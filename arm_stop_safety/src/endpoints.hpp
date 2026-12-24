// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Lei Zhou
//
// The safety topics' quality of service, and one log line per endpoint with what the middleware
// actually gave it. The ROS 2 command-line tools do not show another process's history and depth.
#ifndef ENDPOINTS_HPP_
#define ENDPOINTS_HPP_

#include <rmw/qos_string_conversions.h>

#include <string>

#include "rclcpp/rclcpp.hpp"

namespace arm_stop_safety
{
// Reliable, keep last, depth 1, volatile.
inline rclcpp::QoS safety_qos()
{
  return rclcpp::QoS(rclcpp::KeepLast(1)).reliable().durability_volatile();
}

// "endpoint pub|sub <topic> <history> <depth>"
template <typename EndpointT>
void log_endpoint(
  const rclcpp::Logger & logger, const std::string & direction, EndpointT & endpoint)
{
  const auto qos = endpoint.get_actual_qos().get_rmw_qos_profile();
  RCLCPP_INFO(
    logger, "endpoint %s %s %s %zu", direction.c_str(), endpoint.get_topic_name(),
    rmw_qos_history_policy_to_str(qos.history), qos.depth);
}
}  // namespace arm_stop_safety

#endif  // ENDPOINTS_HPP_
