// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause

#include "Applications/Files/Files.h"

#include <glib.h>
#include <sys/stat.h>
#include <xkbcommon/xkbcommon-keysyms.h>

#include <algorithm>
#include <utility>

#include "Applications/Files/Screens/FolderScreen.h"
#include "Applications/Files/Screens/PlacesScreen.h"
#include "Applications/Files/Screens/PropertiesScreen.h"
#include "Applications/Files/Screens/TransfersScreen.h"
#include "Foundation/Handle.h"
#include "Services/Storage/Paths.h"

namespace veyrune::files {
namespace {

constexpr toolkit::ScreenMotion kNavigation{
    .curve = foundation::Curve::spring(0.36F, 1.0F), .parallax = 0.3F, .shade = 0.12F};
constexpr const char* kGroup = "view";

ViewChoice readView(const std::string& file) {
  ViewChoice choice;
  const foundation::Handle<GKeyFile, g_key_file_unref> keys(g_key_file_new());
  if (!g_key_file_load_from_file(keys.get(), file.c_str(), G_KEY_FILE_NONE, nullptr)) {
    return choice;
  }
  const int sort = g_key_file_get_integer(keys.get(), kGroup, "sort", nullptr);
  choice.sort = static_cast<services::SortKey>(std::clamp(sort, 0, 3));
  choice.ascending = g_key_file_get_boolean(keys.get(), kGroup, "descending", nullptr) == FALSE;
  choice.grid = g_key_file_get_boolean(keys.get(), kGroup, "grid", nullptr) != FALSE;
  choice.previews = g_key_file_get_boolean(keys.get(), kGroup, "previews", nullptr) != FALSE;
  return choice;
}

}  // namespace

FilesApp::FilesApp(Environment environment, std::string settings)
    : environment_(std::move(environment)),
      settings_(std::move(settings)),
      view_(readView(settings_)) {
  commands_ = std::make_unique<interface::FileCommands>(
      environment_.operations, environment_.applications, environment_.dialogs,
      interface::FileCommands::Hooks{.message = environment_.message,
                                     .openWith = environment_.openWith,
                                     .started = [this](std::uint64_t id) { started_.insert(id); },
                                     .asked = {}});
  // Questions of operations started here are asked here; others by their
  // notification.
  conflicts_ = std::make_unique<interface::ConflictWatch>(
      environment_.operations, environment_.dialogs,
      [this](const services::OperationInfo& operation) { return started_.contains(operation.id); });
  stack_ = &emplace<toolkit::ScreenStack>(kNavigation);
  stack_->setOnLeft([this](std::unique_ptr<toolkit::View> left) { keep(std::move(left)); });
  preferencesChanged_ = environment_.preferences.changed().connect([this] { updateScreens(); });
}

FilesApp::~FilesApp() {
  // Screens go before what they use.
  history_.clear();
  clearChildren();
}

void FilesApp::layoutChildren(const toolkit::Appearance& appearance) {
  stack_->arrange(localBounds(), appearance);
}

Screen* FilesApp::current() const { return history_.empty() ? nullptr : history_.back().screen; }

void FilesApp::descend(std::unique_ptr<Screen> screen, toolkit::Transition transition) {
  environment_.names.cancel();
  if (auto* target = host()) {
    target->focus(nullptr);
  }
  stack_->settle();
  Screen* shown = screen.get();
  history_.push_back({.screen = shown, .held = nullptr});
  stack_->show(std::move(screen), history_.size() == 1 ? toolkit::Transition::None : transition);
  shown->update();
}

void FilesApp::back(std::size_t depth, toolkit::Transition transition) {
  if (depth == 0 || depth >= history_.size()) {
    return;
  }
  environment_.names.cancel();
  if (auto* target = host()) {
    target->focus(nullptr);
  }
  stack_->settle();
  history_.resize(depth);
  std::unique_ptr<toolkit::View> below = std::move(history_.back().held);
  if (below) {
    stack_->show(std::move(below), transition);
    history_.back().screen->update();
  }
}

void FilesApp::keep(std::unique_ptr<toolkit::View> left) {
  for (Entry& entry : history_) {
    if (entry.screen == left.get()) {
      entry.held = std::move(left);
      return;
    }
  }
}

bool FilesApp::pop() {
  if (history_.size() <= 1) {
    return false;
  }
  back(history_.size() - 1);
  if (picking_ && history_.size() <= picking_->depth) {
    picking_.reset();
    updateScreens();
  }
  return true;
}

void FilesApp::updateScreens() {
  // Screens out of sight update as they come back.
  if (Screen* screen = current()) {
    screen->update();
  }
}

void FilesApp::showPlaces() {
  descend(std::make_unique<PlacesScreen>(*this), toolkit::Transition::Forward);
}

void FilesApp::showFolder(const std::string& uri) {
  descend(std::make_unique<FolderScreen>(*this, services::Folder::Kind::Directory, uri),
          toolkit::Transition::Forward);
}

void FilesApp::showTrash() {
  descend(std::make_unique<FolderScreen>(*this, services::Folder::Kind::Trash, std::string()),
          toolkit::Transition::Forward);
}

void FilesApp::showRecent() {
  descend(std::make_unique<FolderScreen>(*this, services::Folder::Kind::Recent, std::string()),
          toolkit::Transition::Forward);
}

void FilesApp::showTransfers() {
  descend(std::make_unique<TransfersScreen>(*this), toolkit::Transition::Forward);
}

void FilesApp::showProperties(const std::string& uri) {
  descend(std::make_unique<PropertiesScreen>(*this, uri), toolkit::Transition::Forward);
}

void FilesApp::reveal(const std::string& uri) {
  const std::optional<std::string> path = services::pathFromUri(uri);
  if (!path) {
    return;
  }
  auto screen = std::make_unique<FolderScreen>(*this, services::Folder::Kind::Directory,
                                               services::uriFromPath(services::parentOf(*path)));
  screen->reveal(uri);
  descend(std::move(screen), toolkit::Transition::Forward);
}

std::unique_ptr<Screen> FilesApp::screenFor(const std::string& destination) {
  using Kind = services::Folder::Kind;
  if (destination.starts_with("trash:")) {
    return std::make_unique<FolderScreen>(*this, Kind::Trash, std::string());
  }
  if (destination == "recent:") {
    return std::make_unique<FolderScreen>(*this, Kind::Recent, std::string());
  }
  if (destination == "transfers:") {
    return std::make_unique<TransfersScreen>(*this);
  }
  constexpr std::string_view kReveal = "reveal:";
  if (destination.starts_with(kReveal)) {
    const std::string uri = destination.substr(kReveal.size());
    const std::optional<std::string> path = services::pathFromUri(uri);
    if (!path) {
      return nullptr;
    }
    auto screen = std::make_unique<FolderScreen>(*this, Kind::Directory,
                                                 services::uriFromPath(services::parentOf(*path)));
    screen->reveal(uri);
    return screen;
  }
  constexpr std::string_view kProperties = "properties:";
  if (destination.starts_with(kProperties)) {
    return std::make_unique<PropertiesScreen>(*this, destination.substr(kProperties.size()));
  }
  const std::string uri =
      destination.starts_with("file:") ? destination : services::uriFromPath(destination);
  const std::optional<std::string> path = services::pathFromUri(uri);
  if (!path) {
    environment_.message("Only local files can be shown");
    return nullptr;
  }
  struct stat info{};
  const bool folder = stat(path->c_str(), &info) == 0 && S_ISDIR(info.st_mode);
  return std::make_unique<FolderScreen>(
      *this, Kind::Directory, folder ? uri : services::uriFromPath(services::parentOf(*path)));
}

void FilesApp::open(const std::string& destination) {
  if (history_.empty()) {
    showPlaces();
  }
  if (destination.empty()) {
    return;
  }
  // Nothing of what was shown stays over what is asked for.
  environment_.names.cancel();
  environment_.menus.close(false);
  environment_.dialogs.reject(false);
  picking_.reset();
  std::unique_ptr<Screen> screen = screenFor(destination);
  if (!screen) {
    return;
  }
  // Not stacked on itself when asked again.
  if (current() && current()->destination() == screen->destination() &&
      !destination.starts_with("reveal:")) {
    updateScreens();
    return;
  }
  back(1, toolkit::Transition::None);
  descend(std::move(screen), toolkit::Transition::None);
}

void FilesApp::whenReady(std::function<void()> done) {
  if (Screen* screen = current()) {
    screen->whenReady(std::move(done));
  } else {
    done();
  }
}

void FilesApp::pick(services::OperationType type, std::vector<std::string> uris) {
  picking_ = Picking{.type = type, .uris = std::move(uris), .depth = history_.size()};
  showPlaces();
}

void FilesApp::confirmPick(const std::string& folder) {
  if (!picking_) {
    return;
  }
  const Picking chosen = *picking_;
  picking_.reset();
  back(chosen.depth);
  if (chosen.type == services::OperationType::Move) {
    commands_->moveTo(chosen.uris, folder);
  } else {
    commands_->copyTo(chosen.uris, folder);
  }
}

void FilesApp::cancelPick() {
  if (picking_) {
    const std::size_t depth = picking_->depth;
    picking_.reset();
    back(depth);
  }
}

void FilesApp::setClipboard(std::optional<foundation::FileSelection> clipboard) {
  if (clipboard != clipboard_) {
    clipboard_ = std::move(clipboard);
    updateScreens();
  }
}

void FilesApp::putOnClipboard(bool cut, const std::vector<std::string>& uris) {
  if (uris.empty()) {
    return;
  }
  foundation::FileSelection selection{.cut = cut, .uris = uris};
  environment_.setClipboard(selection);
  setClipboard(std::move(selection));
}

void FilesApp::setView(const ViewChoice& view) {
  view_ = view;
  const foundation::Handle<GKeyFile, g_key_file_unref> keys(g_key_file_new());
  g_key_file_set_integer(keys.get(), kGroup, "sort", static_cast<int>(view_.sort));
  g_key_file_set_boolean(keys.get(), kGroup, "descending", !view_.ascending);
  g_key_file_set_boolean(keys.get(), kGroup, "grid", view_.grid);
  g_key_file_set_boolean(keys.get(), kGroup, "previews", view_.previews);
  g_mkdir_with_parents(services::parentOf(settings_).c_str(), S_IRWXU);
  g_key_file_save_to_file(keys.get(), settings_.c_str(), nullptr);
  updateScreens();
}

void FilesApp::ask(std::uint64_t operation) { conflicts_->ask(operation); }

bool FilesApp::handleKey(const toolkit::KeyEvent& event) {
  // A name being edited takes the keys.
  if (!event.pressed || environment_.names.editing()) {
    return false;
  }
  Screen* screen = current();
  if (event.keysym == XKB_KEY_Escape || event.keysym == XKB_KEY_XF86Back) {
    if (environment_.dialogs.shown()) {
      return false;  // closed by the window's root
    }
    if (screen && screen->back()) {
      return true;
    }
    return pop();
  }
  return !environment_.dialogs.shown() && screen && screen->handleShortcut(event);
}

}  // namespace veyrune::files
