#import "NextMediaPlayer.h"

typedef NS_ENUM(NSInteger, NextLogLevel) {
    NEXT_LOG_DEFAULT = 1,
    NEXT_LOG_DEBUG   = 2,
    NEXT_LOG_INFO    = 3,
    NEXT_LOG_WARN    = 4,
    NEXT_LOG_ERROR   = 5
};

typedef void (^NextPlayerLogCallback)(NextLogLevel level, NSString *tag, NSString *message);

@interface NextPlayerController : NSObject <NextMediaPlayer>

- (instancetype)initWithContentURL:(NSURL *)url withRenderType:(RenderType)renderType;

- (instancetype)initWithContentURLString:(NSString *)urlString withRenderType:(RenderType)renderType;

- (void)stop;

+ (void)setLogCallbackLevel:(NextLogLevel)level;

+ (void)setLogCallback:(NextPlayerLogCallback)callback;

@end
