# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Lei Zhou
"""A withheld heartbeat stops the arm, with ids, every time."""

import unittest

import core_case
from ament_index_python.packages import get_package_share_path

CYCLES = 20
SAMPLES = 20
STILL_RAD = 0.01
MOVING_RAD = 0.05


class TestStop(unittest.TestCase):
    def setUp(self):
        self.bench = core_case.Bench()
        self.addCleanup(self.bench.close)

    def test_withheld(self):
        """20 stops, the first and every fifth out of a running trajectory."""
        bench = self.bench
        for cycle in range(CYCLES):
            moving = cycle % 5 == 0
            script = self.start_moving(first=cycle == 0) if moving else None
            stop_id = self.one_stop(cycle)
            print(f"cycle {cycle}, moving {moving}: stop {stop_id} acknowledged")
            if script:
                script.close()
            state = bench.rearm_and_resume_heartbeat(cycle)
            self.assertEqual(state, "STOPPED")
        self.assertEqual(len(bench.core.events("WD_FIRE")), CYCLES)
        self.assertEqual(bench.core.events("CUT_TX", "LOST"), [])
        self.assertEqual(set(bench.core.power()), {"EN 1"})

    def start_moving(self, first):
        """A trajectory under way."""
        bench = self.bench
        if not first:
            bench.activate(core_case.MOTION[0])
        script = bench.add(
            core_case.Group(
                "script",
                *("ros2", "run", "arm_stop_arm", "trajectory_script", "--ros-args"),
                *("--params-file", self.script_parameters()),
                *("-p", "runs:=100"),
            )
        )
        start = bench.positions(1)[0]
        bench.spin(
            lambda: self.largest_move(start, bench.positions(1)) > MOVING_RAD,
            "the arm to move",
        )
        return script

    @staticmethod
    def script_parameters():
        share = get_package_share_path("arm_stop_arm")
        return str(share / "config" / "trajectory_script.yaml")

    @staticmethod
    def largest_move(start, samples):
        return max(
            abs(sample[joint] - start[joint]) for sample in samples for joint in start
        )

    def one_stop(self, cycle):
        bench, core = self.bench, self.bench.core
        since, stops = len(core.log()), len(bench.stops)
        bench.set_heartbeat("skip_from", 0)
        bench.spin(lambda: len(bench.stops) > stops, "/safety/stop")
        ack = core.wait_event("ACK_RX", since)
        at_stop = bench.positions(1)[0]
        moved = self.largest_move(at_stop, bench.positions(SAMPLES))
        self.assertLessEqual(moved, STILL_RAD)

        fired = core.events("WD_FIRE", since=since)
        sent = core.events("STOP_TX", since=since)
        beats = core.events("HB_RX", since=since)
        last = beats[-1] if beats else core.events("HB_RX")[-1]
        self.assertEqual((len(fired), len(sent)), (1, 1))
        self.assertEqual(fired[0].value, last.value, "the last heartbeat")
        self.assertEqual(sent[0].value, (1 << 32) + cycle + 1)
        self.assertEqual(bench.stops[stops:], [sent[0].value])
        self.assertEqual(ack.value, sent[0].value)
        self.assertLess(last.seq, fired[0].seq)
        self.assertLess(fired[0].seq, sent[0].seq)
        self.assertLess(sent[0].seq, ack.seq)
        self.assertEqual(core.events("CUT_TX", since=since), [])
        self.assertFalse(set(core_case.MOTION) & set(bench.controllers("active")))
        return sent[0].value


if __name__ == "__main__":
    unittest.main()
