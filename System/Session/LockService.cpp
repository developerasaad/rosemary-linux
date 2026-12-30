// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Session/LockService.h"

#include <fcntl.h>
#include <glib.h>

#include <cerrno>
#include <system_error>
#include <utility>

#include "Foundation/UniqueFd.h"

namespace veyrune::session {
namespace {

constexpr std::chrono::seconds kRetry{1};

void mark(const std::filesystem::path& marker) {
  std::error_code error;
  std::filesystem::create_directories(marker.parent_path(), error);
  const foundation::UniqueFd file(open(marker.c_str(), O_WRONLY | O_CREAT | O_CLOEXEC, 0600));
  if (!file) {
    // Locking continues; only a restart of this process would not know.
    g_warning("lock: cannot write %s: %s", marker.c_str(), g_strerror(errno));
  }
}

void unmark(const std::filesystem::path& marker) {
  std::error_code error;
  std::filesystem::remove(marker, error);
  if (error) {
    g_warning("lock: cannot remove %s: %s", marker.c_str(), error.message().c_str());
  }
}

}  // namespace

foundation::Result<std::unique_ptr<LockService>> LockService::create(foundation::MainLoop& loop,
                                                                     graphics::Display& display,
                                                                     Authenticator& authenticator,
                                                                     Options options) {
  std::unique_ptr<LockService> service(
      new LockService(loop, display, authenticator, std::move(options)));
  if (auto ready = service->initialize(); !ready) {
    return ready.error();
  }
  return service;
}

LockService::LockService(foundation::MainLoop& loop, graphics::Display& display,
                         Authenticator& authenticator, Options options)
    : loop_(loop), display_(display), authenticator_(authenticator), options_(std::move(options)) {}

LockService::~LockService() = default;

foundation::Result<void> LockService::initialize() {
  auto surface = AccessSurface::create(
      loop_, display_, false, {.powerChanged = [this](bool on) { machine_.displayChanged(on); }});
  if (!surface) {
    return surface.error();
  }
  surface_ = std::move(surface).value();
  surface_->screen().setOnSubmit([this] { run(machine_.submit()); });
  auto idle = display_.createIdleTimer(options_.idleTimeout,
                                       {.idled = [this] { run(machine_.lockAndBlank()); }});
  if (!idle) {
    return idle.error();
  }
  idle_ = std::move(idle).value();
  std::error_code error;
  run(machine_.start(std::filesystem::exists(options_.marker, error) || error));
  return {};
}

void LockService::lockSignal() { run(machine_.lockSignal()); }

void LockService::sleep(std::function<void()> secured) {
  secured_ = std::move(secured);
  run(machine_.lockAndBlank());
  reportSecured();
}

// Events that arrive while a command is carried out, as during the round trip of
// unlocking, add their commands behind the pending ones.
void LockService::run(LockMachine::Commands commands) {
  pending_.insert(pending_.end(), commands.begin(), commands.end());
  if (running_) {
    return;
  }
  running_ = true;
  while (!pending_.empty()) {
    const Command command = pending_.front();
    pending_.pop_front();
    execute(command);
  }
  running_ = false;
}

void LockService::execute(const Command& command) {
  AccessScreen& screen = surface_->screen();
  switch (command.type) {
    case CommandType::Mark:
      mark(options_.marker);
      break;
    case CommandType::Lock:
      acquireLock();
      break;
    case CommandType::RetryLater:
      retry_ = loop_.after(kRetry, [this] { run(machine_.retryLock()); });
      break;
    case CommandType::Unlock:
      if (lock_) {
        lock_->unlock();
        lock_.reset();
      }
      surface_->showClock(false);
      screen.reset();
      break;
    case CommandType::Unmark:
      unmark(options_.marker);
      break;
    case CommandType::Blank:
      screen.reset();
      surface_->setLit(false);
      break;
    case CommandType::Wake:
      surface_->setLit(true);
      // Counts the idle time anew, also without any input.
      restartIdleTimer();
      break;
    case CommandType::Authenticate:
      screen.setBusy(true);
      authenticator_.authenticate(screen.takePassword(),
                                  [this, attempt = command.attempt](Verdict verdict) {
                                    run(machine_.authenticated(attempt, verdict));
                                    if (machine_.phase() != LockPhase::Authenticating) {
                                      surface_->screen().setBusy(false);
                                    }
                                  });
      break;
    case CommandType::ShowRejected:
      screen.showMessage("Wrong password");
      break;
    case CommandType::ShowError:
      screen.showMessage("The password could not be checked");
      break;
  }
}

void LockService::acquireLock() {
  lock_.reset();
  surface_->screen().reset();
  surface_->screen().focusPassword();
  auto lock = display_.lockSession(
      *surface_, {.locked =
                      [this] {
                        run(machine_.lockConfirmed());
                        reportSecured();
                      },
                  .finished =
                      [this] {
                        g_warning("lock: the compositor refused or ended the lock");
                        run(machine_.lockFinished());
                      }});
  if (!lock) {
    g_warning("lock: %s", lock.error().describe().c_str());
    run(machine_.lockFinished());
    return;
  }
  lock_ = std::move(lock).value();
  surface_->showClock(true);
}

void LockService::restartIdleTimer() {
  auto idle = display_.createIdleTimer(options_.idleTimeout,
                                       {.idled = [this] { run(machine_.lockAndBlank()); }});
  if (idle) {
    idle_ = std::move(idle).value();
  }
}

void LockService::reportSecured() {
  const LockPhase phase = machine_.phase();
  if (secured_ && (phase == LockPhase::Locked || phase == LockPhase::Authenticating)) {
    std::exchange(secured_, nullptr)();
  }
}

}  // namespace veyrune::session
