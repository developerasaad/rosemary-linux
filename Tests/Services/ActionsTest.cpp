// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Services/Storage/Actions.h"

#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "Services/Storage/Paths.h"

namespace veyrune::services::test {
namespace {

using Action = FileAction;

FileEntry file(const std::string& name) {
  return {.uri = "file:///home/u/" + name,
          .name = name,
          .canRead = true,
          .canWrite = true,
          .canRename = true,
          .canDelete = true,
          .canTrash = true};
}

FileEntry folder(const std::string& name) {
  FileEntry entry = file(name);
  entry.folder = true;
  return entry;
}

TEST(Actions, OffersWhatActsOnOneItemOnlyForOne) {
  const ActionContext one{.items = {file("a")}, .writable = true};
  const ActionContext two{.items = {file("a"), file("b")}, .writable = true};
  for (const Action action : {Action::Open, Action::OpenWith, Action::Rename, Action::Properties}) {
    EXPECT_TRUE(applies(action, one)) << static_cast<int>(action);
    EXPECT_FALSE(applies(action, two)) << static_cast<int>(action);
  }
  for (const Action action : {Action::Cut, Action::Copy, Action::Trash, Action::Delete}) {
    EXPECT_TRUE(applies(action, two)) << static_cast<int>(action);
  }
  EXPECT_FALSE(applies(Action::OpenWith, {.items = {folder("d")}}));
}

TEST(Actions, PastesOnlyWhatIsThereIntoAPlaceThatTakesIt) {
  EXPECT_FALSE(applies(Action::Paste, {.writable = true}));
  EXPECT_FALSE(applies(Action::Paste, {.clipboard = true}));
  EXPECT_TRUE(applies(Action::Paste, {.writable = true, .clipboard = true}));
  EXPECT_FALSE(
      applies(Action::Paste, {.location = Location::Recent, .writable = true, .clipboard = true}));
  EXPECT_TRUE(applies(Action::Paste, {.items = {folder("d")}, .clipboard = true}));
  EXPECT_FALSE(applies(Action::Paste, {.items = {file("a")}, .clipboard = true}));
}

TEST(Actions, KeepsEmptyingAndRestoringToTrash) {
  const ActionContext inside{.location = Location::Trash, .trashEmpty = false};
  EXPECT_TRUE(applies(Action::EmptyTrash, inside));
  EXPECT_FALSE(applies(Action::EmptyTrash, {.location = Location::Trash, .trashEmpty = true}));
  EXPECT_FALSE(applies(Action::EmptyTrash, {.location = Location::Folder, .trashEmpty = false}));
  const ActionContext item{.location = Location::Trash, .items = {file("a")}};
  EXPECT_TRUE(applies(Action::Restore, item));
  EXPECT_TRUE(applies(Action::Delete, item));
  for (const Action action : {Action::Open, Action::Cut, Action::Copy, Action::Trash,
                              Action::Rename, Action::Duplicate, Action::NewFolder}) {
    EXPECT_FALSE(applies(action, item)) << static_cast<int>(action);
  }
  EXPECT_FALSE(applies(Action::Restore, {.items = {file("a")}}));
}

TEST(Actions, FollowsWhatMayBeDoneToEveryItem) {
  FileEntry fixed = file("fixed");
  fixed.canDelete = false;
  fixed.canTrash = false;
  fixed.canRename = false;
  const ActionContext mixed{.items = {file("a"), fixed}, .writable = true};
  EXPECT_FALSE(applies(Action::Cut, mixed));
  EXPECT_FALSE(applies(Action::Trash, mixed));
  EXPECT_FALSE(applies(Action::Delete, mixed));
  EXPECT_TRUE(applies(Action::Copy, mixed));
  EXPECT_FALSE(applies(Action::Rename, {.items = {fixed}}));
}

TEST(Actions, CreatesOnlyInAPlaceThatTakesNewFiles) {
  EXPECT_TRUE(applies(Action::NewFolder, {.writable = true}));
  EXPECT_FALSE(applies(Action::NewFolder, {}));
  EXPECT_FALSE(applies(Action::NewFile, {.location = Location::Search, .writable = true}));
}

TEST(Actions, OnlyMakesAFolderWhileADestinationIsChosen) {
  const ActionContext place{.writable = true, .clipboard = true, .picking = true, .listed = true};
  EXPECT_TRUE(applies(Action::NewFolder, place));
  for (const Action action : {Action::NewFile, Action::Paste, Action::Select, Action::SelectAll}) {
    EXPECT_FALSE(applies(action, place)) << static_cast<int>(action);
  }
  EXPECT_FALSE(applies(Action::Trash, {.items = {file("a")}, .writable = true, .picking = true}));
}

TEST(Actions, NeverPutsAFolderIntoItselfOrMovesToWhereItIs) {
  EXPECT_FALSE(canPutInto({"file:///home/u/d"}, "file:///home/u/d"));
  EXPECT_FALSE(canPutInto({"file:///home/u/d"}, "file:///home/u/d/e"));
  EXPECT_TRUE(canPutInto({"file:///home/u/d"}, "file:///home/u/dd"));
  EXPECT_TRUE(alreadyIn({"file:///home/u/a", "file:///home/u/b"}, "file:///home/u/"));
  EXPECT_TRUE(alreadyIn({"file:///a"}, "file:///"));
  EXPECT_FALSE(alreadyIn({"file:///home/u/d/a"}, "file:///home/u"));

  const ActionContext into{.writable = true,
                           .clipboard = true,
                           .folder = "file:///home/u/d",
                           .clipboardUris = {"file:///home/u/d"}};
  EXPECT_FALSE(applies(Action::Paste, into));
  ActionContext back = into;
  back.folder = "file:///home/u";
  EXPECT_TRUE(applies(Action::Paste, back));
  back.clipboardCut = true;
  EXPECT_FALSE(applies(Action::Paste, back));
}

TEST(Actions, ShowsWhereAnItemIsOnlyFromElsewhere) {
  FileEntry link = file("shortcut");
  link.link = true;
  EXPECT_FALSE(applies(Action::Locate, {.items = {file("a")}}));
  EXPECT_TRUE(applies(Action::Locate, {.location = Location::Recent, .items = {file("a")}}));
  EXPECT_TRUE(applies(Action::Locate, {.location = Location::Home, .items = {link}}));
  link.broken = true;
  EXPECT_FALSE(applies(Action::Locate, {.location = Location::Home, .items = {link}}));
}

TEST(Names, SelectsTheStemAndSaysWhyANameCannotBeGiven) {
  EXPECT_EQ(stemLength("photo.jpg", false), 5U);
  EXPECT_EQ(stemLength("backup.tar.gz", false), 6U);
  EXPECT_EQ(stemLength(".bashrc", false), 7U);
  EXPECT_EQ(stemLength("README", false), 6U);
  EXPECT_EQ(stemLength("v1.2", true), 4U);

  EXPECT_FALSE(nameProblem("", {}, false).empty());
  EXPECT_FALSE(nameProblem("..", {}, false).empty());
  EXPECT_FALSE(nameProblem("a/b", {}, false).empty());
  EXPECT_FALSE(nameProblem(std::string(300, 'a'), {}, false).empty());
  EXPECT_FALSE(nameProblem("a", {"a"}, false).empty());
  EXPECT_TRUE(nameProblem("A", {"a"}, false).empty());
  EXPECT_FALSE(nameProblem("A", {"a"}, true).empty());
  EXPECT_TRUE(nameProblem("a:b", {}, false).empty());
  EXPECT_FALSE(nameProblem("a:b", {}, true).empty());

  EXPECT_EQ(unusedName("New file.txt", {}), "New file.txt");
  EXPECT_EQ(unusedName("New file.txt", {"New file.txt", "New file (2).txt"}), "New file (3).txt");
}

}  // namespace
}  // namespace veyrune::services::test
