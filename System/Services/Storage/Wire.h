// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// org.veyrune.FileOperations1: how the file-operation service and its clients
// talk. Part of the service implementations, not of their interfaces.

#pragma once

#include <gio/gio.h>

#include <optional>

#include "Services/Storage/Operation.h"

namespace veyrune::services::wire {

inline constexpr const char* kName = "org.veyrune.FileOperations1";
inline constexpr const char* kPath = "/org/veyrune/FileOperations1";
inline constexpr const char* kInterface = "org.veyrune.FileOperations1";

inline constexpr const char* kIntrospection = R"xml(<node>
  <interface name="org.veyrune.FileOperations1">
    <method name="Start">
      <arg type="s" direction="in" name="type"/>
      <arg type="as" direction="in" name="sources"/>
      <arg type="s" direction="in" name="destination"/>
      <arg type="ay" direction="in" name="name"/>
      <arg type="b" direction="in" name="from_clipboard"/>
      <arg type="t" direction="out" name="id"/>
    </method>
    <method name="Act">
      <arg type="t" direction="in" name="id"/>
      <arg type="s" direction="in" name="action"/>
    </method>
    <method name="ActAll">
      <arg type="s" direction="in" name="action"/>
    </method>
    <method name="Resolve">
      <arg type="t" direction="in" name="id"/>
      <arg type="u" direction="in" name="serial"/>
      <arg type="s" direction="in" name="choice"/>
      <arg type="b" direction="in" name="all"/>
    </method>
    <method name="List">
      <arg type="aa{sv}" direction="out" name="operations"/>
    </method>
    <signal name="Changed"/>
  </interface>
</node>)xml";

GVariant* pack(const OperationInfo& operation);
std::optional<OperationInfo> unpack(GVariant* dictionary);

// The parameters of Start, and back.
GVariant* packRequest(const OperationRequest& request);
std::optional<OperationRequest> unpackRequest(GVariant* parameters);

}  // namespace veyrune::services::wire
