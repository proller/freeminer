#!/usr/bin/env python3
"""Checks for paired native mob scenario comparisons."""
import json
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

import fm_mob_scenario_compare as compare_tool


class ScenarioCompareTest(unittest.TestCase):
    def setUp(self):
        self.setup_hash = "a" * 64

    def record(self, mode, **updates):
        record = {
            "schema": 1,
            "scenario": "held-out-01",
            "mode": mode,
            "population": 12,
            "distance_tier": "near",
            "setup_sha256": self.setup_hash,
            "model_sha256": None if mode == "rules" else "b" * 64,
            "metrics": {
                "feeding_successes": 8,
                "starvation_deaths": 0,
                "time_stuck_seconds": 14.0,
                "repeat_path_requests": 3,
                "goal_changes": 6,
                "step_p95_us": 900.0,
                "step_p99_us": 1200.0,
            },
        }
        record.update(updates)
        return record

    def write_runs(self, directory, records):
        path = Path(directory) / "runs.jsonl"
        path.write_text("".join(json.dumps(record) + "\n" for record in records))
        return path

    def test_paired_metrics_and_cli(self):
        rules = self.record("rules")
        shadow = self.record("shadow", metrics={**rules["metrics"], "goal_changes": 4})
        active = self.record("active", metrics={**rules["metrics"], "feeding_successes": 9,
                                                  "time_stuck_seconds": 10.0})
        with tempfile.TemporaryDirectory() as directory:
            path = self.write_runs(directory, [rules, shadow, active])
            output = subprocess.check_output([sys.executable, str(Path(compare_tool.__file__)), str(path),
                                              "--training-scenario", "train-seed-01"])
        report = json.loads(output)
        self.assertEqual(report["paired_runs"], 1)
        self.assertEqual(report["modes"]["active"]["feeding_successes"]["mean_delta_vs_rules"], 1)
        self.assertEqual(report["modes"]["shadow"]["goal_changes"]["mean_delta_vs_rules"], -2)
        self.assertIn("step_p99_us", report["lower_is_better"])

    def test_rejects_mismatched_or_training_scenarios(self):
        records = [self.record(mode) for mode in compare_tool.MODES]
        records[2]["population"] = 13
        with tempfile.TemporaryDirectory() as directory:
            path = self.write_runs(directory, records)
            with self.assertRaisesRegex(ValueError, "mismatched population"):
                compare_tool.load_runs(path, set())
            records[2]["population"] = 12
            records[2]["model_sha256"] = "c" * 64
            path = self.write_runs(directory, records)
            with self.assertRaisesRegex(ValueError, "different models"):
                compare_tool.load_runs(path, set())
            records[2]["model_sha256"] = "b" * 64
            path = self.write_runs(directory, records)
            with self.assertRaisesRegex(ValueError, "training data"):
                compare_tool.load_runs(path, {"held-out-01"})

    def test_rejects_missing_modes_and_invalid_metrics(self):
        records = [self.record("rules"), self.record("shadow")]
        with tempfile.TemporaryDirectory() as directory:
            path = self.write_runs(directory, records)
            with self.assertRaisesRegex(ValueError, "missing modes"):
                compare_tool.load_runs(path, set())
            records.append(self.record("active", metrics={**records[0]["metrics"],
                                                           "step_p95_us": float("nan")}))
            path = self.write_runs(directory, records)
            with self.assertRaisesRegex(ValueError, "finite number"):
                compare_tool.load_runs(path, set())

    def test_reports_family_macro_deltas(self):
        records = []
        cases = (("seed-a1", "family-a", 4), ("seed-a2", "family-a", 6),
                 ("seed-b1", "family-b", -20))
        for scenario, family, active_delta in cases:
            for mode in compare_tool.MODES:
                record = self.record(mode)
                record["schema"] = 2
                record["scenario"] = scenario
                record["scenario_family"] = family
                record["metrics"] = {**record["metrics"], "time_stuck_seconds": 30.0}
                if mode == "active":
                    record["metrics"] = {
                        **record["metrics"],
                        "time_stuck_seconds": record["metrics"]["time_stuck_seconds"] + active_delta,
                    }
                records.append(record)
        with tempfile.TemporaryDirectory() as directory:
            path = self.write_runs(directory, records)
            report = compare_tool.compare(compare_tool.load_runs(path, set()))
        stuck = report["modes"]["active"]["time_stuck_seconds"]
        self.assertAlmostEqual(stuck["mean_delta_vs_rules"], -10 / 3)
        self.assertEqual(stuck["by_scenario_family"]["family-a"]["paired_scenarios"], 2)
        self.assertEqual(stuck["by_scenario_family"]["family-a"]["mean_delta_vs_rules"], 5)
        self.assertEqual(stuck["family_macro_mean_delta_vs_rules"], -7.5)


if __name__ == "__main__":
    unittest.main()
