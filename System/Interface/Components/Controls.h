// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The controls of every surface. They show the state their owner gave them and
// report what the user asked for. Icons are images that the owner passes in.
#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <string>

#include "Interface/Toolkit/Animation/Animator.h"
#include "Interface/Toolkit/Input.h"
#include "Interface/Components/Scrolling.h"
#include "Interface/Toolkit/View.h"
#include "Interface/Toolkit/Layout/Layouts.h"
#include "Interface/Toolkit/Typography/Text.h"
#include "include/core/SkImage.h"
#include "include/core/SkRefCnt.h"

namespace veyrune::ui {

class Label : public View {
 public:
  explicit Label(std::string text, TextRole role = TextRole::Body,
                 ColorRole color = ColorRole::TextPrimary)
      : text_(std::move(text)), role_(role), color_(color) {}

  const std::string& text() const { return text_; }
  void setText(std::string text);
  void setColor(ColorRole color);
  void setAlignment(TextAlignment alignment);
  void setMaxLines(int lines);

  void paint(SkCanvas& canvas, const Appearance& appearance) const override;
  Semantics semantics() const override { return {.role = Role::Text, .label = text_}; }

 protected:
  SkSize onMeasure(const Constraints& constraints, const Appearance& appearance) override;

 private:
  const TextBlock& shaped(const Appearance& appearance) const;

  std::string text_;
  TextRole role_;
  ColorRole color_;
  TextAlignment alignment_ = TextAlignment::Start;
  int maxLines_ = 1;
  mutable TextBlock block_;
};

// An image at a given size.
class Icon : public View {
 public:
  explicit Icon(float side, std::string label = {}) : side_(side), label_(std::move(label)) {}

  void setImage(sk_sp<SkImage> image);
  // What the image tells, for a standalone indicator.
  void setLabel(std::string label) { label_ = std::move(label); }

  void paint(SkCanvas& canvas, const Appearance& appearance) const override;
  Semantics semantics() const override;

 protected:
  SkSize onMeasure(const Constraints&, const Appearance&) override { return {side_, side_}; }

 private:
  float side_;
  std::string label_;
  sk_sp<SkImage> image_;
};

// Paints an image scaled to fit the box, keeping its shape.
void drawImage(SkCanvas& canvas, const sk_sp<SkImage>& image, const SkRect& box);

// A background with rounded corners, holding its children. An opaque panel takes
// the touches on it, so that they do not reach what it covers.
class Panel : public Overlay {
 public:
  explicit Panel(std::optional<ColorRole> background, float radius = 0, Insets padding = {})
      : Overlay(padding), background_(background), radius_(radius) {}

  // A tap on the panel itself, as for a scrim that closes what is above it.
  void setOnTap(std::function<void()> callback) { tapped_ = std::move(callback); }

  void paint(SkCanvas& canvas, const Appearance& appearance) const override;
  EventResult handle(const TouchEvent& event) override;

 private:
  std::optional<ColorRole> background_;
  float radius_;
  TapRecognizer tap_;
  std::function<void()> tapped_;
};

// The press handling of buttons, tiles and rows.
class Pressable : public View {
 public:
  void setOnClick(std::function<void()> callback) { clicked_ = std::move(callback); }
  bool pressed() const { return pressed_; }

  EventResult handle(const TouchEvent& event) override;
  bool onFrame(Time now) override;

 protected:
  // How far the press animation is, from 0 to 1.
  float pressDepth() const { return press_.value(); }
  // Runs the click callback; the view may not exist afterwards.
  virtual void click();

 private:
  void setPressed(bool pressed);

  TapRecognizer tap_;
  Animator press_{0, 0.01F};
  bool pressed_ = false;
  std::function<void()> clicked_;
};

enum class ButtonStyle {
  Filled,  // the main action, in the accent colour
  Tonal,
  Plain,
  Tile,  // an icon above its name, as on the home screen
};

class Button : public Pressable {
 public:
  explicit Button(std::string title, ButtonStyle style = ButtonStyle::Filled)
      : title_(std::move(title)), style_(style) {}

  void setTitle(std::string title);
  void setIcon(sk_sp<SkImage> icon);
  // The accessible name of a button without a title.
  void setAccessibleName(std::string name) { name_ = std::move(name); }

  void paint(SkCanvas& canvas, const Appearance& appearance) const override;
  Semantics semantics() const override;

 protected:
  SkSize onMeasure(const Constraints& constraints, const Appearance& appearance) override;

 private:
  TextStyle titleStyle(const Appearance& appearance) const;

  std::string title_;
  std::string name_;
  ButtonStyle style_;
  sk_sp<SkImage> icon_;
  mutable TextBlock block_;
};

// A quick setting that is on or off. A tap asks for the other state; the owner
// shows the state that results with setChecked.
class ToggleTile : public Pressable {
 public:
  explicit ToggleTile(std::string title) : title_(std::move(title)) {}

  bool checked() const { return checked_; }
  void setChecked(bool checked);
  void setSubtitle(std::string subtitle);
  void setIcon(sk_sp<SkImage> icon);
  void setOnToggle(std::function<void(bool)> callback) { toggled_ = std::move(callback); }
  // With details, the end of the tile opens them instead of toggling.
  void setOnDetails(std::function<void()> callback) { details_ = std::move(callback); }
  EventResult handle(const TouchEvent& event) override;

  void paint(SkCanvas& canvas, const Appearance& appearance) const override;
  Semantics semantics() const override;

 protected:
  SkSize onMeasure(const Constraints& constraints, const Appearance& appearance) override;
  void click() override;

 private:
  std::string title_;
  std::string subtitle_;
  bool checked_ = false;
  sk_sp<SkImage> icon_;
  std::function<void(bool)> toggled_;
  std::function<void()> details_;
  float touchedAt_ = 0;
  mutable TextBlock titleBlock_;
  mutable TextBlock subtitleBlock_;
};

// A value from 0 to 1, set by dragging along it or tapping it.
class Slider : public View {
 public:
  explicit Slider(std::string label) : label_(std::move(label)) {}

  float value() const { return value_; }
  // The value of the system; ignored while the finger holds the slider.
  void setValue(float value);
  void setIcon(sk_sp<SkImage> icon);
  void setOnChange(std::function<void(float)> callback) { changed_ = std::move(callback); }
  // The finger let go, so that the owner may show the actual value again.
  void setOnRelease(std::function<void()> callback) { released_ = std::move(callback); }

  void paint(SkCanvas& canvas, const Appearance& appearance) const override;
  EventResult handle(const TouchEvent& event) override;
  Semantics semantics() const override;

 protected:
  SkSize onMeasure(const Constraints& constraints, const Appearance& appearance) override;

 private:
  void change(float x);

  std::string label_;
  float value_ = 0;
  sk_sp<SkImage> icon_;
  std::function<void(float)> changed_;
  std::function<void()> released_;
  TapRecognizer tap_;
  DragRecognizer drag_{Axis::Horizontal, 4};
};

// What a list row shows at its end.
enum class Trailing { None, Chevron, SwitchOff, SwitchOn, Check };

// One line of a list: an icon, a title, a subtitle and a trailing mark or image.
class ListRow : public Pressable {
 public:
  explicit ListRow(std::string title) : title_(std::move(title)) {}

  const std::string& title() const { return title_; }
  void setTitle(std::string title);
  void setSubtitle(std::string subtitle);
  void setIcon(sk_sp<SkImage> icon);
  void setAccessory(sk_sp<SkImage> accessory);
  void setTrailing(Trailing trailing);
  // Short text before the trailing mark, such as the value of a setting.
  void setValue(std::string value);
  // Marks the row that is in use, such as the connected network.
  void setSelected(bool selected);

  void paint(SkCanvas& canvas, const Appearance& appearance) const override;
  Semantics semantics() const override;

 protected:
  SkSize onMeasure(const Constraints& constraints, const Appearance& appearance) override;

 private:
  std::string title_;
  std::string subtitle_;
  bool selected_ = false;
  Trailing trailing_ = Trailing::None;
  std::string value_;
  mutable TextBlock valueBlock_;
  sk_sp<SkImage> icon_;
  sk_sp<SkImage> accessory_;
  mutable TextBlock titleBlock_;
  mutable TextBlock subtitleBlock_;
};

// Rows in a scrolling column. The scroll position stays when the rows change.
class List : public ScrollView {
 public:
  List();

  template <typename T>
  T& addRow(std::unique_ptr<T> row) {
    return rows_->add(std::move(row));
  }
  void clearRows() { rows_->clearChildren(); }

  Semantics semantics() const override { return {.role = Role::List}; }

 private:
  Linear* rows_;
};

// The dots below a carousel.
class ScreenIndicator : public View {
 public:
  void setScreens(int current, int count);

  void paint(SkCanvas& canvas, const Appearance& appearance) const override;
  Semantics semantics() const override;

 protected:
  SkSize onMeasure(const Constraints& constraints, const Appearance& appearance) override;

 private:
  int current_ = 0;
  int count_ = 0;
};

}  // namespace veyrune::ui
