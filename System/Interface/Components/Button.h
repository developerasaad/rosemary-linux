// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <string>
#include <utility>

#include "Interface/Components/Pressable.h"
#include "Interface/Toolkit/Icons/Glyphs.h"
#include "Interface/Toolkit/Typography/Text.h"
#include "include/core/SkImage.h"
#include "include/core/SkRect.h"
#include "include/core/SkRefCnt.h"

class SkCanvas;

namespace veyrune::toolkit {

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
  // Leaves the icon of a tile out, while it is drawn elsewhere.
  void setIconShown(bool shown);
  // Where a tile draws its icon, in local coordinates: on whole logical pixels,
  // as the compositor is told of it, so that a window can end exactly on it.
  SkRect iconArea(const Appearance& appearance) const;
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
  bool iconShown_ = true;
  mutable TextBlock block_;
};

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

}  // namespace veyrune::toolkit
