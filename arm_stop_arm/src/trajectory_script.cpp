// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Lei Zhou
//
// Scripted trajectory: a FollowJointTrajectory client of the joint trajectory controller. One run
// sends the waypoint list as one goal, or one goal per waypoint (per_waypoint). A goal passes when
// the controller reports SUCCEEDED and every joint then stays within `tolerance` of the target for
// kSettledSamples consecutive /joint_states messages. Exit status 0 when every goal passes.
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <functional>
#include <iomanip>
#include <iostream>
#include <limits>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "control_msgs/action/follow_joint_trajectory.hpp"
#include "rclcpp/rclcpp.hpp"
#include "rclcpp_action/rclcpp_action.hpp"
#include "sensor_msgs/msg/joint_state.hpp"
#include "trajectory_msgs/msg/joint_trajectory_point.hpp"

namespace
{
using Follow = control_msgs::action::FollowJointTrajectory;
constexpr double kDefaultToleranceRad = 0.02;
constexpr std::size_t kSettledSamples = 25;
constexpr std::size_t kStateDepth = 10;
// Limits on waiting, never results.
constexpr std::chrono::seconds kServerWait{60};
constexpr std::chrono::seconds kGoalWait{120};
constexpr std::chrono::seconds kSettleWait{20};
constexpr std::chrono::milliseconds kSpinSlice{5};
}  // namespace

class TrajectoryScript : public rclcpp::Node
{
public:
  TrajectoryScript()
  : Node("trajectory_script"),
    joints_(declare_parameter<std::vector<std::string>>("joints", std::vector<std::string>{}))
  {
    const auto flat = declare_parameter<std::vector<double>>("waypoints", std::vector<double>{});
    segment_s_ = declare_parameter<double>("segment_s", 1.0);
    runs_ = declare_parameter<int64_t>("runs", 1);
    per_waypoint_ = declare_parameter<bool>("per_waypoint", false);
    tolerance_ = declare_parameter<double>("tolerance", kDefaultToleranceRad);
    if (joints_.empty() || flat.empty() || flat.size() % joints_.size() != 0) {
      throw std::invalid_argument("waypoints must hold one value per joint for each waypoint");
    }
    if (segment_s_ <= 0.0 || runs_ < 1) {
      throw std::invalid_argument("segment_s must be positive and runs at least 1");
    }
    std::vector<double> row;
    for (const double value : flat) {
      row.push_back(value);
      if (row.size() == joints_.size()) {
        waypoints_.push_back(std::exchange(row, {}));
      }
    }
    client_ = rclcpp_action::create_client<Follow>(
      this, "/joint_trajectory_controller/follow_joint_trajectory");
    sub_ = create_subscription<sensor_msgs::msg::JointState>(
      "/joint_states", rclcpp::QoS(kStateDepth),
      [this](sensor_msgs::msg::JointState::ConstSharedPtr in) { on_state(*in); });
  }

  // True when every goal of every run passed.
  bool run()
  {
    if (!client_->wait_for_action_server(kServerWait)) {
      RCLCPP_ERROR(get_logger(), "no joint trajectory controller");
      return false;
    }
    std::size_t passed = 0;
    std::size_t total = 0;
    for (int64_t i = 1; i <= runs_; ++i) {
      if (!per_waypoint_) {
        ++total;
        passed += goal(i, waypoints_.size(), waypoints_) ? 1 : 0;
        continue;
      }
      std::size_t number = 0;
      for (const auto & waypoint : waypoints_) {
        ++total;
        passed += goal(i, ++number, {waypoint}) ? 1 : 0;
      }
    }
    std::cout << "goals passed: " << passed << " of " << total << std::endl;
    return passed == total;
  }

private:
  using GoalHandle = rclcpp_action::ClientGoalHandle<Follow>;

  void on_state(const sensor_msgs::msg::JointState & in)
  {
    for (std::size_t i = 0; i < in.name.size() && i < in.position.size(); ++i) {
      positions_[in.name.at(i)] = in.position.at(i);
    }
    settled_ = within_tolerance() ? settled_ + 1 : 0;
  }

  [[nodiscard]] bool within_tolerance() const
  {
    for (std::size_t j = 0; j < target_.size(); ++j) {
      const auto found = positions_.find(joints_.at(j));
      // Written so that a NaN position is out of tolerance.
      if (found == positions_.end() || !(std::abs(found->second - target_.at(j)) <= tolerance_)) {
        return false;
      }
    }
    return !target_.empty();
  }

  // Spins until `done` or the limit; returns whether it is done.
  bool spin_until(const std::function<bool()> & done, std::chrono::seconds limit)
  {
    const auto end = std::chrono::steady_clock::now() + limit;
    while (rclcpp::ok() && !done() && std::chrono::steady_clock::now() < end) {
      rclcpp::spin_some(get_node_base_interface());
      rclcpp::sleep_for(kSpinSlice);
    }
    return done();
  }

  bool goal(int64_t run, std::size_t waypoint, const std::vector<std::vector<double>> & points)
  {
    Follow::Goal request;
    request.trajectory.joint_names = joints_;
    double at = 0.0;
    for (const auto & positions : points) {
      at += segment_s_;
      trajectory_msgs::msg::JointTrajectoryPoint point;
      point.positions = positions;
      point.time_from_start = rclcpp::Duration::from_seconds(at);
      request.trajectory.points.push_back(point);
    }
    target_ = points.back();

    const std::string status = execute(request);
    settled_ = 0;  // only states received after the result count
    const bool reached = spin_until([this]() { return settled_ >= kSettledSamples; }, kSettleWait);
    const bool pass = status == "SUCCEEDED" && reached;
    std::cout << std::setprecision(std::numeric_limits<double>::max_digits10) << "run " << run
              << " waypoint " << waypoint << ": " << status
              << (reached ? ", every joint within tolerance" : ", NOT within tolerance") << '\n';
    for (std::size_t j = 0; j < joints_.size(); ++j) {
      const auto found = positions_.find(joints_.at(j));
      std::cout << "final run=" << run << " waypoint=" << waypoint << " joint=" << joints_.at(j)
                << " target=" << target_.at(j)
                << " position=" << (found == positions_.end() ? std::nan("") : found->second)
                << '\n';
    }
    return pass;
  }

  std::string execute(const Follow::Goal & request)
  {
    auto sent = client_->async_send_goal(request);
    if (
      rclcpp::spin_until_future_complete(get_node_base_interface(), sent, kGoalWait) !=
      rclcpp::FutureReturnCode::SUCCESS) {
      return "NO RESPONSE";
    }
    const GoalHandle::SharedPtr handle = sent.get();
    if (!handle) {
      return "REJECTED";
    }
    auto result = client_->async_get_result(handle);
    if (
      rclcpp::spin_until_future_complete(get_node_base_interface(), result, kGoalWait) !=
      rclcpp::FutureReturnCode::SUCCESS) {
      return "NO RESULT";
    }
    return result.get().code == rclcpp_action::ResultCode::SUCCEEDED ? "SUCCEEDED" : "FAILED";
  }

  std::vector<std::string> joints_;
  std::vector<std::vector<double>> waypoints_;
  double segment_s_{1.0};
  int64_t runs_{1};
  bool per_waypoint_{false};
  double tolerance_{kDefaultToleranceRad};
  std::vector<double> target_;
  std::map<std::string, double> positions_;
  std::size_t settled_{0};
  rclcpp_action::Client<Follow>::SharedPtr client_;
  rclcpp::Subscription<sensor_msgs::msg::JointState>::SharedPtr sub_;
};

int main(int argc, char ** argv)
{
  try {
    rclcpp::init(argc, argv);
    const bool passed = std::make_shared<TrajectoryScript>()->run();
    rclcpp::shutdown();
    return passed ? 0 : 1;
  } catch (const std::exception & error) {
    static_cast<void>(std::fputs(error.what(), stderr));
    return 1;
  } catch (...) {
    return 1;
  }
}
