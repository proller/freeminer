#!/usr/bin/env python3
"""Dataset admission tests for the optional native mob brain trainer."""
import json
import tempfile
import unittest
from pathlib import Path

import fm_mob_brain_train as trainer


class BrainTrainerDatasetTest(unittest.TestCase):
    def record(self, scenario, family, teacher=0):
        return {
            "schema": 2,
            "scenario": scenario,
            "scenario_family": family,
            "snapshot": {
                "inputs": [0] * 12,
                "base_scores": [1000, 0, 0, 0, 0, 0],
                "eligible": 1,
                "current": 0,
                "switch_margin": 0,
            },
            "teacher_goal": teacher,
        }

    def load(self, records):
        with tempfile.TemporaryDirectory() as directory:
            dataset = Path(directory) / "dataset.jsonl"
            dataset.write_text("".join(json.dumps(record) + "\n" for record in records))
            return trainer.load_records(dataset, {"train-a"}, {"valid-b"})

    def test_splits_disjoint_families(self):
        records = [self.record("train-a", "hungry-rat"),
                   self.record("valid-b", "contested-rat")]
        split = self.load(records)
        self.assertEqual(split["train_families"], ["hungry-rat"])
        self.assertEqual(split["validation_families"], ["contested-rat"])
        self.assertEqual(len(split["train"]), 1)
        self.assertEqual(len(split["validation"]), 1)

    def test_rejects_seed_family_leakage(self):
        records = [self.record("train-a", "hungry-rat"),
                   self.record("valid-b", "hungry-rat")]
        with self.assertRaisesRegex(ValueError, "families must be disjoint"):
            self.load(records)

    def test_rejects_teacher_label_that_differs_from_rule(self):
        records = [self.record("train-a", "hungry-rat", teacher=1),
                   self.record("valid-b", "contested-rat")]
        with self.assertRaisesRegex(ValueError, "teacher label differs"):
            self.load(records)


if __name__ == "__main__":
    unittest.main()
