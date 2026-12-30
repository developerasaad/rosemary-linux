// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <memory>

#include "Services/Authentication/Secret.h"
#include "Foundation/Completion.h"

namespace veyrune::auth {

// Changes the password of the current user: the current one is checked with PAM,
// and the new one goes to AccountsService as a hash. polkit may ask for the
// current password once more.
class PasswordChange {
 public:
  PasswordChange();
  ~PasswordChange();

  void change(Secret current, Secret next, services::Completion done);

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace veyrune::auth
