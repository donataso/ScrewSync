import unittest

from screen import commands, run

AXES_ON = {"zOn.val": 1, "xOn.val": 1}
CONTROLS = [
    ["zPlus.down", "zPlus.up"],
    ["xMinus.down", "xMinus.up"],
    ["step0.up"],
    ["step1.up"],
    ["homeBtn.up"],
    ["zEnable.up"],
    ["xEnable.up"],
]


class LockTest(unittest.TestCase):

    def test_unlocked_controls_send(self):
        for events in CONTROLS:
            with self.subTest(events=events):
                self.assertTrue(commands(run(events, dict(AXES_ON, **{"locked.val": 0}))))

    def test_locked_controls_send_nothing(self):
        for locked in (1, 2):
            for events in CONTROLS:
                with self.subTest(locked=locked, events=events):
                    self.assertEqual(commands(run(events, dict(AXES_ON, **{"locked.val": locked}))), [])

    def test_locked_jog_starts_no_hold(self):
        for locked in (1, 2):
            with self.subTest(locked=locked):
                self.assertEqual(run(["zPlus.down"], dict(AXES_ON, **{"locked.val": locked}))["tmJog.en"], 0)

    def test_zero_asks_only_unlocked(self):
        for locked, shown in ((0, 1), (1, None), (2, None)):
            for axis in ("z", "x"):
                with self.subTest(locked=locked, axis=axis):
                    values = run([axis + "Zero.up"], dict(AXES_ON, **{"locked.val": locked}))
                    self.assertEqual(values.get("vis zeroPanel"), shown)

    def test_estop_sends_while_locked(self):
        for locked in (1, 2):
            with self.subTest(locked=locked):
                values = run(["estopBtn.up"], dict(AXES_ON, **{"locked.val": locked}))
                self.assertEqual(commands(values), ["estop on"])


if __name__ == "__main__":
    unittest.main()
