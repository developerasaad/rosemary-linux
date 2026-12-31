// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Applications/Shared/Application.h"

#include <gio/gio.h>

#include <algorithm>
#include <chrono>
#include <utility>

#include "Interface/Components/Dialog.h"
#include "Interface/Components/Label.h"
#include "Interface/Components/Panel.h"
#include "Interface/Toolkit/Layout/Layouts.h"

namespace veyrune::apps {
namespace {

constexpr auto kMessageTime = std::chrono::seconds(4);
constexpr float kMessageMargin = 24;
constexpr const char* kOpen = "open";

}  // namespace

Root::Root(foundation::MainLoop& loop) : loop_(loop) {
  content_ = &emplace<toolkit::Overlay>();
  message_ = &emplace<toolkit::Panel>(toolkit::ColorRole::SurfaceRaised, 20.0F,
                                      toolkit::Insets::symmetric(16, 10));
  messageText_ = &message_->emplace<toolkit::Label>("", toolkit::TextRole::Label);
  messageText_->setMaxLines(3);
  messageText_->setAlignment(toolkit::TextAlignment::Center);
  message_->setVisible(false);
  dialogs_ = &emplace<toolkit::Dialogs>();
}

void Root::showMessage(const std::string& message) {
  messageText_->setText(message);
  message_->setVisible(!message.empty());
  requestLayout();
  timer_ = loop_.after(kMessageTime, [this] { message_->setVisible(false); });
}

void Root::layoutChildren(const toolkit::Appearance& appearance) {
  const SkRect all = localBounds();
  content_->arrange(all, appearance);
  dialogs_->arrange(all, appearance);
  const float width = std::max(size().width() - 2 * kMessageMargin, 0.0F);
  const SkSize wanted = message_->measure({width, 120}, appearance);
  message_->arrange(
      SkRect::MakeXYWH(kMessageMargin, size().height() - wanted.height() - kMessageMargin, width,
                       wanted.height()),
      appearance);
}

Instance::Instance(const std::string& id, std::function<void(const std::string&)> open)
    : open_(std::move(open)),
      application_(g_application_new(id.c_str(), G_APPLICATION_DEFAULT_FLAGS)) {
  const foundation::GObjectPtr<GSimpleAction> action(
      g_simple_action_new(kOpen, G_VARIANT_TYPE_STRING));
  g_signal_connect(action.get(), "activate",
                   G_CALLBACK(+[](GSimpleAction*, GVariant* argument, gpointer self) {
                     static_cast<Instance*>(self)->open_(g_variant_get_string(argument, nullptr));
                   }),
                   this);
  g_action_map_add_action(G_ACTION_MAP(application_.get()), G_ACTION(action.get()));
}

bool Instance::forward(const std::string& argument) {
  GError* error = nullptr;
  if (!g_application_register(application_.get(), nullptr, &error)) {
    // Without a session bus each start is an application of its own.
    g_warning("%s", error->message);
    g_error_free(error);
    return false;
  }
  if (!g_application_get_is_remote(application_.get())) {
    return false;
  }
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
