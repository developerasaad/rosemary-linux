// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The work of one file operation, which can stop at any step and go on later: to
// pause, to ask about something in the way, or after the program ended. run() is
// called on a worker thread; everything else only while it is not running.
//
// Output is made in staging files named after the operation, which the journal
// records, and moved into place only when complete. Only those are ever removed
// by cleanup. A move removes a source only after its copy is in place, and only
// while the source is still what was copied.

#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "Services/Storage/Journal.h"
#include "Services/Storage/Operation.h"
#include "Services/Storage/Progress.h"
#include "Services/Storage/Tree.h"

namespace veyrune::services {

// What an operation reads and changes, for ordering it against others.
struct PathUse {
  std::vector<std::string> reads;
  std::vector<std::string> writes;
  bool conflictsWith(const PathUse& other) const;
};

class Transfer {
 public:
  enum class Stop { Done, Paused, Conflict, Cancelled, Failed };

  // A new operation, recorded at journal.
  Transfer(std::uint64_t id, OperationRequest request, std::string journal);
  // One that was interrupted, as its record says; null for a record that cannot
  // be understood.
  static std::unique_ptr<Transfer> recover(const std::string& journal);
  Transfer(const Transfer&) = delete;
  Transfer& operator=(const Transfer&) = delete;
  ~Transfer() = default;

  Stop run(TransferControl& control, TransferProgress& progress);

  std::uint64_t id() const { return id_; }
  const OperationRequest& request() const { return request_; }
  PathUse use() const;
  const std::optional<Conflict>& conflict() const { return conflict_; }
  // Answers the question of conflict(); all answers the ones that follow too.
  void decide(ConflictChoice choice, bool all);
  // Tries again what failed.
  void retry();
  // Marks the record, so that an interruption of the cancelling is finished later.
  void markCancelled();
  // Keeps the record of a failure, so that it can be retried after a restart.
  void markFailed();
  bool endedInFailure() const { return ended_; }
  bool cancelled() const { return cancelled_; }

  const std::string& error() const { return error_; }
  const std::vector<std::string>& failed() const { return failed_; }
  bool noTrash() const { return noTrash_; }
  // Whether there may be staging output to remove.
  bool hasStaging() const;
  // Staging output could not be removed, as when its storage has gone.
  bool cleanupPending() const { return cleanupPending_; }
  // Forgets the record.
  void finish();

 private:
  enum class Mode { Undecided, Direct, Staged, Merge, Skip };
  enum class ItemState { Pending, Done, Skipped, Failed };
  struct Root {
    std::string source;  // path
    std::string target;  // path, once decided
    Mode mode = Mode::Undecided;
    bool replace = false;
    bool published = false;
    bool walked = false;
    bool broken = false;                // failed; tried again only on retry
    bool removed = false;               // the source of a move, after its publication
    std::uint64_t publishingInode = 0;  // of staging about to be given its name
    std::uint64_t device = 0;           // of what is deleted or trashed, as asked for
    std::uint64_t inode = 0;
    std::uint64_t folderDevice = 0;  // of the folder that the target is in
    std::size_t first = 0;
    std::size_t count = 0;
  };
  struct Item {
    TreeEntry entry;
    ItemState state = ItemState::Pending;
    std::uint64_t partial = 0;  // bytes of a staging file, made durable
    std::string mapped;         // the destination of a folder while merging
  };

  Transfer(std::uint64_t id, Journal journal) : id_(id), journal_(std::move(journal)) {}

  bool replay(const std::vector<Journal::Line>& lines);
  void applyRetry();
  std::string stagingName(std::size_t index, bool root) const;
  // Where a root is meant to go, before anything is in the way.
  std::string predictedTarget(const Root& root) const;
  // Whether there is something else in the way that this operation will ask
  // about, beyond what is at asked.
  bool moreForeseen(std::size_t root, const std::string& asked, TransferControl& control) const;
  std::optional<Stop> plan(TransferControl& control, TransferProgress& progress);
  // Lists what is below a root, once it is needed.
  std::optional<Stop> walk(std::size_t root, TransferControl& control, TransferProgress& progress);
  void recordRoot(std::size_t root);
  std::optional<std::string> protectedPath(const std::string& path) const;
  std::string targetFolder(const Root& root) const;

  std::optional<Stop> decideRoot(std::size_t root, TransferControl& control,
                                 TransferProgress& progress);
  std::optional<Stop> directMove(std::size_t root, TransferProgress& progress);
  std::optional<Stop> staged(std::size_t root, TransferControl& control,
                             TransferProgress& progress);
  std::optional<Stop> merge(std::size_t root, TransferControl& control, TransferProgress& progress);
  // Copies one file or link into staging. Nothing on success or an item's
  // failure, which is recorded; a stop otherwise.
  std::optional<Stop> copyEntry(std::size_t root, std::size_t item, const std::string& source,
                                const std::string& staging, TransferControl& control,
                                TransferProgress& progress);
  bool onDecidedStorage(const Root& root) const;
  // Records that a root has its name at the destination.
  void published(std::size_t root);
  // Records where a merge put a file.
  void placed(std::size_t item, const std::string& destination);
  bool awaitsRemoval(const Root& root) const;
  void removeSource(std::size_t root);

  Stop runDelete(TransferControl& control, TransferProgress& progress);
  Stop runTrash(TransferControl& control, TransferProgress& progress);
  Stop runCreate();

  Stop stopped(const TransferControl& control, TransferProgress& progress);
  Stop cancelAll(TransferProgress& progress);
  Stop fatal(std::size_t root, int error, TransferProgress& progress);
  Stop fail(std::string message);
  // Removes the staging output of a root that was not published.
  void cleanRoot(std::size_t root);
  void breakRoot(std::size_t root, const std::string& reason);
  // A source that may not be acted on; it fails however often it is tried.
  void refuse(const std::string& path, const std::string& reason);
  // Whether what is at a root's source is still what was asked about.
  bool unchanged(const Root& root) const;

  void setState(std::size_t item, ItemState state);
  void failItem(std::size_t root, std::size_t item, const std::string& reason);
  void addFailed(const std::string& path, const std::string& reason);
  // As addFailed, without recording it again.
  void noteFailed(const std::string& path, const std::string& reason);
  // The answer to a conflict at destination, or nothing, having asked.
  std::optional<ConflictChoice> answer(std::size_t root, const std::string& source,
                                       const std::string& destination, const TreeEntry& entry,
                                       TransferControl& control);

  std::uint64_t id_;
  OperationRequest request_;
  Journal journal_;
  std::vector<Root> roots_;
  std::vector<Item> items_;
  // A decision for one destination, and what was there when it was asked.
  struct Decision {
    ConflictChoice choice = ConflictChoice::Skip;
    std::uint64_t bytes = 0;
    std::int64_t modified = 0;
  };
  std::map<std::string, Decision> decisions_;  // by destination path
  std::optional<ConflictChoice> all_;
  bool allForFolders_ = false;  // the kind of conflict that all_ was chosen for
  std::optional<Conflict> conflict_;
  std::map<std::pair<std::uint64_t, std::uint64_t>, std::string> links_;  // copied hard links
  std::vector<std::string> failed_;                                       // URIs
  std::vector<std::pair<std::string, std::string>> refused_;              // path and why
  std::string error_;
  std::uint32_t asked_ = 0;
  bool planned_ = false;
  bool cancelled_ = false;
  bool ended_ = false;  // failed, as recorded
  bool noTrash_ = false;
  bool cleanupPending_ = false;
};

}  // namespace veyrune::services
