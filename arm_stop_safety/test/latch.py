# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Lei Zhou
"""A latched stop: nothing but the operator port clears it."""

import core_case
from std_msgs.msg import UInt64

CLOCK_LINES = 100
MESSAGES = 20


def check_only_operator_clears(case, bench, state):
    """The core is latched in ``state``; afterwards it is WAITING, and power is off."""
    core = bench.core
    stop_id = core.events("STOP_TX")[-1].value
    since = len(core.log())

    # Heartbeats, acks (the right id and a wrong one) and stops, from the main computer.
    pubs = {
        name: bench.ros.create_publisher(UInt64, name, core_case.SAFETY_QOS)
        for name in ("/safety/zone_clear", "/safety/stop_ack", "/safety/stop")
    }
    for name, pub in pubs.items():
        bench.spin(lambda pub=pub: pub.get_subscription_count() > 0, name)
        for value in range(MESSAGES):
            pub.publish(UInt64(data=stop_id if value % 2 else value))
            bench.executor.spin_once(timeout_sec=0.02)
    # Everything the clock port could be sent, the operator's own request included.
    for number in range(CLOCK_LINES):
        core.clock.send(f"{'PRA'[number % 3]} {number}\n".encode())
    core.wait_event("OVR", len(core.log()))
    case.assertTrue(core.events("HB_RX", since=since), "the heartbeats arrived")
    case.assertEqual(
        core.events("REARM", "WD_FIRE", "STOP_TX", "ACK_RX", "CUT_TX", since=since), []
    )

    # The operator. Asked twice: the second finds WAITING, and changes nothing.
    case.assertEqual(core.rearm(501), state)
    case.assertEqual(core.wait_event("REARM", since).value, 501)
    power = core.power()
    core.wait_event("OVR", len(core.log()))
    case.assertEqual(core.rearm(502), "WAITING")
    core.wait_event("OVR", len(core.log()))
    case.assertEqual(len(core.events("REARM", since=since)), 1)
    case.assertEqual(core.power(), power, "no keep-alive before the next heartbeat")
    print(f"{state}: cleared by the operator port only; power stays off")
