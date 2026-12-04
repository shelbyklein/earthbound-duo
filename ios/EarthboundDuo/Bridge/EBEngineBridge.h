#import <Foundation/Foundation.h>
#import <stdint.h>

NS_ASSUME_NONNULL_BEGIN

typedef NS_ENUM(NSInteger, EBButton) {
    EBButtonB = 0,
    EBButtonY = 1,
    EBButtonSelect = 2,
    EBButtonStart = 3,
    EBButtonUp = 4,
    EBButtonDown = 5,
    EBButtonLeft = 6,
    EBButtonRight = 7,
    EBButtonA = 8,
    EBButtonX = 9,
    EBButtonL = 10,
    EBButtonR = 11
};

typedef NS_ENUM(NSInteger, EBUIAction) {
    EBUIActionNextTab = 0,
    EBUIActionPrevTab = 1,
    EBUIActionScrollUp = 2,
    EBUIActionScrollDown = 3,
    EBUIActionPageLeft = 4,
    EBUIActionPageRight = 5
};

typedef NS_ENUM(NSInteger, EBTouchAction) {
    EBTouchActionDown = 0,
    EBTouchActionMove = 1,
    EBTouchActionUp = 2
};

typedef NS_ENUM(NSInteger, EBHaptic) {
    EBHapticNone = 0,
    EBHapticTick = 1,
    EBHapticClick = 2,
    EBHapticWin = 3,
    EBHapticHit = 4,
    EBHapticEncounter = 5,
    EBHapticSmash = 6,
    EBHapticMortal = 7,
    EBHapticLevelUp = 8,
    EBHapticDefeat = 9
};

typedef NS_ENUM(NSInteger, EBBottomScreenKind) {
    EBBottomScreenKindCompanion = 0,
    EBBottomScreenKindAmbient = 1,
    EBBottomScreenKindKeyboard = 2,
    EBBottomScreenKindBattle = 3,
    EBBottomScreenKindMenu = 4,
    EBBottomScreenKindPowerOff = 5,
    EBBottomScreenKindDefeated = 6
};

@interface EBHTTPRequest : NSObject
@property (nonatomic, readonly) NSInteger requestId;
@property (nonatomic, readonly, copy) NSString *url;
@property (nonatomic, readonly, copy) NSString *postBody;
@property (nonatomic, readonly, copy) NSString *contentType;
@property (nonatomic, readonly, copy) NSString *userAgent;
@property (nonatomic, readonly) BOOL isImage;
@end

typedef void (^EBTopFrameBlock)(const uint32_t *pixels,
                                const uint8_t * _Nullable fixedMask,
                                NSInteger width,
                                NSInteger height,
                                NSInteger shiftX4,
                                NSInteger shiftY4,
                                NSInteger orbitX,
                                NSInteger orbitY,
                                uint64_t generation);

typedef void (^EBBottomFrameBlock)(const uint32_t *pixels,
                                   NSInteger width,
                                   NSInteger height,
                                   NSInteger orbitX,
                                   NSInteger orbitY,
                                   BOOL dimmed,
                                   uint64_t generation);

@interface EBEngineBridge : NSObject

@property (nonatomic, readonly) BOOL isRunning;
@property (nonatomic, readonly) NSInteger topWidth;
@property (nonatomic, readonly) NSInteger topHeight;
@property (nonatomic, readonly) NSInteger bottomWidth;
@property (nonatomic, readonly) NSInteger bottomHeight;
@property (nonatomic, readonly) EBBottomScreenKind currentBottomScreen;
@property (nonatomic, readonly) BOOL isFieldIdle;
@property (nonatomic, readonly) BOOL isAutoRun;
@property (nonatomic, readonly) BOOL isFastForward;
@property (nonatomic, readonly) BOOL hasWalkTarget;
@property (nonatomic, readonly) CGFloat walkTargetNormX;
@property (nonatomic, readonly) CGFloat walkTargetNormY;
@property (nonatomic, readonly) NSInteger stillSeconds;
@property (nonatomic, readonly) uint64_t topGeneration;
@property (nonatomic, readonly) uint64_t bottomGeneration;

- (BOOL)startWithROMPath:(NSString *)romPath saveDirectory:(NSString *)saveDir;
- (void)stop;
- (void)setPaused:(BOOL)paused;
- (void)suspend;

/// Called from CADisplayLink on every display refresh (timestamp in nanoseconds).
- (void)vsyncWithTimestampNanos:(int64_t)timestampNanos;

- (void)setButton:(EBButton)button pressed:(BOOL)pressed;
- (void)releaseAllButtons;
- (void)toggleFastForward;
- (void)setFastForwardToggle:(BOOL)enabled;
- (void)sendTouchX:(NSInteger)x y:(NSInteger)y action:(EBTouchAction)action;
- (void)sendUIAction:(EBUIAction)action NS_SWIFT_NAME(sendUIAction(_:));

/// Touch-to-move on the top game screen (normalized 0..1 coordinates in the game picture).
/// Returns YES if a walk target was set; NO if the tap landed right on Ness (caller should Talk/Check).
- (BOOL)setWalkTargetNormX:(CGFloat)nx y:(CGFloat)ny;
- (void)setFollowFingerNormX:(CGFloat)nx y:(CGFloat)ny;
- (void)clearWalkTarget;
- (void)setBottomDimmed:(BOOL)dimmed;
- (void)setBottomSizeWidth:(NSInteger)width height:(NSInteger)height;
- (void)setTopExtraColumns:(NSInteger)extraColumns;
- (void)setCompanionVisible:(BOOL)visible;
- (void)setTextSpeedMode:(NSInteger)mode;
- (void)setDebugTools:(BOOL)enabled;

/// Returns raw EarthBound ROM 1bpp font data (96 width bytes + 96*32 glyph bytes) once a ROM is loaded.
- (nullable NSData *)copyROMFontData;

/// Lock-free real-time audio pull (called on AVAudioSourceNode render thread).
- (NSInteger)pullAudioFrames:(NSInteger)frameCount
                    intoLeft:(float *)left
                       right:(float *)right;

/// Snapshot readers for Metal texture uploads.
- (void)withTopFrame:(EBTopFrameBlock)block;
- (void)withBottomFrame:(EBBottomFrameBlock)block;

/// Per-frame polled events from the engine.
- (EBHaptic)takeHaptic;
- (BOOL)takeImportRequest;
- (BOOL)takeLoginRequest;

/// Save import (returns Engine::importSave status code: 0 = ok, 1 = invalid, 2 = write failed, 3 = read failed).
- (NSInteger)importSaveData:(NSData * _Nullable)data;

/// RetroAchievements HTTP queue + sign-in.
- (nullable EBHTTPRequest *)takeHTTPRequest;
- (void)completeHTTPRequest:(NSInteger)requestId status:(NSInteger)status body:(NSData * _Nullable)body;
- (void)completeHTTPImageRequest:(NSInteger)requestId
                           width:(NSInteger)width
                          height:(NSInteger)height
                      argbPixels:(const uint32_t * _Nullable)pixels;
- (void)loginRetroAchievementsUser:(NSString *)username password:(NSString *)password;

@end

NS_ASSUME_NONNULL_END
