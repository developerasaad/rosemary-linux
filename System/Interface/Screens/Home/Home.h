// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <functional>
#include <map>
#include <string>
#include <vector>

#include "Interface/Components/Button.h"
#include "Interface/Components/Context.h"
#include "Interface/Components/Label.h"
#include "Interface/Components/Progress.h"
#include "Interface/Components/ScreenIndicator.h"
#include "Interface/Components/Scrolling.h"
#include "Interface/Toolkit/View.h"

namespace veyrune::interface {

// The application grid over the wallpaper: Settings, Terminal and the installed
// graphical applications of the desktop entry standard.
class Home final : public toolkit::View {
 public:
  static constexpr int kColumns = 4;
  static constexpr float kRowHeight = 100;

  Home(Context& context, float topInset, std::function<void(const std::string&)> open);

  // Shows that an application is starting; empty when it is done.
  void setOpening(const std::string& name);
  // Reads the applications and their icons again.
  void refresh();

 protected:
  void layoutChildren(const toolkit::Appearance& appearance) override;

 private:
  struct Entry {
    std::string id;
    std::string name;
    std::string icon;

    bool operator==(const Entry&) const = default;
  };

  void rebuild();

  Context& context_;
  float topInset_;
  std::function<void(const std::string&)> open_;
  std::vector<Entry> entries_;
  toolkit::Carousel* carousel_ = nullptr;
  toolkit::ScreenIndicator* dots_ = nullptr;
  toolkit::Label* opening_ = nullptr;
  toolkit::ProgressBar* progress_ = nullptr;
  std::map<std::string, toolkit::Button*> tiles_;
  std::map<std::string, ImageSlot> icons_;
  int capacity_ = 0;
  bool outdated_ = true;
  services::Subscription subscription_;
};

}  // namespace veyrune::interface
