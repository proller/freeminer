#!/usr/bin/env python3
"""Golden and validation checks for the offline FMB1 tool."""
import json
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

import fm_mob_brain_tool as brain


class BrainToolTest(unittest.TestCase):
    def setUp(self):
        self.parameters = [0] * brain.PARAMETERS
        self.parameters[0] = 4096
        self.parameters[brain.INPUTS * brain.HIDDEN + brain.HIDDEN] = 4096
        self.model = {"id": 42, "parameters": self.parameters}

    def test_codec_and_golden_inference(self):
        encoded = brain.encode(self.model)
        self.assertEqual(len(encoded), 644)
        self.assertEqual(brain.decode(encoded), self.model)
        self.assertEqual(brain.evaluate(self.parameters, [4096] + [0] * 11),
                         [4096, 0, 0, 0, 0, 0])
        self.assertEqual(brain.rounded(-2048), -1)
        for invalid in (encoded[:-1], encoded + b"x", b"NOPE" + encoded[4:]):
            with self.assertRaises(ValueError):
                brain.decode(invalid)
        self.parameters[0] = 8193
        with self.assertRaises(ValueError):
            brain.encode(self.model)

    def test_mask_and_margin(self):
        snapshot = {"inputs": [0] * 12, "base_scores": [1000, 1100, 0, 0, 0, 0],
                    "eligible": 3, "current": 0, "switch_margin": 200}
        self.assertEqual(brain.select(self.parameters, snapshot)["selected"], 0)
        snapshot["switch_margin"] = 50
        self.assertEqual(brain.select(self.parameters, snapshot)["selected"], 1)
        snapshot["base_scores"][1] = 1000
        snapshot["current"] = -1
        self.assertEqual(brain.select(self.parameters, snapshot)["selected"], 0)
        snapshot["eligible"] = 0
        with self.assertRaises(ValueError):
            brain.select(self.parameters, snapshot)

    def test_command_line_round_trip(self):
        script = Path(brain.__file__)
        with tempfile.TemporaryDirectory() as directory:
            directory = Path(directory)
            model, binary, inputs = (directory / name for name in ("model.json", "model.bin", "inputs.json"))
            model.write_text(json.dumps(self.model))
            inputs.write_text(json.dumps([4096] + [0] * 11))
            subprocess.run([sys.executable, str(script), "export", str(model), str(binary)], check=True)
            output = subprocess.check_output([sys.executable, str(script), "evaluate", str(binary), str(inputs)])
            self.assertEqual(json.loads(output), {"id": 42, "residuals": [4096, 0, 0, 0, 0, 0]})
            trace = directory / "trace.log"
            line = ("2026 [fm_mob] event=brain_submitted species=freeminer:rat guid=abc job=7 "
                    "current=idle current_id=0 margin=200 mask=3 "
                    "inputs=0,0,0,0,0,0,0,0,0,0,0,0, scores=1000,1100,0,0,0,0,\n")
            trace.write_text("unrelated\n" + line + line)
            output = subprocess.check_output([sys.executable, str(script), "replay", str(binary), str(trace), "--limit", "1"])
            records = output.decode().splitlines()
            self.assertEqual(len(records), 1)
            self.assertEqual(json.loads(records[0])["selected"], 0)
            self.assertEqual(json.loads(records[0])["job"], 7)
            result = ("2026 [fm_mob] event=brain_result species=freeminer:rat guid=abc job=7 "
                      "model_id=42 proposed=idle residuals=0,0,0,0,0,0,\n")
            trace.write_text(line + result)
            checked = subprocess.check_output([sys.executable, str(script), "verify-trace", str(binary), str(trace)])
            self.assertTrue(json.loads(checked)["match"])
            trace.write_text(line + result.replace("proposed=idle", "proposed=wander"))
            failure = subprocess.run([sys.executable, str(script), "verify-trace", str(binary), str(trace)],
                                     capture_output=True)
            self.assertNotEqual(failure.returncode, 0)
            self.assertFalse(json.loads(failure.stdout)["match"])
            trace.write_text(line + line + result + line.replace("job=7", "job=8") + result.replace("job=7", "job=8"))
            checked = subprocess.run([sys.executable, str(script), "verify-trace", str(binary), str(trace)],
                                     capture_output=True, check=True)
            self.assertEqual(json.loads(checked.stdout)["job"], 8)
            self.assertIn(b"duplicate_submissions=1", checked.stderr)
            self.assertIn(b"unmatched_results=1", checked.stderr)
            extracted = subprocess.check_output([sys.executable, str(script), "dataset", str(trace),
                                                 "--scenario", "held-out-map", "--limit", "1"])
            example = json.loads(extracted)
            self.assertEqual(example["scenario"], "held-out-map")
            self.assertEqual(example["teacher_goal"], 0)
            self.assertEqual(example["snapshot"]["eligible"], 3)
            examples = directory / "examples.jsonl"
            examples.write_bytes(extracted + extracted.replace(b"held-out-map", b"training-map"))
            metrics = subprocess.check_output([sys.executable, str(script), "evaluate-dataset", str(binary),
                                               str(examples), "--scenario", "held-out-map"])
            report = json.loads(metrics)
            self.assertEqual((report["examples"], report["agree"]), (1, 1))
            self.assertEqual(len(report["sha256"]), 64)
            self.assertEqual(report["eligible_counts"], [1, 1, 0, 0, 0, 0])
            self.assertEqual(report["confusion"][0][0], 1)
            example["teacher_goal"] = 1
            examples.write_text(json.dumps(example) + "\n")
            invalid = subprocess.run([sys.executable, str(script), "evaluate-dataset", str(binary),
                                      str(examples)], capture_output=True)
            self.assertNotEqual(invalid.returncode, 0)
            with self.assertRaises(ValueError):
                brain.trace_snapshot("[fm_mob] event=brain_submitted mask=3")


if __name__ == "__main__":
    unittest.main()
