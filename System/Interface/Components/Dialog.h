// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The one place where the system asks the user something: confirmations, a few
// text fields, or a choice from a list. One dialog is shown at a time.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "Interface/Components/TextField.h"
#include "Interface/Toolkit/View.h"

namespace veyrune::toolkit {

struct DialogField {
  std::string placeholder;
  bool secret = false;
  std::string initial = {};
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
};

// Fills its parent; it is visible while a dialog is shown.
class Dialogs final : public View {
 public:
  Dialogs();

  // Shows a dialog, rejecting one that is already shown. The result identifies it.
  std::uint64_t show(DialogRequest request);
  // Removes the dialog without an answer, if it is still shown.
  void close(std::uint64_t id);
  void reject();
  bool shown() const { return visible(); }
  // Called when a dialog appears or goes.
  void setOnChanged(std::function<void()> callback) { changed_ = std::move(callback); }

  void paint(SkCanvas& canvas, const Appearance& appearance) const override;
  EventResult handle(const TouchEvent&) override { return EventResult::Handled; }

 protected:
  void layoutChildren(const Appearance& appearance) override;

 private:
  void accept(std::vector<std::string> values);
  void clear();
  bool ownerGone() const;

  DialogRequest request_;
  std::vector<TextField*> fields_;
  std::uint64_t id_ = 0;
  std::function<void()> changed_;
};

}  // namespace veyrune::toolkit
