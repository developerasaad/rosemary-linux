// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause

#include "Services/Storage/Scheduler.h"

#include <dirent.h>
#include <glib.h>
#include <sys/stat.h>

#include <algorithm>
#include <memory>
#include <utility>

#include "Services/Storage/Paths.h"
#include "Services/Storage/Trash.h"

namespace veyrune::services {
namespace {

constexpr auto kTick = std::chrono::milliseconds(500);
constexpr std::size_t kFinishedKept = 32;
constexpr const char* kSuffix = ".journal";

struct CloseDirectory {
  void operator()(DIR* directory) const { closedir(directory); }
};

// The device of the nearest folder that exists, for a place to be written.
std::uint64_t storageOf(const OperationRequest& request) {
  std::string path = pathFromUri(request.destination).value_or(std::string());
  if (path.empty() && !request.sources.empty()) {
    path = parentOf(pathFromUri(request.sources.front()).value_or("/"));
  }
  struct stat info{};
  while (!path.empty() && stat(path.c_str(), &info) != 0 && path != "/") {
    path = parentOf(path);
  }
  return static_cast<std::uint64_t>(info.st_dev);
}

OperationInfo describe(std::uint64_t id, const OperationRequest& request) {
  OperationInfo info;
  info.id = id;
  info.type = request.type;
  info.sourceCount = static_cast<std::uint32_t>(request.sources.size());
  info.sources.assign(request.sources.begin(),
                      request.sources.begin() + static_cast<std::ptrdiff_t>(std::min(
                                                    request.sources.size(), kListedSources)));
  info.destination = request.destination;
  info.fromClipboard = request.fromClipboard;
  if (!request.sources.empty()) {
    info.label = shownName(nameOf(pathFromUri(request.sources.front()).value_or(std::string())));
  } else {
    info.label = shownName(request.name);
  }
  return info;
}

}  // namespace

Scheduler::Scheduler(foundation::MainLoop& loop, std::string journals,
                     std::function<void()> changed)
    : loop_(loop),
      journals_(std::move(journals)),
      changed_(std::move(changed)),
      // Ids name staging files, so a new run never repeats an old one's.
      nextId_(static_cast<std::uint64_t>(g_get_real_time() / 1000)) {
  g_mkdir_with_parents(journals_.c_str(), S_IRWXU);
}

Scheduler::~Scheduler() {
  alive_.reset();
  for (auto& [id, operation] : operations_) {
    if (operation->running) {
      operation->control->pause = true;
    }
  }
  operations_.clear();  // joins the workers
}

void Scheduler::recover() {
  std::vector<std::string> records;
  const std::unique_ptr<DIR, CloseDirectory> directory(opendir(journals_.c_str()));
  if (directory) {
    while (const dirent* entry = readdir(directory.get())) {
      const std::string name = entry->d_name;
      if (name.ends_with(kSuffix)) {
        records.push_back(join(journals_, name));
      }
    }
  }
  std::sort(records.begin(), records.end());
  for (const std::string& record : records) {
    std::unique_ptr<Transfer> transfer = Transfer::recover(record);
    if (!transfer) {
      // Kept: it may describe staging that someone can still find by it.
      g_warning("storage: cannot understand %s", record.c_str());
      continue;
    }
    nextId_ = std::max(nextId_, transfer->id() + 1);
    if (transfer->cancelled()) {
      add(std::move(transfer), OperationState::Cancelling, {});
    } else if (transfer->endedInFailure()) {
      const std::string error = transfer->error();
      add(std::move(transfer), OperationState::Failed, error);
    } else {
      add(std::move(transfer), OperationState::Paused, "It was interrupted.");
    }
  }
  schedule();
}

void Scheduler::add(std::unique_ptr<Transfer> transfer, OperationState state,
                    const std::string& error) {
  auto operation = std::make_unique<Operation>();
  const std::uint64_t id = transfer->id();
  operation->info = describe(id, transfer->request());
  operation->info.state = state;
  operation->info.error = error;
  operation->use = transfer->use();
  operation->storage = storageOf(transfer->request());
  if (state == OperationState::Cancelling) {
    operation->control->cancel = true;
    operation->cleanupDue = true;
  }
  operation->transfer = std::move(transfer);
  operations_[id] = std::move(operation);
}

void Scheduler::setState(Operation& operation, OperationState state) {
  if (operation.info.state != state && !mayChange(operation.info.state, state)) {
    g_warning("storage: operation from %s to %s",
              std::string(toString(operation.info.state)).c_str(),
              std::string(toString(state)).c_str());
  }
  operation.info.state = state;
}

foundation::Result<std::uint64_t> Scheduler::start(OperationRequest request) {
  if (operations_.size() >= kMostOperations) {
    prune();
    if (operations_.size() >= kMostOperations) {
      return foundation::Error{"storage", "Too many operations are waiting."};
    }
  }
  const bool creates =
      request.type == OperationType::CreateFolder || request.type == OperationType::CreateFile;
  if (request.sources.empty() && !creates && request.type != OperationType::EmptyTrash) {
    return foundation::Error{"storage", "Nothing was chosen."};
  }
  for (const std::string& source : request.sources) {
    if (!pathFromUri(source)) {
      return foundation::Error{"storage", "Only local files can be managed."};
    }
  }
  const bool into =
      creates || request.type == OperationType::Copy || request.type == OperationType::Move;
  if (into && !pathFromUri(request.destination)) {
    return foundation::Error{"storage", "The destination isn't a local folder."};
  }
  if ((creates || request.type == OperationType::Rename) && !isValidName(request.name)) {
    return foundation::Error{"storage", "That name isn't allowed."};
  }
  if (request.type == OperationType::EmptyTrash) {
    // What is in Trash now, and nothing put there later.
    request.sources.clear();
    for (const TrashedEntry& entry : listTrash()) {
      request.sources.push_back(uriFromPath(entry.file));
    }
  }
  const std::uint64_t id = nextId_++;
  auto transfer = std::make_unique<Transfer>(id, std::move(request),
                                             join(journals_, std::to_string(id) + kSuffix));
  add(std::move(transfer), OperationState::Queued, {});
  prune();
  schedule();
  notify();
  return id;
}

void Scheduler::schedule() {
  std::size_t transfers = 0;
  std::size_t quick = 0;
  std::map<std::uint64_t, std::size_t> storages;
  std::vector<const PathUse*> held;
  for (const auto& [id, operation] : operations_) {
    if (operation->running) {
      if (isTransfer(operation->info.type)) {
        ++transfers;
        ++storages[operation->storage];
      } else {
        ++quick;
      }
      held.push_back(&operation->use);
    }
  }
  for (auto& [id, operation] : operations_) {
    const bool waiting = !operation->running &&
                         (operation->info.state == OperationState::Queued || operation->cleanupDue);
    if (!waiting) {
      continue;
    }
    const bool transfer = isTransfer(operation->info.type);
    const bool room =
        transfer ? transfers < kTransferWorkers && storages[operation->storage] < kPerStorage
                 : quick < kQuickWorkers;
    // Cleaning up touches only its own staging files.
    const bool free = operation->cleanupDue ||
                      std::none_of(held.begin(), held.end(), [&operation](const PathUse* other) {
                        return operation->use.conflictsWith(*other);
                      });
    if (room && free) {
      if (transfer) {
        ++transfers;
        ++storages[operation->storage];
      } else {
        ++quick;
      }
      launch(id, *operation);
    }
    // Later operations on the same files wait behind this one either way.
    held.push_back(&operation->use);
  }
}

void Scheduler::launch(std::uint64_t id, Operation& operation) {
  operation.running = true;
  if (!operation.cleanupDue) {
    setState(operation, OperationState::Running);
    operation.info.error.clear();
  }
  operation.sampledBytes = operation.progress->bytesDone;
  operation.sampledAt = std::chrono::steady_clock::now();
  operation.speed = 0;
  Transfer* transfer = operation.transfer.get();
  TransferControl* control = operation.control.get();
  TransferProgress* progress = operation.progress.get();
  const std::weak_ptr<const bool> alive = alive_;
  foundation::MainLoop* loop = &loop_;
  operation.worker = std::jthread([this, alive, loop, id, transfer, control, progress] {
    const Transfer::Stop stop = transfer->run(*control, *progress);
    loop->post([this, alive, id, stop] {
      if (!alive.expired()) {
        finished(id, stop);
      }
    });
  });
  if (!timer_) {
    timer_ = loop_.after(kTick, [this] { tick(); });
  }
}

void Scheduler::finished(std::uint64_t id, Transfer::Stop stop) {
  const auto found = operations_.find(id);
  if (found == operations_.end() || !found->second->running) {
    return;
  }
  Operation& operation = *found->second;
  if (operation.worker.joinable()) {
    operation.worker.join();
  }
  operation.running = false;
  Transfer& transfer = *operation.transfer;
  operation.info.bytesDone = operation.progress->bytesDone;
  operation.info.bytesTotal = operation.progress->bytesTotal;
  operation.info.itemsDone = static_cast<std::uint32_t>(operation.progress->itemsDone);
  operation.info.itemsTotal = static_cast<std::uint32_t>(operation.progress->itemsTotal);
  operation.info.current.clear();
  operation.info.speed = 0;
  operation.info.secondsLeft = -1;
  operation.use = transfer.use();

  const bool cancelling = operation.control->cancel.load();
  const bool stoppedShort = stop == Transfer::Stop::Paused || stop == Transfer::Stop::Conflict;
  if (cancelling && stoppedShort && !operation.cleanupDue) {
    // Asked to cancel while it was stopping: remove what it made.
    transfer.markCancelled();
    operation.cleanupDue = true;
    setState(operation, OperationState::Cancelling);
    schedule();
    notify();
    return;
  }
  operation.cleanupDue = false;
  switch (stop) {
    case Transfer::Stop::Done:
      setState(operation, OperationState::Completed);
      finishRecord(operation);
      break;
    case Transfer::Stop::Paused:
      operation.control->pause = false;
      setState(operation, OperationState::Paused);
      break;
    case Transfer::Stop::Conflict:
      operation.control->pause = false;
      setState(operation, OperationState::AwaitingDecision);
      operation.info.conflict = transfer.conflict();
      break;
    case Transfer::Stop::Cancelled:
      setState(operation, OperationState::Cancelled);
      operation.info.error.clear();
      finishRecord(operation);
      break;
    case Transfer::Stop::Failed:
      setState(operation, cancelling ? OperationState::Cancelled : OperationState::Failed);
      operation.info.error = transfer.error();
      operation.info.failed = transfer.failed();
      operation.info.noTrash = transfer.noTrash();
      finishRecord(operation);
      break;
  }
  prune();
  schedule();
  notify();
}

void Scheduler::finishRecord(Operation& operation) {
  if (operation.transfer->cleanupPending()) {
    // The record stays until the staging can be removed.
    operation.transfer->markCancelled();
    operation.info.error = "Temporary files will be removed when the storage is back.";
  } else if (operation.info.state == OperationState::Failed && isTransfer(operation.info.type)) {
    // Kept until dismissed, so that it can be retried.
    operation.transfer->markFailed();
  } else {
    operation.transfer->finish();
  }
}

void Scheduler::cancel(Operation& operation) {
  if (operation.running) {
    operation.control->cancel = true;
    return;
  }
  if (!canCancel(operation.info)) {
    return;
  }
  operation.transfer->markCancelled();
  operation.info.conflict.reset();
  if (operation.transfer->hasStaging()) {
    operation.control->cancel = true;
    operation.cleanupDue = true;
    setState(operation, OperationState::Cancelling);
  } else {
    setState(operation, OperationState::Cancelled);
    finishRecord(operation);
  }
}

void Scheduler::act(std::uint64_t id, OperationAction action) {
  const auto found = operations_.find(id);
  if (found == operations_.end()) {
    return;
  }
  Operation& operation = *found->second;
  const OperationInfo shown = view(operation);
  switch (action) {
    case OperationAction::Pause:
      if (!canPause(shown)) {
        return;
      }
      if (operation.running) {
        operation.control->pause = true;
      } else {
        setState(operation, OperationState::Paused);
      }
      break;
    case OperationAction::Resume:
      if (!canResume(shown) || operation.running) {
        return;
      }
      operation.control->pause = false;
      operation.info.error.clear();
      setState(operation, OperationState::Queued);
      break;
    case OperationAction::Cancel:
      cancel(operation);
      break;
    case OperationAction::Retry:
      if (!canRetry(shown) || operation.running) {
        return;
      }
      operation.transfer->retry();
      operation.control->pause = false;
      operation.control->cancel = false;
      operation.progress = std::make_unique<TransferProgress>();
      operation.info.error.clear();
      operation.info.failed.clear();
      operation.info.noTrash = false;
      setState(operation, OperationState::Queued);
      break;
    case OperationAction::Dismiss:
      if (!isFinished(shown.state) || operation.running || operation.transfer->cleanupPending()) {
        return;
      }
      operation.transfer->finish();
      operations_.erase(found);
      break;
  }
  schedule();
  notify();
}

void Scheduler::actAll(OperationAction action) {
  std::vector<std::uint64_t> ids;
  for (const auto& [id, operation] : operations_) {
    ids.push_back(id);
  }
  for (const std::uint64_t id : ids) {
    act(id, action);
  }
}

void Scheduler::resolve(std::uint64_t id, std::uint32_t serial, ConflictChoice choice, bool all) {
  const auto found = operations_.find(id);
  if (found == operations_.end()) {
    return;
  }
  Operation& operation = *found->second;
  if (operation.running || operation.info.state != OperationState::AwaitingDecision ||
      !operation.info.conflict || operation.info.conflict->serial != serial) {
    return;
  }
  operation.transfer->decide(choice, all);
  if (operation.transfer->conflict()) {
    return;  // not a choice this conflict allows
  }
  operation.info.conflict.reset();
  setState(operation, OperationState::Queued);
  schedule();
  notify();
}

void Scheduler::retryCleanups() {
  for (auto& [id, operation] : operations_) {
    if (!operation->running && isFinished(operation->info.state) &&
        operation->transfer->cleanupPending()) {
      // A finished operation runs once more, only to clean up.
      operation->control->cancel = true;
      operation->cleanupDue = true;
      operation->info.state = OperationState::Cancelling;
    }
  }
  schedule();
  notify();
}

void Scheduler::prune() {
  std::size_t finished = static_cast<std::size_t>(
      std::count_if(operations_.begin(), operations_.end(), [](const auto& entry) {
        return !entry.second->running && isFinished(entry.second->info.state);
      }));
  for (auto it = operations_.begin(); it != operations_.end() && finished > kFinishedKept;) {
    if (!it->second->running && isFinished(it->second->info.state) &&
        !it->second->transfer->cleanupPending()) {
      it->second->transfer->finish();
      it = operations_.erase(it);
      --finished;
    } else {
      ++it;
    }
  }
}

OperationInfo Scheduler::view(const Operation& operation) {
  OperationInfo info = operation.info;
  if (!operation.running) {
    return info;
  }
  const TransferProgress& progress = *operation.progress;
  info.bytesDone = progress.bytesDone;
  info.bytesTotal = progress.bytesTotal;
  info.itemsDone = static_cast<std::uint32_t>(progress.itemsDone);
  info.itemsTotal = static_cast<std::uint32_t>(progress.itemsTotal);
  info.current = progress.current();
  info.speed = static_cast<std::uint64_t>(operation.speed);
  info.secondsLeft =
      info.bytesTotal > info.bytesDone && info.speed > 0
          ? static_cast<std::int64_t>((info.bytesTotal - info.bytesDone) / info.speed)
          : -1;
  if (operation.control->cancel.load()) {
    info.state = progress.cleaning ? OperationState::CleaningUp : OperationState::Cancelling;
  } else if (operation.control->pause.load()) {
    info.state = OperationState::Pausing;
  } else if (progress.preparing) {
    info.state = OperationState::Preparing;
  } else {
    info.state = OperationState::Running;
  }
  return info;
}

std::vector<OperationInfo> Scheduler::list() const {
  std::vector<OperationInfo> found;
  found.reserve(operations_.size());
  for (const auto& [id, operation] : operations_) {
    found.push_back(view(*operation));
  }
  return found;
}

void Scheduler::tick() {
  timer_.reset();
  const auto now = std::chrono::steady_clock::now();
  bool running = false;
  for (auto& [id, operation] : operations_) {
    if (!operation->running) {
      continue;
    }
    running = true;
    const std::uint64_t bytes = operation->progress->bytesDone;
    const std::chrono::duration<double> passed = now - operation->sampledAt;
    if (passed.count() > 0) {
      const double current =
          bytes > operation->sampledBytes
              ? static_cast<double>(bytes - operation->sampledBytes) / passed.count()
              : 0;
      operation->speed = operation->speed > 0 ? operation->speed * 0.7 + current * 0.3 : current;
      operation->sampledBytes = bytes;
      operation->sampledAt = now;
    }
  }
  if (running) {
    notify();
    timer_ = loop_.after(kTick, [this] { tick(); });
  }
}

void Scheduler::notify() {
  if (changed_) {
    changed_();
  }
}

}  // namespace veyrune::services
