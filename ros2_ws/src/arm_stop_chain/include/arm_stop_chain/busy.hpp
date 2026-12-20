// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Lei Zhou
#pragma once
#include <chrono>

namespace arm_stop_chain
{
// Spin for a fixed wall time so "compute" is visible and deterministic in the trace.
inline void busy_for(std::chrono::microseconds d)
{
  const auto end = std::chrono::steady_clock::now() + d;
  while (std::chrono::steady_clock::now() < end) {
  }
}
}  // namespace arm_stop_chain
