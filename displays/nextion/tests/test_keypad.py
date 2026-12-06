import unittest

from screen import commands, run


class KeypadTest(unittest.TestCase):

    def test_custom_step_in_mm(self):
        values = run(["stepCustom.up", "kp1.up", "kpDot.up", "kp2.up", "kp5.up", "kpOk.up"], {})
        self.assertIn("jog step custom 12500", commands(values))

    def test_custom_step_in_inch(self):
        values = run(["stepCustom.up", "kpDot.up", "kp1.up", "kpOk.up"], {"unitsInch.val": 1})
        self.assertIn("jog step custom 25400", commands(values))

    def test_position_in_inch_diameter(self):
        values = run(["xPos.up", "kpSign.up", "kp1.up", "kpDot.up", "kp5.up", "kpOk.up"],
                     {"xOn.val": 1, "unitsInch.val": 1, "diaMode.val": 1})
        self.assertIn("@G20 G7 G10 L20 P0 X-1.5", commands(values))

    def test_delete_frees_the_dot(self):
        values = run(["stepCustom.up", "kp1.up", "kpDot.up", "kpDel.up", "kpDot.up", "kp5.up"], {})
        self.assertEqual(values["kpValue.txt"], "1.5")

    def test_escape_sends_no_value(self):
        values = run(["stepCustom.up", "kp1.up", "kpEsc.up"], {})
        self.assertEqual(commands(values), ["ui keypad on", "ui keypad off"])


if __name__ == "__main__":
    unittest.main()
