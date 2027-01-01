// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The files of a folder as a list or a grid. It is one view that draws only the
// rows in sight, so that a folder of thousands scrolls as a small one does. Each
// file is shown with the icon of its kind, or, when previews are on, an image
// with its own picture. A tap opens an item, holding and letting go or a right
// click offers more, and holding and moving drags it; what that means with a
// selection is its owner's.

#pragma once

#include <cstddef>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "Applications/Files/Components/Thumbnails.h"
#include "Foundation/Animator.h"
#include "Foundation/MainLoop.h"
#include "Interface/Toolkit/Icons/Images.h"
#include "Interface/Toolkit/Input.h"
#include "Interface/Toolkit/Typography/Text.h"
#include "Interface/Toolkit/View.h"
#include "Services/Storage/Entry.h"
#include "include/core/SkImage.h"
#include "include/core/SkRefCnt.h"

namespace veyrune::files {

class FileList final : public toolkit::View {
 public:
  static constexpr float kRowHeight = 60;
  static constexpr float kCellHeight = 116;
  static constexpr float kCellWidth = 112;

  struct Callbacks {
    std::function<void(std::size_t)> tap;
    // With where the finger or pointer was, in surface coordinates.
    std::function<void(std::size_t, SkPoint)> menu;
    // Starts dragging with this touch of the list.
    std::function<void(std::size_t, int)> drag;
  };
  FileList(interface::Images& images, Thumbnails& thumbnails, Callbacks callbacks);

  void setEntries(std::vector<services::FileEntry> entries, bool grid);
  const std::vector<services::FileEntry>& entries() const { return entries_; }
  // URIs that show as selected; selecting marks every item as selectable.
  void setSelection(std::set<std::string> selected, bool selecting);
  // URIs that a cut holds on the clipboard.
  void setCut(std::set<std::string> cut);
  // What is written under a name, in a list.
  void setSubtitle(std::function<std::string(const services::FileEntry&)> subtitle);
  // Shows images with their own picture instead of the icon of their kind.
  void setPreviews(bool previews);
  // Where the item of a URI is, in surface coordinates; nullopt once it has
  // gone.
  std::optional<SkRect> itemRect(const std::string& uri) const;
  // The item at a point of the surface.
  std::optional<std::size_t> itemAt(SkPoint surface) const;
  // Where the name of the item of a URI is, in surface coordinates.
  std::optional<SkRect> nameRect(const std::string& uri) const;
  // The icon of an item, if it has been decoded.
  sk_sp<SkImage> iconOf(std::size_t index) const;
  // The item a drag would put its files into, highlighted.
  void setDropTarget(std::string uri);
  // Items being dragged, shown faded.
  void setDragged(std::set<std::string> dragged);
  // The item whose name is edited, which the list then leaves out.
  void setEditing(std::string uri);

  void paint(SkCanvas& canvas, const toolkit::Appearance& appearance) const override;
  toolkit::EventResult handle(const toolkit::TouchEvent& event) override;
  bool contextRequested(SkPoint point) override;
  void appearanceChanged() override;
  bool onFrame(toolkit::Time now) override;
  toolkit::Semantics semantics() const override { return {.role = toolkit::Role::List}; }

 protected:
  SkSize onMeasure(const toolkit::Constraints& constraints,
                   const toolkit::Appearance& appearance) override;

 private:
  int columns() const;
  std::optional<std::size_t> at(SkPoint point) const;
  SkRect bounds(std::size_t index) const;
  std::optional<std::size_t> indexOf(const std::string& uri) const;
  SkRect label(std::size_t index) const;  // where its name is drawn
  static std::string iconKey(const services::FileEntry& entry);
  void loadIcons();
  void release();

  interface::Images& images_;
  Thumbnails& thumbnails_;
  Callbacks callbacks_;
  std::vector<services::FileEntry> entries_;
  bool grid_ = false;
  std::set<std::string> selected_;
  std::set<std::string> cut_;
  bool selecting_ = false;
  bool previews_ = false;
  std::function<std::string(const services::FileEntry&)> subtitle_;
  std::map<std::string, sk_sp<SkImage>> icons_;  // by icon names
  std::map<std::string, interface::ImageSlot> slots_;
  sk_sp<SkImage> link_;  // the emblem of a symbolic link
  interface::ImageSlot linkSlot_;
  // Shaped text of the rows drawn last, bounded.
  mutable std::map<std::size_t, std::pair<toolkit::TextBlock, toolkit::TextBlock>> blocks_;
  std::string dropTarget_;
  std::set<std::string> dragged_;
  std::string editing_;

  // The touch that may become a tap, a menu or a drag.
  std::optional<int> touch_;
  std::size_t pressed_ = 0;
  toolkit::HoldRecognizer hold_;
  foundation::Source holdTimer_;
  toolkit::Animator highlight_{0, 0.01F};
  float width_ = 0;
};

}  // namespace veyrune::files
