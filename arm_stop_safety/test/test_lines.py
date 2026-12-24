# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Lei Zhou
"""The clock port and the operator port, on a core alone."""

import random
import unittest

import core_case

EXCHANGES = 7
MALFORMED = 100
LARGEST = 2**64 - 1
FIXED = (
    b"",
    b"P",
    b"P ",
    b"P  1",
    b" P 1",
    b"p 1",
    b"P 1 ",
    b"P -1",
    b"P +1",
    b"P 0x1",
    b"P 1\r",
    b"P 18446744073709551616",
    b"P 99999999999999999999",
    b"P 000000000000000000001",
    b"Q 1",
    b"P 1\0",
    b"P " + b"1" * 500,
)


class TestLines(unittest.TestCase):
    def setUp(self):
        self.core = core_case.Core()
        self.addCleanup(self.core.close)
        self.core.wait_event("OVR")

    def test_exchange(self):
        answers = [self.core.clock.ask(f"P {n}").split() for n in range(EXCHANGES)]
        for number, (tag, seq, boot, _) in enumerate(answers):
            self.assertEqual((tag, seq, boot), ("Q", str(number), "1"))
        cycles = [int(answer[3]) for answer in answers]
        self.assertEqual(cycles, sorted(set(cycles)), "rising")
        largest = self.core.clock.ask(f"P {LARGEST}").split()
        self.assertEqual(largest[1], str(LARGEST))
        print(f"{EXCHANGES} requests, {len(answers)} answers, one boot id, c rising")

    def test_malformed(self):
        rng = random.Random(1)  # noqa: S311 DEV-003
        for port, tag in ((self.core.clock, b"P"), (self.core.operator, b"R")):
            lines = [line.replace(b"P", tag) for line in FIXED]
            while len(lines) < MALFORMED:
                line = rng.randbytes(rng.randint(1, 40)).replace(b"\n", b"")
                if not line.startswith(tag + b" "):
                    lines.append(line)
            for line in lines:
                port.send(line + b"\n")
            # The next answer is the well-formed request's: the others had none.
            answer = port.ask(f"{tag.decode()} 77").split()
            self.assertEqual(answer[1], "77")
            self.assertEqual(len(port.lines()), 1)
            print(f"{tag.decode()}: {len(lines)} malformed lines, no answer")
        self.assertEqual(self.core.events("REARM"), [])


if __name__ == "__main__":
    unittest.main()
