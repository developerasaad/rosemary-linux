// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Services/Storage/Actions.h"

#include <gtest/gtest.h>

#include <string>
#include <vector>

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

}  // namespace
}  // namespace veyrune::services::test
