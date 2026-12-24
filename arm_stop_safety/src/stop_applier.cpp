// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Lei Zhou
//
// Applies the safety core's stop to the arm, through ros2_control's own controller switch, so the
// same node stops the simulated arm and a real one.
//
// On /safety/stop: list the controllers; deactivate, strictly, whichever motion controller is
// active; list again. Once neither is active and every joint has stood still for kStillSamples
// messages of /joint_states, acknowledge the stop id on /safety/stop_ack. If any call fails there
// is no acknowledgement, and the core removes power. This node never activates a controller.
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <memory>
#include <string>
#include <vector>

#include "controller_manager_msgs/srv/list_controllers.hpp"
#include "controller_manager_msgs/srv/switch_controller.hpp"
#include "endpoints.hpp"
#include "rclcpp/rclcpp.hpp"
#include "sensor_msgs/msg/joint_state.hpp"
#include "std_msgs/msg/u_int64.hpp"

namespace
{
using ListControllers = controller_manager_msgs::srv::ListControllers;
using SwitchController = controller_manager_msgs::srv::SwitchController;
constexpr double kStillRadPerS = 0.01;
constexpr std::size_t kStillSamples = 10;
}  // namespace

class StopApplier : public rclcpp::Node
{
public:
  StopApplier()
  : Node("stop_applier"),
    motion_controllers_({"joint_trajectory_controller", "forward_position_controller"})
  {
    const auto qos = arm_stop_safety::safety_qos();
    list_ = create_client<ListControllers>("/controller_manager/list_controllers");
    switch_ = create_client<SwitchController>("/controller_manager/switch_controller");
    ack_pub_ = create_publisher<std_msgs::msg::UInt64>("/safety/stop_ack", qos);
    stop_sub_ = create_subscription<std_msgs::msg::UInt64>(
      "/safety/stop", qos, [this](std_msgs::msg::UInt64::ConstSharedPtr in) { on_stop(in->data); });
    state_sub_ = create_subscription<sensor_msgs::msg::JointState>(
      "/joint_states", qos,
      [this](sensor_msgs::msg::JointState::ConstSharedPtr in) { on_joint_states(*in); });
    arm_stop_safety::log_endpoint(get_logger(), "pub", *ack_pub_);
    arm_stop_safety::log_endpoint(get_logger(), "sub", *stop_sub_);
    arm_stop_safety::log_endpoint(get_logger(), "sub", *state_sub_);
  }

private:
  enum class State { kIdle, kSwitching, kWaitingStill };

  void on_stop(uint64_t stop_id)
  {
    RCLCPP_WARN(get_logger(), "stop %lu", stop_id);
    stop_id_ = stop_id;
    state_ = State::kSwitching;
    list_active([this](const std::vector<std::string> & active) {
      if (active.empty()) {
        wait_still();
      } else {
        deactivate(active);
      }
    });
  }

  void fail(const char * what)
  {
    state_ = State::kIdle;
    RCLCPP_ERROR(get_logger(), "stop %lu NOT applied: %s", stop_id_, what);
  }

  // Calls `next` with the active motion controllers, unless a newer stop has arrived meanwhile.
  template <typename NextT>
  void list_active(NextT next)
  {
    if (!list_->service_is_ready()) {
      fail("no list_controllers service");
      return;
    }
    list_->async_send_request(
      std::make_shared<ListControllers::Request>(),
      [this, next, id = stop_id_](rclcpp::Client<ListControllers>::SharedFuture reply) {
        if (id != stop_id_) {
          return;
        }
        std::vector<std::string> active;
        for (const auto & controller : reply.get()->controller) {
          if (
            is_motion(controller.name) && controller.state != "inactive" &&
            controller.state != "unconfigured") {
            active.push_back(controller.name);
          }
        }
        next(active);
      });
  }

  [[nodiscard]] bool is_motion(const std::string & name) const
  {
    return std::find(motion_controllers_.begin(), motion_controllers_.end(), name) !=
           motion_controllers_.end();
  }

  void deactivate(const std::vector<std::string> & active)
  {
    if (!switch_->service_is_ready()) {
      fail("no switch_controller service");
      return;
    }
    auto request = std::make_shared<SwitchController::Request>();
    request->deactivate_controllers = active;
    request->strictness = SwitchController::Request::STRICT;
    switch_->async_send_request(
      request, [this, id = stop_id_](rclcpp::Client<SwitchController>::SharedFuture reply) {
        if (id != stop_id_) {
          return;
        }
        if (!reply.get()->ok) {
          fail("the switch was refused");
          return;
        }
        // The reply is not trusted alone: the list must show it.
        list_active([this](const std::vector<std::string> & still_active) {
          if (still_active.empty()) {
            wait_still();
          } else {
            fail("a motion controller is still active");
          }
        });
      });
  }

  void wait_still()
  {
    still_samples_ = 0;
    state_ = State::kWaitingStill;
  }

  void on_joint_states(const sensor_msgs::msg::JointState & in)
  {
    if (state_ != State::kWaitingStill) {
      return;
    }
    still_samples_ = is_still(in) ? still_samples_ + 1 : 0;
    if (still_samples_ >= kStillSamples) {
      state_ = State::kIdle;
      std_msgs::msg::UInt64 out;
      out.data = stop_id_;
      ack_pub_->publish(out);
      RCLCPP_WARN(get_logger(), "stop %lu applied: the arm stands still", stop_id_);
    }
  }

  // Every named joint has a velocity below the threshold; a NaN is not still.
  [[nodiscard]] static bool is_still(const sensor_msgs::msg::JointState & in)
  {
    return !in.name.empty() && in.velocity.size() == in.name.size() &&
           std::all_of(in.velocity.begin(), in.velocity.end(), [](double velocity) {
             return std::abs(velocity) < kStillRadPerS;
           });
  }

  std::vector<std::string> motion_controllers_;
  State state_{State::kIdle};
  uint64_t stop_id_{0};
  std::size_t still_samples_{0};
  rclcpp::Client<ListControllers>::SharedPtr list_;
  rclcpp::Client<SwitchController>::SharedPtr switch_;
  rclcpp::Publisher<std_msgs::msg::UInt64>::SharedPtr ack_pub_;
  rclcpp::Subscription<std_msgs::msg::UInt64>::SharedPtr stop_sub_;
  rclcpp::Subscription<sensor_msgs::msg::JointState>::SharedPtr state_sub_;
};

int main(int argc, char ** argv)
{
  try {
    rclcpp::init(argc, argv);
    rclcpp::spin(std::make_shared<StopApplier>());
    rclcpp::shutdown();
    return 0;
  } catch (const std::exception & error) {
    static_cast<void>(std::fputs(error.what(), stderr));
    return 1;
  } catch (...) {
    return 1;
  }
}
