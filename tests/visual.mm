#import "MetalVisual.h"
#include "dream/DreamCore.hpp"
#import "dream/StrokeBuffers.h"
#import <QuartzCore/CAMetalLayer.h>
#import "VisualController.h"
#import "AppearanceSettings.h"
#import "Playback.h"
#import "SkinController.h"
#import "SkinPanel.h"
#include "SilentWav.hpp"
#include <fileref.h>
#include <tvariant.h>
#include <unistd.h>

#define CHECK(x) do { if (!(x)) { NSLog(@"失败，第 %d 行：%s", __LINE__, #x); return 1; } } while (0)

static bool run(NSMenu *menu, NSInteger tag) {
  [menu update];
  NSMenuItem *item = [menu itemWithTag:tag];
  return item.enabled && [NSApp sendAction:item.action to:item.target from:item];
}

// 仅给临时目录内的静音 WAV 嵌入测试封面。宽度用来区分异步返回的两张图。
static bool writeCoverWav(const std::filesystem::path &path, int width) {
  writeSilentWav(path);
  auto rep = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:nullptr pixelsWide:width pixelsHigh:8
    bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace
    bitmapFormat:0 bytesPerRow:width*4 bitsPerPixel:32];
  memset(rep.bitmapData,255,rep.bytesPerRow*8);
  auto data = [rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
  TagLib::VariantMap picture{
    {"data",TagLib::ByteVector((const char *)data.bytes,data.length)},
    {"mimeType","image/png"}, {"pictureType","Front Cover"}
  };
  TagLib::FileRef file(path.c_str(),false);
  return !file.isNull() && file.setComplexProperties("PICTURE",{picture}) && file.save();
}

static int coverTests(SkinController *skins, Playback *playback, const std::filesystem::path &root) {
  auto first = root/"甲.wav", second = root/"乙.wav", cue = root/"album.cue";
  CHECK(writeCoverWav(first,16) && writeCoverWav(second,24));
  std::ofstream(cue) << "FILE \"test.wav\" WAVE\n TRACK 01 AUDIO\n INDEX 01 00:00:00\n"
                        "FILE \"乙.wav\" WAVE\n TRACK 02 AUDIO\n INDEX 01 00:00:00\n";
  auto list = playback.library.active();
  list.insert(1,playlist::collect({first,second,cue},false,true));
  CHECK(list.rows.size()==5 && [playback saveList:list]);
  CHECK([skins.visual save:@{@"visual_mode":@4} section:@"visual"]);
  auto width = [&]() -> NSUInteger {
    id<MTLTexture> texture = [skins.visual valueForKey:@"cover"];
    return texture.width;
  };
  auto waitFor = [&](NSUInteger target) {
    for (int i=0; i<100 && width()!=target; ++i)
      [NSRunLoop.mainRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:.01]];
    return width()==target;
  };
  CHECK([playback playRow:0] && !width());
  CHECK([playback playRow:1] && waitFor(16));
  CHECK([playback playRow:2] && waitFor(24));
  CHECK([playback playRow:0] && !width());
  CHECK([playback playRow:1] && [playback playRow:2] && [playback playRow:1] && waitFor(16));
  CHECK([playback playRow:3] && !width());
  CHECK([playback playRow:4] && waitFor(24));
  return 0;
}

// 只读回本测试窗口的 drawable。单测离屏纹理无法发现图层按逻辑点分配的问题。
@interface DrawableProbe : MetalVisual
@property(nonatomic, strong) id<MTLTexture> snapshot;
@property(nonatomic, strong) id<MTLCommandBuffer> command;
@end

@implementation DrawableProbe
- (id<MTLCommandBuffer>)encodeFrame:(const visual::Frame &)frame layout:(visual::Layout)layout
                             cover:(id<MTLTexture>)cover output:(id<MTLTexture>)output {
  _command = [super encodeFrame:frame layout:layout cover:cover output:output];
  auto desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:output.pixelFormat
    width:output.width height:output.height mipmapped:NO];
  desc.storageMode = MTLStorageModeShared;
  _snapshot = [self.device newTextureWithDescriptor:desc];
  auto copy = [_command blitCommandEncoder];
  [copy copyFromTexture:output toTexture:_snapshot];
  [copy endEncoding];
  return _command;
}
@end

static int drawableTests() {
  auto window = [[NSWindow alloc] initWithContentRect:NSMakeRect(0,0,400,240)
    styleMask:NSWindowStyleMaskBorderless backing:NSBackingStoreBuffered defer:NO];
  window.alphaValue = 0;
  window.ignoresMouseEvents = YES;
  [window orderBack:nil];
  auto device = MTLCreateSystemDefaultDevice();
  auto desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
    width:2 height:2 mipmapped:NO];
  auto cover = [device newTextureWithDescriptor:desc];
  uint32_t corners[] = {0xffff0000,0xff00ff00,0xffffff00,0xff0000ff};
  [cover replaceRegion:MTLRegionMake2D(0,0,2,2) mipmapLevel:0 withBytes:corners bytesPerRow:8];
  for (int zoom : {0,100,125,150,175,200,250}) @autoreleasepool {
    NSRect bounds = NSMakeRect(0,0,400,240);
    auto view = [[DrawableProbe alloc] initWithFrame:zoom ? NSMakeRect(20,0,90,90) : bounds device:device];
    view.framebufferOnly = NO;
    if (zoom) {
      window.contentView = [[NSView alloc] initWithFrame:bounds];
      window.contentView.bounds = NSMakeRect(0,0,40000./zoom,24000./zoom);
      view.embedded = YES;
      [window.contentView addSubview:view];
    } else window.contentView = view;
    auto size = [view convertRectToBacking:view.bounds].size;
    int w = lround(size.width), h = lround(size.height);
    visual::Frame frame;
    frame.playing = true;
    frame.wave = {0,1,1,1};
    frame.samples.assign(512,0);
    frame.bottom = frame.mid = frame.top = {0,1,0,1};
    frame.peaks.assign(128,0);
    for (int i=0; i<128; ++i) frame.bars.push_back((i+1)/128.f);
    std::vector<uint32_t> pixels(w*h);
    auto draw = [&](int mode, int percent = 100) {
      frame.mode = mode;
      view.command = nil;
      [view presentFrame:frame layout:visual::Layout{2,0,100,percent} cover:cover];
      [view.command waitUntilCompleted];
      if (!view.command || view.command.error || view.snapshot.width != NSUInteger(w) ||
          view.snapshot.height != NSUInteger(h)) return false;
      [view.snapshot getBytes:pixels.data() bytesPerRow:w*4 fromRegion:MTLRegionMake2D(0,0,w,h) mipmapLevel:0];
      return true;
    };
    CHECK(draw(4));
    auto originalCover = pixels;
    CHECK(draw(4,25) && pixels == originalCover);
    int left = (w-h)/2, right = left+h-1;
    CHECK(pixels[left] == corners[0] && pixels[right] == corners[1]);
    CHECK(pixels[(h-1)*w+left] == corners[2] && pixels[(h-1)*w+right] == corners[3]);
    CHECK(draw(3));
    CHECK(pixels[(h/2)*w+w/2] == 0xff00ffff && !(pixels[(h-1)*w+w/2] & 0xffffff));
    CHECK(draw(2));
    CHECK(!(pixels[(h/2)*w+w/4] & 0xffffff) && pixels[(h/2)*w+3*w/4] == 0xff00ff00);
  }
  [window orderOut:nil];
  return 0;
}

static int dreamCoreTests() {
  lab::DreamCore small(180,180,visual::pixels[5],11);
  lab::DreamCore large(3840,2160,visual::pixels[5],11);
  float samples[1024]{};
  auto a = small.prepare(samples,1.f/60);
  auto b = large.prepare(samples,1.f/60);
  CHECK(a.params.width == 180 && a.params.height == 180);
  CHECK(b.params.width == 960 && b.params.height == 540);
  CHECK(a.params.rebuild == 2 && b.params.rebuild == 2);
  CHECK(!a.strokes.empty() && !b.strokes.empty());
  CHECK(a.strokes.data() != b.strokes.data());
  // 位移表已初始化，后续静音帧无需 Metal 回写控制器。
  CHECK(small.prepare(samples,1.f/60).params.rebuild == 0);
  CHECK(large.prepare(samples,1.f/60).params.rebuild == 0);
  return 0;
}

static int strokeBufferTests(id<MTLDevice> device) {
  visual::StrokeBuffers buffers;
  auto queue = [device newCommandQueue];
  std::vector<lab::Stroke> points(10);
  auto first = [queue commandBuffer];
  CHECK(!buffers.upload(first, {}));
  auto initial = buffers.upload(first, points);
  CHECK(initial && initial.length >= 1024 * sizeof(lab::Stroke));
  [first commit];
  [first waitUntilCompleted];
  CHECK(!first.error);

  auto second = [queue commandBuffer];
  points[0].rgb = 0x123456;
  auto reused = buffers.upload(second, points);
  CHECK(reused == initial);
  // 前一帧还没有提交，新帧不能覆盖它。
  auto third = [queue commandBuffer];
  points[0].rgb = 0xabcdef;
  auto other = buffers.upload(third, points);
  CHECK(other && other != reused);
  CHECK(static_cast<const lab::Stroke *>(reused.contents)->rgb == 0x123456);
  CHECK(static_cast<const lab::Stroke *>(other.contents)->rgb == 0xabcdef);
  [second commit];
  [second waitUntilCompleted];
  CHECK(!second.error);

  points.resize(reused.length / sizeof(lab::Stroke) + 1);
  points.back().rgb = 0xff00ff;
  auto fourth = [queue commandBuffer];
  auto grown = buffers.upload(fourth, points);
  CHECK(grown && grown.length >= points.size() * sizeof(lab::Stroke));
  CHECK(static_cast<const lab::Stroke *>(grown.contents)[points.size()-1].rgb == 0xff00ff);
  // 模拟切换效果，在旧帧结束前销毁原缓存。
  buffers = visual::StrokeBuffers{};
  [third commit];
  [fourth commit];
  [third waitUntilCompleted];
  [fourth waitUntilCompleted];
  CHECK(!third.error && !fourth.error);
  return 0;
}

static int renderTests() {
  using namespace visual;
  CGSize size = CGSizeMake(800,450);
  CHECK(CGRectIsEmpty(region(1,0,100,size)));
  CHECK(CGRectEqualToRect(region(2,4,25,size),CGRectMake(0,0,800,450)));
  CHECK(CGRectEqualToRect(region(3,1,40,size),CGRectMake(0,180,800,270)));
  CHECK(CGRectEqualToRect(region(3,2,40,size),CGRectMake(0,0,800,270)));
  CHECK(CGRectEqualToRect(region(3,3,25,size),CGRectMake(200,0,600,450)));
  CHECK(CGRectEqualToRect(region(3,4,25,size),CGRectMake(0,0,600,450)));
  CHECK(CGRectEqualToRect(region(3,1,100,size),CGRectMake(0,0,800,450)));
  CHECK(CGSizeEqualToSize(renderSize(size,50),CGSizeMake(400,225)));
  CHECK(CGSizeEqualToSize(renderSize(CGSizeMake(100,400),5),CGSizeMake(10,40)));
  auto logical = lab::dreamHDSize(2160,3840,pixels[5]);
  CHECK(logical.width == 540 && logical.height == 960);
  CHECK(lab::dreamHDSize(180,120,pixels[0]).width == 180);
  auto device = MTLCreateSystemDefaultDevice();
  CHECK(device);
  CHECK(strokeBufferTests(device) == 0);
  auto view = [[MetalVisual alloc] initWithFrame:NSMakeRect(0,0,800,450) device:device];
  auto desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
    width:800 height:450 mipmapped:NO];
  desc.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
  desc.storageMode = MTLStorageModeShared;
  auto target = [device newTextureWithDescriptor:desc];
  CHECK(target);
  desc.width = desc.height = 1;
  auto cover = [device newTextureWithDescriptor:desc];
  uint32_t pixel = 0xff336699;
  [cover replaceRegion:MTLRegionMake2D(0,0,1,1) mipmapLevel:0 withBytes:&pixel bytesPerRow:4];
  Frame frame;
  frame.playing = true;
  frame.wave = {0,1,1,1};
  frame.top = frame.peak = {1,.25,.4,1};
  frame.mid = {0,.6,.7,1};
  frame.bottom = {0,.25,.4,1};
  frame.samples.resize(1024);
  for (int i=0; i<1024; ++i) frame.samples[i] = .7f*sin(i*.03f);
  for (int i=0; i<128; ++i) {
    frame.bars.push_back(.2f+.5f*std::abs(sin(i*.1f)));
    frame.peaks.push_back(frame.bars.back()+.1f);
  }
  std::vector<uint32_t> data(800*450);
  auto draw = [&](Layout layout) {
    auto cmd = [view encodeFrame:frame layout:layout cover:cover output:target];
    [cmd commit];
    [cmd waitUntilCompleted];
    if (cmd.error) { NSLog(@"%@",cmd.error); return false; }
    [target getBytes:data.data() bytesPerRow:800*4 fromRegion:MTLRegionMake2D(0,0,800,450) mipmapLevel:0];
    return true;
  };
  for (int mode : {1,2,3,4}) @autoreleasepool {
    frame.mode = mode;
    frame.paused = false;
    frame.playing = true;
    int scale = mode == 1 ? 100 : 50;
    Layout area{3,3,25,scale};
    for (int i=0; i<(mode == 1 ? 30 : 2); ++i) CHECK(draw(area));
    int lights = 0;
    for (int y=0; y<450; ++y)
      for (int x=0;x<800;++x) {
        uint32_t rgb = data[y*800+x] & 0xffffff;
        if (x < 200) CHECK(!rgb);
        if (rgb) ++lights;
      }
    CHECK(lights > 50);
    if (mode == 4) CHECK(data[225*800+500] == pixel && data[225*800+205] == 0xff000000);
    if (NSString *dir = NSProcessInfo.processInfo.environment[@"TT_SETTINGS_PREVIEWS"]) {
      auto rep = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:nullptr pixelsWide:800 pixelsHigh:450
        bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace
        bitmapFormat:0 bytesPerRow:3200 bitsPerPixel:32];
      for (size_t i = 0; i < data.size(); ++i) {
        auto dst = rep.bitmapData + i*4;
        dst[0] = data[i] >> 16;
        dst[1] = data[i] >> 8;
        dst[2] = data[i];
        dst[3] = data[i] >> 24;
      }
      auto name = [NSString stringWithFormat:@"metal-%d.png",mode];
      [[rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}]
        writeToFile:[dir stringByAppendingPathComponent:name] atomically:YES];
    }
    auto before = data;
    frame.playing = false;
    frame.paused = true;
    CHECK(draw(area) && before == data);
    CHECK(draw(Layout{1}));
    CHECK(std::all_of(data.begin(),data.end(),[](uint32_t p){ return p == 0xff000000; }));
  }
  return 0;
}

int main(int argc, char **argv) {
  @autoreleasepool {
    CHECK(argc == 3);
    [NSApplication.sharedApplication setActivationPolicy:NSApplicationActivationPolicyProhibited];
    try {
      CHECK(dreamCoreTests() == 0);
      CHECK(renderTests() == 0);
      CHECK(drawableTests() == 0);
    } catch (const std::exception &e) {
      NSLog(@"Metal：%s", e.what());
      return 1;
    }
    namespace fs = std::filesystem;
    auto pattern = (fs::path(argv[1]) / "visual.XXXXXX").string();
    CHECK(mkdtemp(pattern.data()));
    NSURL *data = [NSURL fileURLWithPath:@(pattern.c_str()) isDirectory:YES];
    NSURL *resources = [NSURL fileURLWithPath:@(argv[2]) isDirectory:YES];
    auto settings = [[AppearanceSettings alloc] initWithDirectory:data];
    auto playback = [[Playback alloc] initSilent:YES];
    auto skins = [[SkinController alloc] initWithData:data resources:resources settings:settings playback:playback];
    SkinPanel *panel = (SkinPanel *)skins.window.contentView;
    CHECK(!NSIsEmptyRect(panel.visualBounds) && panel.visualStyle[@"TextColor"]);
    CHECK(skins.visual.mode == 2);
    NSMenu *menu = [skins popupForResource:145];
    CHECK([menu itemWithTag:390].submenu && ![[menu itemWithTag:390].submenu itemWithTag:32233].enabled);
    CHECK(run(menu,32905) && skins.visual.mode == 4);
    auto mouse = [](NSView *v, NSEventType type, NSPoint p) {
      return [NSEvent mouseEventWithType:type location:[v convertPoint:p toView:nil] modifierFlags:0
        timestamp:NSProcessInfo.processInfo.systemUptime windowNumber:v.window.windowNumber
        context:nil eventNumber:1 clickCount:1 pressure:1];
    };
    auto center = NSMakePoint(NSMidX(panel.visualBounds),NSMidY(panel.visualBounds));
    [panel mouseDown:mouse(panel,NSEventTypeLeftMouseDown,center)];
    [panel mouseDragged:mouse(panel,NSEventTypeLeftMouseDragged,NSMakePoint(center.x+1,center.y))];
    [panel mouseUp:mouse(panel,NSEventTypeLeftMouseUp,center)];
    CHECK(skins.visual.mode == 1);
    [skins.visual cycle];
    [skins.visual cycle];
    CHECK(skins.visual.mode == 3);
    CHECK([skins.visual save:@{@"SpectrumTopColor":@"#123456"} section:@"Visual"]);
    CHECK([skins.visual.style[@"SpectrumTopColor"] isEqual:@"#123456"]);
    CHECK(![settings valuesInSection:@"Visual"].count);
    auto wav = fs::path(pattern)/"test.wav";
    writeSilentWav(wav);
    std::ofstream(fs::path(pattern)/"test.lrc") << "[00:00.00]测试一\n[00:01.00]测试二\n";
    auto list = playback.library.active();
    list.insert(0,playlist::collect({wav},false,true));
    CHECK([playback saveList:list] && [playback playRow:0]);
    std::vector<float> samples;
    [playback readVisual:1 count:512 samples:samples];
    CHECK(samples.size() == 1024);
    [playback readVisual:2 count:256 samples:samples];
    CHECK(samples.size() == 256);
    [playback readVisual:3 count:768 samples:samples];
    CHECK(samples.size() == 768);
    CHECK([skins.visual save:@{@"display_mode":@1} section:@"fullscreen"]);
    CHECK(run(menu,32901));
    CHECK(run([menu itemWithTag:390].submenu,32233));
    CHECK(skins.visual.mode == 2 && skins.visual.content == 2);
    CHECK(skins.visual.window.visible);
    NSWindow *window = skins.visual.window;
    window.alphaValue = 0;
    CHECK(!window.ignoresMouseEvents);
    auto screen = window.contentView;
    NSRect original = window.frame;
    [screen rightMouseDown:mouse(screen,NSEventTypeRightMouseDown,NSMakePoint(100,100))];
    [screen rightMouseDragged:mouse(screen,NSEventTypeRightMouseDragged,NSMakePoint(115,112))];
    [screen rightMouseUp:mouse(screen,NSEventTypeRightMouseUp,NSMakePoint(100,100))];
    CHECK(NSEqualRects(window.frame,NSOffsetRect(original,15,12)));
    CGFloat edge = NSWidth(original)-1;
    [screen mouseDown:mouse(screen,NSEventTypeLeftMouseDown,NSMakePoint(edge,150))];
    [screen mouseDragged:mouse(screen,NSEventTypeLeftMouseDragged,NSMakePoint(edge-32,150))];
    [screen mouseUp:mouse(screen,NSEventTypeLeftMouseUp,NSMakePoint(edge-32,150))];
    CHECK(NSWidth(window.frame) == NSWidth(original)-32 && skins.visual.mode == 2);
    [screen mouseDown:mouse(screen,NSEventTypeLeftMouseDown,center)];
    [screen mouseUp:mouse(screen,NSEventTypeLeftMouseUp,center)];
    CHECK(skins.visual.mode == 3);
    CHECK([screen.menu itemWithTag:90302] && ![screen.menu itemWithTag:32901]);
    CHECK(run([screen.menu itemWithTag:390].submenu,32232));
    CHECK(skins.visual.content == 1);
    [playback perform:@"pause"];
    [playback seekToMs:0];
    auto dragStart = NSMakePoint(NSMidX(screen.bounds),NSMidY(screen.bounds));
    auto dragEnd = NSMakePoint(dragStart.x,dragStart.y+(screen.flipped ? -90 : 90));
    for (int i=0; i<100 && playback.positionMs < 900; ++i) {
      [NSRunLoop.mainRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:.01]];
      [screen mouseDown:mouse(screen,NSEventTypeLeftMouseDown,dragStart)];
      [screen mouseDragged:mouse(screen,NSEventTypeLeftMouseDragged,dragEnd)];
      [screen mouseUp:mouse(screen,NSEventTypeLeftMouseUp,dragEnd)];
    }
    CHECK(playback.visualState == audio::State::paused && std::abs(playback.positionMs-1000) < 5);
    CHECK(run(screen.menu,90305));
    CHECK(window.ignoresMouseEvents && !window.opaque && !window.canBecomeKeyWindow);
    CHECK(!window.keyWindow && !screen.layer.opaque && window.level == NSFloatingWindowLevel);
    // 让窗口服务器做真实命中测试，不向用户桌面发送点击。
    NSPoint hit = NSMakePoint(NSMidX(window.frame),NSMidY(window.frame));
    window.alphaValue = .1;
    [NSRunLoop.mainRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:.05]];
    NSInteger below = [NSWindow windowNumberAtPoint:hit belowWindowWithWindowNumber:window.windowNumber];
    NSInteger front = [NSWindow windowNumberAtPoint:hit belowWindowWithWindowNumber:0];
    window.alphaValue = 0;
    CHECK(front == below && front != window.windowNumber);
    auto presentation = NSApp.presentationOptions;
    CHECK(run(menu,90307));
    CHECK(NSEqualRects(window.frame,window.screen.frame) && NSApp.presentationOptions == presentation);
    CHECK(run(menu,90307));
    CHECK(run(menu,90305) && !window.ignoresMouseEvents && window.opaque);
    CHECK(run(screen.menu,90305) && window.ignoresMouseEvents);
    CHECK(run([menu itemWithTag:390].submenu,32234));
    CHECK(!window.ignoresMouseEvents && window.opaque && window.canBecomeKeyWindow);
    CHECK(window.level == NSNormalWindowLevel);
    CHECK(run([menu itemWithTag:390].submenu,32232));
    CHECK(window.ignoresMouseEvents);
    CHECK(run([menu itemWithTag:390].submenu,90302));
    [playback perform:@"play"];
    CHECK(skins.visual.content == 0);
    NSRect previous = window.frame;
    [skins.visual enter:3];
    CHECK(NSEqualRects(previous,window.frame));
    auto options = NSApp.presentationOptions;
    CHECK(run(screen.menu,90307));
    CHECK(NSEqualRects(window.frame,window.screen.frame) && !skins.window.visible);
    CGSize pixels = [screen convertRectToBacking:screen.bounds].size;
    CHECK(CGSizeEqualToSize(((CAMetalLayer *)screen.layer).drawableSize, pixels));
    [screen keyDown:[NSEvent keyEventWithType:NSEventTypeKeyDown location:NSZeroPoint modifierFlags:0
      timestamp:0 windowNumber:window.windowNumber context:nil characters:@"\033"
      charactersIgnoringModifiers:@"\033" isARepeat:NO keyCode:53]];
    CHECK(!skins.visual.content && !window.visible && NSApp.presentationOptions == options);
    CHECK(coverTests(skins,playback,pattern)==0);
    [playback perform:@"closeFile"];
    fs::remove_all(pattern);
  }
}
