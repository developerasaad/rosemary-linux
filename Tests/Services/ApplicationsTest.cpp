// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Services/Applications/Applications.h"

#include <gtest/gtest.h>
#include <unistd.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <string>

#include "Bus.h"

namespace veyrune::services::test {
namespace {

namespace fs = std::filesystem;

// The only desktop files that GLib sees. The environment is set up before GLib
// first reads it.
class DesktopFiles {
 public:
  DesktopFiles() : root_(fs::temp_directory_path() / ("veyrune-apps-" + std::to_string(getpid()))) {
    fs::create_directories(root_ / "home" / "applications");
    fs::create_directories(root_ / "data");
    g_setenv("XDG_DATA_HOME", (root_ / "home").c_str(), TRUE);
    g_setenv("XDG_DATA_DIRS", (root_ / "data").c_str(), TRUE);
    g_setenv("XDG_CURRENT_DESKTOP", "Veyrune", TRUE);
    g_setenv("LANGUAGE", "de", TRUE);
  }
  ~DesktopFiles() { fs::remove_all(root_); }

  void add(const std::string& id, const std::string& keys) {
    std::ofstream(root_ / "home" / "applications" / id) << "[Desktop Entry]\nType=Application\n"
                                                        << keys;
  }
  // As update-desktop-database records which applications take a type.
  void associate(const std::string& type, const std::string& id) {
    std::ofstream(root_ / "home" / "applications" / "mimeinfo.cache") << "[MIME Cache]\n"
                                                                      << type << '=' << id << ";\n";
  }
  void remove(const std::string& id) { fs::remove(root_ / "home" / "applications" / id); }

  fs::path program(const std::string& name) {
    const fs::path file = root_ / name;
    std::ofstream(file) << "#!/bin/sh\n";
    fs::permissions(file, fs::perms::owner_all);
    return file;
  }

 private:
  fs::path root_;
};

std::vector<std::string> names(const Applications& applications) {
  std::vector<std::string> found;
  if (applications.entries()) {
    for (const ApplicationEntry& entry : *applications.entries()) {
      found.push_back(entry.name);
    }
  }
  return found;
}

using Names = std::vector<std::string>;

TEST(Applications, ShowsWhatTheDesktopEntryRulesAllow) {
  usePrivateBus();
  DesktopFiles files;
  files.add("a.desktop",
            "Name=Zulu\nName[de]=Alfa\nExec=/bin/true\nIcon=a-icon\nStartupWMClass=A\n");
  files.add("b.desktop", "Name=Bravo\nExec=/bin/true\nOnlyShowIn=Veyrune;\n");
  files.add("hidden.desktop", "Name=Hidden\nExec=/bin/true\nHidden=true\n");
  files.add("nodisplay.desktop", "Name=NoDisplay\nExec=/bin/true\nNoDisplay=true\n");
  files.add("elsewhere.desktop", "Name=Elsewhere\nExec=/bin/true\nOnlyShowIn=GNOME;\n");
  files.add("excluded.desktop", "Name=Excluded\nExec=/bin/true\nNotShowIn=Veyrune;\n");
  files.add("tryexec.desktop", "Name=Missing\nExec=/bin/true\nTryExec=/nonexistent\n");

  Applications applications;
  ASSERT_TRUE(waitFor([&] { return applications.entries().has_value(); }));
  EXPECT_EQ(names(applications), (Names{"Alfa", "Bravo"}));
  const ApplicationEntry& first = applications.entries()->front();
  EXPECT_EQ(first, (ApplicationEntry{"a.desktop", "Alfa", "a-icon", "A", false, {}, {}}));

  // Installed and removed while running.
  files.add("c.desktop", "Name=Charlie\nExec=/bin/true\n");
  EXPECT_TRUE(waitFor([&] { return names(applications) == Names{"Alfa", "Bravo", "Charlie"}; }));
  files.remove("b.desktop");
  EXPECT_TRUE(waitFor([&] { return names(applications) == Names{"Alfa", "Charlie"}; }));
}

TEST(Applications, ReadsWhatAnEntryShowsInAnotherApplication) {
  usePrivateBus();
  DesktopFiles files;
  files.add("org.example.Files.desktop", "Name=Files\nExec=/bin/true\nX-Veyrune-Present=true\n");
  files.add("org.example.Trash.desktop",
            "Name=Trash\nExec=/bin/true\nX-Veyrune-Application=org.example.Files.desktop\n"
            "X-Veyrune-Destination=trash:\n");
  Applications applications;
  ASSERT_TRUE(waitFor([&] { return applications.entries().has_value(); }));
  ASSERT_EQ(names(applications), (Names{"Files", "Trash"}));
  const auto& entries = *applications.entries();
  EXPECT_TRUE(entries[0].presents);
  EXPECT_TRUE(entries[0].application.empty());
  EXPECT_FALSE(entries[1].presents);
  EXPECT_EQ(entries[1].application, "org.example.Files.desktop");
  EXPECT_EQ(entries[1].destination, "trash:");
}

TEST(Applications, OpensAnEmptyFileOfNoKindAsAText) {
  usePrivateBus();
  DesktopFiles files;
  files.add("editor.desktop", "Name=Editor\nExec=/bin/true %f\nMimeType=text/plain;\n");
  files.associate("text/plain", "editor.desktop");
  const Applications applications;
  const std::vector<FileHandler> handlers = applications.handlersFor("application/x-zerosize");
  EXPECT_TRUE(std::any_of(handlers.begin(), handlers.end(),
                          [](const FileHandler& each) { return each.id == "editor.desktop"; }));
  EXPECT_TRUE(applications.handlersFor("application/x-unheard-of").empty());
}

TEST(Applications, LaunchesInAScopeAndNamesWhatFailed) {
  usePrivateBus();
  DesktopFiles files;
  const fs::path program = files.program("vanishing");
  files.add("org.example.True.desktop", "Name=Works\nExec=/bin/true\n");
  files.add("broken.desktop", "Name=Broken\nExec=" + program.string() + "\n");

  Mock systemd("org.freedesktop.systemd1", "/org/freedesktop/systemd1",
               "org.freedesktop.systemd1.Manager", G_BUS_TYPE_SESSION);
  systemd.addMethod("/org/freedesktop/systemd1", "org.freedesktop.systemd1.Manager",
                    "StartTransientUnit", "ssa(sv)a(sa(sv))", "o",
                    "ret = dbus.ObjectPath('/org/freedesktop/systemd1/job/1')");

  Applications applications;
  ASSERT_TRUE(waitFor([&] { return applications.entries().has_value(); }));

  Outcome works;
  applications.launch("org.example.True.desktop", works.completion());
  EXPECT_TRUE(works.succeeded());
  const auto call = systemd.lastCall("/org/freedesktop/systemd1", "StartTransientUnit");
  ASSERT_TRUE(call);
  const foundation::GCharPtr arguments(g_variant_print(call.get(), FALSE));
  const std::string printed = arguments.get();
  EXPECT_NE(printed.find("app-veyrune-org.example.True-"), std::string::npos) << printed;
  EXPECT_NE(printed.find("'PIDs'"), std::string::npos) << printed;

  // Removed after it was found.
  fs::remove(program);
  Outcome broken;
  applications.launch("broken.desktop", broken.completion());
  EXPECT_NE(broken.failure().find("Could not open Broken"), std::string::npos);

  Outcome unknown;
  applications.launch("nothing.desktop", unknown.completion());
  EXPECT_NE(unknown.failure().find("nothing.desktop"), std::string::npos);
}

}  // namespace
}  // namespace veyrune::services::test
