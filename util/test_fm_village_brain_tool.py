#!/usr/bin/env python3
"""Check NPC model format isolation and CLI export."""

import json
import subprocess
import sys
import tempfile
from pathlib import Path
import unittest

import fm_mob_brain_tool as wildlife
import fm_village_brain_tool as village


class VillageBrainToolTest(unittest.TestCase):
    def test_schema_isolation_and_round_trip(self):
        model = {"id": 17, "parameters": [0] * wildlife.PARAMETERS}
        model["parameters"][-1] = -4096
        data = village.encode(model)
        self.assertEqual(village.decode(data), model)
        with self.assertRaises(ValueError):
            wildlife.decode(data)
        with self.assertRaises(ValueError):
            village.decode(wildlife.encode(model))
        for offset in (4, 6, 8, 10):
            malformed = bytearray(data)
            malformed[offset + 1] ^= 1
            with self.assertRaises(ValueError):
                village.decode(malformed)
        with self.assertRaises(ValueError):
            village.decode(data + b"\x00")

    def test_zero_model_cli(self):
        with tempfile.TemporaryDirectory() as directory:
            output = Path(directory) / "villager.fvn"
            tool = Path(__file__).with_name("fm_village_brain_tool.py")
            subprocess.run([sys.executable, str(tool), "zero", str(output), "--id", "42"],
                           check=True)
            inspected = subprocess.check_output(
                [sys.executable, str(tool), "inspect", str(output)], text=True)
            model = json.loads(inspected)
            self.assertEqual(model["id"], 42)
            self.assertEqual(model["parameters"], [0] * wildlife.PARAMETERS)
            snapshot = Path(directory) / "snapshot.json"
            generated = subprocess.check_output(
                [sys.executable, str(tool), "pilot-snapshot", "16"], text=True)
            fields = json.loads(generated)
            self.assertEqual(fields["inputs"][6:8], [4096, 128])
            self.assertEqual(fields["base_scores"][:2], [2452, 2617])
            snapshot.write_text(generated)
            decision = subprocess.check_output(
                [sys.executable, str(tool), "select", str(output), str(snapshot)], text=True)
            self.assertEqual(json.loads(decision)["activity"], "work")


if __name__ == "__main__":
    unittest.main()
