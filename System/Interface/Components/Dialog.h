// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The one place where the system asks the user something: confirmations, a few
// text fields, or a choice from a list. One dialog is shown at a time. As on
// Android it grows out of the control that opened it and goes back into it, and
// its content stays until it has left, with whatever was typed wiped at once.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "Foundation/Animator.h"
#include "Interface/Components/TextField.h"
#include "Interface/Toolkit/View.h"
#include "include/core/SkColor.h"
#include "include/core/SkRect.h"

namespace veyrune::toolkit {

struct DialogField {
  std::string placeholder;
  bool secret = false;
  std::string initial = {};
};

// The control that a dialog grows out of, as it is now.
struct DialogOrigin {
  SkRect bounds = SkRect::MakeEmpty();  // in surface coordinates
  float radius = 0;
  SkColor color = SK_ColorTRANSPARENT;
};

struct DialogRequest {
  std::string title;
  std::string message = {};
  std::vector<DialogField> fields = {};
  // Rows to choose one of; choosing accepts with the row's index.
  std::vector<std::string> choices = {};
  std::optional<std::size_t> selected = {};
  // What the dialog shows below its message, in a scrolling area of its own.
  std::function<std::unique_ptr<View>()> content = {};
  std::string accept = {};  // empty to have no accept button
  std::string reject = "Cancel";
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
};

// Fills its parent; it is visible while a dialog is shown or leaving.
class Dialogs final : public View {
 public:
  Dialogs();

  // Shows a dialog, rejecting one that is already shown. The result identifies it.
  std::uint64_t show(DialogRequest request);
  // Removes the dialog without an answer, if it is still shown.
  void close(std::uint64_t id, bool animated = true);
  void reject(bool animated = true);
  // Shown, or on the way to being shown; not while it leaves.
  bool shown() const { return open_; }
  // Room at the bottom that the card keeps clear of, such as a keyboard's.
  void setBottomInset(float inset);
  // Called when a dialog appears or goes.
  void setOnChanged(std::function<void()> callback) { changed_ = std::move(callback); }

  void paint(SkCanvas& canvas, const Appearance& appearance) const override;
  EventResult handle(const TouchEvent&) override { return EventResult::Handled; }
  bool onFrame(Time now) override;

 protected:
  void layoutChildren(const Appearance& appearance) override;

 private:
  void accept(std::vector<std::string> values);
  // Ends the dialog: no more input, secrets wiped, and it leaves the screen.
  void dismiss(bool animated);
  // Removes what has left the screen.
  void finish();
  void apply();
  bool ownerGone() const;

  DialogRequest request_;
  std::function<std::optional<DialogOrigin>()> origin_;
  std::optional<DialogOrigin> from_;  // where the card grows from, in its coordinates
  View* card_ = nullptr;
  View* content_ = nullptr;
  View* previous_ = nullptr;  // the focus to return to, if it is still there
  std::vector<TextField*> fields_;
  Animator progress_{0, 0.002F};
  bool open_ = false;
  bool list_ = false;  // kept while it leaves, when the request has gone
  float bottomInset_ = 0;
  std::uint64_t id_ = 0;
  std::function<void()> changed_;
};

}  // namespace veyrune::toolkit
