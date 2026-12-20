// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Lei Zhou
//
// Detector stub: on each /frames message, compute, then publish the value on /detections.
#include <chrono>
#include <memory>

#include "arm_stop_chain/busy.hpp"
#include "rclcpp/rclcpp.hpp"
#include "std_msgs/msg/u_int64.hpp"

namespace
{
constexpr int kDefaultWorkUs = 2000;  // default of the work_us parameter
}  // namespace

class Detector : public rclcpp::Node
{
public:
  Detector()
  : Node("detector"),
    work_(std::chrono::microseconds(declare_parameter<int>("work_us", kDefaultWorkUs))),
    pub_(create_publisher<std_msgs::msg::UInt64>("detections", rclcpp::QoS(1))),
    sub_(create_subscription<std_msgs::msg::UInt64>(
      "frames", rclcpp::QoS(1), [this](std_msgs::msg::UInt64::ConstSharedPtr in) {
        arm_stop_chain::busy_for(work_);
        std_msgs::msg::UInt64 out;
        out.data = in->data;
        pub_->publish(out);
      }))
  {
  }

private:
  std::chrono::microseconds work_{0};
  rclcpp::Publisher<std_msgs::msg::UInt64>::SharedPtr pub_;
  rclcpp::Subscription<std_msgs::msg::UInt64>::SharedPtr sub_;
};

int main(int argc, char ** argv)
{
  rclcpp::init(argc, argv);
  rclcpp::spin(std::make_shared<Detector>());
  rclcpp::shutdown();
  return 0;
}
