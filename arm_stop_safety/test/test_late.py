# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Lei Zhou
"""The late-heartbeat test mode: one stop while it is on, none after it is off."""

import unittest

import core_case

LATE_MS = 100
PERIODS = 200


class TestLate(unittest.TestCase):
    def test_delay(self):
        bench = core_case.Bench()
        self.addCleanup(bench.close)
        core = bench.core
        since = len(core.log())
        bench.set_heartbeat("delay_ms", LATE_MS)
        core.wait_event("ACK_RX", since)
        core.wait_event("OVR", len(core.log()))
        self.assertEqual(len(core.events("WD_FIRE", since=since)), 1)
        self.assertEqual(len(core.events("STOP_TX", since=since)), 1)

        bench.set_heartbeat("delay_ms", 0)
        since = len(core.log())
        self.assertEqual(core.rearm(1), "STOPPED")
        rearm = core.wait_event("REARM", since)
        since = rearm.seq
        core_case.wait_for(
            lambda: len(core.events("HB_RX", since=since)) >= PERIODS, "heartbeats"
        )
        self.assertEqual(core.events("WD_FIRE", "STOP_TX", since=since), [])
        print(f"one stop while late; none in {PERIODS} heartbeats on time")


if __name__ == "__main__":
    unittest.main()
