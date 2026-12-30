// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Services/Authentication/Pam.h"

#include <glib.h>
#include <pwd.h>
#include <security/pam_appl.h>
#include <unistd.h>

#include <array>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <utility>

#include "Foundation/Handle.h"

namespace veyrune::auth {
namespace {

void freeResponses(pam_response* responses, int count) {
  for (int i = 0; i < count; ++i) {
    if (responses[i].resp) {
      explicit_bzero(responses[i].resp, std::strlen(responses[i].resp));
      std::free(responses[i].resp);
    }
  }
  std::free(responses);
}

// Answers every hidden prompt with the password. PAM frees the answers.
int converse(int count, const pam_message** messages, pam_response** responses, void* data) {
  if (count <= 0 || count > PAM_MAX_NUM_MSG) {
    return PAM_CONV_ERR;
  }
  auto* reply = static_cast<pam_response*>(
      std::calloc(static_cast<std::size_t>(count), sizeof(pam_response)));
  if (!reply) {
    return PAM_BUF_ERR;
  }
  const Secret& password = *static_cast<const Secret*>(data);
  for (int i = 0; i < count; ++i) {
    switch (messages[i]->msg_style) {
      case PAM_PROMPT_ECHO_OFF:
        reply[i].resp = strdup(password.data());
        if (!reply[i].resp) {
          freeResponses(reply, count);
          return PAM_BUF_ERR;
        }
        break;
      case PAM_ERROR_MSG:
      case PAM_TEXT_INFO:
        break;
      default:  // a visible prompt, which a lock screen has no answer to
        freeResponses(reply, count);
        return PAM_CONV_ERR;
    }
  }
  *responses = reply;
  return PAM_SUCCESS;
}

Verdict verdict(int status) {
  switch (status) {
    case PAM_SUCCESS:
      return Verdict::Success;
    case PAM_AUTH_ERR:
    case PAM_MAXTRIES:
    case PAM_PERM_DENIED:
    case PAM_USER_UNKNOWN:
      return Verdict::Rejected;
    default:
      return Verdict::Error;
  }
}

}  // namespace

Verdict pamCheck(const std::string& service, const std::string& user, const Secret& password) {
  if (password.empty()) {
    return Verdict::Rejected;
  }
  // pam_unix changes the handling of SIGCHLD around its helper, so one check at a
  // time.
  static std::mutex one;
  const std::scoped_lock lock(one);
  const pam_conv conversation = {converse, const_cast<Secret*>(&password)};
  pam_handle_t* handle = nullptr;
  int status = pam_start(service.c_str(), user.c_str(), &conversation, &handle);
  if (status != PAM_SUCCESS) {
    g_warning("pam: cannot start %s: %s", service.c_str(), pam_strerror(handle, status));
    if (handle) {
      pam_end(handle, status);
    }
    return Verdict::Error;
  }
  // An account without a password cannot unlock with an empty one.
  status = pam_authenticate(handle, PAM_DISALLOW_NULL_AUTHTOK);
  if (status == PAM_SUCCESS) {
    status = pam_acct_mgmt(handle, PAM_DISALLOW_NULL_AUTHTOK);
  }
  const Verdict result = verdict(status);
  if (result == Verdict::Error) {
    g_warning("pam: %s", pam_strerror(handle, status));
  }
  pam_end(handle, status);
  return result;
}

PamAuthenticator::PamAuthenticator(foundation::MainLoop& loop, std::string service,
                                   std::string user)
    : loop_(loop), service_(std::move(service)), user_(std::move(user)) {}

PamAuthenticator::~PamAuthenticator() = default;

void PamAuthenticator::authenticate(Secret password, Done done) {
  const auto thread = threads_.emplace(threads_.end());
  // The thread owns the password, and uses nothing of this object but loop_.
  *thread = std::jthread([this, thread, alive = std::weak_ptr<bool>(alive_), service = service_,
                          user = user_, password = std::move(password),
                          done = std::move(done)]() mutable {
    const Verdict result = pamCheck(service, user, password);
    password.wipe();
    loop_.post([this, thread, alive = std::move(alive), done = std::move(done), result] {
      if (alive.expired()) {
        return;
      }
      threads_.erase(thread);  // joins, the thread being about to end
      done(result);
    });
  });
}

std::string currentUser() {
  std::array<char, 4096> buffer{};
  passwd entry{};
  passwd* found = nullptr;
  if (getpwuid_r(getuid(), &entry, buffer.data(), buffer.size(), &found) != 0 || !found) {
    return {};
  }
  return found->pw_name;
}

}  // namespace veyrune::auth
