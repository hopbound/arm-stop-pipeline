// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Lei Zhou
//
// Camera-like source: a wall timer publishes a sequence number on /frames every period_ms.
#include <chrono>
#include <memory>

#include "arm_stop_chain/busy.hpp"
#include "rclcpp/rclcpp.hpp"
#include "std_msgs/msg/u_int64.hpp"

namespace
{
constexpr int kDefaultWorkUs = 500;  // default of the work_us parameter
}  // namespace

class Camera : public rclcpp::Node
{
public:
  Camera() : Node("camera")
  {
    const auto period = std::chrono::milliseconds(declare_parameter<int>("period_ms", 100));
    work_ = std::chrono::microseconds(declare_parameter<int>("work_us", kDefaultWorkUs));
    pub_ = create_publisher<std_msgs::msg::UInt64>("frames", rclcpp::QoS(1));
    timer_ = create_wall_timer(period, [this]() {
      arm_stop_chain::busy_for(work_);
      std_msgs::msg::UInt64 m;
      m.data = seq_++;
      pub_->publish(m);
    });
  }

private:
  std::chrono::microseconds work_{0};
  uint64_t seq_{0};
  rclcpp::Publisher<std_msgs::msg::UInt64>::SharedPtr pub_;
  rclcpp::TimerBase::SharedPtr timer_;
};

int main(int argc, char ** argv)
{
  rclcpp::init(argc, argv);
  rclcpp::spin(std::make_shared<Camera>());
  rclcpp::shutdown();
  return 0;
}
