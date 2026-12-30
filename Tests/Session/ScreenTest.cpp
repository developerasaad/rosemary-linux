// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The lock and login screens at the phone's size, without a compositor, with
// reference images written to VEYRUNE_GALLERY_DIR, and the settings file.
#include <glib.h>
#include <gtest/gtest.h>
#include <xkbcommon/xkbcommon-keysyms.h>

#include <chrono>
#include <fstream>
#include <memory>
#include <string>
#include <utility>

#include "../Interface/Harness.h"
#include "../Interface/Png.h"
#include "Session/AccessScreen.h"
#include "Session/Config.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkSurface.h"

namespace veyrune::session {
namespace {

constexpr float kScale = 2.75F;

class AccessScreens : public ui::SceneTest {
 protected:
  AccessScreen& show(bool askUser) {
    auto screen = std::make_unique<AccessScreen>(askUser);
    AccessScreen& shown = *screen;
    scene = std::make_unique<ui::Scene>(loop, ui::Appearance::darkGraphite(), std::move(screen));
    scene->resize({kWidth, kHeight});
    shown.setTime("09:41", "Tuesday, 29 December");
    shown.focusPassword();
    settle(2);
    return shown;
  }

  void press(const std::string& text) {
    ui::KeyEvent event;
    event.pressed = true;
    event.text = text;
    scene->key(event);
  }

  void enter() {
    ui::KeyEvent event;
    event.pressed = true;
    event.keysym = XKB_KEY_Return;
    scene->key(event);
  }

  // Taps the key of the screen's keyboard with this label.
  void key(const std::string& label) {
    for (const ui::SemanticNode& node : scene->semantics()) {
      if (node.semantics.role == ui::Role::Key && node.semantics.label == label) {
        tap(node.bounds.centerX(), node.bounds.centerY());
        return;
      }
    }
    ADD_FAILURE() << "no key " << label;
  }

  // Taps the text field with this label.
  void field(const std::string& label) {
    for (const ui::SemanticNode& node : scene->semantics()) {
      if (node.semantics.role == ui::Role::TextField && node.semantics.label == label) {
        tap(node.bounds.centerX(), node.bounds.centerY());
        return;
      }
    }
    ADD_FAILURE() << "no field " << label;
  }

  void render(const std::string& name) {
    const char* wanted = g_getenv("VEYRUNE_GALLERY_DIR");
    const std::string directory = wanted ? wanted : testing::TempDir();
    ASSERT_EQ(g_mkdir_with_parents(directory.c_str(), 0755), 0);
    auto surface = SkSurfaces::Raster(SkImageInfo::MakeN32Premul(
        static_cast<int>(kWidth * kScale), static_cast<int>(kHeight * kScale)));
    SkCanvas& canvas = *surface->getCanvas();
    canvas.scale(kScale, kScale);
    scene->paint(canvas);
    EXPECT_TRUE(testing_support::writePng(directory + "/" + name + ".png", *surface));
  }
};

TEST_F(AccessScreens, SubmitsAPasswordTypedOnTheirKeyboard) {
  AccessScreen& screen = show(false);
  int submitted = 0;
  screen.setOnSubmit([&] { ++submitted; });
  enter();
  EXPECT_EQ(submitted, 0) << "nothing was entered";
  key("p");
  key("w");
  key("Return");
  EXPECT_EQ(submitted, 1);
  EXPECT_EQ(screen.takePassword().view(), "pw");
  EXPECT_TRUE(screen.password().text().empty());

  screen.setBusy(true);
  key("x");
  press("y");
  EXPECT_EQ(screen.password().text(), "y") << "only the screen's keyboard is held back";
  enter();
  EXPECT_EQ(submitted, 1) << "a check is running";
  screen.reset();
  EXPECT_TRUE(screen.password().text().empty());
  EXPECT_TRUE(screen.message().empty());
}

TEST_F(AccessScreens, TypeTheUserNameIntoItsFieldOnTheLoginScreen) {
  AccessScreen& screen = show(true);
  int submitted = 0;
  screen.setOnSubmit([&] { ++submitted; });
  screen.setUserName("sam");
  EXPECT_EQ(screen.userName(), "sam");
  // The password field has the keys until the name is tapped.
  key("a");
  EXPECT_EQ(screen.password().text(), "a");
  EXPECT_EQ(screen.userName(), "sam");

  field("User name");
  key("b");
  EXPECT_EQ(screen.userName(), "samb");
  EXPECT_EQ(screen.password().text(), "a");

  // Return in the name field moves on to the password without logging in.
  key("Return");
  EXPECT_EQ(submitted, 0);
  key("c");
  EXPECT_EQ(screen.password().text(), "ac");
  EXPECT_EQ(screen.userName(), "samb");
}

TEST_F(AccessScreens, GiveEveryControlALargeEnoughTouchTarget) {
  for (const bool askUser : {false, true}) {
    show(askUser);
    int keys = 0;
    for (const ui::SemanticNode& node : scene->semantics()) {
      if (!ui::isInteractive(node.semantics.role)) {
        continue;
      }
      SCOPED_TRACE(node.semantics.label);
      EXPECT_GE(node.bounds.height(), 44.0F);
      EXPECT_LE(node.bounds.bottom(), static_cast<float>(kHeight));
      if (node.semantics.role == ui::Role::Key) {
        ++keys;
      } else {
        EXPECT_GE(node.bounds.width(), 44.0F);
      }
    }
    EXPECT_GT(keys, 26);
  }
}

TEST_F(AccessScreens, RenderReferenceImages) {
  AccessScreen& lock = show(false);
  press("pass");
  lock.showMessage("Wrong password");
  settle(2);
  render("lock-screen");

  AccessScreen& login = show(true);
  login.setUserName("sam");
  settle(2);
  render("login-screen");
}

TEST(Config, KeepsTheDefaultForWhatIsMissingOrInvalid) {
  const std::string path = testing::TempDir() + "session.ini";
  EXPECT_EQ(loadConfig(path + ".missing").idleTimeout, std::chrono::seconds(60));
  const auto read = [&path](const char* text) {
    std::ofstream(path) << text;
    return loadConfig(path).idleTimeout;
  };
  EXPECT_EQ(read("[session]\nidle-timeout=120\n"), std::chrono::seconds(120));
  EXPECT_EQ(read("[session]\nidle-timeout=0\n"), std::chrono::seconds(60));
  EXPECT_EQ(read("[session]\nidle-timeout=soon\n"), std::chrono::seconds(60));
  EXPECT_EQ(read("[other]\n"), std::chrono::seconds(60));
}

}  // namespace
}  // namespace veyrune::session
