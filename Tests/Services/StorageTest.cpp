// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The file operations against real folders: what is copied, moved and kept, how
// they stop and go on, and what they leave behind.

#include <dirent.h>
#include <fcntl.h>
#include <glib.h>
#include <glib/gstdio.h>
#include <gtest/gtest.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "Bus.h"
#include "Foundation/FileSelection.h"
#include "Foundation/MainLoop.h"
#include "Services/Storage/CopyFile.h"
#include "Services/Storage/Entry.h"
#include "Services/Storage/Journal.h"
#include "Services/Storage/Operation.h"
#include "Services/Storage/Paths.h"
#include "Services/Storage/Progress.h"
#include "Services/Storage/Scheduler.h"
#include "Services/Storage/Server.h"
#include "Services/Storage/Transfer.h"
#include "Services/Storage/Tree.h"

namespace veyrune::services::test {
namespace {

// A folder of the test's own, removed at its end.
class Folder {
 public:
  Folder() {
    gchar* made = g_dir_make_tmp("veyrune-storage-XXXXXX", nullptr);
    path = made;
    g_free(made);
  }
  Folder(const Folder&) = delete;
  Folder& operator=(const Folder&) = delete;
  ~Folder() {
    TransferControl none;
    removeTree(path, none, [] {});
  }

  std::string at(const std::string& name) const { return join(path, name); }
  std::string uri(const std::string& name) const { return uriFromPath(at(name)); }
  void write(const std::string& name, const std::string& content) const {
    ASSERT_TRUE(g_file_set_contents(at(name).c_str(), content.data(),
                                    static_cast<gssize>(content.size()), nullptr));
  }
  std::string read(const std::string& name) const {
    gchar* content = nullptr;
    gsize length = 0;
    if (!g_file_get_contents(at(name).c_str(), &content, &length, nullptr)) {
      return "<missing>";
    }
    std::string text(content, length);
    g_free(content);
    return text;
  }
  void folder(const std::string& name) const { ASSERT_EQ(g_mkdir(at(name).c_str(), 0700), 0); }
  bool exists(const std::string& name) const {
    struct stat info{};
    return lstat(at(name).c_str(), &info) == 0;
  }

  std::string path;
};

// Whether any staging file or folder is left anywhere below.
bool stagingLeft(const Folder& folder) {
  TransferControl none;
  std::vector<TreeEntry> entries;
  std::vector<std::string> unreadable;
  walkTree(folder.path, none, entries, unreadable);
  for (const TreeEntry& entry : entries) {
    if (nameOf(entry.relative).starts_with(".veyrune-part-")) {
      return true;
    }
  }
  return false;
}

OperationRequest request(OperationType type, std::vector<std::string> sources,
                         const std::string& destination) {
  return {.type = type,
          .sources = std::move(sources),
          .destination = destination,
          .name = {},
          .fromClipboard = false};
}

Transfer::Stop runOnce(Transfer& transfer) {
  TransferControl control;
  TransferProgress progress;
  return transfer.run(control, progress);
}

TEST(Storage, CopiesAFolderWithItsHiddenFilesAndLinks) {
  Folder from;
  Folder to;
  Folder records;
  from.folder("photos");
  from.write("photos/a.txt", "alpha");
  from.write("photos/.hidden", "secret");
  from.folder("photos/inner");
  from.write("photos/inner/b.txt", "beta");
  ASSERT_EQ(symlink("a.txt", from.at("photos/link").c_str()), 0);
  Transfer transfer(1, request(OperationType::Copy, {from.uri("photos")}, uriFromPath(to.path)),
                    records.at("1.journal"));
  EXPECT_EQ(runOnce(transfer), Transfer::Stop::Done);
  EXPECT_EQ(to.read("photos/a.txt"), "alpha");
  EXPECT_EQ(to.read("photos/.hidden"), "secret");
  EXPECT_EQ(to.read("photos/inner/b.txt"), "beta");
  char target[64] = {};
  ASSERT_GT(readlink(to.at("photos/link").c_str(), target, sizeof(target) - 1), 0);
  EXPECT_STREQ(target, "a.txt");
  EXPECT_EQ(from.read("photos/a.txt"), "alpha");
  EXPECT_FALSE(stagingLeft(to));
}

TEST(Storage, AsksBeforeReplacingAndKeepsBoth) {
  Folder from;
  Folder to;
  Folder records;
  from.write("note.txt", "new");
  to.write("note.txt", "old");
  Transfer transfer(2, request(OperationType::Copy, {from.uri("note.txt")}, uriFromPath(to.path)),
                    records.at("2.journal"));
  ASSERT_EQ(runOnce(transfer), Transfer::Stop::Conflict);
  EXPECT_EQ(to.read("note.txt"), "old");
  transfer.decide(ConflictChoice::KeepBoth, false);
  EXPECT_EQ(runOnce(transfer), Transfer::Stop::Done);
  EXPECT_EQ(to.read("note.txt"), "old");
  EXPECT_EQ(to.read("note (2).txt"), "new");
}

TEST(Storage, ReplacesOnlyWhenToldTo) {
  Folder from;
  Folder to;
  Folder records;
  from.write("note.txt", "new");
  to.write("note.txt", "old");
  Transfer transfer(3, request(OperationType::Move, {from.uri("note.txt")}, uriFromPath(to.path)),
                    records.at("3.journal"));
  ASSERT_EQ(runOnce(transfer), Transfer::Stop::Conflict);
  transfer.decide(ConflictChoice::Replace, false);
  EXPECT_EQ(runOnce(transfer), Transfer::Stop::Done);
  EXPECT_EQ(to.read("note.txt"), "new");
  EXPECT_FALSE(from.exists("note.txt"));
}

TEST(Storage, MergesFoldersKeepingWhatWasSkipped) {
  Folder from;
  Folder to;
  Folder records;
  from.folder("music");
  from.write("music/one", "new one");
  from.write("music/two", "two");
  to.folder("music");
  to.write("music/one", "old one");
  Transfer transfer(4, request(OperationType::Move, {from.uri("music")}, uriFromPath(to.path)),
                    records.at("4.journal"));
  ASSERT_EQ(runOnce(transfer), Transfer::Stop::Conflict);
  transfer.decide(ConflictChoice::Replace, false);  // merge the folders
  ASSERT_EQ(runOnce(transfer), Transfer::Stop::Conflict);
  transfer.decide(ConflictChoice::Skip, false);
  EXPECT_EQ(runOnce(transfer), Transfer::Stop::Done);
  EXPECT_EQ(to.read("music/one"), "old one");
  EXPECT_EQ(to.read("music/two"), "two");
  // What was skipped stays where it was.
  EXPECT_EQ(from.read("music/one"), "new one");
  EXPECT_FALSE(from.exists("music/two"));
}

TEST(Storage, RefusesAFolderIntoItself) {
  Folder from;
  Folder records;
  from.folder("outer");
  from.folder("outer/inner");
  Transfer transfer(5, request(OperationType::Copy, {from.uri("outer")}, from.uri("outer/inner")),
                    records.at("5.journal"));
  EXPECT_EQ(runOnce(transfer), Transfer::Stop::Failed);
  EXPECT_FALSE(from.exists("outer/inner/outer"));
}

TEST(Storage, GoesOnFromItsJournalAndCancelsCleanly) {
  Folder from;
  Folder to;
  Folder records;
  from.folder("docs");
  from.write("docs/first", "1");
  from.write("docs/second", "2 new");
  to.folder("docs");
  to.write("docs/second", "2 old");
  {
    Transfer transfer(6, request(OperationType::Copy, {from.uri("docs")}, uriFromPath(to.path)),
                      records.at("6.journal"));
    ASSERT_EQ(runOnce(transfer), Transfer::Stop::Conflict);
    transfer.decide(ConflictChoice::Replace, false);
    ASSERT_EQ(runOnce(transfer), Transfer::Stop::Conflict);
  }
  // As after the program ended while it waited.
  std::unique_ptr<Transfer> recovered = Transfer::recover(records.at("6.journal"));
  ASSERT_NE(recovered, nullptr);
  EXPECT_EQ(recovered->id(), 6U);
  TransferControl control;
  control.cancel = true;
  TransferProgress progress;
  EXPECT_EQ(recovered->run(control, progress), Transfer::Stop::Cancelled);
  EXPECT_EQ(to.read("docs/second"), "2 old");
  EXPECT_EQ(from.read("docs/second"), "2 new");
  EXPECT_FALSE(stagingLeft(to));
  recovered->finish();
  EXPECT_FALSE(records.exists("6.journal"));
}

TEST(Storage, ContinuesAFileFromWhereItStopped) {
  Folder folder;
  const std::string content(std::size_t{3} << 20, 'x');
  folder.write("big", content);
  SourceState state;
  ASSERT_TRUE(sourceState(folder.at("big"), state));
  folder.write("partial", content.substr(0, 1000) + "junk beyond what was made durable");
  TransferControl control;
  TransferProgress progress;
  const CopyResult result =
      copyFile(folder.at("big"), state, folder.at("partial"), 1000, control, progress);
  EXPECT_EQ(result.stop, CopyStop::Done);
  EXPECT_EQ(progress.bytesDone, content.size() - 1000);
  EXPECT_EQ(folder.read("partial"), content);
  // A source that changed since is not continued from.
  folder.write("big", "different");
  EXPECT_EQ(copyFile(folder.at("big"), state, folder.at("partial"), 1000, control, progress).stop,
            CopyStop::Changed);
}

TEST(Storage, RunsIndependentOperationsTogetherAndPausesAQueuedOne) {
  usePrivateBus();
  Folder from;
  Folder to;
  Folder records;
  from.write("a", "a");
  from.write("b", "b");
  foundation::MainLoop loop;
  Scheduler scheduler(loop, records.path, {});
  const auto first =
      scheduler.start(request(OperationType::Copy, {from.uri("a")}, uriFromPath(to.path)));
  const auto second =
      scheduler.start(request(OperationType::Copy, {from.uri("b")}, uriFromPath(to.path)));
  // Writes what the first writes, so it waits for it.
  const auto third =
      scheduler.start(request(OperationType::Copy, {from.uri("a")}, uriFromPath(to.path)));
  ASSERT_TRUE(first && second && third);
  scheduler.act(third.value(), OperationAction::Pause);
  const auto state = [&scheduler](std::uint64_t id) {
    for (const OperationInfo& operation : scheduler.list()) {
      if (operation.id == id) {
        return operation.state;
      }
    }
    return OperationState::Cancelled;
  };
  EXPECT_TRUE(waitFor([&] {
    return state(first.value()) == OperationState::Completed &&
           state(second.value()) == OperationState::Completed;
  }));
  EXPECT_EQ(state(third.value()), OperationState::Paused);
  scheduler.act(third.value(), OperationAction::Resume);
  // The destination now has "a", so it asks.
  EXPECT_TRUE(waitFor([&] { return state(third.value()) == OperationState::AwaitingDecision; }));
  EXPECT_FALSE(transferNotice(scheduler.list())->summary.empty());
  EXPECT_EQ(transferNotice(scheduler.list())->body.find('/'), std::string::npos);
  scheduler.act(third.value(), OperationAction::Cancel);
  EXPECT_TRUE(waitFor([&] { return state(third.value()) == OperationState::Cancelled; }));
  EXPECT_EQ(to.read("a"), "a");
  EXPECT_FALSE(stagingLeft(to));
}

TEST(Storage, DropsATornLineSoThatTheNextStaysWhole) {
  Folder records;
  records.write("journal", "a b\ntorn");
  Journal journal(records.at("journal"));
  journal.append({"c", ""});
  const std::vector<Journal::Line> expected = {{"a", "b"}, {"c", ""}};
  EXPECT_EQ(Journal::read(records.at("journal")), expected);
}

TEST(Storage, KeepsAFailureToRetryUntilItIsDismissed) {
  usePrivateBus();
  Folder from;
  Folder records;
  from.folder("outer");
  from.folder("outer/inner");
  foundation::MainLoop loop;
  std::uint64_t id = 0;
  const auto failed = [&id](const Scheduler& scheduler) {
    const std::vector<OperationInfo> listed = scheduler.list();
    return listed.size() == 1 && listed.front().id == id &&
           listed.front().state == OperationState::Failed;
  };
  {
    Scheduler scheduler(loop, records.path, {});
    const auto started =
        scheduler.start(request(OperationType::Copy, {from.uri("outer")}, from.uri("outer/inner")));
    ASSERT_TRUE(started);
    id = started.value();
    EXPECT_TRUE(waitFor([&] { return failed(scheduler); }));
  }
  Scheduler again(loop, records.path, {});
  again.recover();
  EXPECT_TRUE(failed(again));
  again.act(id, OperationAction::Dismiss);
  EXPECT_TRUE(again.list().empty());
  EXPECT_FALSE(records.exists(std::to_string(id) + ".journal"));
}

TEST(Storage, NeverReplacesWhatTheSameOperationPutThere) {
  Folder from;
  Folder to;
  Folder records;
  from.folder("x");
  from.folder("y");
  from.write("x/a", "from x");
  from.write("y/a", "from y");
  to.write("a", "old");
  Transfer transfer(
      7, request(OperationType::Move, {from.uri("x/a"), from.uri("y/a")}, uriFromPath(to.path)),
      records.at("7.journal"));
  ASSERT_EQ(runOnce(transfer), Transfer::Stop::Conflict);
  transfer.decide(ConflictChoice::Replace, true);
  EXPECT_EQ(runOnce(transfer), Transfer::Stop::Done);
  EXPECT_EQ(to.read("a"), "from x");
  EXPECT_EQ(to.read("a (2)"), "from y");
}

TEST(Storage, CopiesIntoItsOwnFolderUnderANewNameAndNeverOntoItself) {
  Folder folder;
  Folder records;
  folder.write("note.txt", "kept");
  Transfer transfer(
      20, request(OperationType::Copy, {folder.uri("note.txt")}, uriFromPath(folder.path)),
      records.at("20.journal"));
  EXPECT_EQ(runOnce(transfer), Transfer::Stop::Done);
  EXPECT_EQ(folder.read("note.txt"), "kept");
  EXPECT_EQ(folder.read("note (2).txt"), "kept");
}

TEST(Storage, MovingSomethingToWhereItIsChangesNothing) {
  Folder folder;
  Folder records;
  folder.write("note.txt", "kept");
  Transfer transfer(
      21, request(OperationType::Move, {folder.uri("note.txt")}, uriFromPath(folder.path)),
      records.at("21.journal"));
  EXPECT_EQ(runOnce(transfer), Transfer::Stop::Done);
  EXPECT_EQ(folder.read("note.txt"), "kept");
  EXPECT_FALSE(folder.exists("note (2).txt"));
}

TEST(Storage, SaysThatOneCollisionHasNothingElseToDecide) {
  Folder from;
  Folder to;
  Folder records;
  from.write("note.txt", "new");
  to.write("note.txt", "old");
  Transfer transfer(22, request(OperationType::Copy, {from.uri("note.txt")}, uriFromPath(to.path)),
                    records.at("22.journal"));
  ASSERT_EQ(runOnce(transfer), Transfer::Stop::Conflict);
  ASSERT_TRUE(transfer.conflict());
  EXPECT_TRUE(transfer.conflict()->replaceable);
  EXPECT_FALSE(transfer.conflict()->others);
  EXPECT_FALSE(transfer.conflict()->more);
}

TEST(Storage, ForeseesTheConflictsThatAChoiceForAllWouldAnswer) {
  Folder from;
  Folder to;
  Folder records;
  from.write("a", "new a");
  from.write("b", "new b");
  from.write("c", "new c");
  to.write("a", "old a");
  to.write("b", "old b");
  Transfer transfer(23,
                    request(OperationType::Copy, {from.uri("a"), from.uri("b"), from.uri("c")},
                            uriFromPath(to.path)),
                    records.at("23.journal"));
  ASSERT_EQ(runOnce(transfer), Transfer::Stop::Conflict);
  ASSERT_TRUE(transfer.conflict());
  EXPECT_TRUE(transfer.conflict()->others);
  EXPECT_TRUE(transfer.conflict()->more);
  transfer.decide(ConflictChoice::Skip, false);
  ASSERT_EQ(runOnce(transfer), Transfer::Stop::Conflict);
  ASSERT_TRUE(transfer.conflict());
  EXPECT_TRUE(transfer.conflict()->others);
  EXPECT_FALSE(transfer.conflict()->more);
}

TEST(Storage, ReplacingEveryFileDoesNotMergeAFolderUnasked) {
  Folder from;
  Folder to;
  Folder records;
  from.write("a", "new");
  from.folder("d");
  from.write("d/inner", "new inner");
  to.write("a", "old");
  to.folder("d");
  Transfer transfer(
      24, request(OperationType::Copy, {from.uri("a"), from.uri("d")}, uriFromPath(to.path)),
      records.at("24.journal"));
  ASSERT_EQ(runOnce(transfer), Transfer::Stop::Conflict);
  ASSERT_TRUE(transfer.conflict());
  EXPECT_FALSE(transfer.conflict()->sourceIsFolder);
  transfer.decide(ConflictChoice::Replace, true);
  ASSERT_EQ(runOnce(transfer), Transfer::Stop::Conflict);
  ASSERT_TRUE(transfer.conflict());
  EXPECT_TRUE(transfer.conflict()->sourceIsFolder);
  EXPECT_EQ(to.read("a"), "new");
  EXPECT_FALSE(to.exists("d/inner"));
}

TEST(Storage, AsksAgainWhenWhatWouldBeReplacedHasChanged) {
  Folder from;
  Folder to;
  Folder records;
  from.write("note.txt", "new");
  to.write("note.txt", "old");
  Transfer transfer(25, request(OperationType::Copy, {from.uri("note.txt")}, uriFromPath(to.path)),
                    records.at("25.journal"));
  ASSERT_EQ(runOnce(transfer), Transfer::Stop::Conflict);
  to.write("note.txt", "written while the question was shown");
  transfer.decide(ConflictChoice::Replace, false);
  ASSERT_EQ(runOnce(transfer), Transfer::Stop::Conflict);
  EXPECT_EQ(to.read("note.txt"), "written while the question was shown");
}

TEST(Storage, RemembersWhatFailedAcrossARestartAndARetry) {
  Folder from;
  Folder to;
  Folder records;
  from.folder("odd");
  ASSERT_EQ(mkfifo(from.at("odd/pipe").c_str(), 0600), 0);
  from.write("note", "new");
  to.write("note", "old");
  {
    Transfer transfer(
        8, request(OperationType::Copy, {from.uri("odd"), from.uri("note")}, uriFromPath(to.path)),
        records.at("8.journal"));
    ASSERT_EQ(runOnce(transfer), Transfer::Stop::Conflict);
  }
  std::unique_ptr<Transfer> recovered = Transfer::recover(records.at("8.journal"));
  ASSERT_NE(recovered, nullptr);
  ASSERT_EQ(runOnce(*recovered), Transfer::Stop::Conflict);
  recovered->decide(ConflictChoice::Skip, false);
  EXPECT_EQ(runOnce(*recovered), Transfer::Stop::Failed);
  EXPECT_EQ(recovered->failed().size(), 1U);
  recovered->retry();
  EXPECT_EQ(runOnce(*recovered), Transfer::Stop::Failed);
  EXPECT_EQ(to.read("note"), "old");
}

TEST(Storage, ReadsOnlyLocalFilesFromTheClipboard) {
  const foundation::FileSelection cut{.cut = true, .uris = {"file:///tmp/a%20b"}};
  EXPECT_EQ(foundation::parseCopiedFiles(foundation::copiedFilesText(cut)), cut);
  EXPECT_EQ(foundation::parseUriList(foundation::uriListText(cut), true), cut);
  EXPECT_FALSE(foundation::parseCopiedFiles("copy\nhttp://example.org/a").has_value());
  EXPECT_FALSE(foundation::parseCopiedFiles("delete\nfile:///etc/passwd").has_value());
  EXPECT_FALSE(foundation::parseUriList("file://elsewhere/a", false).has_value());
}

TEST(Storage, AllowsOnlyTheLifecycleTransitions) {
  EXPECT_TRUE(mayChange(OperationState::Running, OperationState::Pausing));
  EXPECT_TRUE(mayChange(OperationState::Paused, OperationState::Queued));
  EXPECT_FALSE(mayChange(OperationState::Completed, OperationState::Running));
  EXPECT_FALSE(mayChange(OperationState::Cancelled, OperationState::Queued));
  EXPECT_FALSE(mayChange(OperationState::Paused, OperationState::Completed));
}

TEST(Storage, ClassifiesByNameAndByContentWhereTheNameDoesNotTell) {
  const Folder folder;
  folder.write("script", "#!/bin/sh\necho hi\n");
  folder.write("notes.md", "# Notes\n");
  folder.write("archive.tar.gz", "x");
  ASSERT_EQ(symlink("gone", folder.at("dangling").c_str()), 0);

  const std::optional<FileEntry> script = queryEntry(folder.uri("script"));
  ASSERT_TRUE(script);
  EXPECT_EQ(script->mime, "application/x-shellscript");
  EXPECT_EQ(queryEntry(folder.uri("notes.md"))->mime, "text/markdown");
  EXPECT_EQ(queryEntry(folder.uri("archive.tar.gz"))->mime, "application/x-compressed-tar");
  const std::optional<FileEntry> dangling = queryEntry(folder.uri("dangling"));
  ASSERT_TRUE(dangling);
  EXPECT_TRUE(dangling->link);
  EXPECT_TRUE(dangling->broken);

  const std::vector<std::string>& icons = script->icons;
  EXPECT_NE(std::find(icons.begin(), icons.end(), "text-x-script"), icons.end());
}

TEST(Storage, ShowsAnEmptyFileByItsNameBeforeAndAfterItIsMade) {
  const Folder folder;
  for (const char* name :
       {"New file.txt", "photo.PNG", "document.pdf", "backup.tar.gz", "main.py", "run.sh",
        "app.desktop", ".hidden.txt", "README", "plain", "data.unheardof"}) {
    folder.write(name, "");
    const std::optional<FileEntry> made = queryEntry(folder.uri(name));
    ASSERT_TRUE(made) << name;
    const FileEntry draft = draftEntry("draft:", name, false);
    EXPECT_EQ(made->mime, draft.mime) << name;
    EXPECT_EQ(made->icons, draft.icons) << name;
  }
  EXPECT_EQ(queryEntry(folder.uri("New file.txt"))->mime, "text/plain");
  EXPECT_EQ(queryEntry(folder.uri("photo.PNG"))->mime, "image/png");
  EXPECT_EQ(queryEntry(folder.uri("document.pdf"))->mime, "application/pdf");
  EXPECT_EQ(queryEntry(folder.uri("backup.tar.gz"))->mime, "application/x-compressed-tar");
  EXPECT_EQ(queryEntry(folder.uri("plain"))->mime, "application/x-zerosize");
  EXPECT_EQ(queryEntry(folder.uri("data.unheardof"))->mime, "application/x-zerosize");

  folder.folder("New folder");
  const FileEntry draft = draftEntry("draft:", "New folder", true);
  EXPECT_EQ(queryEntry(folder.uri("New folder"))->mime, draft.mime);
  EXPECT_EQ(queryEntry(folder.uri("New folder"))->icons, draft.icons);
}

TEST(Storage, FollowsANameBeingTypedWithoutOverridingWhatAFileHolds) {
  const FileEntry draft = draftEntry("draft:", "New file.txt", false);
  EXPECT_EQ(renamed(draft, "New file.png").mime, "image/png");
  EXPECT_EQ(renamed(draft, "New file").mime, "application/x-zerosize");
  EXPECT_EQ(renamed(draft, "New file/").mime, "application/x-zerosize");

  const Folder folder;
  // While it is typed, a name of no known kind leaves what was found in a file.
  folder.write("notes.md", "# Notes\n");
  const std::optional<FileEntry> notes = queryEntry(folder.uri("notes.md"));
  ASSERT_TRUE(notes);
  EXPECT_EQ(renamed(*notes, "notes").mime, "text/markdown");
  EXPECT_EQ(renamed(*notes, "notes.py").mime, "text/x-python");

  // A file that becomes non-empty is what is found in it.
  folder.write("later", "");
  EXPECT_EQ(queryEntry(folder.uri("later"))->mime, "application/x-zerosize");
  folder.write("later", "#!/bin/sh\necho hi\n");
  EXPECT_EQ(queryEntry(folder.uri("later"))->mime, "application/x-shellscript");

  // A link to an empty file goes by its own name, as one to any other does.
  folder.write("target", "");
  ASSERT_EQ(symlink("target", folder.at("link.txt").c_str()), 0);
  EXPECT_EQ(queryEntry(folder.uri("link.txt"))->mime, "text/plain");

  // A pipe is a pipe whatever it is called.
  ASSERT_EQ(mkfifo(folder.at("pipe.txt").c_str(), 0600), 0);
  EXPECT_EQ(queryEntry(folder.uri("pipe.txt"))->mime, "inode/fifo");
}

TEST(Storage, GoesByAFilesOwnNameWhereItIsKeptUnderAnother) {
  const Folder folder;
  folder.write("kept.2", "");
  const std::optional<FileEntry> empty = queryEntry(folder.uri("kept.2"), "notes.txt");
  ASSERT_TRUE(empty);
  EXPECT_EQ(empty->name, "notes.txt");
  EXPECT_EQ(empty->mime, "text/plain");

  folder.write("README.2", "Read me.\n");
  EXPECT_EQ(queryEntry(folder.uri("README.2"), "README")->mime, "text/x-readme");

  // Its own name does not replace what is plainly found in it.
  folder.write("stored.png", std::string("\x89PNG\r\n\x1a\n", 8) + std::string(32, '\0'));
  EXPECT_EQ(queryEntry(folder.uri("stored.png"), "picture")->mime, "image/png");
}

}  // namespace
}  // namespace veyrune::services::test
