// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Lei Zhou
//
// The "zone clear" heartbeat: a counter on /safety/zone_clear every period_ms. The safety core
// stops the arm when it is late. Until a person detector exists, nothing here looks at the zone.
//
// Two test-mode parameters, changeable at run time, make the heartbeat fail on purpose:
//   delay_ms   added to every period (0: none)
//   skip_from  first counter that is not published (-1: publish all)
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <memory>
#include <vector>

#include "endpoints.hpp"
#include "rcl_interfaces/msg/set_parameters_result.hpp"
#include "rclcpp/rclcpp.hpp"
#include "std_msgs/msg/u_int64.hpp"

namespace
{
constexpr int64_t kDefaultPeriodMs = 20;
constexpr int64_t kPublishAll = -1;
}  // namespace

class HeartbeatPublisher : public rclcpp::Node
{
public:
  HeartbeatPublisher()
  : Node("heartbeat_publisher"),
    pub_(
      create_publisher<std_msgs::msg::UInt64>("/safety/zone_clear", arm_stop_safety::safety_qos()))
  {
    period_ms_ = declare_parameter<int64_t>("period_ms", kDefaultPeriodMs);
    delay_ms_ = declare_parameter<int64_t>("delay_ms", 0);
    skip_from_ = declare_parameter<int64_t>("skip_from", kPublishAll);
    arm_stop_safety::log_endpoint(get_logger(), "pub", *pub_);
    on_set_ = add_on_set_parameters_callback(
      [this](const std::vector<rclcpp::Parameter> & parameters) { return on_set(parameters); });
    restart_timer();
  }

private:
  rcl_interfaces::msg::SetParametersResult on_set(const std::vector<rclcpp::Parameter> & parameters)
  {
    rcl_interfaces::msg::SetParametersResult result;
    int64_t period = period_ms_;
    int64_t delay = delay_ms_;
    int64_t skip = skip_from_;
    for (const auto & parameter : parameters) {
      if (parameter.get_name() == "period_ms") {
        period = parameter.as_int();
      } else if (parameter.get_name() == "delay_ms") {
        delay = parameter.as_int();
      } else if (parameter.get_name() == "skip_from") {
        skip = parameter.as_int();
      }
    }
    result.successful = period > 0 && delay >= 0;
    if (!result.successful) {
      result.reason = "period_ms is at least 1, delay_ms at least 0";
      return result;
    }
    const bool restart = period != period_ms_ || delay != delay_ms_;
    period_ms_ = period;
    delay_ms_ = delay;
    skip_from_ = skip;
    if (restart) {
      restart_timer();
    }
    return result;
  }

  void restart_timer()
  {
    timer_ =
      create_wall_timer(std::chrono::milliseconds(period_ms_ + delay_ms_), [this]() { publish(); });
  }

  void publish()
  {
    ++counter_;
    if (skip_from_ >= 0 && counter_ >= static_cast<uint64_t>(skip_from_)) {
      return;
    }
    std_msgs::msg::UInt64 out;
    out.data = counter_;
    pub_->publish(out);
  }

  int64_t period_ms_{kDefaultPeriodMs};
  int64_t delay_ms_{0};
  int64_t skip_from_{kPublishAll};
  uint64_t counter_{0};
  rclcpp::Publisher<std_msgs::msg::UInt64>::SharedPtr pub_;
  rclcpp::node_interfaces::OnSetParametersCallbackHandle::SharedPtr on_set_;
  rclcpp::TimerBase::SharedPtr timer_;
};

int main(int argc, char ** argv)
{
  try {
    rclcpp::init(argc, argv);
    rclcpp::spin(std::make_shared<HeartbeatPublisher>());
    rclcpp::shutdown();
    return 0;
  } catch (const std::exception & error) {
    static_cast<void>(std::fputs(error.what(), stderr));
    return 1;
  } catch (...) {
    return 1;
  }
}
