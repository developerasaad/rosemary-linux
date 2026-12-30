// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Shell/Home.h"

#include <algorithm>
#include <cstddef>
#include <memory>

#include "Interface/Layouts.h"

namespace veyrune::shell {
namespace {

constexpr float kPadding = 12;
constexpr float kMessageHeight = 40;

std::unique_ptr<ui::Grid> page() {
  return std::make_unique<ui::Grid>(HomeScreen::kColumns, HomeScreen::kRowHeight, 0.0F,
                                    ui::Insets::all(kPadding));
}

}  // namespace

HomeScreen::HomeScreen() : ui::Panel(ui::ColorRole::Background) {
  auto& column = emplace<ui::Linear>(ui::Axis::Vertical);
  pager_ = &column.emplace<ui::Pager>();
  pager_->setFlex(1);
  dots_ = &column.emplace<ui::PageIndicator>();
  dots_->setAlign(ui::Align::Center, ui::Align::Center);
  message_ = &column.emplace<ui::Label>("", ui::TextRole::Label, ui::ColorRole::Accent);
  message_->setAlignment(ui::TextAlignment::Center);
  message_->setMaxLines(2);
  message_->setPreferredSize({0, kMessageHeight});
  pager_->setOnPageChanged([this](int shown) { dots_->setPages(shown, pager_->pageCount()); });
}

void HomeScreen::setApplications(std::vector<services::ApplicationEntry> entries) {
  if (entries != entries_) {
    entries_ = std::move(entries);
    outdated_ = true;
    requestLayout();
  }
}

void HomeScreen::setIcon(const std::string& id, sk_sp<SkImage> icon) {
  if (ui::Button* found = tile(id)) {
    found->setIcon(icon);
  }
  icons_[id] = std::move(icon);
}

void HomeScreen::showMessage(std::string message) { message_->setText(std::move(message)); }

ui::Button* HomeScreen::tile(const std::string& id) const {
  const auto found = tiles_.find(id);
  return found == tiles_.end() ? nullptr : found->second;
}

void HomeScreen::layoutChildren(const ui::Appearance& appearance) {
  ui::Panel::layoutChildren(appearance);
  // How many tiles a page holds depends on the height that the grid got.
  const int capacity = std::max(page()->capacity(pager_->size()), kColumns);
  if (capacity != capacity_ || outdated_) {
    capacity_ = capacity;
    outdated_ = false;
    rebuild();
    pager_->arrange(pager_->bounds(), appearance);
  }
}

void HomeScreen::rebuild() {
  tiles_.clear();
  pager_->clearChildren();
  ui::Grid* grid = nullptr;
  for (std::size_t i = 0; i < entries_.size(); ++i) {
    if (i % static_cast<std::size_t>(capacity_) == 0) {
      grid = &pager_->addPage(page());
    }
    const services::ApplicationEntry& entry = entries_[i];
    ui::Button& button = grid->emplace<ui::Button>(entry.name, ui::ButtonStyle::Tile);
    button.setAlign(ui::Align::Stretch, ui::Align::Start);
    if (const auto icon = icons_.find(entry.id); icon != icons_.end()) {
      button.setIcon(icon->second);
    }
    button.setOnClick([this, id = entry.id] {
      if (launch_) {
        launch_(id);
      }
    });
    tiles_[entry.id] = &button;
  }
  pager_->setPage(pager_->page(), false);
  dots_->setPages(pager_->page(), pager_->pageCount());
}

}  // namespace veyrune::shell
