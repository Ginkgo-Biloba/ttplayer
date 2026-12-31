#import "MetalVisual.h"
#import "FullscreenLyrics.h"
#include <memory>
#include <stdexcept>
#include "dream/DreamCore.hpp"
#import "dream/StrokeBuffers.h"

namespace {
using Texture = id<MTLTexture>;
using Command = id<MTLCommandBuffer>;
using Pipeline = id<MTLRenderPipelineState>;
using Encoder = id<MTLRenderCommandEncoder>;

void check(id object, NSError *error = nil) {
  if (!object) throw std::runtime_error(error ? error.localizedDescription.UTF8String : "无法创建 Metal 资源");
}

struct Pipelines {
  id<MTLDevice> device;
  id<MTLCommandQueue> queue;
  Pipeline copy, spectrum, trail, wave, stroke, lyric;
  id<MTLComputePipelineState> map, warp;
  id<MTLBuffer> table;
  explicit Pipelines(id<MTLDevice> dev) : device(dev) {
    static const char source[] =
#include "dream/Feedback.metal.inc"
#include "dream/DreamHD.metal.inc"
#include "Visual.metal.inc"
#include "Lyrics.metal.inc"
    ;
    queue = [dev newCommandQueue];
    check(queue);
    NSError *error = nil;
    auto lib = [dev newLibraryWithSource:[NSString stringWithUTF8String:source] options:nil error:&error];
    check(lib, error);
    auto pipeline = [&](NSString *vertex, NSString *fragment, bool blend, bool add = false) {
      auto desc = [MTLRenderPipelineDescriptor new];
      desc.vertexFunction = [lib newFunctionWithName:vertex];
      desc.fragmentFunction = [lib newFunctionWithName:fragment];
      auto attachment = desc.colorAttachments[0];
      attachment.pixelFormat = add ? MTLPixelFormatRGBA8Unorm : MTLPixelFormatBGRA8Unorm;
      attachment.blendingEnabled = blend;
      attachment.sourceRGBBlendFactor = attachment.sourceAlphaBlendFactor = MTLBlendFactorOne;
      attachment.destinationRGBBlendFactor = attachment.destinationAlphaBlendFactor =
        add ? MTLBlendFactorOne : MTLBlendFactorOneMinusSourceAlpha;
      NSError *err = nil;
      auto result = [dev newRenderPipelineStateWithDescriptor:desc error:&err];
      check(result, err);
      return result;
    };
    lyric = pipeline(@"lyricVertex", @"lyricFragment", true);
    copy = pipeline(@"screenQuad", @"copyFrame", true);
    spectrum = pipeline(@"screenQuad", @"spectrum", false);
    trail = pipeline(@"screenQuad", @"trail", false);
    wave = pipeline(@"waveVertex", @"waveColor", true);
    stroke = pipeline(@"strokeVertex", @"strokeLight", true, true);
    auto compute = [&](NSString *name) {
      NSError *err = nil;
      auto result = [dev newComputePipelineStateWithFunction:[lib newFunctionWithName:name] error:&err];
      check(result, err);
      return result;
    };
    map = compute(@"buildMap");
    warp = compute(@"warpHD");
    table = [dev newBufferWithLength:65536 * sizeof(int) options:MTLResourceStorageModeShared];
    check(table);
    lab::DreamCore::initSine(static_cast<int *>(table.contents));
  }

  Texture texture(int width, int height, MTLPixelFormat format = MTLPixelFormatBGRA8Unorm) {
    auto d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:format width:width height:height mipmapped:NO];
    d.storageMode = MTLStorageModePrivate;
    d.usage = MTLTextureUsageShaderRead | (format == MTLPixelFormatRGBA16Float ?
      MTLTextureUsageShaderWrite : MTLTextureUsageRenderTarget);
    auto tex = [device newTextureWithDescriptor:d];
    check(tex);
    return tex;
  }
};

Encoder begin(Command cmd, Texture target, bool black = false) {
  auto pass = [MTLRenderPassDescriptor renderPassDescriptor];
  auto color = pass.colorAttachments[0];
  color.texture = target;
  color.loadAction = MTLLoadActionClear;
  color.storeAction = MTLStoreActionStore;
  color.clearColor = MTLClearColorMake(0, 0, 0, black ? 1 : 0);
  auto e = [cmd renderCommandEncoderWithDescriptor:pass];
  check(e);
  return e;
}

void quad(Encoder enc, Pipeline pipeline) {
  [enc setRenderPipelineState:pipeline];
  [enc drawPrimitives:MTLPrimitiveTypeTriangleStrip vertexStart:0 vertexCount:4];
}

// 复用 VisualLab 的控制器和反馈算法。纹理留在 GPU，所有通道使用同一命令队列。
struct Dream {
  lab::DreamCore core;
  Texture lights, history, next, maps, spare;
  int width, height;
  Dream(Pipelines &gpu, int w, int h, int limit)
      : core(std::clamp(w,16,4096), std::clamp(h,16,4096), limit), width(w), height(h) {
    lights = gpu.texture(w, h, MTLPixelFormatRGBA8Unorm);
    history = gpu.texture(w, h, MTLPixelFormatRGBA16Float);
    next = gpu.texture(w, h, MTLPixelFormatRGBA16Float);
    maps = gpu.texture(core.size.width, core.size.height, MTLPixelFormatRGBA16Float);
    spare = gpu.texture(core.size.width, core.size.height, MTLPixelFormatRGBA16Float);
  }

  Texture render(Pipelines &gpu, Command cmd, const visual::Frame &f, visual::StrokeBuffers &buffers) {
    const auto frame = core.prepare(std::span(f.samples).first<1024>(), f.dt);
    const auto &p = frame.params;
    auto strokes = buffers.upload(cmd, frame.strokes);
    if (!frame.strokes.empty()) check(strokes);
    auto enc = begin(cmd, lights);
    if (strokes) {
      float dims[] = {float(p.width), float(p.height), float(width), float(height)};
      [enc setRenderPipelineState:gpu.stroke];
      [enc setVertexBuffer:strokes offset:0 atIndex:0];
      [enc setVertexBytes:dims length:sizeof(dims) atIndex:1];
      [enc drawPrimitives:MTLPrimitiveTypeTriangleStrip vertexStart:0 vertexCount:4 instanceCount:frame.strokes.size()];
    }
    [enc endEncoding];
    auto compute = [&](id<MTLComputePipelineState> pipe) {
      auto e = [cmd computeCommandEncoder];
      check(e);
      [e setComputePipelineState:pipe];
      [e setBytes:&p length:sizeof(p) atIndex:0];
      return e;
    };
    auto dispatch = [](id<MTLComputeCommandEncoder> e, int w, int h) {
      [e dispatchThreads:MTLSizeMake(w,h,1) threadsPerThreadgroup:MTLSizeMake(32,8,1)];
      [e endEncoding];
    };
    if (p.rebuild) {
      auto e = compute(gpu.map);
      [e setTexture:maps atIndex:0];
      [e setTexture:spare atIndex:1];
      [e setBuffer:gpu.table offset:0 atIndex:1];
      dispatch(e, p.width, p.height);
      std::swap(maps, spare);
    }
    auto e = compute(gpu.warp);
    [e setTexture:history atIndex:0];
    [e setTexture:next atIndex:1];
    [e setTexture:lights atIndex:2];
    [e setTexture:maps atIndex:3];
    dispatch(e, width, height);
    std::swap(history, next);
    return history;
  }
};

struct Scene {
  std::unique_ptr<Dream> dream;
  visual::StrokeBuffers strokeBuffers;
  Texture buffer, previous;
  int width = 0, height = 0, mode = 0, limit = 0;

  Texture render(Pipelines &gpu, Command cmd, const visual::Frame &f, int w, int h, float stroke) {
    // 暂停时即使更改分屏或窗口尺寸，也只缩放最后一帧。
    if (f.paused && mode == f.mode) {
      if (mode == 1 && dream) return dream->history;
      if (mode == 3 && previous) return previous;
    }
    if (width != w || height != h || mode != f.mode || limit != f.logicalPixels) {
      dream.reset();
      buffer = previous = nil;
      width = w;
      height = h;
      mode = f.mode;
      limit = f.logicalPixels;
    }
    if (mode == 1) {
      if (!f.playing && !f.paused) dream.reset();
      if (f.paused || !f.playing || f.samples.size() < 1024) return dream ? dream->history : nil;
      if (!dream) dream = std::make_unique<Dream>(gpu, w, h, limit);
      return dream->render(gpu, cmd, f, strokeBuffers);
    }
    if (mode == 3 && f.paused) return previous;
    if (!buffer) buffer = gpu.texture(w, h);
    auto enc = begin(cmd, buffer);
    if (mode == 2 && !f.bars.empty() && f.bars.size() == f.peaks.size()) {
      simd_float4 data[] = {f.peak, f.top, f.mid, f.bottom, {float(f.bars.size()), float(h), 0, 0}};
      [enc setFragmentBytes:data length:sizeof(data) atIndex:0];
      [enc setFragmentBytes:f.bars.data() length:f.bars.size()*sizeof(float) atIndex:1];
      [enc setFragmentBytes:f.peaks.data() length:f.peaks.size()*sizeof(float) atIndex:2];
      quad(enc, gpu.spectrum);
    } else if (mode == 3) {
      if (previous && f.fade) {
        const float rates[] = {0, .8f, .5f, .2f};
        float decay = std::pow(rates[f.fade], f.dt);
        [enc setFragmentTexture:previous atIndex:0];
        [enc setFragmentBytes:&decay length:sizeof(decay) atIndex:0];
        quad(enc, gpu.trail);
      }
      if (f.playing && f.samples.size() > 1) {
        float dims[] = {float(w), float(h), float(f.samples.size()), std::clamp(stroke,.5f,32.f)};
        [enc setRenderPipelineState:gpu.wave];
        [enc setVertexBytes:f.samples.data() length:f.samples.size()*sizeof(float) atIndex:0];
        [enc setVertexBytes:dims length:sizeof(dims) atIndex:1];
        [enc setFragmentBytes:&f.wave length:sizeof(f.wave) atIndex:0];
        [enc drawPrimitives:MTLPrimitiveTypeTriangleStrip vertexStart:0 vertexCount:4 instanceCount:f.samples.size()-1];
      }
    }
    [enc endEncoding];
    if (mode == 3) {
      std::swap(buffer, previous);
      return previous;
    }
    return buffer;
  }
};
}

@implementation MetalVisual {
  Scene _scene;
  BOOL _failed;
}
- (instancetype)initWithFrame:(NSRect)rect device:(id<MTLDevice>)device {
  if (!(self = [super initWithFrame:rect device:device])) return nil;
  self.paused = YES;
  self.enableSetNeedsDisplay = NO;
  self.autoResizeDrawable = NO;
  self.layer.opaque = NO;
  return self;
}
- (NSView *)hitTest:(NSPoint)p { return _embedded ? nil : [super hitTest:p]; }
- (void)resetHistory { _scene = Scene{}; }
- (void)presentFrame:(const visual::Frame &)frame layout:(visual::Layout)layout cover:(Texture)cover {
  if (_failed || !self.device || !self.window) return;
  try {
    CGSize size = [self convertRectToBacking:self.bounds].size;
    size = CGSizeMake(round(size.width), round(size.height));
    if (size.width < 1 || size.height < 1) return;
    if (!CGSizeEqualToSize(size,self.drawableSize)) self.drawableSize = size;
    // 手动获取 drawable 时，MTKView 的缓存尺寸可能与 CAMetalLayer 不同。
    // 先同步图层，再按本帧实际纹理划分区域，避免缩放或跨屏时裁切。
    CAMetalLayer *layer = (CAMetalLayer *)self.layer;
    if (!CGSizeEqualToSize(size,layer.drawableSize)) layer.drawableSize = size;
    auto drawable = [layer nextDrawable];
    if (!drawable) return;
    Texture output = drawable.texture;
    auto cmd = [self encodeFrame:frame layout:layout cover:cover output:output];
    [cmd presentDrawable:drawable];
    [cmd commit];
  } catch (const std::exception &error) {
    NSLog(@"视觉效果初始化失败：%s", error.what());
    _failed = YES;
  }
}

- (Command)encodeFrame:(const visual::Frame &)frame layout:(visual::Layout)layout
                 cover:(Texture)cover output:(Texture)output {
  static Pipelines gpu(self.device);
  auto cmd = [gpu.queue commandBuffer];
  CGSize size = CGSizeMake(output.width,output.height);
  CGRect rect = visual::region(layout.content,layout.position,layout.lyricPercent,size);
  CGRect lyrics = visual::lyricRegion(layout,size);
  bool overlap = CGRectEqualToRect(lyrics,rect);
  Texture image = nil;
  if (!CGRectIsEmpty(rect) && frame.mode) {
    if (frame.mode == 4) {
      image = cover;
      if (image) {
        double fit = std::min(rect.size.width/image.width, rect.size.height/image.height);
        rect = CGRectMake(CGRectGetMidX(rect)-image.width*fit/2, CGRectGetMidY(rect)-image.height*fit/2,
                          image.width*fit, image.height*fit);
      }
    } else {
      CGSize target = visual::renderSize(rect.size,layout.renderPercent);
      float line = _embedded ? std::max(.6,frame.width*std::min(1.,NSHeight(self.bounds)/480.)) *
                                 target.height/NSHeight(self.bounds) : frame.width*target.height/rect.size.height;
      image = _scene.render(gpu,cmd,frame,target.width,target.height,line);
    }
  }
  auto enc = begin(cmd, output, !_embedded && !(layout.content == 1 && _lyrics.transparent));
  if (image) {
    [enc setViewport:MTLViewport{rect.origin.x,rect.origin.y,rect.size.width,rect.size.height,0,1}];
    float flip = frame.mode == 1;
    [enc setFragmentBytes:&flip length:sizeof(flip) atIndex:0];
    [enc setFragmentTexture:image atIndex:0];
    quad(enc, gpu.copy);
  }
  if (!CGRectIsEmpty(lyrics) && (frame.playing || frame.paused))
    [_lyrics encode:enc pipeline:gpu.lyric rect:lyrics scale:MAX(1.,self.window.backingScaleFactor)
             overlapping:overlap];
  [enc endEncoding];
  return cmd;
}
@end
