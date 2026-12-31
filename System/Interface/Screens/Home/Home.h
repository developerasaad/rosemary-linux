// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <functional>
#include <map>
#include <string>
#include <vector>

#include "Interface/Components/Button.h"
#include "Interface/Components/Context.h"
#include "Interface/Components/ScreenIndicator.h"
#include "Interface/Components/Scrolling.h"
#include "Interface/Toolkit/View.h"
#include "include/core/SkImage.h"
#include "include/core/SkRect.h"
#include "include/core/SkRefCnt.h"

namespace veyrune::interface {

// The application grid over the wallpaper: Settings, Terminal and the installed
// graphical applications of the desktop entry standard.
class Home final : public toolkit::View {
 public:
  static constexpr int kColumns = 4;
  static constexpr float kRowHeight = 100;

  // An application on home: its icon and, on the page shown, where the icon is.
  struct Tile {
    std::string id;  // of the desktop entry
    std::string name;
    std::string startupClass;
    sk_sp<SkImage> icon;
    SkIRect area = SkIRect::MakeEmpty();  // in surface coordinates
  };

  Home(Context& context, float topInset, float bottomInset,
       std::function<void(const std::string&)> open);
  // Reads the applications and their icons again.
  void refresh();
  // Icons have a dark form.
  void appearanceChanged() override { refresh(); }
  std::vector<Tile> tiles() const;
  // Called when tiles, their icons or the page shown change.
  void setOnTiles(std::function<void()> callback) { tilesChanged_ = std::move(callback); }

 protected:
  void layoutChildren(const toolkit::Appearance& appearance) override;

 private:
  struct Entry {
    std::string id;
    std::string name;
    std::string icon;
    std::string startupClass;
    bool operator==(const Entry&) const = default;
  };

  void rebuild();
  void changed();

  Context& context_;
  float topInset_;
  float bottomInset_;
  std::function<void(const std::string&)> open_;
  std::function<void()> tilesChanged_;
  std::vector<Entry> entries_;
  toolkit::Carousel* carousel_ = nullptr;
  toolkit::ScreenIndicator* dots_ = nullptr;
  std::map<std::string, toolkit::Button*> tiles_;
  std::map<std::string, sk_sp<SkImage>> images_;
  std::map<std::string, ImageSlot> icons_;
  int capacity_ = 0;
  bool outdated_ = true;
  services::Subscription subscription_;
};

}  // namespace veyrune::interface
