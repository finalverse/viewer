#import <MetalKit/MetalKit.h>
NS_ASSUME_NONNULL_BEGIN
@interface FVSurface : MTKView
@property(nonatomic,strong,nullable) id radianceEngine;
+ (BOOL)hasRadianceEngine;
+ (void)prepareRadiance:(NSString*)recipe width:(NSUInteger)width height:(NSUInteger)height completion:(void (^)(id _Nullable,NSString * _Nullable))completion NS_SWIFT_NAME(prepareRadiance(_:width:height:completion:));
- (void)applyPose:(NSDictionary*)pose sequence:(NSUInteger)sequence;
@property(nonatomic,copy) NSString *frameDirectory;
@property(nonatomic,copy,nullable) void (^firstFrame)(void);
@property(nonatomic) uint64_t arrivalSequence;
@property(nonatomic,readonly) NSUInteger framesShown;
@end
NS_ASSUME_NONNULL_END
