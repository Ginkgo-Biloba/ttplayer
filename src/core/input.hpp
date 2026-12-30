#pragma once

#include "core/geometry.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace tt::core {

enum class ControlState {
  Normal,
  Hover,
  Pressed,
  Disabled
};

enum class PointerEventType {
  Move,
  ButtonDown,
  ButtonUp,
  Leave,
  CaptureLost
};

struct PointerEvent {
  PointerEventType type = PointerEventType::Move;
  PointF design_pos;
};

enum class CommandId {
  None,
  Play,
  Pause,
  PlayPause,
  Stop,
  Previous,
  Next,
  OpenFile,
  Mute,
  TogglePlaylist,
  ToggleEqualizer,
  ToggleLyrics,
  ToggleAlwaysOnTop,
  ToggleDesktopLyrics,
  ToggleMiniMode,
  CyclePlayMode,
  Minimize,
  Close,
  Options,
  Seek,
  Volume,
  EqBand,
  EqEnable,
  EqReset,
  EqProfile
};

struct ActionEvent {
  CommandId command = CommandId::None;
  float value = 0.0f;
  int param = 0;
  bool is_preview = false;
};

class ButtonController {
public:
  ButtonController() = default;
  ButtonController(RectI bounds_in, CommandId command_in);

  void setBounds(RectI bounds_in);
  RectI const& bounds() const;
  void setCommand(CommandId command_in);
  CommandId command() const;

  void setEnabled(bool enabled_in);
  bool enabled() const;
  ControlState state() const;
  bool hasCapture() const;

  std::optional<ActionEvent> handlePointer(PointerEvent const& ev);

private:
  RectI rect;
  CommandId command_id = CommandId::None;
  ControlState control_state = ControlState::Normal;
  bool captured = false;
};

class SliderController {
public:
  SliderController() = default;
  SliderController(RectI bounds_in, CommandId command_in, bool commit_on_release_in, int param_in = 0);

  void setBounds(RectI bounds_in);
  RectI const& bounds() const;
  void setCommand(CommandId command_in);
  CommandId command() const;
  void setCommitOnRelease(bool commit_on_release_in);
  void setVertical(bool vertical_in, float thumb_extent_in = 0.0f);
  bool isVertical() const;

  void setEnabled(bool enabled_in);
  bool enabled() const;
  ControlState state() const;
  bool hasCapture() const;

  void setValue(float value_in);
  float value() const;

  std::optional<ActionEvent> handlePointer(PointerEvent const& ev);

private:
  float ratioFromPoint(PointF pt) const;

  RectI rect;
  CommandId command_id = CommandId::None;
  ControlState control_state = ControlState::Normal;
  float current_value = 0.0f;
  float drag_start_value = 0.0f;
  int param = 0;
  bool commit_on_release = true;
  bool vertical = false;
  float thumb_extent = 0.0f;
  bool captured = false;
};

} // namespace tt::core
