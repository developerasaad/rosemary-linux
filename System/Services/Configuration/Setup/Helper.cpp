// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// veyrune-setup: the privileged half of first-run setup. systemd starts one for
// each connection to the socket that only the login screen's user may open. It
// does nothing once setup is complete. Everything that it receives is checked.
#include <gio/gio.h>
#include <pwd.h>
#include <string.h>

#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "Services/Configuration/Setup/Setup.h"

namespace veyrune::setup {
namespace {

namespace fs = std::filesystem;

// Runs a program with these arguments, without a shell, and writes input to it.
bool run(const std::vector<std::string>& arguments, const std::string* input = nullptr) {
  std::vector<const char*> argv;
  for (const std::string& argument : arguments) {
    argv.push_back(argument.c_str());
  }
  argv.push_back(nullptr);
  GError* error = nullptr;
  GSubprocess* process =
      g_subprocess_newv(argv.data(),
                        static_cast<GSubprocessFlags>(
                            (input ? G_SUBPROCESS_FLAGS_STDIN_PIPE : G_SUBPROCESS_FLAGS_NONE) |
                            G_SUBPROCESS_FLAGS_STDOUT_SILENCE),
                        &error);
  bool ok = process != nullptr;
  if (ok) {
    GBytes* bytes = input ? g_bytes_new_static(input->data(), input->size()) : nullptr;
    ok = g_subprocess_communicate(process, bytes, nullptr, nullptr, nullptr, &error) &&
         g_subprocess_get_successful(process);
    if (bytes) {
      g_bytes_unref(bytes);
    }
    g_object_unref(process);
  }
  if (error) {
    std::cerr << arguments.front() << ": " << error->message << '\n';
    g_error_free(error);
  }
  return ok;
}

bool supportedLocale(const std::string& locale) {
  std::ifstream input("/usr/share/i18n/SUPPORTED");
  std::string line;
  while (std::getline(input, line)) {
    if (line == locale + " UTF-8") {
      return true;
    }
  }
  return false;
}

bool knownTimezone(const std::string& zone) {
  if (zone.empty() || zone.size() > 64 || zone.front() == '/' ||
      zone.find("..") != std::string::npos) {
    return false;
  }
  std::error_code error;
  return fs::is_regular_file(fs::path("/usr/share/zoneinfo") / zone, error);
}

bool generateLocale(const std::string& locale) {
  const fs::path file = "/etc/locale.gen";
  std::ifstream input(file);
  std::ostringstream out;
  std::string line;
  bool present = false;
  while (std::getline(input, line)) {
    if (line == "# " + locale + " UTF-8" || line == locale + " UTF-8") {
      line = locale + " UTF-8";
      present = true;
    }
    out << line << '\n';
  }
  if (!present) {
    out << locale << " UTF-8\n";
  }
  input.close();
  std::ofstream output(file, std::ios::trunc);
  output << out.str();
  output.close();
  return output.good() && run({"/usr/sbin/locale-gen"}) &&
         run({"/usr/sbin/update-locale", "LANG=" + locale});
}

std::string readLine(const fs::path& file) {
  std::ifstream input(file);
  std::string line;
  std::getline(input, line);
  return line;
}

std::string configure(std::map<std::string, std::string>& values) {
  const fs::path state = kStateDirectory;
  if (!needed(state)) {
    return "this system is already set up";
  }
  const std::string user = values["username"];
  if (auto why = checkUsername(user); !why.empty()) {
    return why;
  }
  if (auto why = checkFullName(values["fullname"]); !why.empty()) {
    return why;
  }
  if (auto why = checkPassword(values["password"]); !why.empty()) {
    return why;
  }
  if (!supportedLocale(values["locale"])) {
    return "unknown language";
  }
  if (!knownTimezone(values["timezone"])) {
    return "unknown time zone";
  }
  std::error_code error;
  fs::create_directories(state, error);
  // An account of an interrupted setup is removed before another is made.
  if (fs::exists(state / kPending, error)) {
    const std::string previous = readLine(state / kPending);
    if (checkUsername(previous).empty() && getpwnam(previous.c_str())) {
      run({"/usr/sbin/userdel", "--remove", previous});
    }
  }
  if (getpwnam(user.c_str())) {
    return "this user name is taken";
  }
  {
    std::ofstream pending(state / kPending, std::ios::trunc);
    pending << user << '\n';
    if (!pending.good()) {
      return "cannot record the setup";
    }
  }
  if (!run({"/usr/sbin/useradd", "--create-home", "--shell", "/bin/bash", "--comment",
            values["fullname"], "--groups", "sudo,audio,video", "--", user})) {
    fs::remove(state / kPending, error);
    return "cannot create the account";
  }
  std::string secret = user + ":" + values["password"] + "\n";
  const bool passwordSet = run({"/usr/sbin/chpasswd"}, &secret);
  explicit_bzero(secret.data(), secret.size());
  std::string failure;
  if (!passwordSet) {
    failure = "cannot set the password";
  } else if (!generateLocale(values["locale"])) {
    failure = "cannot set the language";
  } else if (!run({"/usr/bin/timedatectl", "set-timezone", values["timezone"]})) {
    failure = "cannot set the time zone";
  }
  if (!failure.empty()) {
    run({"/usr/sbin/userdel", "--remove", user});
    fs::remove(state / kPending, error);
    return failure;
  }
  {
    std::ofstream complete(state / kComplete, std::ios::trunc);
    complete << user << '\n';
  }
  fs::remove(state / kPending, error);
  return {};
}

int serve() {
  std::map<std::string, std::string> values;
  std::string line;
  std::size_t total = 0;
  while (std::getline(std::cin, line) && !line.empty()) {
    total += line.size();
    if (total > 4096) {
      break;
    }
    const std::size_t at = line.find('=');
    if (at != std::string::npos) {
      values[line.substr(0, at)] = line.substr(at + 1);
    }
    explicit_bzero(line.data(), line.size());
  }
  const std::string failure = configure(values);
  explicit_bzero(values["password"].data(), values["password"].size());
  if (failure.empty()) {
    std::cout << "ok\n";
    return 0;
  }
  std::cout << "error: " << failure << '\n';
  return 1;
}

}  // namespace
}  // namespace veyrune::setup

int main() { return veyrune::setup::serve(); }
