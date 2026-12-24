// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Lei Zhou
//
// The only glue between ros2_control and Gazebo. Commands: every sensor_msgs/JointState the topic
// hardware plugin publishes becomes one std_msgs/Float64 per joint, value unchanged and in order.
// States: Gazebo's joint states pass through without their effort field, because the plugin
// fails on a field the arm's ros2_control block has no state interface for.
//
// Prints "ready" once every command output has a subscriber and a joint state has passed, then
// "connected" once the hardware plugin's publisher and subscription are matched too. The launch
// file starts controller_manager at the first and activates the hardware at the second, so that
// no command is published before the path to Gazebo exists and no controller starts from an
// unknown position.
#include <chrono>
#include <cstddef>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "rclcpp/rclcpp.hpp"
#include "sensor_msgs/msg/joint_state.hpp"
#include "std_msgs/msg/float64.hpp"

namespace
{
constexpr std::size_t kQueueDepth = 100;
constexpr std::chrono::milliseconds kReadyPoll{100};
constexpr int kWarnPeriodMs = 1000;
}  // namespace

class JointCommandRelay : public rclcpp::Node
{
public:
  JointCommandRelay() : Node("joint_command_relay")
  {
    const auto prefix = declare_parameter<std::string>("prefix", "/gz_arm");
    const auto joints = declare_parameter<std::vector<std::string>>(
      "joints", {"shoulder_pan_joint", "shoulder_lift_joint", "elbow_flex_joint",
                 "wrist_flex_joint", "wrist_roll_joint", "gripper_joint"});
    const auto qos = rclcpp::QoS(kQueueDepth).reliable();
    for (const auto & joint : joints) {
      pubs_[joint] =
        create_publisher<std_msgs::msg::Float64>(prefix + "/" + joint + "/cmd_pos", qos);
    }
    sub_ = create_subscription<sensor_msgs::msg::JointState>(
      prefix + "/joint_commands", qos,
      [this](sensor_msgs::msg::JointState::ConstSharedPtr in) { relay(*in); });
    state_pub_ = create_publisher<sensor_msgs::msg::JointState>(prefix + "/joint_states", qos);
    state_sub_ = create_subscription<sensor_msgs::msg::JointState>(
      prefix + "/sim_joint_states", qos, [this](sensor_msgs::msg::JointState::UniquePtr in) {
        in->effort.clear();
        state_pub_->publish(std::move(in));
        state_seen_ = true;
      });
    ready_timer_ = create_wall_timer(kReadyPoll, [this]() { check_ready(); });
  }

private:
  void relay(const sensor_msgs::msg::JointState & in)
  {
    if (in.position.size() != in.name.size()) {
      RCLCPP_ERROR_THROTTLE(
        get_logger(), *get_clock(), kWarnPeriodMs, "dropped a command: %zu names, %zu positions",
        in.name.size(), in.position.size());
      return;
    }
    for (std::size_t i = 0; i < in.name.size(); ++i) {
      const auto pub = pubs_.find(in.name.at(i));
      if (pub == pubs_.end()) {
        RCLCPP_ERROR_THROTTLE(
          get_logger(), *get_clock(), kWarnPeriodMs, "no output for joint '%s'",
          in.name.at(i).c_str());
        continue;
      }
      std_msgs::msg::Float64 out;
      out.data = in.position.at(i);
      pub->second->publish(out);
    }
  }

  void check_ready()
  {
    if (!state_seen_) {
      return;
    }
    for (const auto & [joint, pub] : pubs_) {
      if (pub->get_subscription_count() == 0) {
        return;
      }
    }
    if (!ready_) {
      ready_ = true;
      RCLCPP_INFO(get_logger(), "ready");
    }
    if (sub_->get_publisher_count() > 0 && state_pub_->get_subscription_count() > 0) {
      ready_timer_->cancel();
      RCLCPP_INFO(get_logger(), "connected");
    }
  }

  std::map<std::string, rclcpp::Publisher<std_msgs::msg::Float64>::SharedPtr> pubs_;
  rclcpp::Subscription<sensor_msgs::msg::JointState>::SharedPtr sub_;
  rclcpp::Publisher<sensor_msgs::msg::JointState>::SharedPtr state_pub_;
  rclcpp::Subscription<sensor_msgs::msg::JointState>::SharedPtr state_sub_;
  bool state_seen_{false};
  bool ready_{false};
  rclcpp::TimerBase::SharedPtr ready_timer_;
};

int main(int argc, char ** argv)
{
  rclcpp::init(argc, argv);
  rclcpp::spin(std::make_shared<JointCommandRelay>());
  rclcpp::shutdown();
  return 0;
}
