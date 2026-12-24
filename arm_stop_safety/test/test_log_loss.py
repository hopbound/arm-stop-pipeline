# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Lei Zhou
"""A full log ring: a loss shows as a LOST line and a jump of the sequence number."""

import unittest

import core_case

LOSSES = 3


class TestLogLoss(unittest.TestCase):
    def test_burst(self):
        core = core_case.Core("log-burst")
        self.addCleanup(core.close)
        core_case.wait_for(lambda: len(core.events("LOST")) >= LOSSES, "LOST lines")
        log = core.log()
        self.assertEqual(log[0].seq, 0)
        for before, event in zip(log, log[1:], strict=False):
            jump = event.seq - before.seq
            self.assertEqual(jump, event.value if event.name == "LOST" else 1, event)
        for event in core.events("LOST")[:LOSSES]:
            print(event)


if __name__ == "__main__":
    unittest.main()
