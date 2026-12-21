#ifdef FINALVERSE_FIRST_LIGHT
#ifdef __cplusplus
extern "C"
#endif
int fv_first_light_run(int argc, char * _Nullable * _Nonnull argv);
#endif
#import <MetalKit/MetalKit.h>
NS_ASSUME_NONNULL_BEGIN
@interface FVSurface : MTKView
@property(nonatomic,strong,nullable) id radianceEngine;
+ (BOOL)hasRadianceEngine;
+ (BOOL)applyBatch:(NSArray<NSString *> *)commands engine:(id)engine identities:(NSArray<NSString *> *)ids NS_SWIFT_NAME(applyBatch(_:engine:identities:));
+ (BOOL)hasEngine:(NSString*)name;
+ (void)prepareEngine:(NSString*)name recipe:(NSString*)recipe width:(NSUInteger)width height:(NSUInteger)height completion:(void (^)(id _Nullable,NSString * _Nullable))completion NS_SWIFT_NAME(prepareEngine(_:recipe:width:height:completion:));
+ (void)engine:(id)engine action:(NSString*)action NS_SWIFT_NAME(engine(_:action:));
+ (nullable NSDictionary*)statusOf:(id)engine NS_SWIFT_NAME(status(of:));
+ (void)engine:(id)engine key:(NSString*)key down:(BOOL)down NS_SWIFT_NAME(engine(_:key:down:));
+ (nullable NSArray*)annotationsOf:(id)engine NS_SWIFT_NAME(annotations(of:));
+ (nullable NSArray*)entitiesOf:(id)engine NS_SWIFT_NAME(entities(of:));
+ (void)prepareRadiance:(NSString*)recipe width:(NSUInteger)width height:(NSUInteger)height completion:(void (^)(id _Nullable,NSString * _Nullable))completion NS_SWIFT_NAME(prepareRadiance(_:width:height:completion:));
- (void)applyPose:(NSDictionary*)pose sequence:(NSUInteger)sequence;
@property(nonatomic,copy) NSString *frameDirectory;
@property(nonatomic,copy,nullable) void (^firstFrame)(void);
@property(nonatomic) uint64_t arrivalSequence;
@property(nonatomic,readonly) NSUInteger framesShown;
@end
NS_ASSUME_NONNULL_END
