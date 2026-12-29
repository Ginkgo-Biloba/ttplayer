#import "PanelDrag.h"
#include <algorithm>
#include <cmath>
#include <vector>

namespace {
CGFloat gap(CGFloat a, CGFloat b, CGFloat c, CGFloat d) {
  return std::max({CGFloat(0), a - d, c - b});
}

bool attached(NSRect a, NSRect b) {
  auto aligned = [](CGFloat l, CGFloat r, CGFloat x, CGFloat y) {
    return l == x || l == y || r == x || r == y;
  };
  return (!gap(NSMinY(a), NSMaxY(a), NSMinY(b), NSMaxY(b)) &&
          aligned(NSMinX(a), NSMaxX(a), NSMinX(b), NSMaxX(b))) ||
         (!gap(NSMinX(a), NSMaxX(a), NSMinX(b), NSMaxX(b)) &&
          aligned(NSMinY(a), NSMaxY(a), NSMinY(b), NSMaxY(b)));
}

struct Display { NSRect frame, visible; };

NSRect workArea(NSRect rect, const std::vector<Display> &screens) {
  if (screens.size() == 1) return screens.front().visible;
  CGFloat bestArea = 0, nearest = CGFLOAT_MAX;
  NSRect work = NSZeroRect;
  for (const Display &screen : screens) {
    NSRect frame = screen.frame, overlap = NSIntersectionRect(frame, rect);
    CGFloat area = NSWidth(overlap) * NSHeight(overlap);
    CGFloat distance = std::hypot(gap(NSMinX(rect), NSMaxX(rect), NSMinX(frame), NSMaxX(frame)),
                                  gap(NSMinY(rect), NSMaxY(rect), NSMinY(frame), NSMaxY(frame)));
    if (area > bestArea || (area == bestArea && distance < nearest)) {
      work = screen.visible;
      bestArea = area;
      nearest = distance;
    }
  }
  return work;
}
}

@implementation PanelDrag {
  NSPoint _anchor, _lastOffset;
  CGFloat _primaryTop;
  std::vector<Display> _screens;
  CGFloat _distance;
  unsigned _edges;
  NSSize _minimum;
  NSArray<NSWindow *> *_moving;
  std::vector<NSRect> _initial, _stationary;
}

- (instancetype)initWithSource:(NSWindow *)source anchor:(NSPoint)anchor
                       windows:(NSArray<NSWindow *> *)windows distance:(NSInteger)distance
                         edges:(unsigned)edges minimum:(NSSize)minimum {
  if (!(self = [super init])) return nil;
  _edges = edges;
  _minimum = minimum;
  _anchor = anchor;
  _distance = distance;
  NSMutableArray<NSWindow *> *moving = [NSMutableArray arrayWithObject:source];
  // 同重制版 BuildAttachedDragGroup。只有主窗发起的拖动才沿相接边扩展。
  if (!edges && distance && source == windows.firstObject) {
    for (NSUInteger i = 0; i < moving.count; ++i) {
      for (NSWindow *window in windows) {
        if (![moving containsObject:window] && attached(moving[i].frame, window.frame))
          [moving addObject:window];
      }
    }
  }
  _moving = moving;
  for (NSWindow *window in moving) _initial.push_back(window.frame);
  for (NSScreen *screen in NSScreen.screens) _screens.push_back({screen.frame, screen.visibleFrame});
  if (!_screens.empty()) _primaryTop = NSMaxY(_screens.front().frame);
  for (NSWindow *target in windows)
    if (target.visible && ![moving containsObject:target]) _stationary.push_back(target.frame);
  return self;
}

- (void)moveWithEvent:(NSEvent *)event {
  // 已排队的事件仍带着当时的窗口局部坐标。用事件采样时的全局位置，
  // 避免上一帧刚移动过的窗口原点再次叠加到鼠标位移上。
  CGEventRef captured = event.CGEvent;
  if (captured && !_screens.empty()) {
    CGPoint p = CGEventGetLocation(captured);
    [self moveTo:NSMakePoint(p.x, _primaryTop - p.y)];
  } else {
    [self moveTo:[_moving.firstObject convertPointToScreen:event.locationInWindow]];
  }
}

- (void)resizeByX:(CGFloat)dx y:(CGFloat)dy {
  NSRect start = _initial.front();
  // AppKit 的屏幕坐标向上递增，顶部是最大 Y。只有抓住的边可以改变。
  CGFloat left = NSMinX(start) + ((_edges & PanelLeft) ? dx : 0);
  CGFloat right = NSMaxX(start) + ((_edges & PanelRight) ? dx : 0);
  CGFloat bottom = NSMinY(start) + ((_edges & PanelBottom) ? dy : 0);
  CGFloat top = NSMaxY(start) + ((_edges & PanelTop) ? dy : 0);
  NSRect work = workArea(NSMakeRect(left, bottom, MAX(1, right - left), MAX(1, top - bottom)), _screens);
  auto resize = [&](CGFloat &low, CGFloat &high, unsigned lowBit, unsigned highBit,
                    CGFloat minimum, bool horizontal) {
    if (!(_edges & (lowBit | highBit))) return;
    minimum = MAX(10, minimum);
    CGFloat limit = horizontal ? NSWidth(work) : NSHeight(work);
    CGFloat maximum = MAX(minimum, limit > 0 ? limit : 4096);
    bool moveLow = (_edges & lowBit) != 0;
    CGFloat fixed = moveLow ? high : low;
    CGFloat direction = moveLow ? -1 : 1;
    CGFloat &edge = moveLow ? low : high;
    edge = fixed + direction * std::clamp(high - low, minimum, maximum);
    if (!_distance) return;

    CGFloat best = _distance + 1, target = edge;
    auto offer = [&](CGFloat candidate) {
      CGFloat length = (candidate - fixed) * direction;
      CGFloat diff = std::abs(candidate - edge);
      if (length >= minimum && length <= maximum && diff <= _distance && diff < best) {
        best = diff;
        target = candidate;
      }
    };
    auto consider = [&](NSRect frame) {
      offer(horizontal ? NSMinX(frame) : NSMaxY(frame));
      offer(horizontal ? NSMaxX(frame) : NSMinY(frame));
    };
    if (!NSIsEmptyRect(work)) consider(work);
    for (NSRect frame : _stationary) consider(frame);
    edge = target;
  };
  resize(left, right, PanelLeft, PanelRight, _minimum.width, true);
  resize(bottom, top, PanelBottom, PanelTop, _minimum.height, false);
  NSRect frame = NSMakeRect(left, bottom, right - left, top - bottom);
  if (!NSEqualRects(frame, _moving.firstObject.frame))
    [_moving.firstObject setFrame:frame display:NO];
}

- (void)moveTo:(NSPoint)point {
  // 总是从按下时的坐标算位移，吸附修正不累加到下一帧。
  CGFloat dx = round(point.x - _anchor.x), dy = round(point.y - _anchor.y);
  if (_edges) return [self resizeByX:dx y:dy];
  if (_distance) {
    NSRect work = workArea(NSOffsetRect(_initial.front(), dx, dy), _screens);
    CGFloat x = CGFLOAT_MAX, y = CGFLOAT_MAX;
    auto offer = [](CGFloat &best, CGFloat value) {
      if (std::abs(value) < std::abs(best)) best = value;
    };
    for (NSRect frame : _initial) {
      NSRect r = NSOffsetRect(frame, dx, dy);
      if (!NSIsEmptyRect(work)) {
        offer(x, NSMinX(work) - NSMinX(r));
        offer(x, NSMaxX(work) - NSMaxX(r));
        offer(y, NSMaxY(work) - NSMaxY(r));
        offer(y, NSMinY(work) - NSMinY(r));
      }
      for (NSRect t : _stationary) {
        if (gap(NSMinY(r), NSMaxY(r), NSMinY(t), NSMaxY(t)) <= _distance) {
          for (CGFloat edge : {NSMinX(r), NSMaxX(r)}) {
            offer(x, NSMinX(t) - edge);
            offer(x, NSMaxX(t) - edge);
          }
        }
        if (gap(NSMinX(r), NSMaxX(r), NSMinX(t), NSMaxX(t)) <= _distance) {
          for (CGFloat edge : {NSMaxY(r), NSMinY(r)}) {
            offer(y, NSMaxY(t) - edge);
            offer(y, NSMinY(t) - edge);
          }
        }
      }
    }
    if (std::abs(x) <= _distance) dx += x;
    if (std::abs(y) <= _distance) dy += y;
  }
  if (_lastOffset.x == dx && _lastOffset.y == dy) return;
  _lastOffset = NSMakePoint(dx, dy);
  for (NSUInteger i = 0; i < _moving.count; ++i)
    [_moving[i] setFrameOrigin:NSOffsetRect(_initial[i], dx, dy).origin];
}
@end

namespace panelLayout {
NSRect decode(NSString *text, CGFloat primaryTop) {
  if (!text.length) return NSZeroRect;
  NSScanner *scanner = [NSScanner scannerWithString:text];
  NSInteger v[4];
  for (int i = 0; i < 4; ++i) {
    if (i && ![scanner scanString:@"," intoString:nil]) return NSZeroRect;
    if (![scanner scanInteger:&v[i]] || v[i] < -1000000 || v[i] > 1000000) return NSZeroRect;
  }
  if (!scanner.atEnd || v[2] <= v[0] || v[3] <= v[1] ||
      v[2] - v[0] > 16384 || v[3] - v[1] > 16384) return NSZeroRect;
  return NSMakeRect(v[0], primaryTop - v[3], v[2] - v[0], v[3] - v[1]);
}

NSString *encode(NSRect rect, CGFloat primaryTop) {
  if (NSIsEmptyRect(rect)) return @"0,0,0,0";
  return [NSString stringWithFormat:@"%ld,%ld,%ld,%ld", lround(NSMinX(rect)),
    lround(primaryTop - NSMaxY(rect)), lround(NSMaxX(rect)), lround(primaryTop - NSMinY(rect))];
}

static bool fits(NSRect r, NSRect area) {
  return NSWidth(r) <= NSWidth(area) && NSHeight(r) <= NSHeight(area);
}

// 优先选能容纳整个组且相交面积最大的工作区。屏幕之间的空洞不是可用区域。
static NSRect nearestArea(NSRect r, std::span<const NSRect> areas) {
  NSRect best = NSZeroRect;
  CGFloat score = -1, distance = CGFLOAT_MAX;
  for (NSRect area : areas) {
    if (NSIsEmptyRect(area)) continue;
    NSRect overlap = NSIntersectionRect(r, area);
    CGFloat size = NSWidth(overlap) * NSHeight(overlap);
    CGFloat d = std::hypot(gap(NSMinX(r), NSMaxX(r), NSMinX(area), NSMaxX(area)),
                           gap(NSMinY(r), NSMaxY(r), NSMinY(area), NSMaxY(area)));
    if (fits(r, best) && !fits(r, area)) continue;
    if (fits(r, area) != fits(r, best) || size > score || (size == score && d < distance)) {
      best = area;
      score = size;
      distance = d;
    }
  }
  return best;
}

NSSize restoredSize(NSRect rect, NSSize minimum, std::span<const NSRect> areas) {
  NSRect work = nearestArea(rect, areas);
  if (NSIsEmptyRect(work)) return rect.size;
  return NSMakeSize(std::clamp(NSWidth(rect), minimum.width, MAX(minimum.width, NSWidth(work))),
                    std::clamp(NSHeight(rect), minimum.height, MAX(minimum.height, NSHeight(work))));
}

static NSRect constrain(NSRect r, NSRect area) {
  if (NSIsEmptyRect(area)) return r;
  // 单窗本身过大时保留标题栏和左上角。
  r.origin.x = std::clamp(NSMinX(r), NSMinX(area), MAX(NSMinX(area), NSMaxX(area) - NSWidth(r)));
  r.origin.y = std::clamp(NSMinY(r), MIN(NSMinY(area), NSMaxY(area) - NSHeight(r)), NSMaxY(area) - NSHeight(r));
  return r;
}

// 先连接完全相接的边。旧配置有小缝时，移动整个相邻子组，避免拉散已拼合的面板。
using Group = std::vector<size_t>;

static NSPoint correction(NSRect a, NSRect b, CGFloat snap) {
  if (attached(a, b)) return NSZeroPoint;
  if (gap(NSMinY(a), NSMaxY(a), NSMinY(b), NSMaxY(b)) > snap ||
      gap(NSMinX(a), NSMaxX(a), NSMinX(b), NSMaxX(b)) > snap)
    return NSMakePoint(CGFLOAT_MAX, CGFLOAT_MAX);
  auto closest = [](CGFloat p, CGFloat q) { return std::abs(p) <= std::abs(q) ? p : q; };
  CGFloat dx = closest(NSMaxX(a) - NSMinX(b), NSMinX(a) - NSMaxX(b));
  CGFloat dy = closest(NSMaxY(a) - NSMinY(b), NSMinY(a) - NSMaxY(b));
  if (std::abs(dx) > snap && std::abs(dy) > snap) return NSMakePoint(CGFLOAT_MAX, CGFLOAT_MAX);
  if (std::abs(dx) > snap) dx = closest(NSMinX(a) - NSMinX(b), NSMaxX(a) - NSMaxX(b));
  if (std::abs(dy) > snap) dy = closest(NSMinY(a) - NSMinY(b), NSMaxY(a) - NSMaxY(b));
  return NSMakePoint(std::abs(dx) <= snap ? dx : 0, std::abs(dy) <= snap ? dy : 0);
}

// 各组独立保留首窗左上角。按旧布局相接的边计算新位置，避免小数比例逐窗取整留缝。
void rescale(std::span<NSRect> frames, std::span<const NSSize> sizes, CGFloat ratio) {
  std::vector<NSRect> old(frames.begin(), frames.end());
  std::vector<bool> placed(frames.size());
  auto align = [ratio](CGFloat low, CGFloat high, CGFloat otherLow, CGFloat otherHigh,
                      CGFloat newLow, CGFloat newHigh, CGFloat extent) {
    if (low == otherLow) return newLow;
    if (low == otherHigh) return newHigh;
    if (high == otherLow) return newLow - extent;
    if (high == otherHigh) return newHigh - extent;
    return newLow + round((low - otherLow) * ratio);
  };
  for (size_t i = 0; i < frames.size(); ++i) {
    if (placed[i] || NSIsEmptyRect(old[i])) continue;
    frames[i] = {{NSMinX(old[i]), NSMaxY(old[i]) - sizes[i].height}, sizes[i]};
    placed[i] = true;
    Group group{i};
    for (size_t k = 0; k < group.size(); ++k) {
      NSRect before = old[group[k]], after = frames[group[k]];
      for (size_t j = 0; j < frames.size(); ++j) {
        NSRect r = old[j];
        if (placed[j] || NSIsEmptyRect(r) || !attached(r, before)) continue;
        CGFloat x = align(NSMinX(r), NSMaxX(r), NSMinX(before), NSMaxX(before),
                          NSMinX(after), NSMaxX(after), sizes[j].width);
        CGFloat y = align(-NSMaxY(r), -NSMinY(r), -NSMaxY(before), -NSMinY(before),
                          -NSMaxY(after), -NSMinY(after), sizes[j].height);
        frames[j] = {{x, -y - sizes[j].height}, sizes[j]};
        placed[j] = true;
        group.push_back(j);
      }
    }
  }
}

void recover(std::span<NSRect> frames, std::span<const NSRect> areas, CGFloat snap) {
  if (areas.empty()) return;
  std::vector<Group> groups;
  for (size_t i = 0; i < frames.size(); ++i)
    if (!NSIsEmptyRect(frames[i])) groups.push_back({i});
  while (snap && groups.size() > 1) {
    size_t anchor = 0, moving = 0;
    NSPoint delta{};
    CGFloat best = CGFLOAT_MAX;
    for (size_t i = 0; i < groups.size(); ++i) {
      for (size_t j = i + 1; j < groups.size(); ++j) {
        for (size_t a : groups[i]) for (size_t b : groups[j]) {
          NSPoint shift = correction(frames[a], frames[b], snap);
          CGFloat cost = MAX(std::abs(shift.x), std::abs(shift.y));
          if (cost >= best) continue;
          best = cost;
          delta = shift;
          anchor = i;
          moving = j;
        }
      }
    }
    if (best > snap) break;
    for (size_t index : groups[moving]) {
      frames[index] = NSOffsetRect(frames[index], delta.x, delta.y);
      groups[anchor].push_back(index);
    }
    groups.erase(groups.begin() + moving);
  }
  for (const Group &group : groups) {
    NSRect bounds = frames[group.front()];
    for (size_t i : group) bounds = NSUnionRect(bounds, frames[i]);
    // 有效的跨屏布局保持原样，断屏时优先平移整组。
    bool inside = std::all_of(group.begin(), group.end(), [&](size_t i) {
      return std::any_of(areas.begin(), areas.end(), [&](NSRect area) {
        return NSContainsRect(area, frames[i]);
      });
    });
    if (inside) continue;
    NSRect area = nearestArea(bounds, areas);
    NSRect corrected = constrain(bounds, area);
    for (size_t i : group) {
      if (fits(bounds, area))
        frames[i] = NSOffsetRect(frames[i], corrected.origin.x - bounds.origin.x, corrected.origin.y - bounds.origin.y);
      else
        frames[i] = constrain(frames[i], nearestArea(frames[i], areas));
    }
  }
}
}
