
#import <Foundation/Foundation.h>
#import <UIKit/UIKit.h>

typedef NS_ENUM(NSInteger, ScalingMode) {
    ScalingModeNone,
    ScalingModeFill,
    ScalingModeAspectFit,
    ScalingModeAspectFill
};

typedef NS_ENUM(NSInteger, PlaybackState) {
    PlaybackStateStopped,
    PlaybackStatePlaying,
    PlaybackStatePaused,
    PlaybackStateInterrupted,
    PlaybackStateSeekingForward,
    PlaybackStateSeekingBackward
};

typedef NS_OPTIONS(NSUInteger, LoadState) {
    LoadStateUnknown,
    LoadStatePlayable = 1 << 0,
    LoadStatePlaythroughOK = 1 << 1,
    LoadStateStalled = 1 << 2
};

typedef NS_ENUM(NSInteger, FinishReason) {
    FinishReasonPlaybackEnded,
    FinishReasonPlaybackError,
    FinishReasonUserExited
};

typedef NS_ENUM(NSInteger, VideoFirstRenderingReason) {
    VideoFirstRenderingReasonStart,
    VideoFirstRenderingReasonWaitStart
};

typedef NS_ENUM(NSUInteger, RenderType) {
    RenderTypeOpenGL,
    RenderTypeMetal,
    RenderTypeSampleBuffer
};

#pragma mark NextMediaPlayer

@protocol NextMediaPlayer <NSObject>

@property(nonatomic, readonly) UIView *view;
@property(nonatomic) NSTimeInterval currentPlaybackTime;
@property(nonatomic, readonly) NSTimeInterval duration;
@property(nonatomic, readonly) NSTimeInterval playableDuration;
@property(nonatomic, readonly) NSInteger bufferingProgress;
@property(nonatomic, readonly) BOOL isPreparedToPlay;
@property(nonatomic, readonly) PlaybackState playbackState;
@property(nonatomic, readonly) LoadState loadState;
@property(nonatomic, readonly) int isSeekBuffering;
@property(nonatomic, readonly) int isAudioSync;
@property(nonatomic, readonly) int isVideoSync;

@property(nonatomic, readonly) int64_t videoCacheBytes;
@property(nonatomic, readonly) int64_t videoFileSize;
@property(nonatomic, readonly) int64_t maxBufferSize;
@property(nonatomic, readonly) int64_t videoBufferBytes;
@property(nonatomic, readonly) int64_t audioBufferBytes;
@property(nonatomic, readonly) int64_t cachedDuration;

@property(nonatomic, readonly) float vDecodeRate;
@property(nonatomic, readonly) float vRenderFps;
@property(nonatomic, readonly) CGSize naturalSize;

@property(nonatomic) BOOL shouldAutoplay;
@property(nonatomic) ScalingMode scalingMode;

@property(nonatomic) float playbackRate;
@property(nonatomic) float playbackVolume;

@property(nonatomic, readonly) CGFloat fpsInMeta;
@property(nonatomic, readonly) BOOL isSoftDecoding;
@property(nonatomic) BOOL notPauseGlviewBackground;


- (void)setContentURL:(NSURL *)URL;

- (void)setContentString:(NSString *)aString;

- (void)setContentURLList:(NSString *)aString;

- (void)prepareToPlay;

- (void)play;

- (void)pause;

- (BOOL)isPlaying;

- (void)shutdown;

- (void)setPauseInBackground:(BOOL)pause;

- (NSString *)getPlayUrl;

- (BOOL)seekCurrentPlaybackTime:(NSTimeInterval)aCurrentPlaybackTime;

- (float)dropPacketRateBeforeDecode;

- (float)dropFrameRate;

- (int)getLoop;

- (void)setLoop:(int)loop;

- (BOOL)getMute;

- (void)setMute:(BOOL)muted;

- (void)setVideoCacheDir:(NSString *)dir;

- (void)setEnableHDR:(BOOL)enable;

- (void)setEnableVTB:(BOOL)enable;

- (BOOL)isVideoToolboxOpen;

- (NSDictionary *)getVideoDebugInfo;

@end

#pragma mark - Notifications

#ifdef __cplusplus
#define OPEN_EXTERN extern "C" __attribute__((visibility("default")))
#else
#define OPEN_EXTERN extern __attribute__((visibility("default")))
#endif

OPEN_EXTERN NSString *const PlayerDidFinishNotification;
OPEN_EXTERN NSString *const MediaPlayerPreparedNotification;
OPEN_EXTERN NSString *const PlayerStateDidChangeNotification;
OPEN_EXTERN NSString *const PlayerLoadStateDidChangeNotification;
OPEN_EXTERN NSString *const PlayerScalingModeChangedNotification;
OPEN_EXTERN NSString *const PlayerNaturalSizeAvailableNotification;


OPEN_EXTERN NSString *const PlayerOpenInputNotification;
OPEN_EXTERN NSString *const PlayerComponentOpenNotification;
OPEN_EXTERN NSString *const PlayerFindStreamInfoNotification;
OPEN_EXTERN NSString *const PlayerVideoDecoderOpenNotification;
OPEN_EXTERN NSString *const PlayerFirstVideoFrameRenderNotification;
OPEN_EXTERN NSString *const PlayerFirstAudioFrameRenderNotification;
OPEN_EXTERN NSString *const PlayerFirstAudioFrameDecodeNotification;
OPEN_EXTERN NSString *const PlayerFirstVideoFrameDecodeNotification;

OPEN_EXTERN NSString *const PlayerCacheDidFinishNotification;
OPEN_EXTERN NSString *const PlayerDidSeekCompleteNotification;

OPEN_EXTERN NSString *const PlayerDidFinishDetailErrorKey;
OPEN_EXTERN NSString *const PlayerDidSeekCompleteTargetKey;
OPEN_EXTERN NSString *const PlayerDidFinishErrorUserInfoKey;
OPEN_EXTERN NSString *const PlayerDidFinishReasonUserInfoKey;
