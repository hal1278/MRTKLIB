#!/usr/bin/env python3
"""Exercise the option table checks and the .conf converter without a C build."""

import subprocess
import sys
import tempfile
import tomllib
import unittest
from pathlib import Path

TOOLS = Path(__file__).resolve().parents[1] / "tools"
sys.path.insert(0, str(TOOLS))
from config_options import load_options  # noqa: E402
from gen_config import validate  # noqa: E402


class OptionTests(unittest.TestCase):
    """The catalog must agree with the C bindings and preserve input-only aliases."""

    def test_missing_option(self):
        """A C binding cannot silently disappear from the catalog."""
        data = load_options()
        del data["option"]["inpstr1-format"]
        with self.assertRaisesRegex(ValueError, "inpstr1-format"):
            validate(data)

    def test_duplicate_path(self):
        """A current path may not shadow a retired one."""
        data = load_options()
        data["option"]["pos1-posmode"]["path"] = "receiver.isb"
        with self.assertRaisesRegex(ValueError, "duplicate TOML path"):
            validate(data)

    def test_wrong_binding(self):
        """Check the storage type, units and enum against the opt_t initializer."""
        for name, field, value in [
            ("pos1-elmask", "type", "int"),
            ("pos1-elmask", "unit", "m"),
            ("pos1-posmode", "enum", "FRQOPT"),
            ("console-soltype", "table", "sysopts"),
        ]:
            with self.subTest(name=name, field=field):
                data = load_options()
                data["option"][name][field] = value
                with self.assertRaisesRegex(ValueError, name):
                    validate(data)

    def test_conversion(self):
        """Run from outside the checkout and exercise both system and receiver options."""
        with tempfile.TemporaryDirectory() as work:
            source = Path(work) / "sample.conf"
            source.write_text(
                "console-passwd = example\n"
                "inpstr1-type = OFF\n"
                "inpstr2-nmealat = 35.5\n"
                "pos1-posmode = 2\n"
                "pos1-frequency = 2\n"
                "pos1-navsys = 25\n"
                "pos1-signals = G1C,G2W\n"
                "pos1-dynamics = on\n"
                "pos2-rejphase = 5\n"
                "stats-prnifb = 2\n"
                "stats-prndcb = 3\n"
                "pos2-arthres2 = 4\n",
                encoding="utf-8",
            )
            subprocess.run(
                [sys.executable, TOOLS / "conf2toml.py", source.name], cwd=work, check=True
            )
            with source.with_suffix(".toml").open("rb") as output:
                data = tomllib.load(output)

        self.assertEqual(
            data["positioning"],
            {
                "mode": "kinematic",
                "frequency": "l1+2",
                "systems": ["GPS", "Galileo", "QZSS"],
                "signals": ["G1C", "G2W"],
                "dynamics": True,
            },
        )
        self.assertEqual(data["rejection"], {"innovation": 5.0})
        self.assertEqual(data["kalman_filter"]["process_noise"], {"ifb": 2.0})
        self.assertEqual(data["unknown"], {"pos2-arthres2": "4"})
        self.assertEqual(data["console"]["passwd"], "example")
        self.assertEqual(data["streams"]["input"]["rover"]["type"], "off")
        self.assertEqual(data["streams"]["input"]["base"]["nmealat"], 35.5)


if __name__ == "__main__":
    unittest.main()
