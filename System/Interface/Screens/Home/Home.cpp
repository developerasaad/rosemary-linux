// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Interface/Screens/Home/Home.h"

#include <algorithm>
#include <cstddef>
#include <memory>
#include <utility>

#include "Interface/Components/Button.h"
#include "Interface/Components/Label.h"
#include "Interface/Components/Progress.h"
#include "Interface/Components/ScreenIndicator.h"
#include "Interface/Components/Scrolling.h"
#include "Interface/Toolkit/Layout/Layouts.h"

namespace veyrune::interface {
namespace {

constexpr float kPadding = 12;

std::unique_ptr<toolkit::Grid> screenGrid() {
  return std::make_unique<toolkit::Grid>(Home::kColumns, Home::kRowHeight, 0.0F,
                                         toolkit::Insets::all(kPadding));
}

}  // namespace

Home::Home(Context& context, float topInset, std::function<void(const std::string&)> open)
    : context_(context), topInset_(topInset), open_(std::move(open)) {
  carousel_ = &emplace<toolkit::Carousel>();
  dots_ = &emplace<toolkit::ScreenIndicator>();
  opening_ = &emplace<toolkit::Label>("", toolkit::TextRole::Label);
  opening_->setAlignment(toolkit::TextAlignment::Center);
  progress_ = &emplace<toolkit::ProgressBar>();
  progress_->setActive(false);
  carousel_->setOnScreenChanged(
      [this](int shown) { dots_->setScreens(shown, carousel_->screenCount()); });
  subscription_ = context_.applications.changed().connect([this] { refresh(); });
  refresh();
}

void Home::setOpening(const std::string& name) {
  opening_->setText(name.empty() ? std::string() : "Opening " + name + "\u2026");
  progress_->setActive(!name.empty());
}

void Home::refresh() {
  std::vector<Entry> entries;
  if (const auto& installed = context_.applications.entries()) {
    for (const services::ApplicationEntry& entry : *installed) {
      entries.push_back({entry.id, entry.name, entry.iconName});
    }
  }
  if (entries != entries_) {
    entries_ = std::move(entries);
  }
  outdated_ = true;
  requestLayout();
}

void Home::layoutChildren(const toolkit::Appearance& appearance) {
  const float width = size().width();
  const float height = size().height();
  const SkRect area = SkRect::MakeLTRB(0, topInset_ + 8, width, std::max(height - 56, topInset_));
  carousel_->arrange(area, appearance);
  dots_->measure({width, 16}, appearance);
  const SkSize dots = dots_->measure({width, 16}, appearance);
  dots_->arrange(SkRect::MakeXYWH((width - dots.width()) / 2, height - 52, dots.width(), 16),
                 appearance);
  opening_->measure({width, 20}, appearance);
  opening_->arrange(SkRect::MakeXYWH(0, height - 32, width, 20), appearance);
  progress_->arrange(SkRect::MakeXYWH(width / 4, height - 8, width / 2, 3), appearance);
  // How many tiles fit depends on the height that the grid got.
  const int capacity = std::max(screenGrid()->capacity(carousel_->size()), kColumns);
  if (capacity != capacity_ || outdated_) {
    capacity_ = capacity;
    outdated_ = false;
    rebuild();
    carousel_->arrange(area, appearance);
  }
}

void Home::rebuild() {
  tiles_.clear();
  icons_.clear();
  carousel_->clearChildren();
  toolkit::Grid* grid = nullptr;
  for (std::size_t i = 0; i < entries_.size(); ++i) {
    if (i % static_cast<std::size_t>(capacity_) == 0) {
      grid = &carousel_->addScreen(screenGrid());
    }
    const Entry& entry = entries_[i];
    toolkit::Button& button =
        grid->emplace<toolkit::Button>(entry.name, toolkit::ButtonStyle::Tile);
    button.setAlign(toolkit::Align::Stretch, toolkit::Align::Start);
    button.setOnClick([this, id = entry.id] {
      const auto open = open_;
      open(id);
    });
    tiles_[entry.id] = &button;
    context_.images.application(icons_[entry.id], entry.icon, appearance().metrics.iconApplication,
                                appearance().dark, [this, id = entry.id](sk_sp<SkImage> image) {
                                  if (const auto found = tiles_.find(id); found != tiles_.end()) {
                                    found->second->setIcon(std::move(image));
                                  }
                                });
  }
  carousel_->setScreen(std::min(carousel_->screen(), std::max(carousel_->screenCount() - 1, 0)),
                       false);
  dots_->setScreens(carousel_->screen(), carousel_->screenCount());
}

}  // namespace veyrune::interface
