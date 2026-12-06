import unittest

import re
from pathlib import Path

from screen import commands, run

_DEFINES = (Path(__file__).resolve().parent.parent / "5in/app.toml").read_text()
COLOR = {m[1]: int(m[2]) for m in re.finditer(r"COLOR_(\w+) = (\d+)", _DEFINES)}

LOCK_JOB = 1
LOCK_ALL = 2


def mdi(events, values=None):
    return run(events, values or {}, page="mdi")


def typed(*keys):
    return [key + ".up" for key in keys]


class TypingTest(unittest.TestCase):

    def test_keys_append(self):
        values = mdi(typed("mkG", "mk1", "mkSpace", "mkX", "mkMinus", "mk5", "mkDot", "mk2"))
        self.assertEqual(values["mdiLine.txt"], "G1 X-5.2")

    def test_every_key_types_its_label(self):
        for key, text in (("mkI", "I"), ("mkSlash", "/"), ("mkStar", "*"), ("mkPlus", "+"), ("mkF", "F")):
            with self.subTest(key=key):
                self.assertEqual(mdi(typed(key))["mdiLine.txt"], text)

    def test_del_removes_the_last_character(self):
        values = mdi(typed("mkG", "mk1", "mkDel"))
        self.assertEqual(values["mdiLine.txt"], "G")

    def test_del_on_an_empty_line(self):
        self.assertEqual(mdi(typed("mkDel"))["mdiLine.txt"], "")

    def test_clr_clears_the_line(self):
        self.assertEqual(mdi(typed("mkG", "mk1", "mkClr"))["mdiLine.txt"], "")

    def test_history_keys_send_the_line(self):
        values = mdi(typed("mkG", "mk1", "mkUp", "mkDown"))
        self.assertEqual(commands(values), ["ui mdi up G1", "ui mdi down G1"])


class SendTest(unittest.TestCase):

    def test_send_sends_the_line_and_clears_it(self):
        values = mdi(typed("mkG", "mk1", "mkSpace", "mkZ", "mk5") + ["mdiSend.up"])
        self.assertEqual(commands(values), ["ui mdi send G1 Z5"])
        self.assertEqual(values["mdiLine.txt"], "")

    def test_send_of_an_empty_line_sends_nothing(self):
        self.assertEqual(commands(mdi(["mdiSend.up"])), [])



class SendStateTest(unittest.TestCase):

    def test_send_is_grey_while_the_line_is_empty(self):
        for events in ([], typed("mkG", "mkDel"), typed("mkG", "mkClr"), typed("mkG") + ["mdiSend.up"]):
            with self.subTest(events=events):
                values = mdi(["lockSync.down"] + events)
                self.assertEqual(values["mdiSend.bco"], COLOR["AXIS_OFF"])

    def test_send_is_green_with_a_line(self):
        values = mdi(["lockSync.down"] + typed("mkG"))
        self.assertEqual(values["mdiSend.bco"], COLOR["START"])

    def test_history_recall_updates_send(self):
        values = mdi(["mdiLineSync.down"], {"mdiLine.txt": "G1"})
        self.assertEqual(values["mdiSend.bco"], COLOR["START"])

class ZeroTest(unittest.TestCase):

    def test_set_zero_sends_g10(self):
        for axis, letter in (("z", "Z"), ("x", "X")):
            with self.subTest(axis=axis):
                values = mdi([axis + "Zero.up", "zeroNo.up"], {axis + "On.val": 1})
                self.assertEqual(commands(values), ["@G10 L20 P0 %s0" % letter])

    def test_locked_zero_does_nothing(self):
        values = mdi(["zZero.up"], {"zOn.val": 1, "locked.val": LOCK_JOB})
        self.assertIsNone(values.get("vis zeroPanel"))

class LockTest(unittest.TestCase):

    def test_locked_keys_do_nothing(self):
        for locked in (LOCK_JOB, LOCK_ALL):
            for key in ("mkG", "mk1", "mkSpace", "mkDel", "mkClr", "mkUp", "mkDown"):
                with self.subTest(locked=locked, key=key):
                    values = mdi(typed(key), {"locked.val": locked, "mdiLine.txt": "G1"})
                    self.assertEqual(values["mdiLine.txt"], "G1")
                    self.assertEqual(commands(values), [])

    def test_locked_send_stops(self):
        for locked in (LOCK_JOB, LOCK_ALL):
            with self.subTest(locked=locked):
                values = mdi(["mdiSend.up"], {"locked.val": locked, "mdiLine.txt": "G1"})
                self.assertEqual(commands(values), ["stop"])
                self.assertEqual(values["mdiLine.txt"], "G1")

    def test_locked_axis_buttons_send_nothing(self):
        for locked in (LOCK_JOB, LOCK_ALL):
            with self.subTest(locked=locked):
                self.assertEqual(commands(mdi(["zEnable.up", "xEnable.up"], {"locked.val": locked})), [])

    def test_unlocked_axis_buttons_send(self):
        values = mdi(["zEnable.up", "xEnable.up"], {"zOn.val": 1})
        self.assertEqual(commands(values), ["power off z", "power on x"])

    def test_estop_sends_while_locked(self):
        values = mdi(["estopBtn.up"], {"locked.val": LOCK_ALL})
        self.assertEqual(commands(values), ["estop on"])

    def test_lock_shows_stop_and_the_cover(self):
        values = mdi(["lockSync.down"], {"locked.val": LOCK_ALL})
        self.assertEqual(values["mdiSend.txt"], "STOP")
        for cover in ("lockTop", "lockLeft", "lockBottom", "lockRight"):
            self.assertEqual(values["vis " + cover], 1)

    def test_unlock_shows_send(self):
        values = mdi(["lockSync.down"], {"locked.val": 0})
        self.assertEqual(values["mdiSend.txt"], "SEND")
        self.assertEqual(values["vis lockTop"], 0)


class MenuTest(unittest.TestCase):

    def test_menu_opens_mdi(self):
        values = run(["menuMdi.up"], {})
        self.assertEqual(values["page opened"], "mdi")

    def test_locked_menu_stays(self):
        values = run(["menuMdi.up"], {"locked.val": LOCK_ALL})
        self.assertIsNone(values.get("page opened"))

    def test_open_views_close_on_the_way(self):
        values = run(["menuMdi.up"], {"pinsOpen": 1})
        self.assertEqual(commands(values), ["ui pins off"])
        self.assertEqual(values["pinsOpen"], 0)

    def test_mode_pick_leaves_mdi(self):
        values = mdi(["menu1.up"], {"menuCmd1.txt": "async"})
        self.assertEqual(commands(values), ["mode async"])
        self.assertEqual(values["page opened"], "page0")

    def test_load_marks_the_entry(self):
        values = mdi(["mdi.load"], {})
        self.assertEqual(values["menuMdi.bco"], 7037)


if __name__ == "__main__":
    unittest.main()
