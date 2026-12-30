// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The greetd side of one connection: it records the requests and answers them
// with scripted replies, on a thread of its own, then stops sending.
#pragma once

#include <json-glib/json-glib.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cstdint>
#include <map>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "Foundation/Handle.h"
#include "Foundation/UniqueFd.h"

namespace veyrune::session::test {

// A request as greetd reads it: its string members, and its lists joined by '|'.
using Request = std::map<std::string, std::string>;

inline Request parseRequest(const std::string& payload) {
  const foundation::GObjectPtr<JsonParser> parser(json_parser_new());
  Request request;
  if (!json_parser_load_from_data(parser.get(), payload.data(), static_cast<gssize>(payload.size()),
                                  nullptr)) {
    return {{"type", "invalid JSON"}};
  }
  JsonObject* object = json_node_get_object(json_parser_get_root(parser.get()));
  GList* names = json_object_get_members(object);
  for (GList* name = names; name; name = name->next) {
    const auto* key = static_cast<const char*>(name->data);
    JsonNode* node = json_object_get_member(object, key);
    if (JSON_NODE_HOLDS_ARRAY(node)) {
      JsonArray* array = json_node_get_array(node);
      std::string joined;
      for (guint i = 0; i < json_array_get_length(array); ++i) {
        joined += std::string(i ? "|" : "") + json_array_get_string_element(array, i);
      }
      request[key] = joined;
    } else {
      request[key] = JSON_NODE_HOLDS_NULL(node) ? "(null)" : json_node_get_string(node);
    }
  }
  g_list_free(names);
  return request;
}

// A reply frame: the length in native byte order and the payload.
inline std::string frame(const std::string& payload) {
  const auto size = static_cast<std::uint32_t>(payload.size());
  std::string bytes(reinterpret_cast<const char*>(&size), sizeof(size));
  return bytes + payload;
}

inline const std::string kSuccess = frame(R"({"type":"success"})");
inline const std::string kSecretPrompt =
    frame(R"({"type":"auth_message","auth_message_type":"secret","auth_message":"Password:"})");
inline const std::string kAuthError =
    frame(R"({"type":"error","error_type":"auth_error","description":"no"})");

class FakeGreetd {
 public:
  // Serves the connection on socket, sending replies[n] after request n and
  // closing when there is none.
  FakeGreetd(foundation::UniqueFd socket, std::vector<std::string> replies)
      : socket_(std::move(socket)), replies_(std::move(replies)), thread_([this] { serve(); }) {}

  // The requests received, once the peer closed its end.
  const std::vector<Request>& requests() {
    if (thread_.joinable()) {
      thread_.join();
    }
    return requests_;
  }

 private:
  bool read(void* data, std::size_t size) {
    return recv(socket_.get(), data, size, MSG_WAITALL) == static_cast<ssize_t>(size);
  }

  void serve() {
    std::size_t next = 0;
    std::uint32_t size = 0;
    while (read(&size, sizeof(size)) && size <= 64 * 1024) {
      std::string payload(size, '\0');
      if (!read(payload.data(), size)) {
        break;
      }
      requests_.push_back(parseRequest(payload));
      if (next < replies_.size()) {
        const std::string& reply = replies_[next++];
        send(socket_.get(), reply.data(), reply.size(), MSG_NOSIGNAL);
      }
      if (next == replies_.size()) {
        // Nothing more to say, but the requests that follow are recorded.
        shutdown(socket_.get(), SHUT_WR);
      }
    }
  }

  foundation::UniqueFd socket_;
  std::vector<std::string> replies_;
  std::vector<Request> requests_;
  std::jthread thread_;
};

}  // namespace veyrune::session::test
