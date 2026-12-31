// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Applications/Shared/Application.h"

#include <gio/gio.h>
#include <xkbcommon/xkbcommon-keysyms.h>

#include <algorithm>
#include <chrono>
#include <utility>

#include "Interface/Components/Dialog.h"
#include "Interface/Components/Label.h"
#include "Interface/Components/Panel.h"
#include "Interface/Toolkit/Layout/Layouts.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkPaint.h"
namespace veyrune::apps {
namespace {

constexpr auto kMessageTime = std::chrono::seconds(4);
constexpr float kMessageMargin = 24;
constexpr const char* kOpen = "open";
constexpr const char* kRaise = "raise";

}  // namespace

Root::Root(foundation::MainLoop& loop) : loop_(loop) {
  content_ = &emplace<toolkit::Overlay>();
  message_ = &emplace<toolkit::Transient>(SkPoint{0, 8});
  auto panel = std::make_unique<toolkit::Panel>(toolkit::ColorRole::SurfaceRaised, 20.0F,
                                                toolkit::Insets::symmetric(16, 10));
  messageText_ = &panel->emplace<toolkit::Label>("", toolkit::TextRole::Label);
  messageText_->setMaxLines(3);
  messageText_->setAlignment(toolkit::TextAlignment::Center);
  message_->set(std::move(panel));
  dialogs_ = &emplace<toolkit::Dialogs>();
}

void Root::showMessage(const std::string& message) {
  if (message.empty()) {
    message_->hide();
    return;
  }
  messageText_->setText(message);
  message_->show();
  requestLayout();
  timer_ = loop_.after(kMessageTime, [this] { message_->hide(); });
}

bool Root::handleKey(const toolkit::KeyEvent& event) {
  if (event.pressed && (event.keysym == XKB_KEY_Escape || event.keysym == XKB_KEY_XF86Back) &&
      dialogs_->shown()) {
    dialogs_->reject();
    return true;
  }
  // Without a focused view the key arrives here first.
  for (const auto& child : content_->children()) {
    if (child->handleKey(event)) {
      return true;
    }
  }
  return false;
}

void Root::setInsets(const toolkit::Insets& insets) {
  insets_ = insets;
  dialogs_->setTopInset(insets.top);
  dialogs_->setBottomInset(insets.bottom);
  requestLayout();
}

void Root::paint(SkCanvas& canvas, const toolkit::Appearance& appearance) const {
  SkPaint paint;
  paint.setColor(background_.value_or(appearance.color(toolkit::ColorRole::Background)));
  canvas.drawRect(localBounds(), paint);
}

void Root::layoutChildren(const toolkit::Appearance& appearance) {
  const SkRect safe = insets_.inside(size());
  content_->arrange(safe, appearance);
  // Its scrim covers the whole window.
  dialogs_->arrange(localBounds(), appearance);
  const float width = std::max(safe.width() - 2 * kMessageMargin, 0.0F);
  const SkSize wanted = message_->measure({width, 120}, appearance);
  message_->arrange(
      SkRect::MakeXYWH(safe.left() + kMessageMargin,
                       safe.bottom() - wanted.height() - kMessageMargin, width, wanted.height()),
      appearance);
}

Instance::Instance(const std::string& id, std::function<void(const std::string&)> open,
                   std::function<void(const std::string&)> raise)
    : open_(std::move(open)),
      raise_(std::move(raise)),
      application_(g_application_new(id.c_str(), G_APPLICATION_DEFAULT_FLAGS)) {
  const auto add = [this](const char* name, GCallback callback) {
    const foundation::GObjectPtr<GSimpleAction> action(
        g_simple_action_new(name, G_VARIANT_TYPE_STRING));
    g_signal_connect(action.get(), "activate", callback, this);
    g_action_map_add_action(G_ACTION_MAP(application_.get()), G_ACTION(action.get()));
  };
  add(kOpen, G_CALLBACK(+[](GSimpleAction*, GVariant* argument, gpointer self) {
        static_cast<Instance*>(self)->open_(g_variant_get_string(argument, nullptr));
      }));
  add(kRaise, G_CALLBACK(+[](GSimpleAction*, GVariant* token, gpointer self) {
        static_cast<Instance*>(self)->raise_(g_variant_get_string(token, nullptr));
      }));
}

foundation::Result<bool> Instance::forward(const std::string& argument) {
  // Taken, so that programs started from here do not use it.
  const char* given = g_getenv("XDG_ACTIVATION_TOKEN");
  const std::string token = given ? given : "";
  g_unsetenv("XDG_ACTIVATION_TOKEN");
  GError* error = nullptr;
  if (!g_application_register(application_.get(), nullptr, &error)) {
    const std::string message = error->message;
    g_error_free(error);
    return foundation::Error{"application", message};
  }
  // GLib registers a non-unique application without an error when there is no
  // session bus.
  if (!g_application_get_dbus_connection(application_.get())) {
    return foundation::Error{"application", "no session bus"};
  }
  if (!g_application_get_is_remote(application_.get())) {
    return false;
  }
  g_action_group_activate_action(G_ACTION_GROUP(application_.get()), kRaise,
                                 g_variant_new_string(token.c_str()));
  g_action_group_activate_action(G_ACTION_GROUP(application_.get()), kOpen,
                                 g_variant_new_string(argument.c_str()));
  g_dbus_connection_flush_sync(g_application_get_dbus_connection(application_.get()), nullptr,
                               nullptr);
  return true;
}

toolkit::Appearance appearanceFor(bool dark) {
  return dark ? toolkit::Appearance::darkGraphite() : toolkit::Appearance::light();
}

}  // namespace veyrune::apps
