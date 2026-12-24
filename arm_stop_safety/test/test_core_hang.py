# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Lei Zhou
"""The core's watchdog thread hangs: it resets, and power is off until it watches."""

import unittest

import core_case


class TestCoreHang(unittest.TestCase):
    def test_reset(self):
        bench = core_case.Bench("block-t1")
        self.addCleanup(bench.close)
        core = bench.core
        core_case.wait_for(lambda: len(core.events("BOOT")) > 1, "the reset")
        boots = [event.value for event in core.events("BOOT")]
        self.assertEqual(boots, [1, 2])
        core_case.wait_for(lambda: "EN 2" in core.power(), "the next keep-alive")
        power = core.power()
        first = power.index("EN 2")
        self.assertEqual(set(power[:first]), {"EN 1"})
        self.assertEqual(set(power[first:]), {"EN 2"})
        # Power came back with a heartbeat of the new boot, not with the boot.
        log = core.log()
        boot = next(n for n, event in enumerate(log) if event[2:4] == ("BOOT", 2))
        self.assertTrue(core.events("HB_RX", since=boot))
        print(
            f"boot ids {boots}; {first} keep-alives before the hang, none until boot 2"
        )


if __name__ == "__main__":
    unittest.main()
