// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Services/Authentication/Greetd.h"

#include <glib.h>
#include <json-glib/json-glib.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/un.h>

#include <array>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <optional>
#include <string_view>
#include <utility>

#include "Foundation/Handle.h"

namespace veyrune::auth {
namespace {

// A password is at most 512 bytes, and each may take six in JSON.
using Request = SecretBuffer<4096>;

// PAM delays failures by seconds; a hung greetd ends the attempt.
constexpr timeval kTimeout = {.tv_sec = 60, .tv_usec = 0};
// Prompts and messages of one login, so that a confused peer cannot loop.
constexpr int kMaxMessages = 8;

struct Reply {
  enum class Type { Success, Error, AuthMessage };
  Type type = Type::Error;
  bool authError = false;  // of Error
  std::string kind;        // of AuthMessage: secret, visible, info or error
  std::string text;
};

// Appends a JSON string.
bool quote(Request& request, std::string_view text) {
  bool fits = request.append("\"");
  for (const char c : text) {
    const auto byte = static_cast<unsigned char>(c);
    if (c == '"' || c == '\\') {
      const std::array<char, 2> escaped = {'\\', c};
      fits = fits && request.append({escaped.data(), escaped.size()});
    } else if (byte < 0x20) {
      std::array<char, 8> escaped{};
      std::snprintf(escaped.data(), escaped.size(), "\\u%04x", static_cast<unsigned>(byte));
      fits = fits && request.append(escaped.data());
    } else {
      fits = fits && request.append({&c, 1});
    }
  }
  return fits && request.append("\"");
}

bool quoteList(Request& request, const std::vector<std::string>& values) {
  bool fits = request.append("[");
  for (std::size_t i = 0; i < values.size(); ++i) {
    fits = fits && (i == 0 || request.append(",")) && quote(request, values[i]);
  }
  return fits && request.append("]");
}

bool sendAll(int socket, const void* data, std::size_t size) {
  const char* bytes = static_cast<const char*>(data);
  while (size > 0) {
    const ssize_t sent = send(socket, bytes, size, MSG_NOSIGNAL);
    if (sent < 0 && errno == EINTR) {
      continue;
    }
    if (sent <= 0) {
      return false;
    }
    bytes += sent;
    size -= static_cast<std::size_t>(sent);
  }
  return true;
}

bool receiveAll(int socket, void* data, std::size_t size) {
  char* bytes = static_cast<char*>(data);
  while (size > 0) {
    const ssize_t received = recv(socket, bytes, size, 0);
    if (received < 0 && errno == EINTR) {
      continue;
    }
    if (received <= 0) {
      return false;
    }
    bytes += received;
    size -= static_cast<std::size_t>(received);
  }
  return true;
}

// The string member of an object, or nullptr when it is absent or not a string.
const char* member(JsonObject* object, const char* name) {
  JsonNode* node = json_object_get_member(object, name);
  if (!node || !JSON_NODE_HOLDS_VALUE(node) || json_node_get_value_type(node) != G_TYPE_STRING) {
    return nullptr;
  }
  return json_node_get_string(node);
}

std::optional<Reply> parse(const std::string& payload) {
  const foundation::GObjectPtr<JsonParser> parser(json_parser_new_immutable());
  if (!json_parser_load_from_data(parser.get(), payload.data(), static_cast<gssize>(payload.size()),
                                  nullptr)) {
    return std::nullopt;
  }
  JsonNode* root = json_parser_get_root(parser.get());
  if (!root || !JSON_NODE_HOLDS_OBJECT(root)) {
    return std::nullopt;
  }
  JsonObject* object = json_node_get_object(root);
  const char* type = member(object, "type");
  if (!type) {
    return std::nullopt;
  }
  Reply reply;
  if (std::strcmp(type, "success") == 0) {
    reply.type = Reply::Type::Success;
  } else if (std::strcmp(type, "error") == 0) {
    const char* error = member(object, "error_type");
    const char* description = member(object, "description");
    reply.type = Reply::Type::Error;
    reply.authError = error && std::strcmp(error, "auth_error") == 0;
    reply.text = description ? description : "";
  } else if (std::strcmp(type, "auth_message") == 0) {
    const char* kind = member(object, "auth_message_type");
    const char* message = member(object, "auth_message");
    if (!kind || !message) {
      return std::nullopt;
    }
    reply.type = Reply::Type::AuthMessage;
    reply.kind = kind;
    reply.text = message;
  } else {
    return std::nullopt;
  }
  return reply;
}

// Sends one request and reads its reply.
std::optional<Reply> exchange(int socket, const Request& request) {
  const auto length = static_cast<std::uint32_t>(request.size());
  if (!sendAll(socket, &length, sizeof(length)) ||
      !sendAll(socket, request.data(), request.size())) {
    return std::nullopt;
  }
  std::uint32_t size = 0;
  if (!receiveAll(socket, &size, sizeof(size)) || size == 0 || size > kMaxReplyBytes) {
    return std::nullopt;
  }
  std::string payload(size, '\0');
  if (!receiveAll(socket, payload.data(), payload.size())) {
    return std::nullopt;
  }
  return parse(payload);
}

LoginResult failure(Verdict verdict, std::string message) { return {verdict, std::move(message)}; }

LoginResult refused(const Reply& reply) {
  return failure(reply.authError ? Verdict::Rejected : Verdict::Error, reply.text);
}

LoginResult attempt(int socket, const std::string& user, const Secret& password) {
  Request create;
  if (!create.append(R"({"type":"create_session","username":)") || !quote(create, user) ||
      !create.append("}")) {
    return failure(Verdict::Error, "the user name is too long");
  }
  std::optional<Reply> reply = exchange(socket, create);
  bool answered = false;
  for (int messages = 0;; ++messages) {
    if (!reply) {
      return failure(Verdict::Error, "no valid reply from greetd");
    }
    if (reply->type == Reply::Type::Success) {
      return {Verdict::Success, {}};
    }
    if (reply->type == Reply::Type::Error) {
      return refused(*reply);
    }
    if (messages == kMaxMessages) {
      return failure(Verdict::Error, "greetd keeps asking");
    }
    Request response;
    bool fits = response.append(R"({"type":"post_auth_message_response","response":)");
    if (reply->kind == "secret" && !answered) {
      answered = true;
      fits = fits && quote(response, password.view());
    } else if (reply->kind == "info" || reply->kind == "error") {
      g_message("greetd: %s", reply->text.c_str());
      fits = fits && response.append("null");
    } else {
      return failure(Verdict::Error, "unsupported prompt: " + reply->text);
    }
    if (!fits || !response.append("}")) {
      return failure(Verdict::Error, "the password is too long");
    }
    reply = exchange(socket, response);
  }
}

LoginResult startSession(int socket, const SessionCommand& session) {
  Request start;
  if (!start.append(R"({"type":"start_session","cmd":)") || !quoteList(start, session.command) ||
      !start.append(R"(,"env":)") || !quoteList(start, session.environment) || !start.append("}")) {
    return failure(Verdict::Error, "the session command is too long");
  }
  const std::optional<Reply> reply = exchange(socket, start);
  if (!reply) {
    return failure(Verdict::Error, "no valid reply to start_session");
  }
  if (reply->type != Reply::Type::Success) {
    return failure(Verdict::Error, "the session did not start: " + reply->text);
  }
  return {Verdict::Success, {}};
}

}  // namespace

foundation::Result<foundation::UniqueFd> connectGreetd(const std::string& path) {
  sockaddr_un address{};
  address.sun_family = AF_UNIX;
  if (path.empty() || path.size() >= sizeof(address.sun_path)) {
    return foundation::Error{"greetd", "no usable GREETD_SOCK"};
  }
  path.copy(address.sun_path, path.size());
  foundation::UniqueFd socketFd(socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0));
  if (!socketFd ||
      connect(socketFd.get(), reinterpret_cast<const sockaddr*>(&address), sizeof(address)) != 0) {
    return foundation::Error{"greetd", g_strerror(errno)};
  }
  setsockopt(socketFd.get(), SOL_SOCKET, SO_RCVTIMEO, &kTimeout, sizeof(kTimeout));
  setsockopt(socketFd.get(), SOL_SOCKET, SO_SNDTIMEO, &kTimeout, sizeof(kTimeout));
  return socketFd;
}

void greetdCancel(int socket) {
  Request cancel;
  if (cancel.append(R"({"type":"cancel_session"})")) {
    // The reply does not matter; greetd may have dropped the attempt already.
    exchange(socket, cancel);
  }
}

LoginResult greetdAuthenticate(int socket, const std::string& user, const Secret& password) {
  LoginResult result = attempt(socket, user, password);
  if (result.verdict != Verdict::Success) {
    greetdCancel(socket);
  }
  return result;
}

LoginResult greetdStart(int socket, const SessionCommand& session) {
  LoginResult result = startSession(socket, session);
  if (result.verdict != Verdict::Success) {
    greetdCancel(socket);
  }
  return result;
}

GreetdAuthenticator::GreetdAuthenticator(foundation::MainLoop& loop, std::string socket,
                                         SessionCommand session)
    : loop_(loop), socket_(std::move(socket)), session_(std::move(session)) {}

GreetdAuthenticator::~GreetdAuthenticator() = default;

void GreetdAuthenticator::run(std::function<LoginResult()> work,
                              std::function<void(LoginResult)> then) {
  const auto worker = workers_.emplace(workers_.end());
  *worker = std::jthread([this, worker, loop = &loop_, alive = std::weak_ptr<bool>(alive_),
                          work = std::move(work), then = std::move(then)]() mutable {
    LoginResult result = work();
    loop->post([this, worker, alive = std::move(alive), then = std::move(then),
                result = std::move(result)] {
      if (alive.expired()) {
        return;
      }
      workers_.erase(worker);  // joins, the thread being about to end
      then(result);
    });
  });
}

void GreetdAuthenticator::authenticate(Secret password, Done done) {
  cancel();
  auto connection = std::make_shared<foundation::UniqueFd>();
  // std::function needs a copyable closure, and a Secret only moves.
  auto secret = std::make_shared<Secret>(std::move(password));
  run(
      [connection, secret, socket = socket_, user = user_] {
        LoginResult result;
        if (auto connected = connectGreetd(socket)) {
          *connection = std::move(connected).value();
          result = greetdAuthenticate(connection->get(), user, *secret);
        } else {
          result.message = connected.error().describe();
        }
        secret->wipe();
        return result;
      },
      [this, connection, done = std::move(done)](const LoginResult& result) {
        if (result.verdict == Verdict::Success) {
          pending_ = connection;
        } else {
          g_message("greetd: login failed: %s", result.message.c_str());
        }
        done(result.verdict);
      });
}

void GreetdAuthenticator::start(Done done) {
  if (!pending_) {
    done(Verdict::Error);
    return;
  }
  run([connection = std::move(pending_),
       session = session_] { return greetdStart(connection->get(), session); },
      [done = std::move(done)](const LoginResult& result) {
        if (result.verdict != Verdict::Success) {
          g_message("greetd: %s", result.message.c_str());
        }
        done(result.verdict);
      });
}

void GreetdAuthenticator::cancel() {
  if (!pending_) {
    return;
  }
  run(
      [connection = std::move(pending_)] {
        greetdCancel(connection->get());
        return LoginResult{};
      },
      [](const LoginResult&) {});
}

}  // namespace veyrune::auth
