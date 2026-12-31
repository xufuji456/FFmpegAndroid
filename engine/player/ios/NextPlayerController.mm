#import "NextPlayerController.h"

#import <AVFAudio/AVAudioSession.h>
#include <algorithm>
#include <cmath>

#include "NextPlayer.h"
#import "NotificationManager.h"
#import "render/ios/RenderViewProtocol.h"

static int nativeLogLevel(NextLogLevel level) {
    switch (level) {
        case NEXT_LOG_DEBUG:
            return LOG_LEVEL_DEBUG;
        case NEXT_LOG_WARN:
            return LOG_LEVEL_WARN;
        case NEXT_LOG_ERROR:
            return LOG_LEVEL_ERROR;
        default:
            return LOG_LEVEL_INFO;
    }
}

@implementation NextPlayerController {
    
    int _loop;
    int _isAudioSync;
    int _isVideoSync;
    int _isSeekBuffering;
    
    float _rate;
    float _volume;
    
    BOOL _mute;
    BOOL _seeking;
    BOOL _prepared;
    BOOL _enableVTB;
    BOOL _enableHDR;
    BOOL _pauseInBackground;
    
    UIView *_view;
    CGSize _naturalSize;
    NSString *_urlString;
    PlaybackState _state;
    LoadState _loadState;
    NSUInteger _generation;
    ScalingMode _scalingMode;
    NSURL *_securityScopedURL;
    NSInteger _bufferingProgress;
    NotificationManager *_notifications;
    std::shared_ptr<NextPlayer> _mediaPlayer;
    UIView<RedRenderViewProtocol> *_renderView;
    
}

@synthesize shouldAutoplay = _shouldAutoplay;
@synthesize notPauseGlviewBackground = _notPauseGlviewBackground;

- (instancetype)init {
    if ((self = [super init])) {

        static dispatch_once_t once;
        dispatch_once(&once, ^{ globalInit(); });
        _rate = 1;
        _loop = 1;
        _volume = 1;
        _shouldAutoplay = YES;
        _pauseInBackground = YES;
        _scalingMode = ScalingModeAspectFit;
        _view = [[UIView alloc] initWithFrame:CGRectZero];
        _view.backgroundColor = UIColor.blackColor;
        
        _notifications = [NotificationManager new];
        [_notifications addObserver:self selector:@selector(applicationDidEnterBackground:)
                               name:UIApplicationDidEnterBackgroundNotification object:nil];
        [_notifications addObserver:self selector:@selector(audioSessionInterrupted:)
                               name:AVAudioSessionInterruptionNotification object:nil];
    }
    return self;
}

- (instancetype)initWithContentURL:(NSURL *)url withRenderType:(RenderType)renderType {
    if (!url) return nil;
    if ((self = [self init])) [self setContentURL:url];
    return self;
}

- (instancetype)initWithContentURLString:(NSString *)urlString withRenderType:(RenderType)renderType {
    if (!urlString) return nil;
    if ((self = [self init])) [self setContentString:urlString];
    return self;
}

- (UIView *)view {
    return _view;
}

- (void)setContentURL:(NSURL *)url {
    _urlString = [(url.isFileURL ? url.path : url.absoluteString) copy];
}

- (void)setContentString:(NSString *)string {
    _urlString = [string copy];
}

- (void)setContentURLList:(NSString *)string {
    id list = [NSJSONSerialization JSONObjectWithData:
               [string dataUsingEncoding:NSUTF8StringEncoding] options:0 error:nil];
    if ([list isKindOfClass:NSArray.class] && [list count] > 0
        && [list[0] isKindOfClass:NSString.class]) {
        [self setContentString:list[0]];
    } else {
        [self setContentString:string];
    }
}

- (NSString *)getPlayUrl {
    return _urlString;
}

- (void)post:(NSString *)name userInfo:(NSDictionary *)info {
    [NSNotificationCenter.defaultCenter postNotificationName:name object:self userInfo:info];
}

- (void)postState {
    [self post:PlayerStateDidChangeNotification userInfo:nil];
}

- (void)prepareToPlay {
    if (_urlString.length == 0) {
        [self handleEvent:MSG_ON_ERROR arg1:ERROR_URL_INVALID arg2:0];
        return;
    }
    
    [self shutdown];
    NSError *error = nil;
    AVAudioSession *session = AVAudioSession.sharedInstance;
    if (![session setCategory:AVAudioSessionCategoryPlayback mode:AVAudioSessionModeMoviePlayback options:0 error:&error] ||
        ![session setActive:YES error:&error]) {
        [self handleEvent:MSG_ON_ERROR arg1:(int)error.code arg2:0];
        return;
    }
    
    NSURL *url = [_urlString hasPrefix:@"/"] ? [NSURL fileURLWithPath:_urlString] : [NSURL URLWithString:_urlString];
    if ([url startAccessingSecurityScopedResource]) _securityScopedURL = url;
    __weak NextPlayerController *weakSelf = self;
    const NSUInteger generation = _generation;
    _mediaPlayer = NextPlayer::create(0, [weakSelf, generation](NextPlayer *player) -> int32_t {
        while (auto message = player->getMessage(true)) {
            const int event = message->mWhat, arg1 = message->mArg1, arg2 = message->mArg2;
            player->recycleMessage(message);
            dispatch_async(dispatch_get_main_queue(), ^{
                NextPlayerController *owner = weakSelf;
                if (owner && owner->_generation == generation) [owner handleEvent:event arg1:arg1 arg2:arg2];
            });
        }
        return 0;
    });
    
    if (!_mediaPlayer) {
        [self handleEvent:MSG_ON_ERROR arg1:ERROR_OTHER_OOM arg2:0];
        return;
    }
    
    _mediaPlayer->setConfig(CONFIG_TYPE_PLAYER, "loop", int64_t(_loop));
    _mediaPlayer->setConfig(CONFIG_TYPE_PLAYER, "Start-on-prepared", int64_t(0));
    _mediaPlayer->setConfig(CONFIG_TYPE_PLAYER, "enable-accurate-seek", int64_t(0));
    _mediaPlayer->setConfig(CONFIG_TYPE_PLAYER, "enable-vtb", int64_t(_enableVTB));
    _mediaPlayer->setConfig(CONFIG_TYPE_PLAYER, "enable-video-hdr", int64_t(_enableHDR));
    
    _renderView = (UIView<RedRenderViewProtocol> *)_mediaPlayer->initWithFrame(VIDEO_RENDER_SAMPLEBUFFER, _view.bounds);
    if (!_renderView) {
        [self handleEvent:MSG_ON_ERROR arg1:ERROR_RENDER_VIDEO_INIT arg2:0];
        return;
    }
    
    _renderView.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
    _renderView.doNotToggleGlviewPause = _notPauseGlviewBackground;
    [_view addSubview:_renderView];
    [self setScalingMode:_scalingMode];
    int result = _mediaPlayer->setDataSource(_urlString.UTF8String);
    if (result == RESULT_OK)
        result = _mediaPlayer->prepareAsync();
    if (result != RESULT_OK)
        [self handleEvent:MSG_ON_ERROR arg1:result arg2:0];
}

- (void)handleEvent:(int)event arg1:(int)arg1 arg2:(int)arg2 {
    switch (event) {
        case MSG_ON_PREPARED:
            _prepared = YES;
            self.playbackRate = _rate;
            self.playbackVolume = _volume;
            [self setMute:_mute];
            _state = PlaybackStatePaused;
            _loadState = LoadStatePlayable | LoadStatePlaythroughOK;
            if (_shouldAutoplay) [self play];
            [self post:MediaPlayerPreparedNotification userInfo:nil];
            break;
        case MSG_ON_ERROR:
            _prepared = NO;
            _seeking = NO;
            _state = PlaybackStateStopped;
            [self post:PlayerDidFinishNotification
              userInfo:@{PlayerDidFinishReasonUserInfoKey: @(FinishReasonPlaybackError),
                PlayerDidFinishErrorUserInfoKey: @(arg1), PlayerDidFinishDetailErrorKey: @(arg2)}];
            break;
        case MSG_ON_COMPLETED:
            _state = PlaybackStateStopped;
            [self post:PlayerDidFinishNotification
              userInfo:@{PlayerDidFinishReasonUserInfoKey: @(FinishReasonPlaybackEnded)}];
            break;
        case MSG_BUFFER_START:
            _isSeekBuffering = arg1 == 1;
            _loadState = LoadStateStalled;
            [self post:PlayerLoadStateDidChangeNotification userInfo:nil];
            break;
        case MSG_BUFFER_END:
            _isSeekBuffering = 0;
            _loadState = LoadStatePlayable | LoadStatePlaythroughOK;
            [self post:PlayerLoadStateDidChangeNotification userInfo:nil];
            break;
        case MSG_BUFFER_UPDATE:
            _bufferingProgress = std::clamp(arg1, 0, 100);
            break;
        case MSG_VIDEO_SIZE_CHANGED:
            _naturalSize = CGSizeMake(arg1, arg2);
            [self post:PlayerNaturalSizeAvailableNotification userInfo:nil];
            break;
        case MSG_SEEK_COMPLETE:
            _seeking = NO;
            [self post:PlayerDidSeekCompleteNotification userInfo:@{PlayerDidSeekCompleteTargetKey: @(arg1)}];
            break;
        case MSG_VIDEO_SEEK_RENDER_START:
            _isVideoSync = arg1;
            break;
        case MSG_AUDIO_SEEK_RENDER_START:
            _isAudioSync = arg1;
            break;
        case MSG_OPEN_INPUT:
            [self post:PlayerOpenInputNotification userInfo:nil];
            break;
        case MSG_FIND_STREAM_INFO:
            [self post:PlayerFindStreamInfoNotification userInfo:nil];
            break;
        case MSG_COMPONENT_OPEN:
            [self post:PlayerComponentOpenNotification userInfo:nil];
            break;
        case MSG_VIDEO_DECODER_OPEN:
            [self post:PlayerVideoDecoderOpenNotification userInfo:nil];
            break;
        case MSG_VIDEO_RENDER_START:
            [self post:PlayerFirstVideoFrameRenderNotification userInfo:nil];
            break;
        case MSG_AUDIO_RENDER_START:
            [self post:PlayerFirstAudioFrameRenderNotification userInfo:nil];
            break;
        case MSG_VIDEO_DECODE_START:
            [self post:PlayerFirstVideoFrameDecodeNotification userInfo:nil];
            break;
        case MSG_AUDIO_DECODE_START:
            [self post:PlayerFirstAudioFrameDecodeNotification userInfo:nil];
            break;
        default: return;
    }
    [self postState];
}

- (void)play {
    if (_mediaPlayer && _prepared && _mediaPlayer->start() == RESULT_OK) {
        _state = PlaybackStatePlaying;
        _renderView.renderPaused = NO;
        [self postState];
    }
}

- (void)pause {
    if (_mediaPlayer && _prepared && _mediaPlayer->pause() == RESULT_OK) {
        _state = PlaybackStatePaused;
        _renderView.renderPaused = YES;
        [self postState];
    }
}

- (BOOL)isPlaying {
    return _state == PlaybackStatePlaying;
}

- (void)stop {
    if (_mediaPlayer) _mediaPlayer->stop();
    _state = PlaybackStateStopped;
    _prepared = NO;
    [self postState];
}

- (void)shutdown {
    ++_generation;
    _seeking = NO;
    _prepared = NO;
    _state = PlaybackStateStopped;
    _loadState = LoadStateUnknown;
    [_renderView shutdown];
    [_renderView removeFromSuperview];
    _renderView = nil;
    auto player = std::move(_mediaPlayer);
    NSURL *scopedURL = _securityScopedURL;
    _securityScopedURL = nil;
    if (player || scopedURL) dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        if (player) { player->stop(); player->release(); }
        [scopedURL stopAccessingSecurityScopedResource];
    });
}

- (void)dealloc {
    [_notifications removeAllObservers:self];
    auto player = std::move(_mediaPlayer);
    NSURL *scopedURL = _securityScopedURL;
    if (player || scopedURL) dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        if (player) { player->stop(); player->release(); }
        [scopedURL stopAccessingSecurityScopedResource];
    });
}

- (BOOL)isPreparedToPlay {
    return _prepared;
}

- (PlaybackState)playbackState {
    return _seeking ? PlaybackStateSeekingForward : _state;
}

- (LoadState)loadState {
    return _loadState;
}

- (NSInteger)bufferingProgress {
    return _bufferingProgress;
}

- (CGSize)naturalSize {
    return _naturalSize;
}

- (NSTimeInterval)currentPlaybackTime {
    int64_t position = 0;
    if (_mediaPlayer && _prepared) _mediaPlayer->getCurrentPosition(position);
    return position / 1000.0;
}

- (void)setCurrentPlaybackTime:(NSTimeInterval)time {
    [self seekCurrentPlaybackTime:time];
}

- (BOOL)seekCurrentPlaybackTime:(NSTimeInterval)time {
    if (!_mediaPlayer || !_prepared || !std::isfinite(time)) return NO;
    const int result = _mediaPlayer->seekTo(int64_t(std::max(0.0, time) * 1000));
    _seeking = result == RESULT_OK;
    if (_seeking) [self postState];
    return _seeking;
}

- (NSTimeInterval)duration {
    int64_t duration = 0;
    if (_mediaPlayer && _prepared) _mediaPlayer->getDuration(duration);
    return duration / 1000.0;
}

- (int64_t)option:(int)key {
    return _mediaPlayer && _prepared ? _mediaPlayer->getOption(key, int64_t(0)) : 0;
}

- (NSTimeInterval)playableDuration {
    int64_t audio = [self option:OPTION_INT64_AUDIO_CACHE_TIME];
    int64_t video = [self option:OPTION_INT64_VIDEO_CACHE_TIME];
    return self.currentPlaybackTime + (audio > 0 && video > 0
           ? std::min(audio, video) : std::max(audio, video)) / 1000.0;
}

- (float)playbackRate {
    return _rate;
}

- (void)setPlaybackRate:(float)rate {
    if (!std::isfinite(rate) || rate <= 0) return;
    _rate = rate;
    if (_mediaPlayer && _prepared)
        _mediaPlayer->setOption(OPTION_FLOAT_PLAYBACK_RATE, rate);
}

- (float)playbackVolume {
    return _volume;
}

- (void)setPlaybackVolume:(float)volume {
    if (!std::isfinite(volume)) return;
    _volume = std::clamp(volume, 0.0f, 1.0f);
    if (_mediaPlayer && _prepared)
        _mediaPlayer->setVolume(_mute ? 0 : _volume, _mute ? 0 : _volume);
}

- (BOOL)getMute {
    return _mute;
}

- (void)setMute:(BOOL)mute {
    _mute = mute; self.playbackVolume = _volume;
}

- (int)getLoop {
    return _loop;
}

- (void)setLoop:(int)loop {
    _loop = loop; if (_mediaPlayer) _mediaPlayer->setConfig(CONFIG_TYPE_PLAYER, "loop", int64_t(loop));
}

- (int64_t)videoCacheBytes {
    return [self option:OPTION_INT64_CACHE_SIZE];
}

- (int64_t)videoFileSize {
    return [self option:OPTION_INT64_FILE_SIZE];
}

- (int64_t)maxBufferSize {
    return [self option:OPTION_INT64_MAX_BUFFER_SIZE];
}

- (int64_t)videoBufferBytes {
    return [self option:OPTION_INT64_VIDEO_CACHE_SIZE];
}

- (int64_t)audioBufferBytes {
    return [self option:OPTION_INT64_AUDIO_CACHE_SIZE];
}

- (int64_t)cachedDuration {
    return std::max([self option:OPTION_INT64_VIDEO_CACHE_TIME],
                    [self option:OPTION_INT64_AUDIO_CACHE_TIME]);
}

- (float)vDecodeRate {
    return [self option:OPTION_INT64_VIDEO_DECODE_RATE];
}

- (float)vRenderFps {
    return [self option:OPTION_INT64_VIDEO_RENDER_RATE];
}

- (CGFloat)fpsInMeta {
    return _mediaPlayer && _prepared ? _mediaPlayer->getOptionFloat(OPTION_FLOAT_VIDEO_FRAME_RATE, 0) : 0;
}

- (BOOL)isSoftDecoding {
    return [self option:OPTION_INT64_VIDEO_DECODER] == OPTION_STR_DECODER_AVCODEC;
}

- (BOOL)isVideoToolboxOpen {
    return [self option:OPTION_INT64_VIDEO_DECODER] == OPTION_STR_DECODER_VTB; }

- (float)dropPacketRateBeforeDecode {
    return _mediaPlayer && _prepared ? _mediaPlayer->getOptionFloat(OPTION_FLOAT_DROP_PACKET_RATE, 0) : 0;
}

- (float)dropFrameRate {
    return _mediaPlayer && _prepared ? _mediaPlayer->getOptionFloat(OPTION_FLOAT_DROP_FRAME_RATE, 0) : 0;
}

- (int)isSeekBuffering {
    return _isSeekBuffering;
}

- (int)isAudioSync {
    return _isAudioSync;
}

- (int)isVideoSync {
    return _isVideoSync;
}

- (ScalingMode)scalingMode {
    return _scalingMode;
}

- (void)setScalingMode:(ScalingMode)mode {
    _scalingMode = mode;
    switch (mode) {
        case ScalingModeNone:
            _renderView.contentMode = UIViewContentModeCenter;
            break;
        case ScalingModeFill:
            _renderView.contentMode = UIViewContentModeScaleToFill;
            break;
        case ScalingModeAspectFill:
            _renderView.contentMode = UIViewContentModeScaleAspectFill;
            break;
        default:
            _renderView.contentMode = UIViewContentModeScaleAspectFit;
            break;
    }
    [self post:PlayerScalingModeChangedNotification userInfo:nil];
}

- (void)setEnableVTB:(BOOL)enable {
    _enableVTB = enable;
}

- (void)setEnableHDR:(BOOL)enable {
    _enableHDR = enable;
}

- (void)setVideoCacheDir:(NSString *)directory {
    NEXT_LOGW("NextPlayerController", "Cache is not implemented by the engine\n");
}

- (void)setPauseInBackground:(BOOL)pause {
    _pauseInBackground = pause;
}

- (void)applicationDidEnterBackground:(NSNotification *)notification {
    if (_pauseInBackground) [self pause];
}

- (void)audioSessionInterrupted:(NSNotification *)notification {
    if ([notification.userInfo[AVAudioSessionInterruptionTypeKey] unsignedIntegerValue] == AVAudioSessionInterruptionTypeBegan) [self pause];
}

- (NSDictionary *)getVideoDebugInfo {
    return @{@"decoder": self.isVideoToolboxOpen ? @"VideoToolbox" : @"avcodec",
             @"render": @"SampleBuffer",
             @"speed": @(_rate),
             @"position": @(self.currentPlaybackTime),
             @"duration": @(self.duration),
             @"decodeFps": @(self.vDecodeRate),
             @"renderFps": @(self.vRenderFps)};
}

+ (void)setLogCallbackLevel:(NextLogLevel)level {
    ::setLogLevel(nativeLogLevel(level));
}

+ (void)setLogCallback:(NextPlayerLogCallback)callback {
    if (!callback) {
        ::setLogCallback(LogCallback{});
        return;
    }
    
    NextPlayerLogCallback copied = [callback copy];
    ::setLogCallback([copied](int level, const char *tag, const char *message) {
        @autoreleasepool {
            NextLogLevel logLevel = NEXT_LOG_DEBUG;
            switch (level) {
                case LOG_LEVEL_DEBUG:
                    logLevel = NEXT_LOG_DEBUG; break;
                case LOG_LEVEL_WARN:
                    logLevel = NEXT_LOG_WARN; break;
                case LOG_LEVEL_ERROR:
                    logLevel = NEXT_LOG_ERROR; break;
                default:
                    logLevel = NEXT_LOG_INFO; break;
            }
            copied(logLevel, [NSString stringWithUTF8String:tag ? tag : ""],
                   [NSString stringWithUTF8String:message ? message : ""]);
        }
    });
}

@end
