# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Lei Zhou
"""The endpoints of the safety path, as safety.launch.py starts it: these, no others."""

import re
import unittest
from pathlib import Path

import core_case

U64 = "std_msgs/msg/UInt64"
SWITCH = "/controller_manager/switch_controller"
LIST = "/controller_manager/list_controllers"
SERVICES = "controller_manager_msgs/srv"
CORE = "arm_stop_core"
# (node, kind, name, type): every endpoint of the safety path.
ENDPOINTS = {
    ("heartbeat_publisher", "Publishers", "/safety/zone_clear", U64),
    (CORE, "Subscribers", "/safety/zone_clear", U64),
    (CORE, "Publishers", "/safety/stop", U64),
    (CORE, "Subscribers", "/safety/stop_ack", U64),
    ("stop_applier", "Subscribers", "/safety/stop", U64),
    ("stop_applier", "Subscribers", "/joint_states", "sensor_msgs/msg/JointState"),
    ("stop_applier", "Service Clients", SWITCH, f"{SERVICES}/SwitchController"),
    ("stop_applier", "Service Clients", LIST, f"{SERVICES}/ListControllers"),
    ("stop_applier", "Publishers", "/safety/stop_ack", U64),
}
NODES = {row[0] for row in ENDPOINTS}
KINDS = {"Publishers": "PUBLISHER", "Subscribers": "SUBSCRIPTION"}
LOGGED = {"pub": "Publishers", "sub": "Subscribers"}
CORE_SOURCE = Path(__file__).parents[2] / "arm_stop_core" / "src" / "ros.c"


def of_ros_itself(node, name):
    """What every rclcpp node has: its log, its parameters, its type descriptions."""
    if name in ("/rosout", "/parameter_events"):
        return True
    own = (
        "describe_parameters",
        "get_parameter_types",
        "get_parameters",
        "list_parameters",
        "set_parameters",
        "set_parameters_atomically",
        "get_type_description",
    )
    return name in {f"/{node}/{service}" for service in own}


def node_info(node):
    """The endpoints that `ros2 node info` shows: {(node, kind, name, type)}."""
    found, kind = set(), None
    for line in core_case.command("ros2", "node", "info", f"/{node}").splitlines():
        if line.startswith("    "):
            name, _, type_name = line.strip().partition(": ")
            if not of_ros_itself(node, name):
                found.add((node, kind, name, type_name))
        elif line.startswith("  "):
            kind = line.strip().rstrip(":")
    return found


def topic_info(topic):
    """What `ros2 topic info -v` shows: {endpoint: (reliability, durability)}."""
    text = core_case.command("ros2", "topic", "info", "-v", topic)
    found = {}
    for block in text.split("Node name: ")[1:]:
        fields = dict(re.findall(r"^\s*([A-Z][\w ]+): (\S+)$", "Node: " + block, re.M))
        kind = next(k for k, v in KINDS.items() if v == fields["Endpoint type"])
        row = (fields["Node"], kind, topic, fields["Topic type"])
        if row in found:
            raise AssertionError(f"twice on the graph: {row}")
        found[row] = (fields["Reliability"], fields["Durability"])
    return found


class TestInterfaces(unittest.TestCase):
    def setUp(self):
        self.core = core_case.Core()
        self.addCleanup(self.core.close)
        self.launch = core_case.Group(
            "launch",
            *("ros2", "launch", "arm_stop_safety", "safety.launch.py"),
            f"device:={self.core.agent_device}",
        )
        self.addCleanup(self.launch.close)
        self.core.wait_event("HB_RX")

    def test_endpoints(self):
        topics = {row[:4] for row in ENDPOINTS if row[1] in KINDS}
        # The graph takes a moment to reach a new observer: wait, then compare.
        found = set()

        def settled():
            found.clear()
            for node in NODES:
                found.update(node_info(node))
            return len(found) >= len(ENDPOINTS)

        try:
            core_case.wait_for(settled, "the endpoints", 20)
        except AssertionError:
            print("fewer endpoints than expected")
        self.assertEqual(found, ENDPOINTS)

        seen = {}
        for topic in {row[2] for row in topics}:
            seen.update(topic_info(topic))
        ours = {row: qos for row, qos in seen.items() if row[0] in NODES}
        self.assertEqual(set(ours), topics)
        # The safety topics have no other endpoint, whichever node it is in.
        others = {row for row in seen if row[2].startswith("/safety/")} - topics
        self.assertEqual(others, set())
        for row, qos in ours.items():
            self.assertEqual(qos, ("RELIABLE", "VOLATILE"), row)
        print(f"{len(found)} endpoints as listed; {len(ours)} reliable and volatile")

    def test_history(self):
        """Keep last, depth 1: DDS does not announce it, so ask each endpoint."""
        logged = {
            (node, LOGGED[way], topic): (history, depth)
            for node, way, topic, history, depth in re.findall(
                r"\[(\w+)\]: endpoint (pub|sub) (\S+) (\w+) (\d+)", self.launch.text()
            )
        }
        expected = {row[:3] for row in ENDPOINTS if row[1] in KINDS and row[0] != CORE}
        self.assertEqual(set(logged), expected)
        self.assertEqual(set(logged.values()), {("keep_last", "1")})

        source = CORE_SOURCE.read_text(encoding="utf-8")
        profile = re.search(r"topic_qos = \{(.*?)\};", source, re.S).group(1)
        self.assertIn(".history = RMW_QOS_POLICY_HISTORY_KEEP_LAST", profile)
        self.assertRegex(profile, r"\.depth = 1\b")
        made = re.findall(r"rclc_(?:publisher|subscription)_init(\w*)\(", source)
        rows = [row for row in ENDPOINTS if row[0] == CORE]
        self.assertEqual(made, [""] * len(rows))
        self.assertEqual(source.count("&topic_qos"), len(rows))
        print(f"{len(logged) + len(rows)} endpoints keep the last message only")


if __name__ == "__main__":
    unittest.main()
