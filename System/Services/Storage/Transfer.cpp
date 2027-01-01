// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause

#include "Services/Storage/Transfer.h"

#include <fcntl.h>
#include <gio/gio.h>
#include <glib.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <climits>
#include <cstdio>
#include <set>

#include "Foundation/Handle.h"
#include "Foundation/UniqueFd.h"
#include "Services/Storage/CopyFile.h"
#include "Services/Storage/Mounts.h"
#include "Services/Storage/Paths.h"
#include "Services/Storage/Trash.h"

namespace veyrune::services {
namespace {

constexpr const char* kStagingPrefix = ".veyrune-part-";

// Errors after which nothing more can go to the destination.
bool isFatal(int error) {
  return error == ENOSPC || error == EDQUOT || error == EROFS || error == EIO || error == ENODEV ||
         error == ENXIO || error == ESTALE || error == ENOTCONN;
}

std::string describe(int error) {
  switch (error) {
    case ENOSPC:
    case EDQUOT:
      return "There isn't enough space on the storage.";
    case EROFS:
      return "The storage is read-only.";
    case EIO:
    case ENODEV:
    case ENXIO:
    case ESTALE:
    case ENOTCONN:
      return "The storage stopped responding.";
    case EACCES:
    case EPERM:
      return "Permission denied.";
    case EINVAL:
    case EILSEQ:
      return "The storage doesn't allow this name.";
    case EFBIG:
      return "The file is too large for the storage.";
    case ENOENT:
      return "It no longer exists.";
    default:
      return g_strerror(error);
  }
}

// More failures than this are counted by the first one's reason only.
constexpr std::size_t kMostFailuresNamed = 100;

bool sameName(const std::string& a, const std::string& b) {
  const foundation::GCharPtr first(g_utf8_casefold(shownName(a).c_str(), -1));
  const foundation::GCharPtr second(g_utf8_casefold(shownName(b).c_str(), -1));
  return std::string_view(first.get()) == second.get();
}

bool entryIsFile(const TreeEntry& entry) { return entry.kind == EntryKind::File; }
bool movesSource(OperationType type) {
  return type == OperationType::Move || type == OperationType::Rename ||
         type == OperationType::Restore;
}

bool overlap(const std::string& a, const std::string& b) {
  return isWithin(a, b) || isWithin(b, a);
}

std::uint64_t number(const std::string& field) {
  return g_ascii_strtoull(field.c_str(), nullptr, 10);
}

std::int64_t signedNumber(const std::string& field) {
  return g_ascii_strtoll(field.c_str(), nullptr, 10);
}

std::string text(std::uint64_t value) { return std::to_string(value); }
std::string text(std::int64_t value) { return std::to_string(value); }

// Whether the copy of a file is at path, as long as the original.
bool holds(const std::string& path, std::uint64_t size) {
  struct stat info{};
  return lstat(path.c_str(), &info) == 0 && S_ISREG(info.st_mode) &&
         static_cast<std::uint64_t>(info.st_size) == size;
}

// Flushes a folder's entries, so that a published name survives a loss of power.
void syncFolder(const std::string& folder) {
  const foundation::UniqueFd fd(::open(folder.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
  if (fd) {
    fsync(fd.get());
  }
}

bool syncFile(const std::string& path) {
  const foundation::UniqueFd fd(
      ::open(path.c_str(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC));
  return fd && fdatasync(fd.get()) == 0;
}
// Everything on the filesystem that holds folder.
bool syncStorage(const std::string& folder) {
  const foundation::UniqueFd fd(::open(folder.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
  return fd && syncfs(fd.get()) == 0;
}

// Renames, refusing to replace anything unless asked to. Returns 0 or errno.
int renameTo(const std::string& from, const std::string& to, bool replace) {
  if (replace) {
    return rename(from.c_str(), to.c_str()) == 0 ? 0 : errno;
  }
  if (renameat2(AT_FDCWD, from.c_str(), AT_FDCWD, to.c_str(), RENAME_NOREPLACE) == 0) {
    return 0;
  }
  // FAT and some others cannot refuse on their own.
  if (errno != EINVAL) {
    return errno;
  }
  struct stat info{};
  if (lstat(to.c_str(), &info) == 0) {
    return EEXIST;
  }
  return rename(from.c_str(), to.c_str()) == 0 ? 0 : errno;
}

void setTimes(const std::string& path, const TreeEntry& entry) {
  const struct timespec times[2] = {
      {0, UTIME_OMIT},
      {static_cast<time_t>(entry.modifiedSeconds), static_cast<long>(entry.modifiedNanoseconds)}};
  utimensat(AT_FDCWD, path.c_str(), times, AT_SYMLINK_NOFOLLOW);
}

// Lets the staging folders be removed again, whatever modes they were given.
void makeWritable(const std::string& staging) {
  TransferControl none;
  std::vector<TreeEntry> entries;
  std::vector<std::string> unreadable;
  walkTree(staging, none, entries, unreadable);
  for (const TreeEntry& entry : entries) {
    if (entry.kind == EntryKind::Folder) {
      const std::string path = entry.relative.empty() ? staging : join(staging, entry.relative);
      chmod(path.c_str(), (entry.mode & 0777) | S_IRWXU);
    }
  }
}

}  // namespace

bool PathUse::conflictsWith(const PathUse& other) const {
  const auto touches = [](const std::vector<std::string>& changed, const PathUse& use) {
    return std::any_of(changed.begin(), changed.end(), [&use](const std::string& path) {
      const auto same = [&path](const std::string& each) { return overlap(path, each); };
      return std::any_of(use.reads.begin(), use.reads.end(), same) ||
             std::any_of(use.writes.begin(), use.writes.end(), same);
    });
  };
  return touches(writes, other) || touches(other.writes, *this);
}

Transfer::Transfer(std::uint64_t id, OperationRequest request, std::string journal)
    : id_(id), request_(std::move(request)), journal_(std::move(journal)) {
  journal_.append({"operation", text(id_), toString(request_.type),
                   request_.fromClipboard ? "clipboard" : "-"});
  journal_.append({"destination", request_.destination});
  journal_.append({"name", request_.name});
  for (const std::string& source : request_.sources) {
    journal_.append({"source", source});
  }
  journal_.sync();
}

std::unique_ptr<Transfer> Transfer::recover(const std::string& journal) {
  const std::vector<Journal::Line> lines = Journal::read(journal);
  if (lines.empty() || lines.front().size() != 4 || lines.front()[0] != "operation") {
    return nullptr;
  }
  std::unique_ptr<Transfer> transfer(new Transfer(number(lines.front()[1]), Journal(journal)));
  if (!transfer->replay(lines)) {
    return nullptr;
  }
  return transfer;
}

bool Transfer::replay(const std::vector<Journal::Line>& lines) {
  const auto root = [this](const std::string& field) -> Root* {
    const std::size_t index = number(field);
    return index < roots_.size() ? &roots_[index] : nullptr;
  };
  const auto item = [this](const std::string& field) -> Item* {
    const std::size_t index = number(field);
    return index < items_.size() ? &items_[index] : nullptr;
  };
  for (const Journal::Line& line : lines) {
    const std::string& key = line.front();
    const std::size_t size = line.size();
    if (key == "operation" && size == 4) {
      const std::optional<OperationType> type = operationType(line[2]);
      if (!type) {
        return false;
      }
      request_.type = *type;
      request_.fromClipboard = line[3] == "clipboard";
    } else if (key == "destination" && size == 2) {
      request_.destination = line[1];
    } else if (key == "name" && size == 2) {
      request_.name = line[1];
    } else if (key == "source" && size == 2) {
      request_.sources.push_back(line[1]);
    } else if (key == "root" && size == 3 && number(line[1]) == roots_.size()) {
      roots_.push_back({.source = line[2], .target = {}});
    } else if (key == "target" && size == 3 && root(line[1])) {
      root(line[1])->target = line[2];
    } else if (key == "item" && size == 11 && number(line[1]) == items_.size()) {
      Item added;
      added.entry = {
          .relative = line[10],
          .kind = line[2].empty() ? EntryKind::Other : static_cast<EntryKind>(line[2].front()),
          .size = number(line[3]),
          .modifiedSeconds = signedNumber(line[4]),
          .modifiedNanoseconds = signedNumber(line[5]),
          .device = number(line[6]),
          .inode = number(line[7]),
          .mode = static_cast<std::uint32_t>(number(line[8])),
          .links = static_cast<std::uint32_t>(number(line[9]))};
      items_.push_back(std::move(added));
    } else if (key == "range" && size == 4 && root(line[1])) {
      Root& added = *root(line[1]);
      added.first = number(line[2]);
      added.count = number(line[3]);
      added.walked = added.first + added.count <= items_.size() && added.count > 0;
    } else if (key == "replan") {
      roots_.clear();
      items_.clear();
      refused_.clear();
      failed_.clear();
      error_.clear();
      planned_ = false;
    } else if (key == "identity" && size == 4 && root(line[1])) {
      root(line[1])->device = number(line[2]);
      root(line[1])->inode = number(line[3]);
    } else if (key == "broken" && size == 2 && root(line[1])) {
      root(line[1])->broken = true;
    } else if (key == "refused" && size == 3) {
      refused_.emplace_back(line[1], line[2]);
    } else if (key == "failure" && size == 3) {
      noteFailed(line[1], line[2]);
    } else if (key == "publishing" && size == 4 && root(line[1])) {
      root(line[1])->publishingInode = number(line[2]);
      root(line[1])->target = line[3];
    } else if (key == "removed" && size == 2 && root(line[1])) {
      root(line[1])->removed = true;
    } else if (key == "ended" && size == 2) {
      ended_ = true;
      error_ = line[1];
    } else if (key == "planned") {
      planned_ = true;
    } else if (key == "mode" && size == 6 && root(line[1])) {
      Root& decided = *root(line[1]);
      decided.mode = static_cast<Mode>(std::min<std::uint64_t>(number(line[2]), 4));
      decided.target = line[3];
      decided.replace = line[4] == "replace";
      decided.folderDevice = number(line[5]);
    } else if ((key == "done" || key == "skipped" || key == "failed") && size == 2 &&
               item(line[1])) {
      item(line[1])->state = key == "done"      ? ItemState::Done
                             : key == "skipped" ? ItemState::Skipped
                                                : ItemState::Failed;
    } else if ((key == "mapped" || key == "staging") && size == 3 && item(line[1])) {
      item(line[1])->mapped = line[2];
    } else if (key == "partial" && size == 3 && item(line[1])) {
      item(line[1])->partial = number(line[2]);
    } else if (key == "published" && size == 2 && root(line[1])) {
      root(line[1])->published = true;
    } else if (key == "reset" && size == 2 && root(line[1])) {
      root(line[1])->publishingInode = 0;
      const Root& reset = *root(line[1]);
      for (std::size_t i = reset.first; i < reset.first + reset.count && i < items_.size(); ++i) {
        items_[i].state = ItemState::Pending;
        items_[i].partial = 0;
      }
    } else if (key == "all" && (size == 2 || size == 3)) {
      all_ = conflictChoice(line[1]);
      allForFolders_ = size == 3 && line[2] == "folder";
    } else if (key == "retry") {
      applyRetry();
    } else if (key == "cancel") {
      cancelled_ = true;
    }
  }
  if (!planned_) {
    // Planning did not finish, so nothing was written yet: plan again.
    roots_.clear();
    items_.clear();
  }
  return !request_.sources.empty() || request_.type == OperationType::CreateFolder ||
         request_.type == OperationType::CreateFile || request_.type == OperationType::EmptyTrash;
}

std::string Transfer::stagingName(std::size_t index, bool root) const {
  return kStagingPrefix + text(id_) + (root ? "-r" : "-") + std::to_string(index);
}

PathUse Transfer::use() const {
  PathUse use;
  const std::optional<std::string> folder = pathFromUri(request_.destination);
  if (request_.type == OperationType::CreateFolder || request_.type == OperationType::CreateFile) {
    if (folder) {
      use.writes.push_back(join(*folder, request_.name));
    }
    return use;
  }
  for (const std::string& uri : request_.sources) {
    const std::optional<std::string> path = pathFromUri(uri);
    if (!path) {
      continue;
    }
    switch (request_.type) {
      case OperationType::Copy:
        use.reads.push_back(*path);
        if (folder) {
          use.writes.push_back(join(*folder, nameOf(*path)));
        }
        break;
      case OperationType::Duplicate:
        use.reads.push_back(*path);
        break;
      case OperationType::Move:
        use.writes.push_back(*path);
        if (folder) {
          use.writes.push_back(join(*folder, nameOf(*path)));
        }
        break;
      case OperationType::Rename:
        use.writes.push_back(*path);
        use.writes.push_back(join(parentOf(*path), request_.name));
        break;
      default:
        use.writes.push_back(*path);
        break;
    }
  }
  return use;
}

void Transfer::decide(ConflictChoice choice, bool all) {
  if (!conflict_ || (choice == ConflictChoice::Replace && !conflict_->canReplace())) {
    return;
  }
  if (const std::optional<std::string> path = pathFromUri(conflict_->destination)) {
    decisions_[*path] = {.choice = choice,
                         .bytes = conflict_->destinationBytes,
                         .modified = conflict_->destinationModified};
  }
  if (all) {
    all_ = choice;
    allForFolders_ = conflict_->sourceIsFolder;
    journal_.append({"all", toString(choice), allForFolders_ ? "folder" : "file"});
  }
  conflict_.reset();
}

void Transfer::retry() {
  journal_.append({"retry"});
  applyRetry();
}

void Transfer::applyRetry() {
  failed_.clear();
  error_.clear();
  noTrash_ = false;
  cancelled_ = false;
  ended_ = false;
  cleanupPending_ = false;
  for (const auto& [path, reason] : refused_) {
    noteFailed(path, reason);
  }
  for (Root& root : roots_) {
    if (root.broken) {
      root.broken = false;
      root.mode = Mode::Undecided;
    }
    const bool unfinished = std::any_of(
        items_.begin() + static_cast<std::ptrdiff_t>(std::min(root.first, items_.size())),
        items_.begin() +
            static_cast<std::ptrdiff_t>(std::min(root.first + root.count, items_.size())),
        [](const Item& each) { return each.state == ItemState::Failed; });
    if (root.published && root.walked && unfinished) {
      // What failed goes into what was published, without asking again.
      root.published = false;
      root.mode = Mode::Merge;
      for (std::size_t i = root.first; i < root.first + root.count && i < items_.size(); ++i) {
        Item& item = items_[i];
        if (item.state == ItemState::Done && item.entry.kind == EntryKind::Folder) {
          item.mapped =
              item.entry.relative.empty() ? root.target : join(root.target, item.entry.relative);
        }
      }
    }
  }
  for (Item& item : items_) {
    if (item.state == ItemState::Failed) {
      item.state = ItemState::Pending;
      item.partial = 0;
    }
  }
}

void Transfer::markCancelled() {
  cancelled_ = true;
  journal_.append({"cancel"});
}

bool Transfer::hasStaging() const {
  // Whether or not it can be reached now: cleanup knows how to wait for it.
  return std::any_of(roots_.begin(), roots_.end(), [](const Root& root) {
    return !root.published && !root.target.empty() &&
           (root.mode == Mode::Staged || root.mode == Mode::Merge);
  });
}
void Transfer::markFailed() {
  ended_ = true;
  journal_.append({"ended", error_});
  journal_.sync();
}
void Transfer::breakRoot(std::size_t root, const std::string& reason) {
  addFailed(roots_[root].source, reason);
  roots_[root].broken = true;
  journal_.append({"broken", std::to_string(root)});
}
void Transfer::refuse(const std::string& path, const std::string& reason) {
  refused_.emplace_back(path, reason);
  journal_.append({"refused", path, reason});
  addFailed(path, reason);
}
bool Transfer::unchanged(const Root& root) const {
  struct stat info{};
  return lstat(root.source.c_str(), &info) == 0 &&
         (root.inode == 0 || (static_cast<std::uint64_t>(info.st_dev) == root.device &&
                              static_cast<std::uint64_t>(info.st_ino) == root.inode));
}

void Transfer::finish() { journal_.remove(); }

void Transfer::setState(std::size_t item, ItemState state) {
  items_[item].state = state;
  journal_.append({state == ItemState::Done      ? "done"
                   : state == ItemState::Skipped ? "skipped"
                                                 : "failed",
                   std::to_string(item)});
}

void Transfer::addFailed(const std::string& path, const std::string& reason) {
  if (failed_.size() < kMostFailuresNamed) {
    journal_.append({"failure", path, reason});
  }
  noteFailed(path, reason);
}

void Transfer::noteFailed(const std::string& path, const std::string& reason) {
  if (failed_.size() < kMostFailuresNamed) {
    failed_.push_back(uriFromPath(path));
  }
  // The first reason stands for the rest.
  if (error_.empty()) {
    error_ = shownName(nameOf(path)) + ": " + reason;
  }
}

void Transfer::failItem(std::size_t root, std::size_t item, const std::string& reason) {
  const std::string& relative = items_[item].entry.relative;
  addFailed(relative.empty() ? roots_[root].source : join(roots_[root].source, relative), reason);
  setState(item, ItemState::Failed);
}

Transfer::Stop Transfer::fail(std::string message) {
  error_ = std::move(message);
  return Stop::Failed;
}

Transfer::Stop Transfer::fatal(std::size_t root, int error, TransferProgress& progress) {
  progress.cleaning = true;
  cleanRoot(root);
  addFailed(roots_[root].source, describe(error));
  error_ = describe(error);
  return Stop::Failed;
}

Transfer::Stop Transfer::stopped(const TransferControl& control, TransferProgress& progress) {
  return control.cancel.load() ? cancelAll(progress) : Stop::Paused;
}

Transfer::Stop Transfer::cancelAll(TransferProgress& progress) {
  progress.cleaning = true;
  cleanupPending_ = false;
  if (!cancelled_) {
    markCancelled();
    journal_.sync();
  }
  for (std::size_t r = 0; r < roots_.size(); ++r) {
    if (!roots_[r].published) {
      cleanRoot(r);
    }
  }
  return Stop::Cancelled;
}

void Transfer::cleanRoot(std::size_t root) {
  const Root& cleaned = roots_[root];
  if (cleaned.target.empty() || (cleaned.mode != Mode::Staged && cleaned.mode != Mode::Merge)) {
    return;
  }
  // Only while the storage that holds the staging is still there.
  const auto present = [&cleaned](const std::string& folder) {
    struct stat info{};
    return stat(folder.c_str(), &info) == 0 &&
           (cleaned.folderDevice == 0 ||
            static_cast<std::uint64_t>(info.st_dev) == cleaned.folderDevice ||
            cleaned.mode == Mode::Merge);
  };
  if (cleaned.mode == Mode::Staged) {
    const std::string folder = parentOf(cleaned.target);
    if (!present(folder)) {
      cleanupPending_ = true;
      return;
    }
    const std::string staging = join(folder, stagingName(root, true));
    struct stat info{};
    if (lstat(staging.c_str(), &info) == 0) {
      // Forgotten before it is removed: a removal cut short must never be
      // mistaken for a finished copy.
      if (cleaned.walked) {
        journal_.append({"reset", std::to_string(root)});
        journal_.sync();
        roots_[root].publishingInode = 0;
        for (std::size_t i = cleaned.first; i < cleaned.first + cleaned.count && i < items_.size();
             ++i) {
          items_[i].state = ItemState::Pending;
          items_[i].partial = 0;
        }
      }
      makeWritable(staging);
      TransferControl none;
      if (removeTree(staging, none, [] {}) != 0) {
        cleanupPending_ = true;
        return;
      }
    }
  }
  for (std::size_t i = cleaned.first; i < cleaned.first + cleaned.count && i < items_.size(); ++i) {
    const Item& item = items_[i];
    if (cleaned.mode != Mode::Merge || item.entry.kind == EntryKind::Folder ||
        item.state != ItemState::Pending || item.mapped.empty() ||
        !nameOf(item.mapped).starts_with(kStagingPrefix + text(id_) + "-")) {
      continue;
    }
    if (!present(parentOf(item.mapped))) {
      cleanupPending_ = true;
      return;
    }
    if (unlink(item.mapped.c_str()) != 0 && errno != ENOENT) {
      cleanupPending_ = true;
      return;
    }
  }
}

std::optional<std::string> Transfer::protectedPath(const std::string& path) const {
  // The home folder, and any folder that holds it, such as /home.
  if (path == "/" || isWithin(g_get_home_dir(), path) || isMountPoint(path)) {
    return shownName(nameOf(path).empty() ? "/" : nameOf(path)) + " can't be moved or deleted.";
  }
  return std::nullopt;
}

std::string Transfer::targetFolder(const Root& root) const {
  switch (request_.type) {
    case OperationType::Rename:
    case OperationType::Duplicate:
      return parentOf(root.source);
    case OperationType::Restore:
      return parentOf(root.target);
    default:
      return pathFromUri(request_.destination).value_or(std::string());
  }
}

std::optional<Transfer::Stop> Transfer::walk(std::size_t root, TransferControl& control,
                                             TransferProgress& progress) {
  if (roots_[root].walked) {
    return std::nullopt;
  }
  std::vector<TreeEntry> found;
  std::vector<std::string> unreadable;
  const int error = walkTree(roots_[root].source, control, found, unreadable);
  if (error == EINTR) {
    return stopped(control, progress);
  }
  if (error == EMLINK) {
    return fail("There are too many files to copy at once.");
  }
  if (found.empty()) {
    return std::nullopt;  // the caller reports it
  }
  for (const std::string& path : unreadable) {
    refuse(path, "The folder can't be read.");
  }
  Root& walked = roots_[root];
  walked.first = items_.size();
  walked.count = found.size();
  walked.walked = true;
  std::uint64_t bytes = 0;
  for (TreeEntry& entry : found) {
    bytes += entry.size;
    journal_.append({"item", std::to_string(items_.size()),
                     std::string(1, static_cast<char>(entry.kind)), text(entry.size),
                     text(entry.modifiedSeconds), text(entry.modifiedNanoseconds),
                     text(entry.device), text(entry.inode), std::to_string(entry.mode),
                     std::to_string(entry.links), entry.relative});
    Item item;
    item.entry = std::move(entry);
    items_.push_back(std::move(item));
  }
  journal_.append(
      {"range", std::to_string(root), std::to_string(walked.first), std::to_string(walked.count)});
  progress.bytesTotal += bytes;
  // It counted as one item until now.
  progress.itemsTotal += walked.count > 0 ? walked.count - 1 : 0;
  return std::nullopt;
}

std::optional<Transfer::Stop> Transfer::plan(TransferControl& control, TransferProgress& progress) {
  progress.preparing = true;
  journal_.append({"replan"});
  roots_.clear();
  items_.clear();
  refused_.clear();
  failed_.clear();
  const OperationType type = request_.type;
  std::optional<std::string> destination;
  if (type == OperationType::Copy || type == OperationType::Move) {
    const std::optional<std::string> path = pathFromUri(request_.destination);
    char resolved[PATH_MAX];
    struct stat info{};
    if (!path || !realpath(path->c_str(), resolved) || stat(resolved, &info) != 0 ||
        !S_ISDIR(info.st_mode)) {
      return fail("The destination folder no longer exists.");
    }
    destination = resolved;
    request_.destination = uriFromPath(*destination);
    journal_.append({"destination", request_.destination});
  }
  if (type == OperationType::Rename && !isValidName(request_.name)) {
    return fail("That name isn't allowed.");
  }

  for (const std::string& uri : request_.sources) {
    const std::optional<std::string> path = pathFromUri(uri);
    const std::optional<std::string> source =
        path ? resolvedParent(*path) : std::optional<std::string>();
    struct stat info{};
    if (!source || lstat(source->c_str(), &info) != 0) {
      if (path) {
        refuse(*path, describe(ENOENT));
      }
      continue;
    }
    if (type == OperationType::Move || type == OperationType::Rename ||
        type == OperationType::Trash || type == OperationType::Delete) {
      if (const std::optional<std::string> refused = protectedPath(*source)) {
        refuse(*source, *refused);
        continue;
      }
    }
    if (destination && S_ISDIR(info.st_mode) && isWithin(*destination, *source)) {
      return fail("A folder can't be copied or moved into itself.");
    }
    Root root{.source = *source, .target = {}};
    root.device = static_cast<std::uint64_t>(info.st_dev);
    root.inode = static_cast<std::uint64_t>(info.st_ino);
    std::string target;
    if (type == OperationType::Restore) {
      const std::optional<TrashedEntry> entry = trashedEntry(*source);
      if (!entry) {
        refuse(*source, "Where it was isn't recorded.");
        continue;
      }
      root.target = entry->original;
    }
    if (type == OperationType::Move && parentOf(*source) == *destination) {
      root.mode = Mode::Skip;  // already there
    }
    roots_.push_back(std::move(root));
  }

  std::uint64_t needed = 0;
  for (std::size_t r = 0; r < roots_.size(); ++r) {
    const Root& root = roots_[r];
    journal_.append({"root", std::to_string(r), root.source});
    journal_.append({"identity", std::to_string(r), text(root.device), text(root.inode)});
    if (!root.target.empty()) {
      journal_.append({"target", std::to_string(r), root.target});
    }
  }
  progress.itemsTotal = roots_.size();
  progress.bytesTotal = 0;
  for (std::size_t r = 0; r < roots_.size(); ++r) {
    const Root root = roots_[r];
    // A move within a filesystem renames, so what it holds is not listed.
    bool copies = type == OperationType::Copy || type == OperationType::Duplicate;
    if ((type == OperationType::Move || type == OperationType::Restore) &&
        root.mode != Mode::Skip) {
      struct stat source{};
      struct stat folder{};
      // The folder to restore into may have gone; its parent says where it was.
      const std::string into = targetFolder(root);
      if (lstat(root.source.c_str(), &source) == 0 &&
          (stat(into.c_str(), &folder) == 0 || stat(parentOf(into).c_str(), &folder) == 0)) {
        copies = source.st_dev != folder.st_dev;
      }
    }
    if (copies) {
      const std::uint64_t before = progress.bytesTotal;
      if (const std::optional<Stop> stop = walk(r, control, progress)) {
        return stop;
      }
      needed += progress.bytesTotal - before;
    }
  }
  if (needed > 0 && destination) {
    struct statvfs space{};
    if (statvfs(destination->c_str(), &space) == 0 &&
        static_cast<std::uint64_t>(space.f_bavail) * space.f_frsize < needed) {
      return fail(describe(ENOSPC));
    }
  }
  planned_ = true;
  journal_.append({"planned"});
  journal_.sync();
  return std::nullopt;
}

void Transfer::recordRoot(std::size_t root) {
  const Root& recorded = roots_[root];
  journal_.append({"mode", std::to_string(root), std::to_string(static_cast<int>(recorded.mode)),
                   recorded.target, recorded.replace ? "replace" : "-",
                   text(recorded.folderDevice)});
}

std::string Transfer::predictedTarget(const Root& root) const {
  if (request_.type == OperationType::Restore) {
    return root.target;
  }
  return join(targetFolder(root),
              request_.type == OperationType::Rename ? request_.name : nameOf(root.source));
}

bool Transfer::moreForeseen(std::size_t current, const std::string& asked,
                            TransferControl& control) const {
  if (request_.type == OperationType::Duplicate) {
    return false;  // always takes a free name
  }
  // What is in the way of below, which neither folder merges into nor is asked.
  const auto collides = [&asked](const TreeEntry& entry, const std::string& below) {
    const std::string destination = join(below, entry.relative);
    struct stat there{};
    return destination != asked && lstat(destination.c_str(), &there) == 0 &&
           !(entry.kind == EntryKind::Folder && S_ISDIR(there.st_mode));
  };
  for (std::size_t r = current; r < roots_.size(); ++r) {
    const Root& root = roots_[r];
    if (root.published || root.broken || root.mode == Mode::Skip) {
      continue;
    }
    const std::string target = root.mode == Mode::Merge ? root.target : predictedTarget(root);
    struct stat from{};
    struct stat there{};
    if (lstat(root.source.c_str(), &from) != 0 || lstat(target.c_str(), &there) != 0 ||
        (there.st_dev == from.st_dev && there.st_ino == from.st_ino)) {
      continue;
    }
    if (!S_ISDIR(from.st_mode) || !S_ISDIR(there.st_mode)) {
      if (target != asked) {
        return true;
      }
      continue;
    }
    if (r != current && target != asked) {
      return true;  // the folders themselves are asked about
    }
    if (root.walked) {
      for (std::size_t i = root.first + 1; i < root.first + root.count && i < items_.size(); ++i) {
        if (items_[i].state == ItemState::Pending && collides(items_[i].entry, target)) {
          return true;
        }
      }
      continue;
    }
    std::vector<TreeEntry> entries;
    std::vector<std::string> unreadable;
    walkTree(root.source, control, entries, unreadable);
    if (std::any_of(entries.begin(), entries.end(), [&](const TreeEntry& entry) {
          return !entry.relative.empty() && collides(entry, target);
        })) {
      return true;
    }
  }
  return false;
}

std::optional<ConflictChoice> Transfer::answer(std::size_t index, const std::string& source,
                                               const std::string& destination,
                                               const TreeEntry& entry, TransferControl& control) {
  struct stat existing{};
  lstat(destination.c_str(), &existing);
  Conflict conflict{.serial = asked_ + 1,
                    .source = uriFromPath(source),
                    .destination = uriFromPath(destination),
                    .name = shownName(nameOf(destination)),
                    .sourceIsFolder = entry.kind == EntryKind::Folder,
                    .destinationIsFolder = S_ISDIR(existing.st_mode),
                    .sourceBytes = entry.size,
                    .destinationBytes = static_cast<std::uint64_t>(existing.st_size),
                    .sourceModified = entry.modifiedSeconds,
                    .destinationModified = existing.st_mtim.tv_sec};
  conflict.replaceable = conflict.sourceIsFolder == conflict.destinationIsFolder &&
                         !isWithin(source, destination) && !isWithin(destination, source);
  // Two sources of the same name both survive: nothing this operation put there
  // is replaced by what follows. Folders merge, which asks about each file.
  const bool ours = !(conflict.sourceIsFolder && conflict.destinationIsFolder) &&
                    (std::any_of(roots_.begin(), roots_.end(),
                                 [&destination](const Root& root) {
                                   return root.published && root.mode != Mode::Merge &&
                                          isWithin(destination, root.target);
                                 }) ||
                     std::any_of(items_.begin(), items_.end(), [&destination](const Item& item) {
                       return item.state == ItemState::Done && item.mapped == destination;
                     }));
  if (ours) {
    return ConflictChoice::KeepBoth;
  }
  // A file replaces only what was there when the user was asked; folders merge,
  // which asks about each file.
  if (const auto found = decisions_.find(destination); found != decisions_.end()) {
    const Decision decision = found->second;
    decisions_.erase(found);
    const bool unchanged =
        conflict.destinationIsFolder || (decision.bytes == conflict.destinationBytes &&
                                         decision.modified == conflict.destinationModified);
    if (decision.choice != ConflictChoice::Replace || (conflict.canReplace() && unchanged)) {
      return decision.choice;
    }
  }
  // Replacing all files does not merge folders, nor merging all replace files.
  if (all_ && (*all_ != ConflictChoice::Replace ||
               (conflict.canReplace() && conflict.sourceIsFolder == allForFolders_))) {
    return all_;
  }
  const Root& root = roots_[index];
  conflict.others = request_.sources.size() > 1 || (root.mode == Mode::Merge && root.count > 2);
  conflict.more = moreForeseen(index, destination, control);
  // Stopped while it looked: asked when it goes on.
  if (control.stopRequested()) {
    return std::nullopt;
  }
  ++asked_;
  conflict_ = std::move(conflict);
  return std::nullopt;
}

std::optional<Transfer::Stop> Transfer::decideRoot(std::size_t index, TransferControl& control,
                                                   TransferProgress& progress) {
  const Root root = roots_[index];
  const std::string folder = targetFolder(root);
  if (request_.type == OperationType::Restore) {
    g_mkdir_with_parents(folder.c_str(), 0777);
  }
  const std::string name = request_.type == OperationType::Rename    ? request_.name
                           : request_.type == OperationType::Restore ? nameOf(root.target)
                                                                     : nameOf(root.source);
  struct stat source{};
  struct stat into{};
  if (lstat(root.source.c_str(), &source) != 0) {
    breakRoot(index, describe(errno));
    progress.itemsDone += 1;
    return std::nullopt;
  }
  if (folder.empty() || stat(folder.c_str(), &into) != 0) {
    return fail("The destination folder no longer exists.");
  }
  const bool isFolder = S_ISDIR(source.st_mode);
  const bool sameDevice = source.st_dev == into.st_dev;
  const bool moves = movesSource(request_.type);
  std::string target = join(folder, name);
  if (request_.type == OperationType::Duplicate) {
    target = join(folder, availableName(folder, name, isFolder));
  }
  Mode mode = moves && sameDevice ? Mode::Direct : Mode::Staged;
  bool replace = false;
  struct stat existing{};
  if (lstat(target.c_str(), &existing) == 0) {
    if (existing.st_dev == source.st_dev && existing.st_ino == source.st_ino) {
      if (request_.type == OperationType::Rename && name != nameOf(root.source)) {
        if (!sameName(name, nameOf(root.source)) || (!isFolder && source.st_nlink > 1)) {
          return fail("\u201C" + shownName(name) + "\u201D already exists.");
        }
        mode = Mode::Direct;
      } else if (moves) {
        mode = Mode::Skip;
      } else {
        target = join(folder, availableName(folder, name, isFolder));
      }
    } else if (request_.type == OperationType::Rename) {
      return fail("\u201C" + shownName(name) + "\u201D already exists.");
    } else {
      const TreeEntry entry{.relative = {},
                            .kind = isFolder ? EntryKind::Folder : EntryKind::File,
                            .size = isFolder ? 0 : static_cast<std::uint64_t>(source.st_size),
                            .modifiedSeconds = source.st_mtim.tv_sec};
      const std::optional<ConflictChoice> choice =
          answer(index, root.source, target, entry, control);
      if (!choice) {
        return conflict_ ? Stop::Conflict : stopped(control, progress);
      }
      switch (*choice) {
        case ConflictChoice::KeepBoth:
          target = join(folder, availableName(folder, name, isFolder));
          break;
        case ConflictChoice::Skip:
          mode = Mode::Skip;
          break;
        case ConflictChoice::Replace:
          if (isFolder && S_ISDIR(existing.st_mode)) {
            mode = Mode::Merge;
          } else {
            replace = true;
          }
          break;
      }
    }
  }
  Root& decided = roots_[index];
  decided.target = std::move(target);
  decided.mode = mode;
  decided.replace = replace;
  decided.folderDevice = static_cast<std::uint64_t>(into.st_dev);
  recordRoot(index);
  if (mode == Mode::Skip) {
    if (decided.walked) {
      for (std::size_t i = decided.first; i < decided.first + decided.count; ++i) {
        setState(i, ItemState::Skipped);
      }
      progress.itemsDone += decided.count;
    } else {
      progress.itemsDone += 1;
    }
  }
  return std::nullopt;
}

std::optional<Transfer::Stop> Transfer::directMove(std::size_t index, TransferProgress& progress) {
  const Root root = roots_[index];
  progress.setCurrent(shownName(nameOf(root.source)));
  struct stat from{};
  struct stat to{};
  const bool there = lstat(root.target.c_str(), &to) == 0;
  int error = 0;
  if (lstat(root.source.c_str(), &from) != 0) {
    // Renamed just before an interruption, if what is there is what was asked.
    const bool renamed = there && root.inode != 0 &&
                         static_cast<std::uint64_t>(to.st_dev) == root.device &&
                         static_cast<std::uint64_t>(to.st_ino) == root.inode;
    error = renamed ? 0 : ENOENT;
  } else if (request_.type == OperationType::Rename && there && from.st_ino == to.st_ino &&
             from.st_dev == to.st_dev) {
    // Only the case differs, which one rename would ignore.
    const std::string folder = parentOf(root.target);
    const std::string between =
        join(folder, availableName(folder, nameOf(root.source) + " (renaming)", false));
    error = renameTo(root.source, between, false);
    if (error == 0) {
      error = renameTo(between, root.target, false);
      if (error != 0) {
        renameTo(between, root.source, false);
      }
    }
  } else {
    error = renameTo(root.source, root.target, root.replace);
  }
  if (error == EXDEV) {
    roots_[index].mode = Mode::Staged;
    recordRoot(index);
    return std::nullopt;
  }
  if (error == EEXIST || error == ENOTEMPTY || error == EISDIR) {
    // Something arrived there meanwhile: ask again.
    roots_[index].mode = Mode::Undecided;
    return std::nullopt;
  }
  if (error != 0) {
    if (isFatal(error)) {
      return fatal(index, error, progress);
    }
    breakRoot(index, describe(error));
    progress.itemsDone += 1;
    return std::nullopt;
  }
  syncFolder(parentOf(root.target));
  syncFolder(parentOf(root.source));
  if (request_.type == OperationType::Restore) {
    const std::string trash = parentOf(parentOf(root.source));
    unlink(join(join(trash, "info"), nameOf(root.source) + ".trashinfo").c_str());
  }
  roots_[index].published = true;
  journal_.append({"published", std::to_string(index)});
  if (root.walked) {
    for (std::size_t i = root.first; i < root.first + root.count; ++i) {
      if (items_[i].state == ItemState::Pending) {
        setState(i, ItemState::Done);
        progress.bytesDone += items_[i].entry.size;
      }
    }
    progress.itemsDone += root.count;
  } else {
    progress.itemsDone += 1;
  }
  return std::nullopt;
}

std::optional<Transfer::Stop> Transfer::copyEntry(std::size_t root, std::size_t index,
                                                  const std::string& source,
                                                  const std::string& staging,
                                                  TransferControl& control,
                                                  TransferProgress& progress) {
  const TreeEntry entry = items_[index].entry;
  progress.setCurrent(shownName(nameOf(source)));
  switch (entry.kind) {
    case EntryKind::Folder:
      if (mkdir(staging.c_str(), S_IRWXU) != 0 && errno != EEXIST) {
        if (isFatal(errno)) {
          return fatal(root, errno, progress);
        }
        failItem(root, index, describe(errno));
      }
      return std::nullopt;
    case EntryKind::Link: {
      std::string target(PATH_MAX, '\0');
      const ssize_t length = readlink(source.c_str(), target.data(), target.size());
      if (length < 0) {
        failItem(root, index, describe(errno));
        return std::nullopt;
      }
      target.resize(static_cast<std::size_t>(length));
      unlink(staging.c_str());
      if (symlink(target.c_str(), staging.c_str()) != 0) {
        const int error = errno;
        if (isFatal(error)) {
          return fatal(root, error, progress);
        }
        failItem(root, index, error == EPERM ? "The storage can't hold links." : describe(error));
        return std::nullopt;
      }
      setTimes(staging, entry);
      return std::nullopt;
    }
    case EntryKind::Other:
      failItem(root, index, "Devices, pipes and sockets aren't copied.");
      return std::nullopt;
    case EntryKind::File:
      break;
  }

  const auto linked = std::make_pair(entry.device, entry.inode);
  if (entry.links > 1) {
    if (const auto found = links_.find(linked); found != links_.end()) {
      unlink(staging.c_str());
      if (link(found->second.c_str(), staging.c_str()) == 0) {
        progress.bytesDone += entry.size;
        return std::nullopt;
      }
    }
  }
  SourceState state{.device = entry.device,
                    .inode = entry.inode,
                    .size = entry.size,
                    .modifiedSeconds = entry.modifiedSeconds,
                    .modifiedNanoseconds = entry.modifiedNanoseconds};
  std::uint64_t offset = items_[index].partial;
  struct stat partial{};
  if (offset > 0 && (lstat(staging.c_str(), &partial) != 0 ||
                     static_cast<std::uint64_t>(partial.st_size) < offset)) {
    progress.bytesDone -= std::min<std::uint64_t>(progress.bytesDone, offset);
    offset = 0;
  }
  for (int attempt = 0; attempt < 2; ++attempt) {
    const CopyResult result = copyFile(source, state, staging, offset, control, progress);
    switch (result.stop) {
      case CopyStop::Done:
        items_[index].partial = 0;
        if (entry.links > 1) {
          links_[linked] = staging;
        }
        return std::nullopt;
      case CopyStop::Paused:
        items_[index].partial = result.offset;
        journal_.append({"partial", std::to_string(index), text(result.offset)});
        journal_.sync();
        return Stop::Paused;
      case CopyStop::Cancelled:
        return cancelAll(progress);
      case CopyStop::Changed: {
        // It is copied anew, as it is now.
        progress.bytesDone -= std::min<std::uint64_t>(progress.bytesDone, result.offset);
        offset = 0;
        items_[index].partial = 0;
        SourceState now;
        if (!sourceState(source, now)) {
          unlink(staging.c_str());
          failItem(root, index, describe(ENOENT));
          return std::nullopt;
        }
        progress.bytesTotal += now.size;
        progress.bytesTotal -= std::min<std::uint64_t>(progress.bytesTotal, state.size);
        state = now;
        TreeEntry& planned = items_[index].entry;
        planned.device = now.device;
        planned.inode = now.inode;
        planned.size = now.size;
        planned.modifiedSeconds = now.modifiedSeconds;
        planned.modifiedNanoseconds = now.modifiedNanoseconds;
        break;
      }
      case CopyStop::Failed:
        if (isFatal(result.error)) {
          return fatal(root, result.error, progress);
        }
        unlink(staging.c_str());
        failItem(root, index, describe(result.error));
        return std::nullopt;
    }
  }
  unlink(staging.c_str());
  failItem(root, index, "It kept changing while it was copied.");
  return std::nullopt;
}

std::optional<Transfer::Stop> Transfer::staged(std::size_t index, TransferControl& control,
                                               TransferProgress& progress) {
  if (const std::optional<Stop> stop = walk(index, control, progress)) {
    return stop;
  }
  if (!roots_[index].walked) {
    breakRoot(index, "It can't be read.");
    return std::nullopt;
  }
  const Root root = roots_[index];
  const std::size_t top = root.first;
  const bool folder = items_[top].entry.kind == EntryKind::Folder;
  const std::string targetParent = parentOf(root.target);
  const std::string staging = join(targetParent, stagingName(index, true));
  if (!onDecidedStorage(root)) {
    breakRoot(index, "The destination's storage isn't there.");
    return std::nullopt;
  }
  struct stat named{};
  if (root.publishingInode != 0 && lstat(staging.c_str(), &named) != 0 &&
      lstat(root.target.c_str(), &named) == 0 &&
      static_cast<std::uint64_t>(named.st_ino) == root.publishingInode) {
    // Given its name just before an interruption.
    published(index);
    progress.itemsDone += 1;
    return std::nullopt;
  }

  if (folder) {
    struct stat present{};
    if (lstat(staging.c_str(), &present) != 0) {
      // Removed by another program while the operation waited: copy it all anew.
      journal_.append({"reset", std::to_string(index)});
      for (std::size_t i = top; i < top + root.count; ++i) {
        if (items_[i].state == ItemState::Done) {
          progress.itemsDone -= std::min<std::uint64_t>(progress.itemsDone, 1);
          progress.bytesDone -= std::min<std::uint64_t>(progress.bytesDone, items_[i].entry.size);
        }
        items_[i].state = ItemState::Pending;
        items_[i].partial = 0;
      }
    }
    if (mkdir(staging.c_str(), S_IRWXU) != 0 && errno != EEXIST) {
      return fatal(index, errno, progress);
    }
    for (std::size_t i = top + 1; i < top + root.count; ++i) {
      const std::string relative = items_[i].entry.relative;
      if (items_[i].state == ItemState::Done && items_[i].entry.kind == EntryKind::File &&
          !holds(join(staging, relative), items_[i].entry.size)) {
        // Lost, as when a storage was pulled out: copied again.
        items_[i].state = ItemState::Pending;
        items_[i].partial = 0;
        progress.itemsDone -= std::min<std::uint64_t>(progress.itemsDone, 1);
        progress.bytesDone -= std::min<std::uint64_t>(progress.bytesDone, items_[i].entry.size);
      }
      if (items_[i].state != ItemState::Pending) {
        continue;
      }
      if (control.stopRequested()) {
        return stopped(control, progress);
      }
      if (const std::optional<Stop> stop = copyEntry(index, i, join(root.source, relative),
                                                     join(staging, relative), control, progress)) {
        return stop;
      }
      // Recorded as done only once it is on the storage.
      if (items_[i].state != ItemState::Failed && items_[i].entry.kind == EntryKind::File &&
          !syncFile(join(staging, relative))) {
        return fatal(index, errno, progress);
      }
      if (items_[i].state != ItemState::Failed) {
        setState(i, ItemState::Done);
        progress.itemsDone += 1;
      }
    }
    // Folders get their modes and times once their contents are in, deepest
    // first.
    for (std::size_t i = top + root.count; i-- > top;) {
      const TreeEntry& entry = items_[i].entry;
      if (entry.kind == EntryKind::Folder) {
        const std::string path = entry.relative.empty() ? staging : join(staging, entry.relative);
        chmod(path.c_str(), entry.mode & 0777);
        setTimes(path, entry);
      }
    }
  } else if (items_[top].state == ItemState::Pending) {
    if (control.stopRequested()) {
      return stopped(control, progress);
    }
    if (const std::optional<Stop> stop =
            copyEntry(index, top, root.source, staging, control, progress)) {
      return stop;
    }
    if (items_[top].state == ItemState::Failed) {
      unlink(staging.c_str());
      roots_[index].broken = true;
      return std::nullopt;
    }
  }

  // Everything is on the storage before it is given its name.
  if (folder) {
    const foundation::UniqueFd fd(::open(targetParent.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
    if (!fd || syncfs(fd.get()) != 0) {
      return fatal(index, errno, progress);
    }
  } else if (entryIsFile(items_[top].entry) && !syncFile(staging)) {
    return fatal(index, errno, progress);
  }
  std::string target = root.target;
  struct stat staged{};
  if (lstat(staging.c_str(), &staged) != 0) {
    return fatal(index, errno, progress);
  }
  const auto publishing = [this, index, &staged](const std::string& name) {
    journal_.append({"publishing", std::to_string(index),
                     text(static_cast<std::uint64_t>(staged.st_ino)), name});
    journal_.sync();
  };
  publishing(target);
  int error = renameTo(staging, target, root.replace);
  if (error == EEXIST || error == ENOTEMPTY) {
    target = join(targetParent, availableName(targetParent, nameOf(target), folder));
    publishing(target);
    error = renameTo(staging, target, false);
  }
  if (error != 0) {
    return fatal(index, error, progress);
  }
  syncFolder(targetParent);
  roots_[index].target = target;
  recordRoot(index);
  published(index);
  progress.itemsDone += 1;
  return std::nullopt;
}

std::optional<Transfer::Stop> Transfer::merge(std::size_t index, TransferControl& control,
                                              TransferProgress& progress) {
  if (const std::optional<Stop> stop = walk(index, control, progress)) {
    return stop;
  }
  if (!roots_[index].walked) {
    breakRoot(index, "It can't be read.");
    return std::nullopt;
  }
  const Root root = roots_[index];
  if (!onDecidedStorage(root)) {
    breakRoot(index, "The destination's storage isn't there.");
    return std::nullopt;
  }
  std::map<std::string, std::string> folders = {{std::string(), root.target}};
  for (std::size_t i = root.first; i < root.first + root.count; ++i) {
    const Item& item = items_[i];
    if (item.entry.kind == EntryKind::Folder && item.state == ItemState::Done &&
        !item.mapped.empty()) {
      folders[item.entry.relative] = item.mapped;
    }
  }
  std::set<std::string> broken;
  for (std::size_t i = root.first; i < root.first + root.count; ++i) {
    if (items_[i].entry.kind == EntryKind::Folder && items_[i].state == ItemState::Failed) {
      broken.insert(items_[i].entry.relative);
    }
  }
  struct stat source{};
  struct stat into{};
  const bool renames = movesSource(request_.type) && lstat(root.source.c_str(), &source) == 0 &&
                       stat(root.target.c_str(), &into) == 0 && source.st_dev == into.st_dev;

  for (std::size_t i = root.first + 1; i < root.first + root.count; ++i) {
    const TreeEntry entry = items_[i].entry;
    const std::size_t slash = entry.relative.rfind('/');
    const std::string above =
        slash == std::string::npos ? std::string() : entry.relative.substr(0, slash);
    const auto parent = folders.find(above);
    if (parent == folders.end()) {
      if (items_[i].state == ItemState::Pending) {
        if (broken.contains(above)) {
          if (entry.kind == EntryKind::Folder) {
            broken.insert(entry.relative);
          }
          failItem(index, i, "Its folder couldn't be made.");
        } else {
          setState(i, ItemState::Skipped);
        }
        progress.itemsDone += 1;
      }
      continue;
    }
    if (items_[i].state != ItemState::Pending) {
      continue;
    }
    if (control.stopRequested()) {
      return stopped(control, progress);
    }
    const std::string from = join(root.source, entry.relative);
    std::string destination = join(parent->second, nameOf(entry.relative));
    struct stat existing{};
    bool exists = lstat(destination.c_str(), &existing) == 0;

    if (entry.kind == EntryKind::Folder) {
      if (exists && !S_ISDIR(existing.st_mode)) {
        const std::optional<ConflictChoice> choice =
            answer(index, from, destination, entry, control);
        if (!choice) {
          return conflict_ ? Stop::Conflict : stopped(control, progress);
        }
        if (*choice != ConflictChoice::KeepBoth) {
          setState(i, ItemState::Skipped);
          progress.itemsDone += 1;
          continue;
        }
        destination =
            join(parent->second, availableName(parent->second, nameOf(destination), true));
        exists = false;
      }
      if (!exists && mkdir(destination.c_str(), (entry.mode & 0777) | S_IRWXU) != 0 &&
          errno != EEXIST) {
        if (isFatal(errno)) {
          return fatal(index, errno, progress);
        }
        failItem(index, i, describe(errno));
        broken.insert(entry.relative);
        progress.itemsDone += 1;
        continue;
      }
      folders[entry.relative] = destination;
      items_[i].mapped = destination;
      journal_.append({"mapped", std::to_string(i), destination});
      setState(i, ItemState::Done);
      progress.itemsDone += 1;
      continue;
    }

    bool replace = false;
    if (exists) {
      if (existing.st_dev == entry.device && existing.st_ino == entry.inode) {
        setState(i, ItemState::Skipped);
        progress.itemsDone += 1;
        continue;
      }
      const std::optional<ConflictChoice> choice = answer(index, from, destination, entry, control);
      if (!choice) {
        return conflict_ ? Stop::Conflict : stopped(control, progress);
      }
      if (*choice == ConflictChoice::Skip) {
        if (!items_[i].mapped.empty()) {
          unlink(items_[i].mapped.c_str());
        }
        setState(i, ItemState::Skipped);
        progress.itemsDone += 1;
        progress.bytesDone += entry.size;
        continue;
      }
      if (*choice == ConflictChoice::KeepBoth) {
        destination =
            join(parent->second, availableName(parent->second, nameOf(destination), false));
      } else {
        replace = true;
      }
    }
    if (renames) {
      const int error = renameTo(from, destination, replace);
      if (error == 0) {
        placed(i, destination);
        progress.itemsDone += 1;
        progress.bytesDone += entry.size;
        continue;
      }
      if (error != EXDEV) {
        if (isFatal(error)) {
          return fatal(index, error, progress);
        }
        failItem(index, i, describe(error));
        progress.itemsDone += 1;
        continue;
      }
    }
    const std::string staging = join(parentOf(destination), stagingName(i, false));
    items_[i].mapped = staging;
    journal_.append({"staging", std::to_string(i), staging});
    if (const std::optional<Stop> stop = copyEntry(index, i, from, staging, control, progress)) {
      return stop;
    }
    if (items_[i].state == ItemState::Failed) {
      progress.itemsDone += 1;
      continue;
    }
    if (entry.kind == EntryKind::File && !syncFile(staging)) {
      const int reason = errno;
      unlink(staging.c_str());
      if (isFatal(reason)) {
        return fatal(index, reason, progress);
      }
      failItem(index, i, describe(reason));
      progress.itemsDone += 1;
      continue;
    }
    int error = renameTo(staging, destination, replace);
    if (error == EEXIST) {
      destination = join(parentOf(destination),
                         availableName(parentOf(destination), nameOf(destination), false));
      error = renameTo(staging, destination, false);
    }
    if (error != 0) {
      unlink(staging.c_str());
      if (isFatal(error)) {
        return fatal(index, error, progress);
      }
      failItem(index, i, describe(error));
    } else {
      placed(i, destination);
    }
    progress.itemsDone += 1;
  }

  syncFolder(root.target);
  if (items_[root.first].state == ItemState::Pending) {
    items_[root.first].mapped = root.target;
    setState(root.first, ItemState::Done);
    progress.itemsDone += 1;
  }
  roots_[index].published = true;
  journal_.append({"published", std::to_string(index)});
  return std::nullopt;
}

bool Transfer::onDecidedStorage(const Root& root) const {
  struct stat info{};
  return stat(parentOf(root.target).c_str(), &info) == 0 &&
         (root.folderDevice == 0 || static_cast<std::uint64_t>(info.st_dev) == root.folderDevice);
}

void Transfer::published(std::size_t index) {
  roots_[index].published = true;
  journal_.append({"published", std::to_string(index)});
  const std::size_t top = roots_[index].first;
  if (top < items_.size() && items_[top].state == ItemState::Pending) {
    setState(top, ItemState::Done);
  }
}

void Transfer::placed(std::size_t item, const std::string& destination) {
  items_[item].mapped = destination;
  journal_.append({"mapped", std::to_string(item), destination});
  setState(item, ItemState::Done);
}

bool Transfer::awaitsRemoval(const Root& root) const {
  return movesSource(request_.type) && root.published && !root.removed && root.walked &&
         (root.mode == Mode::Staged || root.mode == Mode::Merge) &&
         std::none_of(items_.begin() + static_cast<std::ptrdiff_t>(root.first),
                      items_.begin() + static_cast<std::ptrdiff_t>(root.first + root.count),
                      [](const Item& item) { return item.state == ItemState::Failed; });
}

void Transfer::removeSource(std::size_t index) {
  const Root root = roots_[index];
  bool removed = true;
  const auto kept = [this, &removed](const std::string& path, const std::string& reason) {
    removed = false;
    addFailed(path, reason);
  };
  // Nothing goes until its copy, and the record of it, survive a loss of power.
  if (!onDecidedStorage(root) || !syncStorage(parentOf(root.target))) {
    addFailed(root.source, "The copy couldn't be written safely, so the original was kept.");
    return;
  }
  journal_.sync();
  // What was skipped stays, and so do the folders around it.
  const bool skipped =
      std::any_of(items_.begin() + static_cast<std::ptrdiff_t>(root.first),
                  items_.begin() + static_cast<std::ptrdiff_t>(root.first + root.count),
                  [](const Item& item) { return item.state == ItemState::Skipped; });
  // Deepest first, and only what was copied and is unchanged since.
  for (std::size_t i = root.first + root.count; i-- > root.first;) {
    const TreeEntry& entry = items_[i].entry;
    if (items_[i].state != ItemState::Done) {
      continue;
    }
    const std::string path =
        entry.relative.empty() ? root.source : join(root.source, entry.relative);
    if (entry.kind == EntryKind::Folder) {
      if (rmdir(path.c_str()) != 0 && errno == ENOTEMPTY && entry.relative.empty() && !skipped) {
        kept(path, "Some items stayed in the original folder.");
      }
      continue;
    }
    if (entry.kind == EntryKind::File) {
      SourceState now;
      if (!sourceState(path, now)) {
        continue;  // already gone
      }
      if (now.size != entry.size || now.modifiedSeconds != entry.modifiedSeconds ||
          now.modifiedNanoseconds != entry.modifiedNanoseconds || now.inode != entry.inode) {
        kept(path, "It changed after it was copied, so the original was kept.");
        continue;
      }
    }
    if (entry.kind == EntryKind::Link) {
      struct stat now{};
      if (lstat(path.c_str(), &now) != 0) {
        continue;
      }
      if (static_cast<std::uint64_t>(now.st_ino) != entry.inode || !S_ISLNK(now.st_mode)) {
        kept(path, "It changed after it was copied, so the original was kept.");
        continue;
      }
    }
    // Where the copy is: beside the others, or wherever a merge put it.
    const std::string copy = root.mode == Mode::Merge ? items_[i].mapped
                             : entry.relative.empty() ? root.target
                                                      : join(root.target, entry.relative);
    if (entry.kind == EntryKind::File && !holds(copy, entry.size)) {
      kept(path, "Its copy isn't there, so the original was kept.");
      continue;
    }
    if (unlink(path.c_str()) != 0 && errno != ENOENT) {
      kept(path, describe(errno));
    }
  }
  if (request_.type == OperationType::Restore) {
    struct stat left{};
    if (lstat(root.source.c_str(), &left) != 0) {
      const std::string trash = parentOf(parentOf(root.source));
      unlink(join(join(trash, "info"), nameOf(root.source) + ".trashinfo").c_str());
    }
  }
  syncFolder(parentOf(root.source));
  if (removed) {
    roots_[index].removed = true;
    journal_.append({"removed", std::to_string(index)});
  }
}

Transfer::Stop Transfer::runDelete(TransferControl& control, TransferProgress& progress) {
  std::uint64_t total = progress.itemsDone;
  for (const Root& root : roots_) {
    if (!root.published && !root.broken) {
      std::vector<TreeEntry> entries;
      std::vector<std::string> unreadable;
      if (walkTree(root.source, control, entries, unreadable) == EINTR) {
        return stopped(control, progress);
      }
      total += entries.size();
    }
  }
  progress.itemsTotal = total;
  progress.preparing = false;
  for (std::size_t r = 0; r < roots_.size(); ++r) {
    const Root root = roots_[r];
    if (root.published || root.broken) {
      continue;
    }
    if (control.stopRequested()) {
      // What was deleted stays deleted.
      return control.cancel.load() ? Stop::Cancelled : Stop::Paused;
    }
    if (!unchanged(root)) {
      breakRoot(r, "It changed since you asked, so it was kept.");
      continue;
    }
    progress.setCurrent(shownName(nameOf(root.source)));
    const int error = removeTree(root.source, control, [&progress] { progress.itemsDone += 1; });
    if (error == EINTR) {
      return control.cancel.load() ? Stop::Cancelled : Stop::Paused;
    }
    if (error != 0) {
      breakRoot(r, error == EBUSY ? "A storage is mounted inside." : describe(error));
      continue;
    }
    if (request_.type == OperationType::EmptyTrash) {
      const std::string trash = parentOf(parentOf(root.source));
      unlink(join(join(trash, "info"), nameOf(root.source) + ".trashinfo").c_str());
    } else {
      const std::string files = parentOf(root.source);
      if (nameOf(files) == "files") {
        // A trashed item deleted for good takes its record with it.
        const std::string trash = parentOf(files);
        unlink(join(join(trash, "info"), nameOf(root.source) + ".trashinfo").c_str());
      }
    }
    roots_[r].published = true;
    journal_.append({"published", std::to_string(r)});
  }
  return failed_.empty() ? Stop::Done : Stop::Failed;
}

Transfer::Stop Transfer::runTrash(TransferControl& control, TransferProgress& progress) {
  progress.preparing = false;
  // Only these may be offered for deletion instead.
  std::vector<std::string> untrashable;
  for (std::size_t r = 0; r < roots_.size(); ++r) {
    const Root root = roots_[r];
    if (root.published || root.broken) {
      continue;
    }
    if (control.stopRequested()) {
      return control.cancel.load() ? Stop::Cancelled : Stop::Paused;
    }
    if (!unchanged(root)) {
      breakRoot(r, "It changed since you asked, so it was kept.");
      continue;
    }
    progress.setCurrent(shownName(nameOf(root.source)));
    const foundation::GObjectPtr<GFile> file(g_file_new_for_path(root.source.c_str()));
    GError* error = nullptr;
    if (!g_file_trash(file.get(), nullptr, &error)) {
      const foundation::GErrorPtr reason(error);
      if (g_error_matches(error, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED)) {
        untrashable.push_back(uriFromPath(root.source));
        breakRoot(r, "This storage has no Trash.");
      } else {
        breakRoot(r, reason->message);
      }
      continue;
    }
    roots_[r].published = true;
    journal_.append({"published", std::to_string(r)});
    progress.itemsDone += 1;
  }
  if (!untrashable.empty()) {
    noTrash_ = true;
    failed_ = std::move(untrashable);
  }
  return failed_.empty() ? Stop::Done : Stop::Failed;
}

Transfer::Stop Transfer::runCreate() {
  const std::optional<std::string> folder = pathFromUri(request_.destination);
  if (!folder || !isValidName(request_.name)) {
    return fail("That name isn't allowed.");
  }
  const std::string path = join(*folder, request_.name);
  bool made = false;
  if (request_.type == OperationType::CreateFolder) {
    made = mkdir(path.c_str(), 0777) == 0;
  } else {
    const foundation::UniqueFd file(
        ::open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0666));
    made = static_cast<bool>(file);
  }
  if (!made) {
    return fail(errno == EEXIST ? "\u201C" + shownName(request_.name) + "\u201D already exists."
                                : describe(errno));
  }
  return Stop::Done;
}

Transfer::Stop Transfer::run(TransferControl& control, TransferProgress& progress) {
  progress.cleaning = false;
  if (control.cancel.load()) {
    return cancelAll(progress);
  }
  if (request_.type == OperationType::CreateFolder || request_.type == OperationType::CreateFile) {
    return runCreate();
  }
  if (!planned_) {
    if (const std::optional<Stop> stop = plan(control, progress)) {
      return *stop;
    }
  } else {
    // How far it came before.
    std::uint64_t items = 0;
    std::uint64_t itemsDone = 0;
    std::uint64_t bytes = 0;
    std::uint64_t bytesDone = 0;
    for (const Root& root : roots_) {
      if (!root.walked) {
        items += 1;
        itemsDone += root.published ? 1U : 0U;
        continue;
      }
      items += root.count;
      for (std::size_t i = root.first; i < root.first + root.count && i < items_.size(); ++i) {
        const Item& item = items_[i];
        bytes += item.entry.size;
        if (item.state != ItemState::Pending) {
          itemsDone += 1;
          bytesDone += item.entry.size;
        } else {
          bytesDone += item.partial;
        }
      }
    }
    progress.itemsTotal = items;
    progress.itemsDone = itemsDone;
    progress.bytesTotal = bytes;
    progress.bytesDone = bytesDone;
  }
  progress.preparing = false;
  switch (request_.type) {
    case OperationType::Delete:
    case OperationType::EmptyTrash:
      return runDelete(control, progress);
    case OperationType::Trash:
      return runTrash(control, progress);
    default:
      break;
  }
  for (std::size_t r = 0; r < roots_.size(); ++r) {
    while (!roots_[r].published && roots_[r].mode != Mode::Skip && !roots_[r].broken) {
      if (control.stopRequested()) {
        return stopped(control, progress);
      }
      if (roots_[r].mode == Mode::Undecided) {
        if (const std::optional<Stop> stop = decideRoot(r, control, progress)) {
          return *stop;
        }
        continue;
      }
      std::optional<Stop> stop;
      if (roots_[r].mode == Mode::Direct) {
        stop = directMove(r, progress);
        if (!stop && !roots_[r].published) {
          continue;  // the mode changed
        }
      } else if (roots_[r].mode == Mode::Staged) {
        stop = staged(r, control, progress);
      } else {
        stop = merge(r, control, progress);
      }
      if (stop) {
        return *stop;
      }
      break;
    }
    if (awaitsRemoval(roots_[r])) {
      removeSource(r);
    }
  }
  if (!failed_.empty()) {
    if (failed_.size() > 1) {
      error_ = std::to_string(failed_.size()) + " items couldn't be done. " + error_;
    }
    return Stop::Failed;
  }
  return Stop::Done;
}

}  // namespace veyrune::services
