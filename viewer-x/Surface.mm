#import "Surface.h"
#include "../spatial-render/frame_transport.h"

@protocol FVRadianceRenderer <NSObject>
- (id)initWithDevice:(id<MTLDevice>)gpu recipe:(NSString*)recipe width:(NSUInteger)width height:(NSUInteger)height error:(NSError**)error;
- (void)move:(NSDictionary*)pose sequence:(NSUInteger)sequence;
- (BOOL)draw:(MTKView*)view log:(NSFileHandle*)log;
@optional
- (BOOL)applyCaptureBatch:(NSArray<NSString *> *)commands identities:(NSArray<NSString *> *)ids;
- (void)notifyFirstPresentation:(void (^)(void))callback;
- (void)key:(NSString*)key down:(BOOL)down;
- (void)look:(CGPoint)delta;
@end

// The renderer owns scene evaluation. This view owns presentation and native-resolution UI.
@implementation FVSurface {
    fvft::Consumer _consumer;
    id<MTLCommandQueue> _queue;
    id<MTLRenderPipelineState> _pipeline;
    id<MTLTexture> _textures[3];
    dispatch_semaphore_t _available[3];
    id<MTLTexture> _outgoing;
    UInt64 _composedSequence;
    NSFileHandle *_presentationLog;
    CFTimeInterval _blendStart;
    NSUInteger _next, _framesShown;
    CGFloat _dragDistance;   // pointer travel since mouse down: a click picks, a drag looks
}
+ (BOOL)hasRadianceEngine { return NSClassFromString(@"StormRadiance") != nil; }
+ (BOOL)hasEngine:(NSString*)name { return NSClassFromString(name) != nil; }
+ (void)prepareEngine:(NSString*)name recipe:(NSString*)recipe width:(NSUInteger)width height:(NSUInteger)height completion:(void (^)(id,NSString *))completion {
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0),^{
        NSError *error=nil;
        id<FVRadianceRenderer> renderer=[NSClassFromString(name) alloc];
        renderer=[renderer initWithDevice:MTLCreateSystemDefaultDevice() recipe:recipe width:width height:height error:&error];
        dispatch_async(dispatch_get_main_queue(),^{ completion(renderer,error.localizedDescription); });
    });
}
+ (BOOL)applyBatch:(NSArray<NSString *> *)commands engine:(id)engine identities:(NSArray<NSString *> *)ids {
    return [engine respondsToSelector:@selector(applyCaptureBatch:identities:)] &&
        [(id<FVRadianceRenderer>)engine applyCaptureBatch:commands identities:ids];
}
+ (void)engine:(id)engine action:(NSString*)action {
    if([engine respondsToSelector:@selector(action:)]) [engine performSelector:@selector(action:) withObject:action];
}
+ (void)engine:(id)engine key:(NSString*)key down:(BOOL)down { if([engine respondsToSelector:@selector(key:down:)]) [(id<FVRadianceRenderer>)engine key:key down:down]; }
+ (NSDictionary*)statusOf:(id)engine { return [engine respondsToSelector:@selector(status)] ? [engine performSelector:@selector(status)] : nil; }
+ (NSArray*)annotationsOf:(id)engine { return [engine respondsToSelector:@selector(annotations)] ? [engine performSelector:@selector(annotations)] : nil; }
+ (NSArray*)entitiesOf:(id)engine { return [engine respondsToSelector:@selector(entities)] ? [engine performSelector:@selector(entities)] : nil; }
// Engines that own navigation (NEBULA) receive keys and pointer deltas directly: continuous, per-frame motion.
- (BOOL)ownsInput { return [self.radianceEngine respondsToSelector:@selector(key:down:)]; }
- (BOOL)acceptsFirstResponder { return [self ownsInput]; }
- (void)viewDidMoveToWindow { [super viewDidMoveToWindow]; if ([self ownsInput]) [self.window makeFirstResponder:self]; }
- (void)mouseDown:(NSEvent*)e { if ([self ownsInput]) { [self.window makeFirstResponder:self]; _dragDistance=0; } else [super mouseDown:e]; }
- (void)mouseDragged:(NSEvent*)e {
    if (![self ownsInput]) { [super mouseDragged:e]; return; }
    _dragDistance+=hypot(e.deltaX,e.deltaY);
    [self.radianceEngine look:CGPointMake(e.deltaX,e.deltaY)];
}
// HORIZON: a click (not a drag) on a NEBULA world selects the entity under the pointer.
- (void)mouseUp:(NSEvent*)e {
    if (![self ownsInput]) { [super mouseUp:e]; return; }
    if (_dragDistance>4) return;
    NSPoint p=[self convertPoint:e.locationInWindow fromView:nil];
    NSSize s=self.bounds.size; if(s.width<1||s.height<1) return;
    [FVSurface engine:self.radianceEngine action:[NSString stringWithFormat:@"pick:%.5f,%.5f",p.x/s.width,1.0-p.y/s.height]];
}
- (void)keyDown:(NSEvent*)e {
    if (![self ownsInput]) { [super keyDown:e]; return; }
    NSString *k=e.charactersIgnoringModifiers.lowercaseString;
    if (e.modifierFlags & NSEventModifierFlagCommand) { [super keyDown:e]; return; }
    if ([@"wasdqe" rangeOfString:k].location!=NSNotFound && k.length==1) { if(!e.isARepeat)[self.radianceEngine key:k down:YES]; return; }
    if ([k isEqual:@"b"] && !e.isARepeat) { [FVSurface engine:self.radianceEngine action:@"throw"]; return; }
    [super keyDown:e];
}
- (void)keyUp:(NSEvent*)e {
    if (![self ownsInput]) { [super keyUp:e]; return; }
    NSString *k=e.charactersIgnoringModifiers.lowercaseString;
    if ([@"wasdqe" rangeOfString:k].location!=NSNotFound && k.length==1) { [self.radianceEngine key:k down:NO]; return; }
    [super keyUp:e];
}
- (void)flagsChanged:(NSEvent*)e {
    if ([self ownsInput]) [self.radianceEngine key:@"shift" down:(e.modifierFlags & NSEventModifierFlagShift)!=0];
    [super flagsChanged:e];
}
+ (void)prepareRadiance:(NSString*)recipe width:(NSUInteger)width height:(NSUInteger)height completion:(void (^)(id,NSString *))completion {
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0),^{
        NSError *error=nil;
        id<FVRadianceRenderer> renderer=[NSClassFromString(@"StormRadiance") alloc];
        renderer=[renderer initWithDevice:MTLCreateSystemDefaultDevice() recipe:recipe width:width height:height error:&error];
        dispatch_async(dispatch_get_main_queue(),^{ completion(renderer,error.localizedDescription); });
    });
}
- (void)setRadianceEngine:(id)engine {
    if(engine==_radianceEngine)return;
    _radianceEngine=engine;_framesShown=0;
    if([engine respondsToSelector:@selector(notifyFirstPresentation:)]){
        __weak FVSurface *weakSelf=self;
        [(id<FVRadianceRenderer>)engine notifyFirstPresentation:^{
            FVSurface *view=weakSelf;
            if(view.firstFrame)view.firstFrame();
        }];
    }
}
- (void)applyPose:(NSDictionary*)pose sequence:(NSUInteger)seq {
    [(id<FVRadianceRenderer>)self.radianceEngine move:pose sequence:seq];
}
- (instancetype)initWithFrame:(NSRect)rect device:(id<MTLDevice>)device {
    if ((self = [super initWithFrame:rect device:device])) {
        self.preferredFramesPerSecond = 60;
        self.clearColor = MTLClearColorMake(.035,.05,.065,1);
        _queue = [device newCommandQueue];
        NSString *log = NSProcessInfo.processInfo.environment[@"FINALVERSE_PRESENTATION_LOG"];
        if (log && ![NSFileManager.defaultManager fileExistsAtPath:log] &&
            [NSFileManager.defaultManager createFileAtPath:log contents:nil attributes:nil])
            _presentationLog=[NSFileHandle fileHandleForWritingAtPath:log];
        for (auto &slot : _available) slot = dispatch_semaphore_create(1);
        NSString *shader = [NSString stringWithUTF8String:R"(
#include <metal_stdlib>
using namespace metal;
struct Point {float4 p [[position]]; float2 uv;};
vertex Point screen(uint i [[vertex_id]],constant float2& fit [[buffer(0)]]) {
    float2 uv=float2((i<<1)&2,i&2);
    return {float4((uv*2-1)*fit,0,1),float2(uv.x,1-uv.y)};
}
fragment float4 display(Point in [[stage_in]], texture2d<float> tex [[texture(0)]], texture2d<float> previous [[texture(1)]], constant float& weight [[buffer(0)]]) {
    constexpr sampler s(filter::linear,address::clamp_to_edge);
    float3 target=tex.sample(s,in.uv).rgb;
    if (weight>=1) return float4(target,1);
    return float4(mix(previous.sample(s,in.uv).rgb,target,smoothstep(0.f,1.f,weight)),1);
})"];
        NSError *error = nil;
        auto lib = [device newLibraryWithSource:shader options:nil error:&error];
        MTLRenderPipelineDescriptor *desc = [MTLRenderPipelineDescriptor new];
        desc.vertexFunction = [lib newFunctionWithName:@"screen"];
        desc.fragmentFunction = [lib newFunctionWithName:@"display"];
        desc.colorAttachments[0].pixelFormat = self.colorPixelFormat;
        _pipeline = [device newRenderPipelineStateWithDescriptor:desc error:&error];
        if (!_pipeline) NSLog(@"Storm presentation error: %@",error);
    }
    return self;
}
- (void)drawRect:(NSRect)dirty {
    if (self.radianceEngine) {
        if ([(id<FVRadianceRenderer>)self.radianceEngine draw:self log:_presentationLog] && ++_framesShown==1 && self.firstFrame && ![self.radianceEngine respondsToSelector:@selector(notifyFirstPresentation:)])
            dispatch_async(dispatch_get_main_queue(),self.firstFrame);
        return;
    }
    if (!_pipeline || !self.frameDirectory) return;
    if (!_consumer.attached()) {
        NSData *data = [NSData dataWithContentsOfFile:[self.frameDirectory stringByAppendingPathComponent:@"transport.json"]];
        NSDictionary *info = data ? [NSJSONSerialization JSONObjectWithData:data options:0 error:nil] : nil;
        NSString *shm = info[@"shm"], *nonce = info[@"nonce"];
        std::string error;
        if (!shm || !nonce || !_consumer.attach(shm.UTF8String,nonce.UTF8String,error)) return;
    }
    auto slot = _available[_next];
    if (dispatch_semaphore_wait(slot, DISPATCH_TIME_NOW)) return;
    fvft::Acquired f;
    if (!_consumer.acquire(f) || fvft::text(f.meta.context,sizeof f.meta.context) != "4f9d0c8e-0000-5000-8000-0000000000d4" || f.meta.control_sequence == 0 || f.meta.control_sequence < self.arrivalSequence || (f.meta.flags & fvft::AWAITING_TERRAIN)) {
        dispatch_semaphore_signal(slot); return;
    }
    auto drawable = self.currentDrawable;
    auto pass = self.currentRenderPassDescriptor;
    if (!drawable || !pass) { dispatch_semaphore_signal(slot); return; }
    auto w=f.meta.width, h=f.meta.height;
    if (!_textures[_next] || _textures[_next].width != w || _textures[_next].height != h) {
        auto d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:w height:h mipmapped:NO];
        d.usage = MTLTextureUsageShaderRead;
        _textures[_next] = [self.device newTextureWithDescriptor:d];
    }
    if (_composedSequence != self.arrivalSequence) {
        _composedSequence=self.arrivalSequence;
        // Remove the previous texture from the upload ring before retaining it for the dissolve.
        if (_framesShown && !NSWorkspace.sharedWorkspace.accessibilityDisplayShouldReduceMotion) {
            NSUInteger last=(_next+2)%3;
            _outgoing=_textures[last];
            _textures[last]=nil;
        }
        _blendStart=CACurrentMediaTime();
    }
    float weight = _outgoing ? std::min(1.,(CACurrentMediaTime()-_blendStart)/0.38) : 1;
    if (weight>=1) _outgoing=nil;
    auto tex = _textures[_next];
    [tex replaceRegion:MTLRegionMake2D(0,0,w,h) mipmapLevel:0 withBytes:f.pixels bytesPerRow:f.meta.stride];
    auto cb = [_queue commandBuffer];
    auto encoder = [cb renderCommandEncoderWithDescriptor:pass];
    float ratio = (float(w)/h) / (self.drawableSize.width/self.drawableSize.height);
    // Aspect-fill with a symmetrical crop; the HUD stays in logical window coordinates.
    float fit[2] = {std::max(1.f,ratio),std::max(1.f,1.f/ratio)};
    [encoder setRenderPipelineState:_pipeline];
    [encoder setVertexBytes:fit length:sizeof fit atIndex:0];
    [encoder setFragmentTexture:tex atIndex:0];
    [encoder setFragmentTexture:_outgoing ?: tex atIndex:1];
    [encoder setFragmentBytes:&weight length:sizeof weight atIndex:0];
    [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    [encoder endEncoding];
    if (_presentationLog) {
        NSFileHandle *log=_presentationLog;
        uint64_t frame=f.meta.frame_index, sequence=f.meta.control_sequence;
        [drawable addPresentedHandler:^(id<MTLDrawable> d) {
            NSString *row=[NSString stringWithFormat:@"%llu,%llu,%.6f\n",frame,sequence,d.presentedTime];
            @synchronized(log) { [log writeData:[row dataUsingEncoding:NSUTF8StringEncoding]]; }
        }];
    }
    [cb presentDrawable:drawable];
    [cb addCompletedHandler:^(id<MTLCommandBuffer> b){dispatch_semaphore_signal(slot);}];
    [cb commit];
    _next = (_next + 1) % 3;
    if (++_framesShown == 1 && self.firstFrame) dispatch_async(dispatch_get_main_queue(),self.firstFrame);
}
@end
