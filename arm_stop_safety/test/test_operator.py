# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Lei Zhou
"""The operator clears a stop; clearing it moves nothing until the operator resumes."""

import unittest

import core_case
import latch

SAMPLES = 20
STILL_RAD = 0.01


class TestOperator(unittest.TestCase):
    def test_clear_then_resume(self):
        bench = core_case.Bench()
        self.addCleanup(bench.close)
        core = bench.core

        # Armed: a rearm changes nothing.
        since = len(core.log())
        self.assertEqual(core.rearm(1), "ARMED")
        core.wait_event("OVR", since)
        self.assertEqual(core.events("REARM", "WD_FIRE", since=since), [])

        bench.set_heartbeat("skip_from", 0)
        core.wait_event("ACK_RX", since)
        latch.check_only_operator_clears(self, bench, "STOPPED")

        # The next heartbeat arms the core and allows power; the arm does not move.
        powered, since = len(core.power()), len(core.log())
        start = bench.positions(1)[0]
        bench.set_heartbeat("skip_from", -1)
        core.wait_event("HB_RX", since)
        core_case.wait_for(lambda: len(core.power()) > powered, "the keep-alive")
        for sample in bench.positions(SAMPLES):
            for joint, position in sample.items():
                self.assertLessEqual(abs(position - start[joint]), STILL_RAD, joint)
        self.assertEqual(
            set(core_case.MOTION) - set(bench.controllers("inactive")), set()
        )
        bench.activate(core_case.MOTION[0])
        self.assertIn(core_case.MOTION[0], bench.controllers("active"))
        self.assertEqual(core.events("WD_FIRE", since=since), [])
        print("cleared, armed, still; moving again only after the operator's resume")


if __name__ == "__main__":
    unittest.main()
