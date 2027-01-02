#!/usr/bin/env python3
"""Compare paired held-out native mob scenario runs across brain modes.

Input is JSONL with one summary per scenario and mode. Each record contains
the same setup hash, population, and distance tier, plus the gameplay metrics
listed in doc/fm_mob_neural_plan.md. This tool reports paired differences; it
does not infer outcomes from brain-choice traces.
"""
import argparse
import hashlib
import json
import math
import sys
from collections import defaultdict
from pathlib import Path


MODES = ("rules", "shadow", "active")
METRICS = (
    "feeding_successes",
    "starvation_deaths",
    "time_stuck_seconds",
    "repeat_path_requests",
    "goal_changes",
    "step_p95_us",
    "step_p99_us",
)
COUNT_METRICS = {
    "feeding_successes", "starvation_deaths", "repeat_path_requests", "goal_changes"
}
POLICY_LIMITS = {
    "max_active_starvation_deaths_family_delta": "starvation_deaths",
    "max_active_time_stuck_seconds_family_delta": "time_stuck_seconds",
    "max_active_repeat_path_requests_family_delta": "repeat_path_requests",
    "max_active_goal_changes_family_delta": "goal_changes",
    "max_active_step_p95_us_family_delta": "step_p95_us",
    "max_active_step_p99_us_family_delta": "step_p99_us",
}
POLICY_KEYS = {
    "schema", "minimum_scenario_families", "minimum_active_feeding_success_delta",
    *POLICY_LIMITS,
}
COMPARATOR_SOURCE_SHA256 = hashlib.sha256(Path(__file__).read_bytes()).hexdigest()


def finite_number(value, name):
    if isinstance(value, bool) or not isinstance(value, (int, float)) or not math.isfinite(value):
        raise ValueError(f"{name} must be a finite number")
    if value < 0:
        raise ValueError(f"{name} must be nonnegative")
    return value


def load_runs(path, training_scenarios, training_families=None):
    training_families = training_families or set()
    runs = defaultdict(dict)
    evaluated_model_hash = None
    if isinstance(path, (bytes, bytearray)):
        lines = bytes(path).decode("utf-8").splitlines()
    else:
        with Path(path).open(encoding="utf-8") as source:
            lines = list(source)
    for line_number, line in enumerate(lines, 1):
        if not line.strip():
            continue
        try:
            record = json.loads(line)
        except json.JSONDecodeError as error:
            raise ValueError(f"line {line_number}: invalid JSON") from error
        if not isinstance(record, dict):
            raise ValueError(f"line {line_number}: unsupported run schema")
        schema = record.get("schema")
        if type(schema) is not int or schema not in (1, 2):
            raise ValueError(f"line {line_number}: unsupported run schema")
        scenario = record.get("scenario")
        if not isinstance(scenario, str) or not scenario or len(scenario) > 128:
            raise ValueError(f"line {line_number}: invalid scenario ID")
        if scenario in training_scenarios:
            raise ValueError(f"scenario {scenario!r} is also listed as training data")
        if schema == 2:
            scenario_family = record.get("scenario_family")
        else:
            scenario_family = scenario
        if not isinstance(scenario_family, str) or not scenario_family or len(scenario_family) > 128:
            raise ValueError(f"line {line_number}: invalid scenario family")
        if scenario_family in training_families:
            raise ValueError(
                f"scenario family {scenario_family!r} is also listed as training data"
            )
        mode = record.get("mode")
        if mode not in MODES:
            raise ValueError(f"line {line_number}: mode must be rules, shadow, or active")
        if mode in runs[scenario]:
            raise ValueError(f"scenario {scenario!r} has duplicate {mode!r} runs")
        population = record.get("population")
        if type(population) is not int or not 1 <= population <= 100000:
            raise ValueError(f"line {line_number}: invalid population")
        tier = record.get("distance_tier")
        if not isinstance(tier, str) or not tier or len(tier) > 32:
            raise ValueError(f"line {line_number}: invalid distance tier")
        setup_hash = record.get("setup_sha256")
        if not isinstance(setup_hash, str) or len(setup_hash) != 64 or any(
                char not in "0123456789abcdef" for char in setup_hash):
            raise ValueError(f"line {line_number}: setup_sha256 must be lowercase SHA-256")
        model_hash = record.get("model_sha256")
        if mode == "rules":
            if model_hash is not None:
                raise ValueError(f"line {line_number}: rules mode must not name an evaluated model")
        elif not isinstance(model_hash, str) or len(model_hash) != 64 or any(
                char not in "0123456789abcdef" for char in model_hash):
            raise ValueError(f"line {line_number}: {mode} mode needs a lowercase model SHA-256")
        else:
            if evaluated_model_hash is None:
                evaluated_model_hash = model_hash
            elif evaluated_model_hash != model_hash:
                raise ValueError(f"line {line_number}: different models across scenarios")
        metrics = record.get("metrics")
        if not isinstance(metrics, dict) or set(metrics) != set(METRICS):
            raise ValueError(f"line {line_number}: metrics must contain exactly {', '.join(METRICS)}")
        normalized_metrics = {}
        for name in METRICS:
            value = finite_number(metrics[name], name)
            if name in COUNT_METRICS and type(value) is not int:
                raise ValueError(f"line {line_number}: {name} must be an integer count")
            normalized_metrics[name] = value
        runs[scenario][mode] = {
            "population": population,
            "distance_tier": tier,
            "setup_sha256": setup_hash,
            "scenario_family": scenario_family,
            "model_sha256": model_hash,
            "metrics": normalized_metrics,
        }
    if not runs:
        raise ValueError("no scenario runs found")
    for scenario, modes in runs.items():
        if set(modes) != set(MODES):
            missing = sorted(set(MODES) - set(modes))
            raise ValueError(f"scenario {scenario!r} is missing modes: {', '.join(missing)}")
        baseline = modes["rules"]
        for mode in MODES[1:]:
            candidate = modes[mode]
            for field in ("population", "distance_tier", "setup_sha256", "scenario_family"):
                if candidate[field] != baseline[field]:
                    raise ValueError(f"scenario {scenario!r} has mismatched {field} in {mode!r} run")
        if modes["shadow"]["model_sha256"] != modes["active"]["model_sha256"]:
            raise ValueError(f"scenario {scenario!r} uses different models in shadow and active runs")
    return runs


def compare(runs):
    scenarios = sorted(runs)
    result = {"schema": 2, "scenarios": scenarios,
              "scenario_families": {scenario: runs[scenario]["rules"]["scenario_family"]
                                    for scenario in scenarios},
              "paired_runs": len(scenarios), "modes": {}}
    for mode in MODES:
        metrics = {}
        for metric in METRICS:
            values = [runs[scenario][mode]["metrics"][metric] for scenario in scenarios]
            deltas = [runs[scenario][mode]["metrics"][metric] -
                      runs[scenario]["rules"]["metrics"][metric] for scenario in scenarios]
            if mode == "rules":
                deltas = [0.0] * len(scenarios)
            family_deltas = defaultdict(list)
            for scenario, delta in zip(scenarios, deltas):
                family = runs[scenario]["rules"]["scenario_family"]
                family_deltas[family].append(delta)
            family_summaries = {
                family: {
                    "paired_scenarios": len(family_values),
                    "mean_delta_vs_rules": sum(family_values) / len(family_values),
                    "paired_deltas_vs_rules": family_values,
                }
                for family, family_values in sorted(family_deltas.items())
            }
            metrics[metric] = {
                "mean": sum(values) / len(values),
                "mean_delta_vs_rules": sum(deltas) / len(deltas),
                "paired_deltas_vs_rules": deltas,
                "family_macro_mean_delta_vs_rules": sum(
                    summary["mean_delta_vs_rules"]
                    for summary in family_summaries.values()
                ) / len(family_summaries),
                "by_scenario_family": family_summaries,
            }
        result["modes"][mode] = metrics
    result["lower_is_better"] = [
        "starvation_deaths", "time_stuck_seconds", "repeat_path_requests",
        "goal_changes", "step_p95_us", "step_p99_us",
    ]
    result["higher_is_better"] = ["feeding_successes"]
    return result


def load_policy(path):
    raw = Path(path).read_bytes()
    try:
        policy = json.loads(raw)
    except (UnicodeDecodeError, json.JSONDecodeError) as error:
        raise ValueError("acceptance policy is not valid UTF-8 JSON") from error
    if not isinstance(policy, dict) or set(policy) != POLICY_KEYS:
        raise ValueError("acceptance policy must contain exactly the documented fields")
    if type(policy.get("schema")) is not int or policy["schema"] != 1:
        raise ValueError("acceptance policy schema must be integer 1")
    family_count = policy.get("minimum_scenario_families")
    if type(family_count) is not int or family_count < 2 or family_count > 10000:
        raise ValueError("minimum_scenario_families must be an integer from 2 to 10000")
    feeding_delta = policy.get("minimum_active_feeding_success_delta")
    if (isinstance(feeding_delta, bool) or not isinstance(feeding_delta, (int, float)) or
            not math.isfinite(feeding_delta) or feeding_delta <= 0 or
            feeding_delta > 1_000_000_000):
        raise ValueError("minimum_active_feeding_success_delta must be in (0, 1000000000]")
    normalized = dict(policy)
    normalized["minimum_active_feeding_success_delta"] = feeding_delta
    for key in POLICY_LIMITS:
        value = finite_number(policy[key], key)
        if value > 1_000_000_000_000:
            raise ValueError(f"{key} must not exceed 1000000000000")
        normalized[key] = value
    return normalized, hashlib.sha256(raw).hexdigest()


def evaluate_acceptance(runs, policy, policy_hash, comparison=None):
    report = comparison if comparison is not None else compare(runs)
    active = report["modes"]["active"]
    families = sorted({entry["rules"]["scenario_family"] for entry in runs.values()})
    failures = []
    if len(families) < policy["minimum_scenario_families"]:
        failures.append(
            f"only {len(families)} held-out scenario families; "
            f"{policy['minimum_scenario_families']} required"
        )
    feeding_delta = active["feeding_successes"]["mean_delta_vs_rules"]
    feeding_macro_delta = active["feeding_successes"]["family_macro_mean_delta_vs_rules"]
    required_feeding = policy["minimum_active_feeding_success_delta"]
    if feeding_delta < required_feeding or feeding_macro_delta < required_feeding:
        failures.append(
            "active feeding improvement is below the required mean or family-macro delta "
            f"({feeding_delta:g}, {feeding_macro_delta:g} < {required_feeding:g})"
        )
    family_violations = {}
    for policy_key, metric in POLICY_LIMITS.items():
        maximum = policy[policy_key]
        deltas = active[metric]["by_scenario_family"]
        exceeded = {
            family: summary["mean_delta_vs_rules"]
            for family, summary in deltas.items()
            if summary["mean_delta_vs_rules"] > maximum
        }
        if exceeded:
            family_violations[metric] = exceeded
            failures.append(
                f"active {metric} exceeds its family delta budget {maximum:g} "
                f"in {len(exceeded)} family/families"
            )
    return {
        "status": "pass" if not failures else "fail",
        "policy_sha256": policy_hash,
        "scenario_count": len(runs),
        "scenario_family_count": len(families),
        "active_feeding_mean_delta": feeding_delta,
        "active_feeding_family_macro_delta": feeding_macro_delta,
        "active_family_budget_violations": family_violations,
        "failures": failures,
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("runs", help="JSONL scenario summaries")
    parser.add_argument("--training-scenario", action="append", required=True,
                        help="scenario ID used for training; may be repeated")
    parser.add_argument("--training-family", action="append", default=[],
                        help="scenario family used for training; may be repeated")
    parser.add_argument("--policy", help="JSON acceptance budgets; without it results are descriptive only")
    args = parser.parse_args()
    if any(not value or len(value) > 128 for value in args.training_scenario + args.training_family):
        parser.error("training scenario IDs and family IDs must contain 1 to 128 characters")
    if args.policy and not args.training_family:
        parser.error("--policy requires at least one --training-family exclusion")
    try:
        run_bytes = Path(args.runs).read_bytes()
        runs = load_runs(run_bytes, set(args.training_scenario), set(args.training_family))
        report = compare(runs)
        report["runs_sha256"] = hashlib.sha256(run_bytes).hexdigest()
        report["comparator_sha256"] = COMPARATOR_SOURCE_SHA256
        if args.policy:
            policy, policy_hash = load_policy(args.policy)
            report["acceptance"] = evaluate_acceptance(runs, policy, policy_hash, report)
        else:
            report["acceptance"] = {"status": "not_evaluated",
                                    "reason": "no acceptance policy was supplied"}
        print(json.dumps(report, sort_keys=True, separators=(",", ":")))
    except (OSError, ValueError) as error:
        print(f"scenario comparison failed: {error}", file=sys.stderr)
        return 2
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
