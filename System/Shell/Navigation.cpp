// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Shell/Navigation.h"

#include <algorithm>
#include <cctype>
#include <string>
#include <utility>

namespace veyrune::shell {
namespace {

constexpr std::string_view kDesktopSuffix = ".desktop";

const graphics::Toplevel* find(const std::vector<graphics::Toplevel>& toplevels, std::uint64_t id) {
  const auto found = std::find_if(toplevels.begin(), toplevels.end(),
                                  [id](const auto& entry) { return entry.id == id; });
  return found == toplevels.end() ? nullptr : &*found;
}

std::string_view withoutSuffix(std::string_view id) {
  if (id.ends_with(kDesktopSuffix)) {
    id.remove_suffix(kDesktopSuffix.size());
  }
  return id;
}

bool equalIgnoringCase(std::string_view a, std::string_view b) {
  return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](char left, char right) {
    return std::tolower(static_cast<unsigned char>(left)) ==
           std::tolower(static_cast<unsigned char>(right));
  });
}

}  // namespace

std::vector<graphics::Toplevel> Navigation::running() const {
  std::vector<graphics::Toplevel> result;
  for (const std::uint64_t id : recent_) {
    const graphics::Toplevel* toplevel = find(toplevels_, id);
    if (toplevel && toplevel->parent == 0) {
      result.push_back(*toplevel);
    }
  }
  return result;
}

void Navigation::use(std::uint64_t id) {
  std::erase(recent_, id);
  recent_.insert(recent_.begin(), id);
}

void Navigation::update(std::vector<graphics::Toplevel> toplevels) {
  const std::vector<graphics::Toplevel> previous =
      std::exchange(toplevels_, std::move(toplevels));
  for (const graphics::Toplevel& before : previous) {
    if (find(toplevels_, before.id)) {
      continue;
    }
    std::erase(recent_, before.id);
    fresh_.erase(before.id);
    if (before.activated && screen_ != Screen::Application) {
      refocus_ = true;
      // Whichever is activated next was there already.
      fresh_.clear();
    }
  }
  for (const graphics::Toplevel& now : toplevels_) {
    if (!find(previous, now.id)) {
      use(now.id);
      fresh_.insert(now.id);
    }
  }
  for (const graphics::Toplevel& now : toplevels_) {
    const graphics::Toplevel* before = find(previous, now.id);
    if (!now.activated || (before && before->activated)) {
      continue;
    }
    use(now.id);
    // A new window is always shown. An old one that got the focus back, or got it
    // because another one closed, is not.
    const bool returned = std::exchange(activated_, now.id) == now.id;
    if (fresh_.contains(now.id) || (!refocus_ && !returned)) {
      screen_ = Screen::Application;
    }
    // The others are no longer new: they were there before this one had the focus.
    fresh_.clear();
    refocus_ = false;
  }
  if (toplevels_.empty()) {
    screen_ = Screen::Home;
    under_ = Screen::Home;
    refocus_ = false;
  }
}

void Navigation::goHome() { screen_ = Screen::Home; }

void Navigation::openSwitcher() {
  if (screen_ != Screen::Switcher) {
    under_ = std::exchange(screen_, Screen::Switcher);
  }
}

void Navigation::closeSwitcher() {
  if (screen_ == Screen::Switcher) {
    // The window that was there may have closed meanwhile.
    screen_ = toplevels_.empty() ? Screen::Home : under_;
  }
}

void Navigation::show(std::uint64_t id) {
  if (find(toplevels_, id)) {
    use(id);
    fresh_.erase(id);
    refocus_ = false;
    screen_ = Screen::Application;
  }
}

const services::ApplicationEntry* findApplication(
    const std::vector<services::ApplicationEntry>& entries, std::string_view appId) {
  if (appId.empty()) {
    return nullptr;
  }
  // The desktop file id, then StartupWMClass for X11 applications, then either
  // of them however it is capitalised.
  for (const auto& entry : entries) {
    if (withoutSuffix(entry.id) == appId) {
      return &entry;
    }
  }
  for (const auto& entry : entries) {
    if (entry.startupClass == appId) {
      return &entry;
    }
  }
  for (const auto& entry : entries) {
    if (equalIgnoringCase(withoutSuffix(entry.id), appId) ||
        equalIgnoringCase(entry.startupClass, appId)) {
      return &entry;
    }
  }
  return nullptr;
}

}  // namespace veyrune::shell
