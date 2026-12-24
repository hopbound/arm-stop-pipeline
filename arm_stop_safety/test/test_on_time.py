# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Lei Zhou
"""Boot without power; then heartbeats on time never stop the arm."""

import unittest

import core_case

PERIODS = 1000
LINE_PERIODS = 200  # of the watchdog thread, per overrun line


class TestOnTime(unittest.TestCase):
    def test_boot_then_on_time(self):
        bench = core_case.Bench(heartbeat=False)
        self.addCleanup(bench.close)
        core = bench.core
        boot = core.wait_event("BOOT")
        self.assertEqual((boot.seq, boot.value), (0, 1))
        self.assertGreater(boot.second, 0, "cycles per second")
        core.wait_event("OVR", since=len(core.log()))
        self.assertEqual(core.power(), [], "no power before the first heartbeat")

        bench.start_heartbeat()
        core_case.wait_for(core.power, "the keep-alive")
        first = core.events("HB_RX")[0].value
        core_case.wait_for(
            lambda: core.events("HB_RX")[-1].value >= first + PERIODS, "heartbeats"
        )
        beats = core.events("HB_RX")
        counters = [beat.value for beat in beats]
        print(f"heartbeats {counters[0]} to {counters[-1]}: {len(beats)} logged")
        self.assertEqual(counters, sorted(set(counters)))
        self.assertEqual(core.events("WD_FIRE", "STOP_TX", "CUT_TX", "LOST"), [])
        self.assertEqual(set(core.power()), {"EN 1"})
        self.assertEqual(bench.stops, [])

        # The safety path stays off shared memory; the arm shows the check can see it.
        self.assertTrue(bench.arm.dds_shared_memory())
        for part in (bench.agent, bench.applier, bench.heartbeat):
            self.assertEqual(part.dds_shared_memory(), set(), part.log.name)
        # One late wake-up is counted once, not in every period after it.
        overruns = [event.second for event in core.events("OVR")]
        self.assertLess(min(overruns), LINE_PERIODS)
        for event in core.events("OVR")[:3]:
            print("overrun line:", event)


if __name__ == "__main__":
    unittest.main()
