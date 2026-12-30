// Copyright (c) 2026 Asaad Khan
// SPDX-License-Identifier: BSD-3-Clause
//
// The processor time of this process, for the tests that it is idle when nothing
// happens (Requirement 21.1).
#pragma once
#include <chrono>
#include <ctime>

namespace veyrune::testing_support {

inline std::chrono::nanoseconds processCpuTime() {
  timespec time{};
  clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &time);
  return std::chrono::seconds(time.tv_sec) + std::chrono::nanoseconds(time.tv_nsec);
}

// The milliseconds of processor time, of all threads, spent while run() ran.
template <typename Run>
long cpuMilliseconds(Run&& run) {
  const std::chrono::nanoseconds before = processCpuTime();
  run();
  return static_cast<long>(
      std::chrono::duration_cast<std::chrono::milliseconds>(processCpuTime() - before).count());
}

}  // namespace veyrune::testing_support
