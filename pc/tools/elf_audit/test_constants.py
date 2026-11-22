import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest


class StringConstantRecovery(unittest.TestCase):
    def recover(self, string_source):
        instructions = [
            "stdu 1, -160(1)",
            "addi 28, 1, 124",
            "li 31, 1",
            "li 7, 483",
            "stw 31, 124(1)",
            "stw 7, 128(1)",
            string_source,
            "bl 0xe06b4",
            "clrldi 4, 3, 32",
            "ori 3, 28, 0",
            "bl 0x319fa0",
            'addi 5, 4, 0\t; ref=0x3747d0 "VERSION_TIMESTAMP"',
            "ori 6, 28, 0",
            "bl 0xf2670",
            "stw 31, 124(1)",
            "li 7, 1785",
            "stw 7, 128(1)",
            'addi 5, 4, 0\t; ref=0x3747a8 "VERSION_MINOR"',
            "ori 6, 28, 0",
            "bl 0xf2670",
        ]
        with tempfile.TemporaryDirectory() as directory:
            ann = Path(directory) / "eboot.ann"
            output = Path(directory) / "constants.json"
            ann.write_text("".join(f"{0x63e00 + i * 4:x}\t{op}\n"
                                   for i, op in enumerate(instructions)))
            subprocess.run([sys.executable, str(Path(__file__).with_name("constants.py")),
                            str(ann), str(output)], check=True, capture_output=True)
            return json.loads(output.read_text())

    def test_string_constructor_replaces_previous_integer(self):
        rows = self.recover('addi 4, 4, 0\t; ref=0x36cb40 "15:10:01.95 Wed 10/22/2014"')
        self.assertEqual((rows[0]["type"], rows[0]["kind"], rows[0]["value"]),
                         (37, "str", "15:10:01.95 Wed 10/22/2014"))
        self.assertEqual((rows[1]["type"], rows[1]["value"]), (1, 1785))

    def test_unknown_string_does_not_reuse_previous_integer(self):
        rows = self.recover("lwz 4, 352(30)")
        self.assertEqual(rows[0]["type"], 37)
        self.assertNotIn("value", rows[0])


if __name__ == "__main__":
    unittest.main()
