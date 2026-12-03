#import <MetalKit/MetalKit.h>
NS_ASSUME_NONNULL_BEGIN
@interface FVSurface : MTKView
@property(nonatomic,copy) NSString *frameDirectory;
@property(nonatomic,copy,nullable) void (^firstFrame)(void);
@property(nonatomic) uint64_t arrivalSequence;
@property(nonatomic,readonly) NSUInteger framesShown;
@end
NS_ASSUME_NONNULL_END
