#include "core/input.hpp"

#include <algorithm>

namespace tt::core {

namespace detail {

static bool containsDesign(RectI const& rect, PointF pt) {
  if (rect.empty())
    return false;
  return pt.x >= static_cast<float>(rect.left()) &&
         pt.x < static_cast<float>(rect.right()) &&
         pt.y >= static_cast<float>(rect.top()) &&
         pt.y < static_cast<float>(rect.bottom());
}

} // namespace detail

ButtonController::ButtonController(RectI rectin, CommandId command_idin)
    : rect(rectin), command_id(command_idin) {
}

void ButtonController::setBounds(RectI rectin) {
  rect = rectin;
}

RectI const& ButtonController::bounds() const {
  return rect;
}

void ButtonController::setCommand(CommandId command_idin) {
  command_id = command_idin;
}

CommandId ButtonController::command() const {
  return command_id;
}

void ButtonController::setEnabled(bool enabled_in) {
  if (!enabled_in) {
    control_state = ControlState::Disabled;
    captured = false;
  } else if (control_state == ControlState::Disabled) {
    control_state = ControlState::Normal;
  }
}

bool ButtonController::enabled() const {
  return control_state != ControlState::Disabled;
}

ControlState ButtonController::state() const {
  return control_state;
}

bool ButtonController::hasCapture() const {
  return captured;
}

std::optional<ActionEvent> ButtonController::handlePointer(PointerEvent const& ev) {
  if (control_state == ControlState::Disabled)
    return std::nullopt;

  bool const inside = detail::containsDesign(rect, ev.design_pos);
  switch (ev.type) {
    case PointerEventType::Move:
      if (!captured)
        control_state = inside ? ControlState::Hover : ControlState::Normal;
      else
        control_state = inside ? ControlState::Pressed : ControlState::Normal;
      break;

    case PointerEventType::ButtonDown:
      if (inside) {
        control_state = ControlState::Pressed;
        captured = true;
      }
      break;

    case PointerEventType::ButtonUp:
      if (captured) {
        captured = false;
        if (inside) {
          control_state = ControlState::Hover;
          if (command_id != CommandId::None)
            return ActionEvent{command_id, 1.0f, 0, false};
        } else {
          control_state = ControlState::Normal;
        }
      }
      break;

    case PointerEventType::Leave:
      if (!captured)
        control_state = ControlState::Normal;
      break;

    case PointerEventType::CaptureLost:
      captured = false;
      control_state = ControlState::Normal;
      break;
  }
  return std::nullopt;
}

SliderController::SliderController(RectI rectin, CommandId command_idin, bool commit_on_releasein, int paramin)
    : rect(rectin),
      command_id(command_idin),
      param(paramin),
      commit_on_release(commit_on_releasein) {
}

void SliderController::setBounds(RectI rectin) {
  rect = rectin;
}

RectI const& SliderController::bounds() const {
  return rect;
}

void SliderController::setCommand(CommandId command_idin) {
  command_id = command_idin;
}

CommandId SliderController::command() const {
  return command_id;
}

void SliderController::setCommitOnRelease(bool commit_on_releasein) {
  commit_on_release = commit_on_releasein;
}

void SliderController::setVertical(bool vertical_in, float thumb_extent_in) {
  vertical = vertical_in;
  thumb_extent = std::max(0.0f, thumb_extent_in);
}

bool SliderController::isVertical() const {
  return vertical;
}

void SliderController::setEnabled(bool enabled_in) {
  if (!enabled_in) {
    control_state = ControlState::Disabled;
    captured = false;
  } else if (control_state == ControlState::Disabled) {
    control_state = ControlState::Normal;
  }
}

bool SliderController::enabled() const {
  return control_state != ControlState::Disabled;
}

ControlState SliderController::state() const {
  return control_state;
}

bool SliderController::hasCapture() const {
  return captured;
}

void SliderController::setValue(float current_valuein) {
  current_value = std::clamp(current_valuein, 0.0f, 1.0f);
}

float SliderController::value() const {
  return current_value;
}

float SliderController::ratioFromPoint(PointF pt) const {
  if (vertical) {
    if (rect.height <= 0)
      return 0.0f;
    float const half_thumb = thumb_extent * 0.5f;
    float const span = std::max(1.0f, static_cast<float>(rect.height) - thumb_extent);
    float const raw = ((static_cast<float>(rect.bottom()) - half_thumb) - pt.y) / span;
    return std::clamp(raw, 0.0f, 1.0f);
  }
  if (rect.width <= 0)
    return 0.0f;
  float const half_thumb = thumb_extent * 0.5f;
  float const span = std::max(1.0f, static_cast<float>(rect.width) - thumb_extent);
  float const raw = (pt.x - (static_cast<float>(rect.left()) + half_thumb)) / span;
  return std::clamp(raw, 0.0f, 1.0f);
}

std::optional<ActionEvent> SliderController::handlePointer(PointerEvent const& ev) {
  if (control_state == ControlState::Disabled)
    return std::nullopt;

  bool const inside = detail::containsDesign(rect, ev.design_pos);
  switch (ev.type) {
    case PointerEventType::Move:
      if (captured) {
        current_value = ratioFromPoint(ev.design_pos);
        if (command_id != CommandId::None)
          return ActionEvent{command_id, current_value, param, commit_on_release};
      } else {
        control_state = inside ? ControlState::Hover : ControlState::Normal;
      }
      break;

    case PointerEventType::ButtonDown:
      if (inside) {
        captured = true;
        control_state = ControlState::Pressed;
        drag_start_value = current_value;
        current_value = ratioFromPoint(ev.design_pos);
        if (command_id != CommandId::None)
          return ActionEvent{command_id, current_value, param, commit_on_release};
      }
      break;

    case PointerEventType::ButtonUp:
      if (captured) {
        captured = false;
        current_value = ratioFromPoint(ev.design_pos);
        control_state = inside ? ControlState::Hover : ControlState::Normal;
        if (command_id != CommandId::None)
          return ActionEvent{command_id, current_value, param, false};
      }
      break;

    case PointerEventType::Leave:
      if (!captured)
        control_state = ControlState::Normal;
      break;

    case PointerEventType::CaptureLost:
      if (captured) {
        captured = false;
        control_state = ControlState::Normal;
        if (commit_on_release)
          current_value = drag_start_value;
      }
      break;
  }
  return std::nullopt;
}

} // namespace tt::core
