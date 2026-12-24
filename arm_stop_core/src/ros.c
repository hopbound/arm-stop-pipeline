/*
 * SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Lei Zhou
 */
#include "ros.h"

#include <stdbool.h>

#include <zephyr/drivers/uart.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/ring_buffer.h>

#include <rcl/rcl.h>
#include <rclc/executor.h>
#include <rclc/rclc.h>
#include <rmw_microros/rmw_microros.h>
#include <std_msgs/msg/u_int64.h>

/* After the headers that declare struct uxrCustomTransport, which it uses undeclared. */
#include <microros_transports.h>

#include "shared.h"

#define SPIN_SLICE_MS     2
#define PING_TIMEOUT_MS   100
#define SILENCE_MS        500 /* no message for this long: ask the Agent */
#define RECONNECT_WAIT_MS 100
#define SUBSCRIPTIONS     2U
#define DOMAIN_OF_AGENT   255U /* the Agent replaces it with its XRCE_DOMAIN_ID_OVERRIDE */

/* Reliable, keep last, depth 1, volatile: every topic of the safety path. */
static const rmw_qos_profile_t topic_qos = {
	.history = RMW_QOS_POLICY_HISTORY_KEEP_LAST,
	.depth = 1,
	.reliability = RMW_QOS_POLICY_RELIABILITY_RELIABLE,
	.durability = RMW_QOS_POLICY_DURABILITY_VOLATILE,
};

static struct {
	rclc_support_t support;
	rcl_allocator_t allocator;
	rcl_node_t node;
	rcl_publisher_t stop_pub;
	rcl_subscription_t zone_clear_sub;
	rcl_subscription_t stop_ack_sub;
	rclc_executor_t executor;
	std_msgs__msg__UInt64 zone_clear;
	std_msgs__msg__UInt64 stop_ack;
	int64_t last_message_ms;
} ros;

/* The module's receive buffer; its header does not declare it. */
extern struct ring_buf in_ringbuf;

/*
 * The module's read turns the receive interrupt off while it empties its buffer. A UART that
 * raises the interrupt only as a byte arrives (the CMSDK UART does) raises none for a byte that
 * came in meanwhile, nor for any after it: the link would stay dead. So after each read, a byte
 * left in the UART goes to the buffer here.
 */
static size_t read_link(struct uxrCustomTransport *transport, uint8_t *buf, size_t len, int timeout,
			uint8_t *err)
{
	const zephyr_transport_params_t *params = transport->args;
	const size_t count = zephyr_transport_read(transport, buf, len, timeout, err);
	const unsigned int key = irq_lock();
	uint8_t byte;

	if ((ring_buf_space_get(&in_ringbuf) > 0U) &&
	    (uart_fifo_read(params->uart_dev, &byte, 1) == 1)) {
		(void)ring_buf_put(&in_ringbuf, &byte, 1);
	}
	irq_unlock(key);
	return count;
}

static void on_zone_clear(const void *message)
{
	const std_msgs__msg__UInt64 *msg = message;

	shared_post_heartbeat(msg->data, k_cycle_get_64());
	ros.last_message_ms = k_uptime_get();
}

static void on_stop_ack(const void *message)
{
	const std_msgs__msg__UInt64 *msg = message;

	shared_post_ack(msg->data, k_cycle_get_64());
	ros.last_message_ms = k_uptime_get();
}

static bool init_support(void)
{
	rcl_init_options_t options = rcl_get_zero_initialized_init_options();

	if (rcl_init_options_init(&options, ros.allocator) != RCL_RET_OK) {
		return false;
	}

	const bool ok = (rcl_init_options_set_domain_id(&options, DOMAIN_OF_AGENT) == RCL_RET_OK) &&
			(rclc_support_init_with_options(&ros.support, 0, NULL, &options,
							&ros.allocator) == RCL_RET_OK);

	return (rcl_init_options_fini(&options) == RCL_RET_OK) && ok;
}

static bool create_entities(void)
{
	const rosidl_message_type_support_t *type =
		ROSIDL_GET_MSG_TYPE_SUPPORT(std_msgs, msg, UInt64);

	ros.allocator = rcl_get_default_allocator();
	ros.node = rcl_get_zero_initialized_node();
	ros.stop_pub = rcl_get_zero_initialized_publisher();
	ros.zone_clear_sub = rcl_get_zero_initialized_subscription();
	ros.stop_ack_sub = rcl_get_zero_initialized_subscription();
	ros.executor = rclc_executor_get_zero_initialized_executor();

	return init_support() &&
	       (rclc_node_init_default(&ros.node, "arm_stop_core", "", &ros.support) ==
		RCL_RET_OK) &&
	       (rclc_publisher_init(&ros.stop_pub, &ros.node, type, "/safety/stop", &topic_qos) ==
		RCL_RET_OK) &&
	       (rclc_subscription_init(&ros.zone_clear_sub, &ros.node, type, "/safety/zone_clear",
				       &topic_qos) == RCL_RET_OK) &&
	       (rclc_subscription_init(&ros.stop_ack_sub, &ros.node, type, "/safety/stop_ack",
				       &topic_qos) == RCL_RET_OK) &&
	       (rclc_executor_init(&ros.executor, &ros.support.context, SUBSCRIPTIONS,
				   &ros.allocator) == RCL_RET_OK) &&
	       (rclc_executor_add_subscription(&ros.executor, &ros.zone_clear_sub, &ros.zone_clear,
					       &on_zone_clear, ON_NEW_DATA) == RCL_RET_OK) &&
	       (rclc_executor_add_subscription(&ros.executor, &ros.stop_ack_sub, &ros.stop_ack,
					       &on_stop_ack, ON_NEW_DATA) == RCL_RET_OK);
}

/* Frees what create_entities() made, without waiting for an Agent that may be gone. */
static void destroy_entities(void)
{
	rmw_context_t *context = rcl_context_get_rmw_context(&ros.support.context);

	if (context != NULL) {
		(void)rmw_uros_set_context_entity_destroy_session_timeout(context, 0);
	}

	/* Every one is tried; with the Agent gone a failure is expected and changes nothing. */
	const rcl_ret_t results[] = {
		rclc_executor_fini(&ros.executor),
		rcl_subscription_fini(&ros.stop_ack_sub, &ros.node),
		rcl_subscription_fini(&ros.zone_clear_sub, &ros.node),
		rcl_publisher_fini(&ros.stop_pub, &ros.node),
		rcl_node_fini(&ros.node),
		rclc_support_fini(&ros.support),
	};

	ARG_UNUSED(results);
}

/* Moves data until the session is lost. */
static void run_session(void)
{
	std_msgs__msg__UInt64 stop;
	bool pending = false;

	ros.last_message_ms = k_uptime_get();
	while (true) {
		(void)rclc_executor_spin_some(&ros.executor, RCL_MS_TO_NS(SPIN_SLICE_MS));
		pending = shared_take_stop(&stop.data) || pending;
		if (pending && (rcl_publish(&ros.stop_pub, &stop, NULL) == RCL_RET_OK)) {
			pending = false;
		}
		/* A message is proof of the session; only silence asks for more. */
		if ((k_uptime_get() - ros.last_message_ms) > SILENCE_MS) {
			if (rmw_uros_ping_agent(PING_TIMEOUT_MS, 1) != RMW_RET_OK) {
				return;
			}
			ros.last_message_ms = k_uptime_get();
		}
	}
}

void ros_run(void)
{
	(void)rmw_uros_set_custom_transport(MICRO_ROS_FRAMING_REQUIRED, (void *)&default_params,
					    zephyr_transport_open, zephyr_transport_close,
					    zephyr_transport_write, read_link);
	while (true) {
		if (rmw_uros_ping_agent(PING_TIMEOUT_MS, 1) == RMW_RET_OK) {
			if (create_entities()) {
				run_session();
				shared_post_session_lost(k_cycle_get_64());
			}
			destroy_entities();
		}
		k_msleep(RECONNECT_WAIT_MS);
	}
}
