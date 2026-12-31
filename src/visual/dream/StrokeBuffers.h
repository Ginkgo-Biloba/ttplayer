#pragma once
#import <Metal/Metal.h>
#include "DreamCore.hpp"
#include <algorithm>
#include <cstring>

namespace visual {
// 每个画面单独缓存空闲缓冲区。调整画面大小时仍可复用点线存储。
class StrokeBuffers {
  NSMutableArray<id<MTLBuffer>> *idle = [NSMutableArray arrayWithCapacity:3];

public:
  id<MTLBuffer> upload(id<MTLCommandBuffer> command, std::span<const lab::Stroke> strokes) {
    if (strokes.empty()) return nil;

    // 完成回调可能晚于窗口关闭或切换效果，只持有缓存和本帧缓冲区。
    auto pool = idle;
    id<MTLBuffer> buffer = nil;
    @synchronized (pool) {
      buffer = pool.lastObject;
      if (buffer) [pool removeLastObject];
    }
    if (buffer.length < strokes.size_bytes()) {
      auto capacity = std::max<size_t>(1024, 2 * strokes.size());
      buffer = [command.device newBufferWithLength:capacity * sizeof(lab::Stroke)
                                           options:MTLResourceStorageModeShared];
      if (!buffer) return nil;
    }
    std::memcpy(buffer.contents, strokes.data(), strokes.size_bytes());
    [command addCompletedHandler:^(id<MTLCommandBuffer>) {
      @synchronized (pool) {
        if (pool.count < 3) [pool addObject:buffer];
      }
    }];
    return buffer;
  }
};
} // namespace visual
