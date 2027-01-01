// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The one menu: the context menu of an item, the dropdown of a value and the
// overflow menu of a screen. A menu is a compact card next to what it belongs
// to, over content that stays as it is, neither dimmed nor blurred. A touch or a
// click outside it closes it and does nothing else; Back and Escape close a
// submenu first, then the menu. It knows nothing of what its items do.
#pragma once
#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "Foundation/Animator.h"
#include "Interface/Toolkit/Icons/Images.h"
#include "Interface/Toolkit/View.h"
#include "include/core/SkPoint.h"
#include "include/core/SkRect.h"

namespace veyrune::toolkit {

struct MenuItem {
  enum class Kind {
    Action,
    Check,  // a switch that the item turns on and off, ticked while on
    Radio,  // one of a set, ticked when it is the chosen one
    Separator,
  };
  Kind kind = Kind::Action;
  std::string label = {};
  std::string icon = {};  // a Vetrio symbol, such as action/copy; empty for none
  std::function<void()> activate = {};
  std::vector<MenuItem> submenu = {};  // opens beside instead of activating
  bool checked = false;
  bool enabled = true;
  bool destructive = false;  // removes something that cannot be brought back
};

inline MenuItem menuSeparator() { return {.kind = MenuItem::Kind::Separator}; }
// Drops separators that would open, close or double up, as items were left out.
std::vector<MenuItem> tidied(std::vector<MenuItem> items);

enum class MenuPlacement {
  Context,   // at the finger or the pointer, else below what it belongs to
  Dropdown,  // below the control that holds the value, or above it
  Overflow,  // over the button that opens it
};

struct MenuRequest {
  std::vector<MenuItem> items = {};
  MenuPlacement placement = MenuPlacement::Context;
  // What the menu belongs to, in surface coordinates, asked as it is placed;
  // nullopt once it has gone, which closes the menu.
  std::function<std::optional<SkRect>()> anchor = {};
  std::optional<SkPoint> point = {};  // in surface coordinates
  // Whoever the items act on. Once it has gone, nothing is activated.
  std::optional<std::weak_ptr<const void>> owner = {};
  // A request with the key of the menu that is shown does not replace it.
  std::string key = {};
};

// Where a menu of this size goes within the room for it, and from which of its
// corners it grows.
struct MenuPosition {
  SkRect rect;
  SkPoint pivot;
};
MenuPosition placeMenu(MenuPlacement placement, const SkRect& room, const SkRect& anchor,
                       const std::optional<SkPoint>& point, SkSize size);

// Fills its parent, above everything it may belong to; visible while a menu is.
class Menus final : public View {
 public:
  Menus();
  ~Menus() override;

  // Where the items' symbols come from.
  void setImages(interface::Images& images) { images_ = &images; }

  // Replaces the open menu, unless both have the same key.
  void show(MenuRequest request);
  // Without animation it is gone at once; never from an item of its own.
  void close(bool animated = true);
  // As Back: closes the submenu in front, else the menu; false when none is open.
  bool back();
  bool shown() const { return open_; }
  // Room at the top and bottom that menus keep clear of, such as a status bar's
  // or a keyboard's.
  void setInsets(float top, float bottom);
  // Called when a menu appears or goes.
  void setOnChanged(std::function<void()> callback) { changed_ = std::move(callback); }

  bool hits(SkPoint point) const override { return open_ && View::hits(point); }
  bool trapsFocus() const override { return open_; }
  EventResult handle(const TouchEvent& event) override;
  bool contextRequested(SkPoint point) override;
  bool handleKey(const KeyEvent& event) override;
  bool onFrame(Time now) override;

 protected:
  void layoutChildren(const Appearance& appearance) override;

 private:
  class Card;
  struct Level {
    Card* card = nullptr;
    std::vector<MenuItem> items;
  };

  void open(std::vector<MenuItem> items, const std::string& title);
  void activate(std::size_t level, std::size_t index);
  // Closes the submenus above this level.
  void popTo(std::size_t level);
  void place();
  std::optional<SkRect> anchorNow() const;
  bool ownerGone() const;
  void removeAll();

  interface::Images* images_ = nullptr;
  MenuRequest request_;
  std::vector<Level> levels_;  // the menu and its open submenus
  std::vector<Card*> leaving_;
  View* previous_ = nullptr;  // the focus to return to, if it is still there
  bool open_ = false;
  float topInset_ = 0;
  float bottomInset_ = 0;
  std::function<void()> changed_;
};

}  // namespace veyrune::toolkit
