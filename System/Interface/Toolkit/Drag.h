// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// Drag and drop as views see it, over the clipboard protocol of Wayland
// (wl_data_device). A view describes what it drags by MIME type; another, of the
// same program or of any other, says what it would do with what is over it. The
// compositor routes the drag between surfaces and decides nothing about what the
// data means.
#pragma once

#include <algorithm>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "include/core/SkSize.h"

class SkCanvas;

namespace veyrune::toolkit {

// Files that Veyrune drags, as their text/uri-list. A drop may move what has
// this type: its source never deletes anything itself.
inline constexpr const char* kFileDragType = "application/x-veyrune-files";
// An item of the home screen, as its identifier, to move it among the others.
inline constexpr const char* kHomeDragType = "application/x-veyrune-home-item";
inline constexpr const char* kUriDragType = "text/uri-list";
inline constexpr const char* kTextDragType = "text/plain;charset=utf-8";
inline constexpr const char* kPlainDragType = "text/plain";

enum class DragAction { None, Copy, Move };

// What is dragged, as a destination sees it.
struct Drag {
  std::vector<std::string> types = {};
  // The type that data is in: the most specific of those that Veyrune knows.
  std::string type = {};
  // Empty until it has been read from the source, which may take a moment.
  std::string data = {};
  bool copyAllowed = true;
  bool moveAllowed = false;

  bool offers(const std::string& wanted) const {
    return std::find(types.begin(), types.end(), wanted) != types.end();
  }
};

// What a view drags.
struct DragContent {
  std::vector<std::pair<std::string, std::string>> formats = {};  // MIME type, data
  bool movable = false;  // a destination may move it instead of copying
  // What follows the finger, drawn once into a picture of this size.
  SkSize size = SkSize::MakeEmpty();
  std::function<void(SkCanvas&)> paint = {};
  // The drag ended, dropped or not. It may come after the view has gone.
  std::function<void()> ended = {};
};

// Whether the drag carries something that can be put down as text.
bool carriesText(const Drag& drag);

// What is dropped as text: of a list of URIs the local files as their paths and
// the others as they are, and otherwise the text itself. Empty until the data is
// read.
std::vector<std::string> droppedItems(const Drag& drag);

}  // namespace veyrune::toolkit
