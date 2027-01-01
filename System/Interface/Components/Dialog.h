// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The one place where the system asks the user something: confirmations, a few
// text fields or a choice from a list; menus are Menus. One dialog is open at a
// time. As
// on Android it grows out of the control that opened it and goes back into it;
// without one it grows and fades in place. The backdrop behind it dims and blurs
// as it comes. A dialog that leaves keeps its content and its place until it has
// left, with whatever was typed wiped at once, and the next one may already come
// in over the same backdrop.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "Foundation/Animator.h"
#include "Interface/Components/TextField.h"
#include "Interface/Toolkit/Input.h"
#include "Interface/Toolkit/View.h"
#include "include/core/SkColor.h"

namespace veyrune::toolkit {

struct DialogField {
  std::string placeholder;
  bool secret = false;
  std::string initial = {};
};

// The control that a dialog grows out of, as it is now. The view is used only
// within the call that it came from.
struct DialogOrigin {
  View* view = nullptr;
  float radius = 0;
  SkColor color = SK_ColorTRANSPARENT;
};

struct DialogRequest {
  std::string title = {};  // empty for none
  std::string message = {};
  // A control at the end of the title's line, such as a switch for all that the
  // dialog lists.
  std::function<std::unique_ptr<View>()> control = {};
  std::vector<DialogField> fields = {};
  // Rows to choose one of; choosing accepts with the row's index.
  std::vector<std::string> choices = {};
  // What the dialog shows below its message, in a scrolling area of its own,
  // before any choices.
  std::function<std::unique_ptr<View>()> content = {};
  std::string accept = {};        // empty to have no accept button
  std::string reject = "Cancel";  // empty to have no reject button
  // The texts of the fields, or the index of the choice as text. The dialog is
  // gone by then.
  std::function<void(const std::vector<std::string>&)> accepted = {};
  std::function<void()> rejected = {};
  // Whoever the callbacks act on. Once it has gone, neither is called.
  std::optional<std::weak_ptr<const void>> owner = {};
  // A request with the key of the dialog that is shown does not replace it.
  std::string key = {};
  // The control that opened it, asked each frame; nullopt once it has gone.
  std::function<std::optional<DialogOrigin>()> origin = {};
  // A tap outside it rejects it, which never accepts. Off where an answer is
  // required, such as for a password that was asked for.
  bool dismissible = true;
  // Takes most of the height from the start, so that what arrives in it later
  // does not resize it.
  bool fill = false;
};

// Fills its parent; it is visible while a dialog is shown or leaving.
class Dialogs final : public View {
 public:
  Dialogs();

  // Shows a dialog, rejecting one that is already open. The result identifies it.
  std::uint64_t show(DialogRequest request);
  // Removes the dialog without an answer, if it is still open. Without animation
  // every dialog, also a leaving one, is gone at once.
  void close(std::uint64_t id, bool animated = true);
  void reject(bool animated = true);
  // Open, or on the way to being shown; not while it leaves.
  bool shown() const { return open_; }
  // How far the backdrop is dimmed and blurred, from 0 to 1.
  float backdrop() const;
  // Whether the surface holds something below the dialogs, which their backdrop
  // then blurs; asked as it is painted. Without it, it always does.
  void setBlursBelow(std::function<bool()> below) { blursBelow_ = std::move(below); }
  // Room at the top and bottom that the card keeps clear of, such as a status
  // bar's or a keyboard's.
  void setTopInset(float inset);
  void setBottomInset(float inset);
  // Called when a dialog appears or goes.
  void setOnChanged(std::function<void()> callback) { changed_ = std::move(callback); }
  // Called as a dialog is about to be shown, before it takes the focus.
  void setOnRaise(std::function<void()> callback) { raise_ = std::move(callback); }

  void paint(SkCanvas& canvas, const Appearance& appearance) const override;
  // While nothing is open, what lies below takes the touches.
  bool hits(SkPoint point) const override { return open_ && View::hits(point); }
  // Tab moves within the open dialog, not into what lies below.
  bool trapsFocus() const override { return open_; }
  EventResult handle(const TouchEvent& event) override;
  bool onFrame(Time now) override;

 protected:
  void layoutChildren(const Appearance& appearance) override;

 private:
  class Card;

  void accept(std::vector<std::string> values);
  // Ends the open dialog: no more input, secrets wiped, and it leaves the screen.
  void dismiss(bool animated);
  void drop(Card& card);
  void removeAll();
  bool ownerGone() const;

  DialogRequest request_;
  Card* card_ = nullptr;        // of the open dialog
  std::vector<Card*> leaving_;  // below the open one
  View* previous_ = nullptr;    // the focus to return to, if it is still there
  std::vector<TextField*> fields_;
  Animator dim_{0, 0.002F};
  TapRecognizer tap_;
  bool open_ = false;
  std::function<bool()> blursBelow_;
  float topInset_ = 0;
  float bottomInset_ = 0;
  std::uint64_t id_ = 0;
  std::function<void()> changed_;
  std::function<void()> raise_;
};

}  // namespace veyrune::toolkit
