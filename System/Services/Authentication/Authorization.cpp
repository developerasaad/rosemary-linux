// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
#include "Services/Authentication/Authorization.h"

#include <polkit/polkit.h>
#include <polkitagent/polkitagent.h>
#include <unistd.h>

#include <algorithm>
#include <cstring>
#include <deque>
#include <functional>
#include <thread>
#include <vector>

#include "Foundation/Gio.h"
#include "Foundation/SignalConnection.h"
#include "Foundation/Text.h"

namespace veyrune::services {
namespace {

constexpr const char* kObjectPath = "/org/veyrune/PolicyKit1/AuthenticationAgent";
// How often a wrong answer is asked for again.
constexpr int kAttempts = 3;

struct Request {
  AuthenticationRequest view;
  std::string cookie;
  foundation::GObjectPtr<PolkitIdentity> identity;
  foundation::GObjectPtr<GTask> task;
  foundation::SignalConnection cancelled;
  int attempts = 0;
  bool responded = false;
};

// The user running the agent if polkit accepts them, else the first other user.
PolkitIdentity* choose(GList* identities) {
  PolkitIdentity* first = nullptr;
  for (GList* item = identities; item != nullptr; item = item->next) {
    auto* identity = static_cast<PolkitIdentity*>(item->data);
    if (!POLKIT_IS_UNIX_USER(identity)) {
      continue;
    }
    if (static_cast<uid_t>(polkit_unix_user_get_uid(POLKIT_UNIX_USER(identity))) == getuid()) {
      return identity;
    }
    if (first == nullptr) {
      first = identity;
    }
  }
  return first;
}

// Everything in this class happens on the agent's thread and main context.
class Agent {
 public:
  using Publish = std::function<void(std::optional<AuthorizationState>)>;

  Agent(std::string session, Publish publish)
      : session_(std::move(session)),
        publish_(std::move(publish)),
        listener_(static_cast<PolkitAgentListener*>(g_object_new(listenerType(), nullptr))) {
    reinterpret_cast<Listener*>(listener_.get())->agent = this;
    // polkit is started by D-Bus when it is first needed.
    watch_ = std::make_unique<NameWatch>(
        G_BUS_TYPE_SYSTEM, "org.freedesktop.PolicyKit1", [this](GDBusConnection*) { appeared(); },
        [this] { vanished(); }, G_BUS_NAME_WATCHER_FLAGS_AUTO_START);
  }

  Agent(const Agent&) = delete;
  Agent& operator=(const Agent&) = delete;

  ~Agent() {
    watch_.reset();
    drop("the agent is closing");
    if (registration_ != nullptr) {
      polkit_agent_listener_unregister(registration_);
    }
    reinterpret_cast<Listener*>(listener_.get())->agent = nullptr;
  }

  void respond(std::uint64_t id, std::string& response) {
    if (queue_.empty() || queue_.front()->view.id != id || !queue_.front()->view.awaitingResponse) {
      return;
    }
    Request& request = *queue_.front();
    request.responded = true;
    request.view.awaitingResponse = false;
    request.view.error.clear();
    publish();
    polkit_agent_session_response(conversation_.get(), response.c_str());
  }

  void cancel(std::uint64_t id) {
    remove([id](const Request& request) { return request.view.id == id; }, "cancelled by the user");
  }

 private:
  // The listener is a subclass of PolkitAgentListener.
  struct Listener {
    PolkitAgentListener parent;
    Agent* agent;
  };

  static GType listenerType() {
    static const GType type = g_type_register_static_simple(
        polkit_agent_listener_get_type(), "VeyruneAuthenticationAgent",
        sizeof(PolkitAgentListenerClass),
        [](gpointer type_class, gpointer) {
          auto* listener = static_cast<PolkitAgentListenerClass*>(type_class);
          listener->initiate_authentication = initiate;
          listener->initiate_authentication_finish = finish;
        },
        sizeof(Listener), nullptr, GTypeFlags{});
    return type;
  }

  static void initiate(PolkitAgentListener* listener, const gchar* action, const gchar* message,
                       const gchar* icon, PolkitDetails*, const gchar* cookie, GList* identities,
                       GCancellable* cancellable, GAsyncReadyCallback callback, gpointer data) {
    foundation::GObjectPtr<GTask> task(g_task_new(listener, cancellable, callback, data));
    Agent* agent = reinterpret_cast<Listener*>(listener)->agent;
    PolkitIdentity* identity = choose(identities);
    if (agent == nullptr || identity == nullptr) {
      g_task_return_new_error(task.get(), POLKIT_ERROR, POLKIT_ERROR_FAILED, "%s",
                              "no user can authenticate");
      return;
    }
    agent->add(std::move(task), action, message, icon, cookie, identity, cancellable);
  }

  static gboolean finish(PolkitAgentListener*, GAsyncResult* result, GError** error) {
    return g_task_propagate_boolean(G_TASK(result), error);
  }

  void add(foundation::GObjectPtr<GTask> task, const char* action, const char* message,
           const char* icon, const char* cookie, PolkitIdentity* identity,
           GCancellable* cancellable) {
    auto request = std::make_unique<Request>();
    request->view.id = ++lastId_;
    request->view.actionId = displayText(action, 256);
    request->view.message = displayText(message, 1024);
    request->view.iconName = displayText(icon != nullptr ? icon : "", 256);
    const char* user = polkit_unix_user_get_name(POLKIT_UNIX_USER(identity));
    request->view.user = displayText(user != nullptr ? user : "", 128);
    request->cookie = cookie;
    request->identity.reset(static_cast<PolkitIdentity*>(g_object_ref(identity)));
    request->task = std::move(task);
    if (cancellable != nullptr) {
      request->cancelled = foundation::SignalConnection(
          cancellable, "cancelled", G_CALLBACK((onSignal0<Agent, &Agent::withdraw>)), this);
    }
    queue_.push_back(std::move(request));
    if (g_cancellable_is_cancelled(cancellable)) {
      withdraw();
    } else if (queue_.size() == 1) {
      start();
      publish();
    }
  }

  // polkit no longer wants some of the requests.
  void withdraw() {
    remove(
        [](const Request& request) {
          return g_cancellable_is_cancelled(g_task_get_cancellable(request.task.get()));
        },
        "cancelled");
  }

  template <typename Match>
  void remove(Match match, const char* why) {
    if (queue_.empty()) {
      return;
    }
    const bool current = match(*queue_.front());
    if (current) {
      endConversation();
    }
    for (auto request = queue_.begin(); request != queue_.end();) {
      if (match(**request)) {
        fail(**request, POLKIT_ERROR_CANCELLED, why);
        request = queue_.erase(request);
      } else {
        ++request;
      }
    }
    if (current && !queue_.empty()) {
      start();
    }
    publish();
  }

  void drop(const char* why) {
    remove([](const Request&) { return true; }, why);
  }

  static void fail(Request& request, PolkitError code, const char* why) {
    request.cancelled = {};
    g_task_return_new_error(request.task.get(), POLKIT_ERROR, code, "%s", why);
  }

  void endConversation() {
    // Disconnected first: cancelling reports completion.
    conversationSignals_.clear();
    if (conversation_) {
      polkit_agent_session_cancel(conversation_.get());
      conversation_.reset();
    }
  }

  // The PAM conversation for the first request, through polkit's helper.
  void start() {
    Request& request = *queue_.front();
    request.responded = false;
    conversationSignals_.clear();
    conversation_.reset(polkit_agent_session_new(request.identity.get(), request.cookie.c_str()));
    GObject* object = G_OBJECT(conversation_.get());
    conversationSignals_.emplace_back(object, "request", G_CALLBACK(onPrompt), this);
    conversationSignals_.emplace_back(object, "show-error", G_CALLBACK(onError), this);
    conversationSignals_.emplace_back(object, "completed", G_CALLBACK(onCompleted), this);
    // It may complete, and be replaced, before it returns.
    const foundation::GObjectPtr<PolkitAgentSession> held(
        static_cast<PolkitAgentSession*>(g_object_ref(conversation_.get())));
    polkit_agent_session_initiate(held.get());
  }

  static void onPrompt(PolkitAgentSession*, const gchar* text, gboolean echo, gpointer self) {
    auto* agent = static_cast<Agent*>(self);
    AuthenticationRequest& view = agent->queue_.front()->view;
    view.prompt = displayText(text, 128);
    view.echo = echo != FALSE;
    view.awaitingResponse = true;
    agent->publish();
  }

  static void onError(PolkitAgentSession*, const gchar* text, gpointer self) {
    auto* agent = static_cast<Agent*>(self);
    agent->queue_.front()->view.error = displayText(text, 256);
    agent->publish();
  }

  static void onCompleted(PolkitAgentSession*, gboolean gained, gpointer self) {
    static_cast<Agent*>(self)->completed(gained != FALSE);
  }

  void completed(bool gained) {
    Request& request = *queue_.front();
    // Without an answer the helper failed by itself, and would again.
    if (!gained && request.responded && ++request.attempts < kAttempts) {
      request.view.error = "Authentication failed";
      request.view.prompt.clear();
      request.view.awaitingResponse = false;
      start();
      publish();
      return;
    }
    conversationSignals_.clear();
    conversation_.reset();
    const auto finished = std::move(queue_.front());
    queue_.pop_front();
    if (gained) {
      finished->cancelled = {};
      g_task_return_boolean(finished->task.get(), TRUE);
    } else {
      fail(*finished, POLKIT_ERROR_FAILED, "authentication failed");
    }
    if (!queue_.empty()) {
      start();
    }
    publish();
  }

  void appeared() {
    // The library registers again by itself when polkit restarts.
    if (registration_ == nullptr) {
      const foundation::GObjectPtr<PolkitSubject> subject(
          polkit_unix_session_new(session_.c_str()));
      GError* error = nullptr;
      registration_ =
          polkit_agent_listener_register(listener_.get(), POLKIT_AGENT_REGISTER_FLAGS_NONE,
                                         subject.get(), kObjectPath, nullptr, &error);
      if (registration_ == nullptr) {
        g_warning("%s", busError("authorization", foundation::GErrorPtr(error)).describe().c_str());
      }
    }
    available_ = registration_ != nullptr;
    publish();
  }

  void vanished() {
    available_ = false;
    drop("polkit stopped");
    publish();
  }

  void publish() {
    std::optional<AuthorizationState> state;
    if (available_) {
      state.emplace();
      if (!queue_.empty()) {
        state->request = queue_.front()->view;
      }
    }
    publish_(std::move(state));
  }

  std::string session_;
  Publish publish_;
  foundation::GObjectPtr<PolkitAgentListener> listener_;
  gpointer registration_ = nullptr;
  bool available_ = false;
  std::deque<std::unique_ptr<Request>> queue_;
  std::uint64_t lastId_ = 0;
  foundation::GObjectPtr<PolkitAgentSession> conversation_;
  std::vector<foundation::SignalConnection> conversationSignals_;
  std::unique_ptr<NameWatch> watch_;
};

}  // namespace

struct Authorization::Impl {
  explicit Impl(foundation::MainLoop& mainLoop) : loop(mainLoop) {}

  foundation::MainLoop& loop;
  std::optional<AuthorizationState> state;
  Signal changed;
  foundation::Handle<GMainContext, g_main_context_unref> context;
  foundation::Handle<GMainLoop, g_main_loop_unref> agentLoop;
  // Set and used on the agent's thread only.
  Agent* agent = nullptr;
  std::thread thread;
  // What was posted to the loop is ignored once this is gone.
  std::shared_ptr<Impl*> alive;

  // Runs call on the agent's thread.
  void onAgent(std::function<void(Impl&)> call) {
    struct Task {
      Impl* impl;
      std::function<void(Impl&)> call;
    };
    g_main_context_invoke_full(
        context.get(), G_PRIORITY_DEFAULT,
        [](gpointer data) {
          auto* task = static_cast<Task*>(data);
          task->call(*task->impl);
          return G_SOURCE_REMOVE;
        },
        new Task{this, std::move(call)}, [](gpointer data) { delete static_cast<Task*>(data); });
  }

  void run(const std::string& session, std::weak_ptr<Impl*> self) {
    g_main_context_push_thread_default(context.get());
    {
      Agent running(session, [this, self](std::optional<AuthorizationState> next) {
        loop.post([self, next = std::move(next)] {
          const auto impl = self.lock();
          if (impl && (*impl)->state != next) {
            (*impl)->state = next;
            (*impl)->changed.emit();
          }
        });
      });
      agent = &running;
      g_main_loop_run(agentLoop.get());
      agent = nullptr;
    }
    // Sends the answers to the requests that were still open.
    while (g_main_context_iteration(context.get(), FALSE)) {
    }
    g_main_context_pop_thread_default(context.get());
  }
};

Authorization::Authorization(foundation::MainLoop& loop, std::string session)
    : impl_(std::make_unique<Impl>(loop)) {
  Impl* impl = impl_.get();
  if (session.empty()) {
    g_warning("authorization: there is no logind session to be the agent of");
    return;
  }
  impl->context.reset(g_main_context_new());
  impl->agentLoop.reset(g_main_loop_new(impl->context.get(), FALSE));
  impl->alive = std::make_shared<Impl*>(impl);
  impl->thread =
      std::thread([impl, session = std::move(session), self = std::weak_ptr<Impl*>(impl->alive)] {
        impl->run(session, self);
      });
}

Authorization::~Authorization() {
  if (impl_->thread.joinable()) {
    impl_->onAgent([](Impl& impl) { g_main_loop_quit(impl.agentLoop.get()); });
    impl_->thread.join();
  }
}

const std::optional<AuthorizationState>& Authorization::state() const { return impl_->state; }

Signal& Authorization::changed() { return impl_->changed; }

void Authorization::respond(std::uint64_t id, std::string response) {
  if (impl_->thread.joinable()) {
    impl_->onAgent([id, response = std::move(response)](Impl& impl) mutable {
      if (impl.agent != nullptr) {
        impl.agent->respond(id, response);
      }
      explicit_bzero(response.data(), response.size());
    });
  }
}

void Authorization::cancel(std::uint64_t id) {
  if (impl_->thread.joinable()) {
    impl_->onAgent([id](Impl& impl) {
      if (impl.agent != nullptr) {
        impl.agent->cancel(id);
      }
    });
  }
}

}  // namespace veyrune::services
