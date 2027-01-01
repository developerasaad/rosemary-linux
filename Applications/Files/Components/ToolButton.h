// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// A toolbar control showing one of Vetrio's action symbols in the text colour.

#pragma once

#include <string>
#include <utility>

#include "Interface/Components/Pressable.h"
#include "Interface/Toolkit/Icons/Images.h"
#include "include/core/SkImage.h"
#include "include/core/SkRefCnt.h"

namespace veyrune::files {

class ToolButton final : public toolkit::Pressable {
 public:
  static constexpr float kSide = 44;
  static constexpr float kIcon = 24;

  // symbol is such as action/search; name is what it does.
  ToolButton(interface::Images& images, std::string symbol, std::string name)
      : images_(images), symbol_(std::move(symbol)), name_(std::move(name)) {}

  void setSymbol(const std::string& symbol);
  void appearanceChanged() override { load(); }
  void paint(SkCanvas& canvas, const toolkit::Appearance& appearance) const override;
  toolkit::Semantics semantics() const override {
    return {.role = toolkit::Role::Button, .label = name_};
  }

 protected:
  SkSize onMeasure(const toolkit::Constraints&, const toolkit::Appearance&) override {
    return {kSide, kSide};
  }

 private:
  void load();

  interface::Images& images_;
  std::string symbol_;
  std::string name_;
  sk_sp<SkImage> icon_;
  interface::ImageSlot slot_;
};

}  // namespace veyrune::files
