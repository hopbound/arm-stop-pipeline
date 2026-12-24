/*
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Lei Zhou
 *
 * The micro-ROS side: subscribes /safety/zone_clear and /safety/stop_ack, publishes /safety/stop.
 * It only moves data between the topics and the shared records.
 */
#ifndef ARM_STOP_CORE_ROS_H_
#define ARM_STOP_CORE_ROS_H_

/* The micro-ROS thread's body: connects to the Agent, and again after a lost session. */
void ros_run(void);

#endif /* ARM_STOP_CORE_ROS_H_ */
