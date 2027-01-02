// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// Naming something in place: a compact field over the name it replaces, where the
// item stays. Return or a touch elsewhere accepts the name, Back and Escape give
// it up, and a name that cannot be given says why under the field. It knows
// nothing of files: its owner says what may be given and does the naming.

#pragma once

#include <cstddef>
#include <functional>
#include <optional>
#include <string>

#include "Foundation/MainLoop.h"
#include "Interface/Toolkit/View.h"
#include "include/core/SkRect.h"

namespace veyrune::toolkit {

class Label;
class Panel;
class TextField;

struct NameRequest {
  std::string initial = {};
  // Bytes from the start that are selected at first, as a name without its
  // extension.
  std::size_t selected = 0;
  bool centred = false;  // as the name under an icon
  // Why a name cannot be given, for display; empty if it can.
  std::function<std::string(const std::string&)> problem = {};
  // Takes a name that can be given. Not called for the unchanged name unless
  // commitUnchanged, as for something new.
  std::function<void(const std::string&)> commit = {};
  bool commitUnchanged = false;
  // Called once as the editing ends, after commit or without it.
  std::function<void()> ended = {};
  // Where the replaced name is, in surface coordinates; nullopt once it has gone,
  // which gives the editing up.
  std::function<std::optional<SkRect>()> anchor = {};
  // Told the name as it is typed, so that the item can show what it would be.
  std::function<void(const std::string&)> changed = {};
};

// Fills its parent, above what it names; visible while a name is edited.
class NameEditor final : public View {
 public:
  NameEditor();

  // Starts editing, giving up an editing that runs.
  void edit(NameRequest request);
  bool editing() const { return request_.has_value(); }
  // Accepts the name if it can be given; otherwise shows why and returns false.
  bool confirm();
  void cancel();
  // Room at the top and bottom to keep clear of, as a keyboard's.
  void setInsets(float top, float bottom);

  bool hits(SkPoint point) const override { return editing() && View::hits(point); }
  bool trapsFocus() const override { return editing(); }
  // A touch outside the field accepts the name, or gives the editing up where it
  // cannot be given, and does nothing else.
  EventResult handle(const TouchEvent& event) override;
  bool contextRequested(SkPoint) override { return editing(); }
  bool handleKey(const KeyEvent& event) override;
  void paint(SkCanvas& canvas, const Appearance& appearance) const override;

 protected:
  void layoutChildren(const Appearance& appearance) override;

 private:
  void finish(bool accept);
  void showProblem(const std::string& problem);

  std::optional<NameRequest> request_;
  TextField* field_ = nullptr;  // while editing
  Panel* card_ = nullptr;       // of the problem
  Label* problem_ = nullptr;
  float topInset_ = 0;
  float bottomInset_ = 0;
  foundation::Source gone_;  // gives up once the anchor has gone
};

}  // namespace veyrune::toolkit
