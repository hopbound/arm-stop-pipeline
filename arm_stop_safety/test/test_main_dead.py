# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Lei Zhou
"""The safety nodes killed: power is cut, and only the operator clears it."""

import unittest

import core_case
import latch


class TestMainDead(unittest.TestCase):
    def test_cut(self):
        bench = core_case.Bench()
        self.addCleanup(bench.close)
        core = bench.core
        since = len(core.log())
        bench.heartbeat.kill()
        bench.applier.kill()
        cut = core.wait_event("CUT_TX", since)
        sent = core.events("STOP_TX", since=since)
        self.assertEqual(len(core.events("WD_FIRE", since=since)), 1)
        self.assertEqual([event.value for event in sent], [cut.value])
        self.assertEqual(core.events("ACK_RX", since=since), [])
        core_case.wait_for(
            lambda: f"CUT {cut.value}" in core.power(), "CUT on the power line"
        )
        power = core.power()
        self.assertEqual(power[-1], f"CUT {cut.value}")
        self.assertEqual(set(power[:-1]), {"EN 1"})
        # Two overrun lines are two seconds of the core's life: no keep-alive in them.
        for _ in range(2):
            core.wait_event("OVR", len(core.log()))
        self.assertEqual(core.power(), power)
        print(f"cut {cut.value}; the power line stays silent after it")
        latch.check_only_operator_clears(self, bench, "CUT")


if __name__ == "__main__":
    unittest.main()
