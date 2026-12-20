// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Lei Zhou
//
// Stop decision (sampling stage): the subscription only caches the latest /detections value; a
// wall timer running at its own period consumes it and publishes the command on /cmd. The gap
// between "cached" and "timer fires" is the sampling wait.
#include <chrono>
#include <memory>
#include <optional>

#include "arm_stop_chain/busy.hpp"
#include "rclcpp/rclcpp.hpp"
#include "std_msgs/msg/u_int64.hpp"

namespace
{
constexpr int kDefaultWorkUs = 1000;  // default of the work_us parameter
}  // namespace

class StopDecision : public rclcpp::Node
{
public:
  StopDecision() : Node("stop_decision")
  {
    const auto period = std::chrono::milliseconds(declare_parameter<int>("period_ms", 100));
    work_ = std::chrono::microseconds(declare_parameter<int>("work_us", kDefaultWorkUs));
    pub_ = create_publisher<std_msgs::msg::UInt64>("cmd", rclcpp::QoS(1));
    sub_ = create_subscription<std_msgs::msg::UInt64>(
      "detections", rclcpp::QoS(1),
      [this](std_msgs::msg::UInt64::ConstSharedPtr in) { latest_ = in->data; });
    timer_ = create_wall_timer(period, [this]() {
      if (!latest_) {
        return;  // nothing new since the last tick: publish nothing
      }
      arm_stop_chain::busy_for(work_);
      std_msgs::msg::UInt64 out;
      out.data = *latest_;
      latest_.reset();
      pub_->publish(out);
    });
  }

private:
  std::chrono::microseconds work_{0};
  std::optional<uint64_t> latest_;
  rclcpp::Publisher<std_msgs::msg::UInt64>::SharedPtr pub_;
  rclcpp::Subscription<std_msgs::msg::UInt64>::SharedPtr sub_;
  rclcpp::TimerBase::SharedPtr timer_;
};

int main(int argc, char ** argv)
{
  rclcpp::init(argc, argv);
  rclcpp::spin(std::make_shared<StopDecision>());
  rclcpp::shutdown();
  return 0;
}
