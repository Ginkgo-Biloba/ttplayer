#import "FullscreenLyrics.h"
#import "MetalVisual.h"
#include "Playlist.hpp"
#include <fstream>

#define CHECK(x) do { if (!(x)) { NSLog(@"失败，第 %d 行：%s", __LINE__, #x); return 1; } } while (0)

static int timelineTests(const char *root) {
  auto data = lyrics::parse("[offset:+250]\r\n[00:04.50][00:01.5]甲\n[00:03.000]乙\n[xx]无时间\n"
                            "[00:05:000,00:06:500]丙\r[00:07]末行");
  CHECK(data.lines.size() == 5 && data.lines[0].text == "甲" && data.lines[2].text == "甲");
  CHECK(data.at(1249,9000).index == -1 && data.at(1250,9000).index == 0);
  CHECK(data.at(2000,9000).progress == .5 && data.seek(.5,9000) == 2000);
  CHECK(data.at(4750,9000).index == 3 && data.at(5500,9000).progress == .5);
  CHECK(data.at(9000,9000).progress == 1 && data.seek(99,9000) == 6750);
  CHECK(lyrics::parse("[offset:-100]\n[00:00.2]a").at(299,1000).index == -1);
  CHECK(lyrics::parse("[00:60]error\n[00:01.2222]error").lines.empty());
  CHECK(lyrics::parse("[00:00.00]   \n[00:01.00]\t").lines.empty());
  namespace fs = std::filesystem;
  auto path = (fs::path(root)/"lrc.XXXXXX").string();
  CHECK(mkdtemp(path.data()));
  playlist::Track track;
  track.path = fs::path(path)/"test.wav";
  auto write = [&](NSString *name, NSStringEncoding encoding) {
    NSData *bytes = [@"[00:01.20]测试" dataUsingEncoding:encoding];
    std::ofstream out(fs::path(path)/name.UTF8String,std::ios::binary);
    out.write((const char *)bytes.bytes,bytes.length);
  };
  for (auto encoding : std::initializer_list<NSStringEncoding>{NSUTF8StringEncoding,NSUTF16StringEncoding,
       CFStringConvertEncodingToNSStringEncoding(kCFStringEncodingGB_18030_2000)}) {
    write(@"test.lrc",encoding);
    auto result = lyrics::load(track);
    CHECK(result.lines.size() == 1 && result.lines[0].text == "测试");
  }
  fs::remove(fs::path(path)/"test.lrc");
  track.title = "song";
  write(@"song.txt",NSUTF8StringEncoding);
  CHECK(lyrics::load(track).lines.size() == 1);
  fs::remove_all(path);
  return 0;
}

static int renderTests() {
  using namespace visual;
  auto device = MTLCreateSystemDefaultDevice();
  CHECK(device);
  constexpr int w=800,h=450;
  auto view = [[MetalVisual alloc] initWithFrame:NSMakeRect(0,0,w,h) device:device];
  auto desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
    width:w height:h mipmapped:NO];
  desc.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
  desc.storageMode = MTLStorageModeShared;
  auto target = [device newTextureWithDescriptor:desc];
  auto layer = [FullscreenLyrics new];
  view.lyrics = layer;
  NSMutableDictionary *style = [@{@"lyric_color_text":@"#FF0000", @"lyric_color_hilight":@"#00FF00",
    @"lyric_color_bg":@"#123456", @"lyric_font_family":@"Helvetica Neue, PingFang SC",
    @"lyric_font_size":@36, @"lyric_line_space":@8, @"lyric_align":@1,
    @"lyric_karaoke":@1, @"lyric_auto_font":@1, @"lyric_fade_mode":@3} mutableCopy];
  layer.options = style;
  layer.durationMs = 18000;
  layer.positionMs = 5000;
  layer.fallback = @"千千静听 · 标题";
  Frame frame;
  frame.playing = true;
  frame.mode = 2;
  frame.bottom = frame.mid = frame.top = {0,0,1,1};
  frame.bars.assign(128,1);
  frame.peaks.assign(128,0);
  std::vector<uint32_t> pixels(w*h);
  auto draw = [&](Layout layout) {
    auto cmd = [view encodeFrame:frame layout:layout cover:nil output:target];
    [cmd commit];
    [cmd waitUntilCompleted];
    if (!cmd || cmd.error) return false;
    [target getBytes:pixels.data() bytesPerRow:w*4 fromRegion:MTLRegionMake2D(0,0,w,h) mipmapLevel:0];
    if (NSString *dir = NSProcessInfo.processInfo.environment[@"TT_SETTINGS_PREVIEWS"]) {
      auto rep = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:nullptr pixelsWide:w pixelsHigh:h
        bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace
        bitmapFormat:0 bytesPerRow:w*4 bitsPerPixel:32];
      for (size_t i=0; i<pixels.size(); ++i) {
        uint8_t *dst = rep.bitmapData+i*4;
        dst[0] = pixels[i] >> 16;
        dst[1] = pixels[i] >> 8;
        dst[2] = pixels[i];
        dst[3] = pixels[i] >> 24;
      }
      static int count = 0;
      NSString *name = [NSString stringWithFormat:@"lyrics-%d.png",++count];
      [[rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}]
        writeToFile:[dir stringByAppendingPathComponent:name] atomically:YES];
    }
    return true;
  };
  auto count = [&](uint32_t color) { return std::count(pixels.begin(),pixels.end(),color); };
  CHECK(draw({1}) && pixels.front() == 0xff123456 && count(0xffff0000) > 50);
  auto timeline = std::make_shared<lyrics::Timeline>(lyrics::parse(
    "[00:00.00]第一行\n[00:04.00]全屏歌词 显示测试\n[00:06.00]第三行\n[00:08.00]末行"));
  [layer setTimeline:timeline];
  layer.transparent = YES;
  CHECK(draw({1}) && !pixels.front() && count(0xff00ff00) > 50 && count(0xffff0000) > 50);
  int left=0,right=0;
  for (int y=175; y<215; ++y) for (int x=0; x<w; ++x) {
    uint32_t c = pixels[y*w+x];
    if (c == 0xff00ff00) { CHECK(x < w/2); ++left; }
    if (c == 0xffff0000) { CHECK(x >= w/2); ++right; }
  }
  CHECK(left > 50 && right > 50);
  auto frozen = pixels;
  frame.playing = false;
  frame.paused = true;
  CHECK(draw({1}) && frozen == pixels);
  CHECK(draw({1,0,100,25}) && frozen == pixels);
  [layer beginDragAt:CGPointMake(200,200)];
  CHECK(![layer dragTo:CGPointMake(200,50)]);
  layer.transparent = NO;
  style[@"lyric_karaoke"] = @0;
  layer.options = style;
  CHECK(draw({1}) && count(0xff00ff00) > left);
  CHECK(draw({3,0,100,100}) && pixels.front() == 0xff0000ff && count(0xff00ff00) > 50);
  for (int rel=1; rel<=4; ++rel) {
    Layout layout{3,rel,40,50};
    auto area = lyricRegion(layout,CGSizeMake(w,h));
    CHECK(draw(layout));
    auto halfScale = pixels;
    layout.renderPercent = 100;
    CHECK(draw(layout));
    for (int y=area.origin.y; y<CGRectGetMaxY(area); ++y) {
      int start = y*w+area.origin.x;
      CHECK(std::equal(pixels.begin()+start,pixels.begin()+start+int(area.size.width),halfScale.begin()+start));
    }
    CHECK(pixels[int(area.origin.y)*w+int(area.origin.x)] == 0xff123456);
    auto green = std::count_if(pixels.begin(),pixels.end(),[](auto c){return ((c >> 8)&255)>180;});
    CHECK(green > 30);
    for (int y=0; y<h; ++y) for (int x=0; x<w; ++x) {
      if (!CGRectContainsPoint(area,CGPointMake(x,y))) CHECK(pixels[y*w+x] == 0xff0000ff);
    }
  }
  [layer beginDragAt:CGPointMake(100,225)];
  CHECK(![layer dragTo:CGPointMake(100,0)]);
  [layer beginDragAt:CGPointMake(550,225)];
  CHECK([layer dragTo:CGPointMake(550,0)] && draw({3,4,40,50}));
  CHECK([layer endDrag] == 8000);
  [layer setTimeline:nullptr];
  layer.fallback = @"对齐";
  for (int align=0; align<=2; ++align) {
    style[@"lyric_align"] = @(align);
    layer.options = style;
    CHECK(draw({1}));
    auto start = std::find(pixels.begin(),pixels.end(),0xffff0000);
    CHECK(start != pixels.end());
    int x = (start-pixels.begin())%w;
    CHECK(std::abs(x-align*w/2) < w/6);
  }
  style[@"lyric_align"] = @1;
  layer.options = style;
  layer.fallback = @"甲乙丙丁甲乙丙丁甲乙丙丁甲乙丙丁甲乙丙丁甲乙丙丁甲乙丙丁甲乙丙丁";
  auto inkHeight = [&] {
    int n = 0;
    for (int y=0; y<h; ++y)
      if (std::any_of(pixels.begin()+y*w,pixels.begin()+(y+1)*w,[](auto c){return c!=0xff123456;})) ++n;
    return n;
  };
  CHECK(draw({1}));
  int fit = inkHeight();
  style[@"lyric_auto_font"] = @0;
  layer.options = style;
  CHECK(draw({1}) && fit > 5 && inkHeight() > fit);

  // 用相同的字形和颜色跟踪三行的亮度重心，隔离卡拉 OK、换色和边缘渐隐。
  style[@"lyric_color_bg"] = @"#000000";
  style[@"lyric_color_text"] = style[@"lyric_color_hilight"];
  style[@"lyric_fade_mode"] = @0;
  style[@"lyric_fade_current"] = @0;
  layer.options = style;
  [layer setTimeline:std::make_shared<lyrics::Timeline>(lyrics::parse(
    "[00:00][00:04][00:04.160]千千静听 测试文字"))];
  layer.durationMs = 8160;
  frame.playing = true;
  frame.paused = false;
  constexpr double spacing = 58; // 36 × 1.38 ＋ 8，按物理像素取整。
  for (int transparent=0; transparent<=1; ++transparent) {
    layer.transparent = transparent;
    double initialCenter = 0, initialEnergy = 0;
    // 慢滚时每帧移不到一个像素，换行后加速到 160 毫秒一行。
    for (int ms : {0,17,33,50,67,83,100,3983,3999,4000,4017,4050,4100,4159,4160}) {
      layer.positionMs = ms;
      CHECK(draw({1}));
      double scroll = ms < 4000 ? ms/4000. : 1+(ms-4000)/160.;
      for (int i=0; i<3; ++i) {
        double offset = (i-scroll)*spacing;
        int center = std::lround(h*.5+offset);
        double sum = 0, moment = 0, energy = 0;
        for (int y=center-27; y<=center+27; ++y) for (int x=0; x<w; ++x) {
          double ink = ((pixels[y*w+x] >> 8)&255)/255.;
          sum += ink;
          moment += ink*y;
          energy += ink*ink;
        }
        CHECK(sum > 50);
        if (!ms && !i) {
          initialCenter = moment/sum;
          initialEnergy = energy;
        }
        CHECK(std::abs(moment/sum-initialCenter-offset) < .05);
        CHECK(std::abs(energy/initialEnergy-1) < .01);
      }
    }
  }
  return 0;
}

int main(int argc, char **argv) {
  @autoreleasepool {
    [NSApplication.sharedApplication setActivationPolicy:NSApplicationActivationPolicyProhibited];
    CHECK(argc == 2);
    CHECK(timelineTests(argv[1]) == 0);
    CHECK(renderTests() == 0);
  }
}
