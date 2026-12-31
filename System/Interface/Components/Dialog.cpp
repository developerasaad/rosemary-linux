// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Components/Dialog.h"

#include <string.h>

#include <algorithm>
#include <memory>
#include <utility>

#include "Interface/Components/Button.h"
#include "Interface/Components/Label.h"
#include "Interface/Components/ListRow.h"
#include "Interface/Components/Panel.h"
#include "Interface/Components/Scrolling.h"
#include "Interface/Components/TextField.h"
#include "Interface/Toolkit/Layout/Layouts.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkPaint.h"

namespace veyrune::toolkit {
namespace {

constexpr float kMargin = 20;

}  // namespace

Dialogs::Dialogs() { setVisible(false); }

std::uint64_t Dialogs::show(DialogRequest request) {
  if (shown()) {
    reject();
  }
  request_ = std::move(request);
  const std::uint64_t id = ++id_;

  Panel& card = emplace<Panel>(ColorRole::Surface, 28.0F, Insets::all(20));
  Linear& column = card.emplace<Linear>(Axis::Vertical, 12.0F);
  Label& title = column.emplace<Label>(request_.title, TextRole::Headline);
  title.setMaxLines(2);
  if (!request_.message.empty()) {
    Label& message =
        column.emplace<Label>(request_.message, TextRole::Label, ColorRole::TextSecondary);
    message.setMaxLines(6);
  }
  for (const DialogField& field : request_.fields) {
    TextField& added = column.emplace<TextField>(
        field.placeholder, field.secret ? TextFieldKind::Password : TextFieldKind::Plain);
    if (!field.initial.empty()) {
      added.setText(field.initial);
    }
    added.setOnSubmit([this] {
      std::vector<std::string> values;
      for (const TextField* each : fields_) {
        values.push_back(each->text());
      }
      accept(std::move(values));
    });
    fields_.push_back(&added);
  }
  if (!request_.choices.empty()) {
    List& list = column.emplace<List>();
    list.setFlex(1);
    for (std::size_t i = 0; i < request_.choices.size(); ++i) {
      auto row = std::make_unique<ListRow>(request_.choices[i]);
      if (request_.selected == i) {
        row->setTrailing(Trailing::Check);
      }
      row->setOnClick([this, i] { accept({std::to_string(i)}); });
      list.addRow(std::move(row));
    }
  }
  if (request_.content) {
    ScrollView& scroll = column.emplace<ScrollView>();
    scroll.setFlex(1);
    scroll.setContent(request_.content());
  }
  Linear& buttons = column.emplace<Linear>(Axis::Horizontal, 12.0F);
  if (!request_.reject.empty()) {
    Button& button = buttons.emplace<Button>(request_.reject, ButtonStyle::Tonal);
    button.setFlex(1);
    button.setOnClick([this] { reject(); });
  }
  if (!request_.accept.empty()) {
    Button& button = buttons.emplace<Button>(request_.accept, ButtonStyle::Filled);
    button.setFlex(1);
    button.setOnClick([this] {
      std::vector<std::string> values;
      for (const TextField* each : fields_) {
        values.push_back(each->text());
      }
      accept(std::move(values));
    });
  }
  setVisible(true);
  invalidate();
  requestLayout();
  if (!fields_.empty()) {
    fields_.front()->focus();
  }
  if (changed_) {
    changed_();
  }
  return id;
}

void Dialogs::close(std::uint64_t id) {
  if (shown() && id == id_) {
    clear();
  }
}

void Dialogs::reject() {
  if (!shown()) {
    return;
  }
  const auto rejected = ownerGone() ? std::function<void()>() : std::move(request_.rejected);
  clear();
  if (rejected) {
    rejected();
  }
}

void Dialogs::accept(std::vector<std::string> values) {
  // Copied first: the button or field that called this is destroyed below.
  const auto accepted = ownerGone() ? std::function<void(const std::vector<std::string>&)>()
                                    : std::move(request_.accepted);
  clear();
  if (accepted) {
    accepted(values);
  }
  // A value may be a password.
  for (std::string& value : values) {
    explicit_bzero(value.data(), value.size());
  }
}

bool Dialogs::ownerGone() const { return request_.owner && request_.owner->expired(); }

void Dialogs::clear() {
  fields_.clear();
  request_ = {};
  clearChildren();
  setVisible(false);
  if (changed_) {
    changed_();
  }
}

void Dialogs::paint(SkCanvas& canvas, const Appearance& appearance) const {
  SkPaint paint;
  paint.setColor(appearance.color(ColorRole::Scrim));
  canvas.drawRect(localBounds(), paint);
}

void Dialogs::layoutChildren(const Appearance& appearance) {
  const float width = std::min(size().width() - 2 * kMargin, 420.0F);
  const float limit = std::max(size().height() - 2 * kMargin, 0.0F);
  for (const auto& child : children()) {
    const bool list = !request_.choices.empty() || request_.content;
    const SkSize wanted = child->measure({width, limit}, appearance);
    const float height = list ? limit * 0.8F : std::min(wanted.height(), limit);
    child->arrange(SkRect::MakeXYWH((size().width() - width) / 2, (size().height() - height) / 2,
                                    width, height),
                   appearance);
  }
}

}  // namespace veyrune::toolkit
