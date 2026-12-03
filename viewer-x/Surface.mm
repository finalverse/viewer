#import "Surface.h"
#include "../spatial-render/frame_transport.h"

// The renderer owns scene evaluation. This view owns presentation and native-resolution UI.
@implementation FVSurface {
    fvft::Consumer _consumer;
    id<MTLCommandQueue> _queue;
    id<MTLRenderPipelineState> _pipeline;
    id<MTLTexture> _textures[3];
    dispatch_semaphore_t _available[3];
    NSUInteger _next, _framesShown;
}
- (instancetype)initWithFrame:(NSRect)rect device:(id<MTLDevice>)device {
    if ((self = [super initWithFrame:rect device:device])) {
        self.preferredFramesPerSecond = 60;
        self.clearColor = MTLClearColorMake(.035,.05,.065,1);
        _queue = [device newCommandQueue];
        for (auto &slot : _available) slot = dispatch_semaphore_create(1);
        NSString *shader = [NSString stringWithUTF8String:R"(
#include <metal_stdlib>
using namespace metal;
struct Point {float4 p [[position]]; float2 uv;};
vertex Point screen(uint i [[vertex_id]],constant float2& fit [[buffer(0)]]) {
    float2 uv=float2((i<<1)&2,i&2);
    return {float4((uv*2-1)*fit,0,1),float2(uv.x,1-uv.y)};
}
fragment float4 display(Point in [[stage_in]], texture2d<float> tex [[texture(0)]]) {
    constexpr sampler s(filter::linear,address::clamp_to_edge);
    return float4(tex.sample(s,in.uv).rgb,1);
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
    if (!_consumer.acquire(f) || fvft::text(f.meta.context,sizeof f.meta.context) != "4f9d0c8e-0000-5000-8000-0000000000d4" || f.meta.control_sequence == 0) {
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
    [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    [encoder endEncoding];
    [cb presentDrawable:drawable];
    [cb addCompletedHandler:^(id<MTLCommandBuffer> b){dispatch_semaphore_signal(slot);}];
    [cb commit];
    _next = (_next + 1) % 3;
    if (++_framesShown == 1 && self.firstFrame) dispatch_async(dispatch_get_main_queue(),self.firstFrame);
}
@end
