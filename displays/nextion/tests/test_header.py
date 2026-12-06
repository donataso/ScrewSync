import unittest

from screen import commands, run

# page0's components with the header code of the other pages.
AWAY = 'include "lib/header_away.nx"\n'
OPEN_SETTINGS = 1
OPEN_PINS = 2
OPEN_NETWORK = 3


class AwayMenuTest(unittest.TestCase):

    def test_mode_pick_goes_to_page0(self):
        values = run(["menu1.up"], {"menuCmd1.txt": "async", "pinsOpen": 1}, AWAY)
        self.assertEqual(commands(values), ["mode async", "ui pins off"])
        self.assertEqual(values["page opened"], "page0")
        self.assertEqual(values["mainOpen"], 0)

    def test_locked_mode_pick_stays(self):
        values = run(["menu1.up"], {"menuCmd1.txt": "async", "locked.val": 1}, AWAY)
        self.assertEqual(commands(values), [])
        self.assertIsNone(values.get("page opened"))

    def test_views_open_on_page0(self):
        for events, values, view in ((["menuSettings.up"], {}, OPEN_SETTINGS),
                                     (["menu2.up"], {"menuCmd2.txt": "pins", "locked.val": 2}, OPEN_PINS),
                                     (["menuNetwork.up"], {}, OPEN_NETWORK)):
            with self.subTest(events=events):
                values = run(events, values, AWAY)
                self.assertEqual(commands(values), [])
                self.assertEqual(values["page opened"], "page0")
                self.assertEqual(values["mainOpen"], view)


class MainOpenTest(unittest.TestCase):

    def test_load_opens_settings(self):
        values = run(["page0.load"], {"mainOpen": OPEN_SETTINGS})
        self.assertEqual(values["mainOpen"], 0)
        self.assertEqual(values["settingsOpen"], 1)
        self.assertEqual(values["mode.txt"], "SETTINGS")

    def test_load_opens_views(self):
        for view, line in ((OPEN_PINS, "ui pins on"), (OPEN_NETWORK, "ui network on")):
            with self.subTest(view=view):
                values = run(["page0.load"], {"mainOpen": view})
                self.assertEqual(values["mainOpen"], 0)
                self.assertEqual(commands(values), [line])

    def test_load_without_view_sends_nothing(self):
        self.assertEqual(commands(run(["page0.load"], {})), [])


if __name__ == "__main__":
    unittest.main()
