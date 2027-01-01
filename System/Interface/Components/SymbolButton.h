// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once
#include <string>
#include <utility>

#include "Interface/Components/Pressable.h"
#include "Interface/Toolkit/Icons/Images.h"
#include "include/core/SkImage.h"
#include "include/core/SkRefCnt.h"

class SkCanvas;

namespace veyrune::toolkit {

// A touch target showing one of Vetrio's symbols, such as "action/back".
class SymbolButton final : public Pressable {
 public:
  static constexpr float kSide = 44;
  static constexpr float kSymbol = 24;

  SymbolButton(interface::Images& images, std::string symbol, std::string name)
      : images_(images), symbol_(std::move(symbol)), name_(std::move(name)) {}
  void setSymbol(const std::string& symbol);
  void setName(std::string name) { name_ = std::move(name); }
  void paint(SkCanvas& canvas, const Appearance& appearance) const override;
  Semantics semantics() const override { return {.role = Role::Button, .label = name_}; }
  void appearanceChanged() override { load(); }

 protected:
  SkSize onMeasure(const Constraints&, const Appearance&) override { return {kSide, kSide}; }

 private:
  void load();

  interface::Images& images_;
  std::string symbol_;
  std::string name_;
  interface::ImageSlot slot_;
  sk_sp<SkImage> image_;
};

}  // namespace veyrune::toolkit
