// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// A pseudo terminal with the user's login shell in a process of its own. The
// shell never runs in this process; closing the terminal hangs it up.
#pragma once

#include <sys/types.h>

#include <functional>
#include <memory>
#include <string>
#include <string_view>

#include "Foundation/MainLoop.h"
#include "Foundation/Result.h"
#include "Foundation/UniqueFd.h"

namespace veyrune::interface {

class Pty {
 public:
  struct Callbacks {
    std::function<void(std::string_view)> output;
    std::function<void()> exited;  // may destroy the Pty
  };

  static foundation::Result<std::unique_ptr<Pty>> spawn(foundation::MainLoop& loop, int rows,
                                                        int columns, Callbacks callbacks);
  ~Pty();
  Pty(const Pty&) = delete;
  Pty& operator=(const Pty&) = delete;

  void write(std::string_view bytes);
  void resize(int rows, int columns);

 private:
  Pty(foundation::MainLoop& loop, foundation::UniqueFd master, pid_t child, Callbacks callbacks);
  bool read();
  void flush();

  foundation::MainLoop& loop_;
  foundation::UniqueFd master_;
  pid_t child_;
  // Set once the shell has been reaped.
  std::shared_ptr<bool> reaped_ = std::make_shared<bool>(false);
  Callbacks callbacks_;
  std::string pending_;  // not yet accepted by the terminal
  foundation::Source readWatch_;
  foundation::Source writeWatch_;
};

}  // namespace veyrune::interface
