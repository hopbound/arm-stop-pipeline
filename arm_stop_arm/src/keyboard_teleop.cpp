// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Lei Zhou
//
// Keyboard teleoperation: reads keys from stdin (a terminal or a pipe) and jogs one joint at a
// time through the forward position controller, which the launch file has activated. Keys: 1-5
// select a joint, + and - move it by step_rad, q quits. The first target is the arm's measured
// position, so starting the node moves nothing.
//
// The controller's command message carries values without joint names, in the order of the
// controller's own `joints` parameter. That order is read from the controller at start; the node
// ends when the controller's joints are not the ones it was given.
#include <poll.h>
#include <termios.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdio>
#include <exception>
#include <iomanip>
#include <iostream>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "rclcpp/rclcpp.hpp"
#include "sensor_msgs/msg/joint_state.hpp"
#include "std_msgs/msg/float64_multi_array.hpp"

namespace
{
constexpr double kDefaultStepRad = 0.05;
constexpr const char * kController = "/forward_position_controller";
constexpr std::size_t kQueueDepth = 100;
constexpr int kKeyPollMs = 20;
// Limits on waiting, never results.
constexpr std::chrono::seconds kStartWait{60};
constexpr std::chrono::seconds kFlushWait{5};
constexpr std::chrono::milliseconds kStartPoll{50};

// Keys one at a time and without echo while stdin is a terminal; restored on exit.
class RawTerminal
{
public:
  RawTerminal() : active_(tcgetattr(STDIN_FILENO, &saved_) == 0)
  {
    if (active_) {
      termios raw = saved_;
      raw.c_lflag &= ~static_cast<tcflag_t>(ICANON | ECHO);
      active_ = tcsetattr(STDIN_FILENO, TCSANOW, &raw) == 0;
    }
  }
  ~RawTerminal()
  {
    if (active_) {
      tcsetattr(STDIN_FILENO, TCSANOW, &saved_);
    }
  }
  RawTerminal(const RawTerminal &) = delete;
  RawTerminal & operator=(const RawTerminal &) = delete;
  RawTerminal(RawTerminal &&) = delete;
  RawTerminal & operator=(RawTerminal &&) = delete;

private:
  termios saved_{};
  bool active_;
};
}  // namespace

class KeyboardTeleop : public rclcpp::Node
{
public:
  // `joints`: keys 1 to 5 select from this list, in this order.
  KeyboardTeleop()
  : Node("keyboard_teleop"),
    joints_(declare_parameter<std::vector<std::string>>(
      "joints", {"shoulder_pan_joint", "shoulder_lift_joint", "elbow_flex_joint",
                 "wrist_flex_joint", "wrist_roll_joint"})),
    step_(declare_parameter<double>("step_rad", kDefaultStepRad)),
    pub_(create_publisher<std_msgs::msg::Float64MultiArray>(
      std::string(kController) + "/commands", rclcpp::QoS(kQueueDepth)))
  {
    sub_ = create_subscription<sensor_msgs::msg::JointState>(
      "/joint_states", rclcpp::QoS(1), [this](sensor_msgs::msg::JointState::ConstSharedPtr in) {
        for (std::size_t i = 0; i < in->name.size() && i < in->position.size(); ++i) {
          measured_[in->name.at(i)] = in->position.at(i);
        }
      });
  }

  // Reads keys until q, end of input or shutdown. False when the arm never came up.
  bool run()
  {
    if (!wait_for_arm()) {
      RCLCPP_ERROR(get_logger(), "no joint states or no forward position controller");
      return false;
    }
    if (!read_command_order()) {
      RCLCPP_ERROR(get_logger(), "the controller's joints are not this node's");
      return false;
    }
    std::cout << "1-" << joints_.size() << " joint, + and - move, q quits" << std::endl;
    show();
    const RawTerminal terminal;
    bool more = true;
    while (more && rclcpp::ok()) {
      rclcpp::spin_some(shared_from_this());
      pollfd input{STDIN_FILENO, POLLIN, 0};
      if (poll(&input, 1, kKeyPollMs) > 0) {
        char key = 'q';
        more = read(STDIN_FILENO, &key, 1) == 1 && on_key(key);
      }
    }
    return pub_->wait_for_all_acked(kFlushWait);
  }

private:
  bool wait_for_arm()
  {
    const auto end = std::chrono::steady_clock::now() + kStartWait;
    while (rclcpp::ok() && std::chrono::steady_clock::now() < end) {
      rclcpp::spin_some(shared_from_this());
      if (pub_->get_subscription_count() > 0 && take_measured()) {
        return true;
      }
      rclcpp::sleep_for(kStartPoll);
    }
    return false;
  }

  // Reads the controller's joints, in its order; false unless they are the ones in joints_.
  bool read_command_order()
  {
    const auto client =
      std::make_shared<rclcpp::AsyncParametersClient>(shared_from_this(), kController);
    if (!client->wait_for_service(kStartWait)) {
      return false;
    }
    auto reply = client->get_parameters({"joints"});
    if (
      rclcpp::spin_until_future_complete(shared_from_this(), reply, kStartWait) !=
      rclcpp::FutureReturnCode::SUCCESS) {
      return false;
    }
    const auto values = reply.get();
    if (
      values.size() != 1 ||
      values.front().get_type() != rclcpp::ParameterType::PARAMETER_STRING_ARRAY) {
      return false;
    }
    command_order_ = values.front().as_string_array();
    return std::is_permutation(
      command_order_.begin(), command_order_.end(), joints_.begin(), joints_.end());
  }

  // Sets the target to the measured position; false until every joint has one.
  bool take_measured()
  {
    std::map<std::string, double> target;
    for (const auto & joint : joints_) {
      const auto found = measured_.find(joint);
      if (found == measured_.end()) {
        return false;
      }
      target[joint] = found->second;
    }
    target_ = target;
    return !target_.empty();
  }

  // False when the key ends the session.
  bool on_key(char key)
  {
    if (key == 'q') {
      return false;
    }
    if (key == '+' || key == '-') {
      target_.at(joints_.at(selected_)) += key == '+' ? step_ : -step_;
      std_msgs::msg::Float64MultiArray out;
      for (const auto & joint : command_order_) {
        out.data.push_back(target_.at(joint));
      }
      pub_->publish(out);
      show();
    } else if (key >= '1' && static_cast<std::size_t>(key - '1') < joints_.size()) {
      selected_ = static_cast<std::size_t>(key - '1');
      show();
    }
    return true;
  }

  void show() const
  {
    std::cout << joints_.at(selected_) << " target " << std::fixed << std::setprecision(3)
              << target_.at(joints_.at(selected_)) << " rad" << std::endl;
  }

  std::vector<std::string> joints_;
  std::vector<std::string> command_order_;
  double step_{kDefaultStepRad};
  std::map<std::string, double> measured_;
  std::map<std::string, double> target_;
  std::size_t selected_{0};
  rclcpp::Publisher<std_msgs::msg::Float64MultiArray>::SharedPtr pub_;
  rclcpp::Subscription<sensor_msgs::msg::JointState>::SharedPtr sub_;
};

int main(int argc, char ** argv)
{
  try {
    rclcpp::init(argc, argv);
    const bool passed = std::make_shared<KeyboardTeleop>()->run();
    rclcpp::shutdown();
    return passed ? 0 : 1;
  } catch (const std::exception & error) {
    static_cast<void>(std::fputs(error.what(), stderr));
    return 1;
  } catch (...) {
    return 1;
  }
}
