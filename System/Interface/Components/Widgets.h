// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// Small controls that screens share: glyph buttons, headers, section titles,
// skeletons and progress.
#pragma once

#include <functional>
#include <string>
#include <utility>

#include "Interface/Components/Controls.h"
#include "Interface/Components/Scrolling.h"
#include "Interface/Toolkit/Icons/Glyphs.h"
#include "Interface/Toolkit/Layout/Layouts.h"

namespace veyrune::ui {

// A touch target showing a glyph.
class GlyphButton final : public Pressable {
 public:
  static constexpr float kSide = 44;
  GlyphButton(Glyph glyph, std::string name) : glyph_(glyph), name_(std::move(name)) {}

  void paint(SkCanvas& canvas, const Appearance& appearance) const override;
  Semantics semantics() const override { return {.role = Role::Button, .label = name_}; }

 protected:
  SkSize onMeasure(const Constraints&, const Appearance&) override { return {kSide, kSide}; }

 private:
  Glyph glyph_;
  std::string name_;
};

// The title of a screen, with a back control where there is a screen to return to.
class ScreenHeader final : public Linear {
 public:
  static constexpr float kHeight = 56;
  ScreenHeader(std::string title, std::function<void()> back);

 protected:
  SkSize onMeasure(const Constraints& constraints, const Appearance& appearance) override;
};

// The title of a group of rows.
class SectionHeader final : public Label {
 public:
  explicit SectionHeader(std::string title)
      : Label(std::move(title), TextRole::Label, ColorRole::Accent) {}

  void paint(SkCanvas& canvas, const Appearance& appearance) const override;

 protected:
  SkSize onMeasure(const Constraints& constraints, const Appearance& appearance) override;
};

// Stands in for list rows whose content is still being read. It does not move,
// so that an idle screen is not repainted.
class Skeleton final : public View {
 public:
  explicit Skeleton(int rows) : rows_(rows) {}

  void paint(SkCanvas& canvas, const Appearance& appearance) const override;
  Semantics semantics() const override { return {.role = Role::Text, .label = "Loading"}; }

 protected:
  SkSize onMeasure(const Constraints& constraints, const Appearance& appearance) override;

 private:
  int rows_;
};

// A thin bar for an operation of unknown length, animated while it is shown.
class ProgressBar final : public View {
 public:
  ProgressBar() { animate(); }

  void paint(SkCanvas& canvas, const Appearance& appearance) const override;
  bool onFrame(Time now) override;
  Semantics semantics() const override { return {.role = Role::Text, .label = "Working"}; }

  // Starts or stops showing progress.
  void setActive(bool active);

 protected:
  SkSize onMeasure(const Constraints& constraints, const Appearance&) override;

 private:
  float phase_ = 0;
  Time last_{};
  bool active_ = true;
};

// A screen of rows below a header, on the background colour. topInset keeps the
// header clear of the status bar.
class ListScreen : public Panel {
 public:
  ListScreen(std::string title, std::function<void()> back, float topInset);

  // The rows of the screen. The scroll position stays when they change.
  Linear& rows() { return *rows_; }
  // A row of the screen that does not scroll, below the header.
  Linear& top() { return *top_; }

 private:
  Linear* top_ = nullptr;
  Linear* rows_ = nullptr;
};

}  // namespace veyrune::ui
