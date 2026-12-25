#include "core/input.hpp"
#include "core/logger.hpp"
#include "core/text.hpp"

#include <cmath>
#include <cstdlib>

namespace tt::tests {

static void check(bool cond) {
  if (!cond)
    std::exit(1);
}

static void testButtonStateMachine() {
  tt::core::ButtonController btn({10, 10, 20, 20}, tt::core::CommandId::Play);
  check(btn.state() == tt::core::ControlState::Normal);

  auto ev = btn.handlePointer({tt::core::PointerEventType::Move, {15.0f, 15.0f}});
  check(!ev.has_value());
  check(btn.state() == tt::core::ControlState::Hover);

  ev = btn.handlePointer({tt::core::PointerEventType::ButtonDown, {15.0f, 15.0f}});
  check(!ev.has_value());
  check(btn.state() == tt::core::ControlState::Pressed);
  check(btn.hasCapture());

  // Drag outside and release -> no command, back to Normal
  ev = btn.handlePointer({tt::core::PointerEventType::Move, {50.0f, 50.0f}});
  check(!ev.has_value());
  check(btn.state() == tt::core::ControlState::Normal);
  ev = btn.handlePointer({tt::core::PointerEventType::ButtonUp, {50.0f, 50.0f}});
  check(!ev.has_value());
  check(!btn.hasCapture());

  // Press and release inside -> emits one command
  btn.handlePointer({tt::core::PointerEventType::ButtonDown, {12.0f, 12.0f}});
  ev = btn.handlePointer({tt::core::PointerEventType::ButtonUp, {18.0f, 18.0f}});
  check(ev.has_value());
  check(ev->command == tt::core::CommandId::Play);
  check(btn.state() == tt::core::ControlState::Hover);

  // Disabled blocks input
  btn.setEnabled(false);
  check(btn.state() == tt::core::ControlState::Disabled);
  ev = btn.handlePointer({tt::core::PointerEventType::ButtonDown, {12.0f, 12.0f}});
  check(!ev.has_value());
}

static void testSlider() {
  tt::core::SliderController seek({0, 0, 100, 10}, tt::core::CommandId::Seek, true);
  seek.setValue(0.25f);

  auto ev = seek.handlePointer({tt::core::PointerEventType::ButtonDown, {50.0f, 5.0f}});
  check(ev.has_value() && ev->is_preview);
  check(std::fabs(ev->value - 0.5f) < 0.01f);

  ev = seek.handlePointer({tt::core::PointerEventType::ButtonUp, {80.0f, 5.0f}});
  check(ev.has_value() && !ev->is_preview);
  check(std::fabs(ev->value - 0.8f) < 0.01f);

  // Capture lost restores original value when commit_on_release is true
  seek.handlePointer({tt::core::PointerEventType::ButtonDown, {10.0f, 5.0f}});
  seek.handlePointer({tt::core::PointerEventType::CaptureLost, {0.0f, 0.0f}});
  check(std::fabs(seek.value() - 0.8f) < 0.01f);

  // EQ slider commits immediately
  tt::core::SliderController eq({0, 0, 100, 10}, tt::core::CommandId::EqBand, false, 3);
  ev = eq.handlePointer({tt::core::PointerEventType::ButtonDown, {60.0f, 5.0f}});
  check(ev.has_value() && !ev->is_preview && ev->param == 3);
}

static void testTextAndI18n() {
  // UTF-8 BOM
  std::string const bom_utf8 = "\xEF\xBB\xBF" "Hello";
  auto const d1 = tt::core::decodeBytes(bom_utf8);
  check(d1.had_bom && d1.detected == tt::core::TextEncoding::Utf8 && d1.text == L"Hello");

  // GBK bytes for "中文" (0xD6 0xD0 0xCE 0xC4, invalid UTF-8)
  std::string const gbk_bytes = "\xD6\xD0\xCE\xC4";
  auto const d2 = tt::core::decodeBytes(gbk_bytes);
  check(!d2.had_bom && d2.detected == tt::core::TextEncoding::Gbk && d2.text == L"\u4E2D\u6587");

  // Tr and formatIndexed
  check(tt::core::tr(L"msg.missing", L"\u539F\u59CB") == L"\u539F\u59CB");
  auto const formatted = tt::core::formatIndexed(L"{1} \u4E2D\u7684 {0}", {L"1", L"10"});
  check(formatted == L"10 \u4E2D\u7684 1");

  // formatString (short and long)
  check(tt::core::formatString(L"v=%d,%s", 42, L"ok") == L"v=42,ok");
  std::wstring const long_arg(1500, L'A');
  auto const long_out = tt::core::formatString(L"%s!", long_arg.c_str());
  check(long_out.size() == 1501 && long_out.back() == L'!');

  // Logger hot toggle without creating file when file logging is disabled
  auto& logger = tt::core::Logger::global();
  logger.setFileEnabled(false);
  logger.setLevel(tt::core::LogLevel::Off);
  check(!logger.shouldLog(tt::core::LogLevel::Error));
  logger.setLevel(tt::core::LogLevel::Debug);
  check(logger.shouldLog(tt::core::LogLevel::Debug));
}

} // namespace tt::tests

int main() {
  tt::tests::testButtonStateMachine();
  tt::tests::testSlider();
  tt::tests::testTextAndI18n();
  return 0;
}
