#pragma once
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace playlist { struct Track; }

namespace lyrics {
struct Line {
  int64_t start, end; // 毫秒，end 为零时取下一行时间。
  std::string text;
};

struct Cursor {
  int index = -1;
  double progress = 0;
  double row() const { return index < 0 ? 0 : index + progress; }
};

struct Timeline {
  std::vector<Line> lines;
  int64_t offset = 0;
  int64_t end(int index, int64_t duration) const;
  Cursor at(int64_t position, int64_t duration) const;
  int64_t seek(double row, int64_t duration) const;
};

Timeline parse(std::string_view utf8);
Timeline load(const playlist::Track &track);
}
