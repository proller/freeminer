#!/usr/bin/env python3
"""Export and inspect fixed-point FMB1 and FMB2 native mob model formats.

This tool does not train a model. JSON inputs contain already-quantized integer
coefficients and snapshots; no floating-point conversion is performed.
"""
import argparse
import hashlib
import json
import struct
import sys
from collections import OrderedDict
from pathlib import Path

SCALE = 4096
INPUTS, HIDDEN, OUTPUTS = 12, 16, 6
FMB2_OUTPUTS = 7
FMB3_OUTPUTS = 8
FVN2_OUTPUTS = 8
FEATURES = (
    "health", "satiety", "thermal_stress", "hazard", "threat_present",
    "threat_proximity", "food_present", "food_proximity", "home_distance",
    "path_failure", "goal_elapsed", "goal_eligible",
)
THERMAL_STRESS_INPUT = FEATURES.index("thermal_stress")
PARAMETERS = INPUTS * HIDDEN + HIDDEN + HIDDEN * OUTPUTS + OUTPUTS
FMB2_PARAMETERS = INPUTS * HIDDEN + HIDDEN + HIDDEN * FMB2_OUTPUTS + FMB2_OUTPUTS
FMB3_PARAMETERS = INPUTS * HIDDEN + HIDDEN + HIDDEN * FMB3_OUTPUTS + FMB3_OUTPUTS
FVN2_PARAMETERS = INPUTS * HIDDEN + HIDDEN + HIDDEN * FVN2_OUTPUTS + FVN2_OUTPUTS
HEADER = struct.Struct(">4s6HII")
MODEL_SIZE = HEADER.size + PARAMETERS * 2
FMB2_MODEL_SIZE = HEADER.size + FMB2_PARAMETERS * 2
FMB3_MODEL_SIZE = HEADER.size + FMB3_PARAMETERS * 2


def integer(value, low, high, label):
    if type(value) is not int or not low <= value <= high:
        raise ValueError(f"invalid {label}")
    return value


def encode(model):
    model_id = integer(model.get("id"), 0, 0xFFFFFFFF, "model id")
    schema = model.get("schema", "fmb1")
    if schema not in ("fmb1", "fmb2", "fmb3", "fvn1", "fvn2"):
        raise ValueError("unsupported model schema")
    outputs = (OUTPUTS if schema in ("fmb1", "fvn1") else FMB2_OUTPUTS if schema == "fmb2"
               else FMB3_OUTPUTS if schema == "fmb3" else FVN2_OUTPUTS)
    parameter_count = (PARAMETERS if schema in ("fmb1", "fvn1") else
                       FMB2_PARAMETERS if schema == "fmb2" else
                       FMB3_PARAMETERS if schema == "fmb3" else FVN2_PARAMETERS)
    params = model.get("parameters")
    if not isinstance(params, list) or len(params) != parameter_count:
        raise ValueError(f"expected {parameter_count} parameters")
    params = [integer(v, -8192, 8192, "coefficient") for v in params]
    magic, version, features, goals = ((b"FMB1", 1, 1, 1) if schema == "fmb1" else
                                       (b"FMB2", 2, 1, 2) if schema == "fmb2" else
                                       (b"FMB3", 3, 1, 3) if schema == "fmb3" else
                                       (b"FVN1", 2, 2, 2) if schema == "fvn1" else
                                       (b"FVN2", 2, 3, 3))
    return HEADER.pack(magic, version, features, goals, INPUTS, HIDDEN, outputs, SCALE, model_id) + struct.pack(
        f">{parameter_count}h", *params
    )


def decode(data):
    if len(data) < HEADER.size:
        raise ValueError("invalid model length")
    magic, version, features, goals, inputs, hidden, outputs, scale, model_id = HEADER.unpack_from(data)
    if magic == b"FMB1":
        schema, expected = "fmb1", (1, 1, OUTPUTS, MODEL_SIZE)
    elif magic == b"FMB2":
        schema, expected = "fmb2", (2, 2, FMB2_OUTPUTS, FMB2_MODEL_SIZE)
    elif magic == b"FMB3":
        schema, expected = "fmb3", (3, 3, FMB3_OUTPUTS, FMB3_MODEL_SIZE)
    elif magic == b"FVN2":
        schema, expected = "fvn2", (2, 3, FVN2_OUTPUTS, HEADER.size + FVN2_PARAMETERS * 2)
    elif magic == b"FVN1":
        schema, expected = "fvn1", (2, 2, OUTPUTS, MODEL_SIZE)
    else:
        raise ValueError("unsupported model header")
    expected_version, expected_goals, expected_outputs, expected_size = expected
    expected_features = 3 if schema == "fvn2" else 2 if schema == "fvn1" else 1
    if len(data) != expected_size or (version, features, goals, inputs, hidden, outputs, scale) != (
        expected_version, expected_features, expected_goals, INPUTS, HIDDEN, expected_outputs, SCALE
    ):
        raise ValueError("unsupported model header")
    parameter_count = (PARAMETERS if schema in ("fmb1", "fvn1") else
                       FMB2_PARAMETERS if schema == "fmb2" else
                       FMB3_PARAMETERS if schema == "fmb3" else FVN2_PARAMETERS)
    model = {"id": model_id, "parameters": list(struct.unpack_from(
        f">{parameter_count}h", data, HEADER.size
    ))}
    if schema != "fmb1":
        model["schema"] = schema
    encode(model)  # Also enforce coefficient bounds.
    return model


def rounded(value):
    return (value + SCALE // 2) // SCALE if value >= 0 else -((-value + SCALE // 2) // SCALE)


def evaluate(params, inputs):
    if not isinstance(inputs, list) or len(inputs) != INPUTS:
        raise ValueError("expected 12 inputs")
    for i, value in enumerate(inputs):
        integer(value, -SCALE if i == THERMAL_STRESS_INPUT else 0, SCALE, "input")
    hidden_bias = INPUTS * HIDDEN
    output_weights = hidden_bias + HIDDEN
    output_parameters = len(params) - output_weights
    if output_parameters < 0 or output_parameters % (HIDDEN + 1):
        raise ValueError("unsupported parameter count")
    outputs = output_parameters // (HIDDEN + 1)
    if (outputs not in (OUTPUTS, FMB2_OUTPUTS, FMB3_OUTPUTS, FVN2_OUTPUTS) or
            len(params) != output_weights + HIDDEN * outputs + outputs):
        raise ValueError("unsupported parameter count")
    output_bias = output_weights + HIDDEN * outputs
    hidden = []
    for h in range(HIDDEN):
        value = params[hidden_bias + h] * SCALE
        value += sum(inputs[i] * params[h * INPUTS + i] for i in range(INPUTS))
        hidden.append(max(0, min(16384, rounded(value))))
    result = []
    for o in range(outputs):
        value = params[output_bias + o] * SCALE
        value += sum(hidden[h] * params[output_weights + o * HIDDEN + h] for h in range(HIDDEN))
        result.append(max(-SCALE, min(SCALE, rounded(value))))
    return result


def select(params, snapshot):
    if not isinstance(snapshot, dict):
        raise ValueError("expected a snapshot object")
    inputs = snapshot.get("inputs")
    scores = snapshot.get("base_scores")
    outputs = len(evaluate(params, inputs))
    if not isinstance(scores, list) or len(scores) != outputs:
        raise ValueError(f"expected {outputs} base scores")
    scores = [integer(value, 0, SCALE, "base score") for value in scores]
    mask = integer(snapshot.get("eligible"), 1, (1 << outputs) - 1, "eligible mask")
    current = integer(snapshot.get("current", -1), -2147483648, 2147483647, "current goal")
    margin = integer(snapshot.get("switch_margin", 0), 0, SCALE, "switch margin")
    residuals = evaluate(params, inputs)
    adjusted = [scores[i] + rounded(residuals[i] * 409) for i in range(outputs)]
    eligible = [i for i in range(outputs) if mask & (1 << i)]
    best = max(eligible, key=lambda i: adjusted[i])
    if 0 <= current < outputs and mask & (1 << current) and adjusted[best] < adjusted[current] + margin:
        best = current
    return {"selected": best, "residuals": residuals, "adjusted_scores": adjusted}


def trace_snapshot(line):
    """Parse a server brain_submitted record; unrelated lines return None."""
    if "[fm_mob] event=brain_submitted " not in line:
        return None
    fields = {}
    for token in line.split():
        if "=" in token:
            key, value = token.split("=", 1)
            fields[key] = value
    try:
        def numbers(name):
            return [int(value) for value in fields[name].rstrip(",").split(",")]
        snapshot = {"inputs": numbers("inputs"), "base_scores": numbers("scores"),
                    "eligible": int(fields["mask"]), "current": int(fields["current_id"]),
                    "switch_margin": int(fields["margin"])}
        identity = {"species": fields["species"], "guid": fields["guid"], "job": int(fields["job"]),
                    "tree": fields.get("tree", "unknown"),
                    "schema": fields.get("schema", "fmb1")}
        if "target_id" in fields:
            identity["target_id"] = int(fields["target_id"])
            identity["target_guid"] = fields.get("target_guid", "")
            if identity["target_id"] <= 0 or not identity["target_guid"]:
                raise ValueError("invalid target identity")
        if "follow_id" in fields:
            identity["follow_id"] = int(fields["follow_id"])
            identity["follow_guid"] = fields.get("follow_guid", "")
            if identity["follow_id"] <= 0 or not identity["follow_guid"]:
                raise ValueError("invalid follow target identity")
        if identity["schema"] == "fmb2" and int(fields["mask"]) & (1 << 6) and \
                "target_id" not in identity:
            raise ValueError("FMB2 Hunt eligibility lacks a validated target")
        if identity["schema"] == "fmb3" and int(fields["mask"]) & (1 << 6) and \
                "target_id" not in identity:
            raise ValueError("FMB3 Hunt eligibility lacks a validated target")
        if identity["schema"] == "fmb3" and int(fields["mask"]) & (1 << 7) and \
                "follow_id" not in identity:
            raise ValueError("FMB3 Follow eligibility lacks a validated target")
        if "session" in fields:
            identity["session"] = fields["session"]
    except (KeyError, ValueError) as error:
        raise ValueError("invalid brain submission trace") from error
    return identity, snapshot


def trace_result(line):
    if "[fm_mob] event=brain_result " not in line:
        return None
    fields = dict(token.split("=", 1) for token in line.split() if "=" in token)
    try:
        schema = fields.get("schema", "fmb1")
        goals = (("idle", "wander", "forage", "return_home", "seek_shelter", "regroup")
                 if schema == "fmb1" else
                 ("idle", "wander", "forage", "return_home", "seek_shelter", "regroup", "hunt")
                 if schema == "fmb2" else
                 ("idle", "wander", "forage", "return_home", "seek_shelter", "regroup",
                  "hunt", "follow") if schema == "fmb3" else ())
        if not goals:
            raise ValueError("unsupported trace schema")
        result = {"species": fields["species"], "guid": fields["guid"], "job": int(fields["job"]),
                  "model_id": int(fields["model_id"]), "selected": goals.index(fields["proposed"]),
                  "residuals": [int(x) for x in fields["residuals"].rstrip(",").split(",")],
                  "tree": fields.get("tree", "unknown"), "schema": schema}
        if "target_id" in fields:
            result["target_id"] = int(fields["target_id"])
            result["target_guid"] = fields.get("target_guid", "")
            if result["target_id"] <= 0 or not result["target_guid"]:
                raise ValueError("invalid target identity")
        if "follow_id" in fields:
            result["follow_id"] = int(fields["follow_id"])
            result["follow_guid"] = fields.get("follow_guid", "")
            if result["follow_id"] <= 0 or not result["follow_guid"]:
                raise ValueError("invalid follow target identity")
        if schema == "fmb2" and result["selected"] == 6 and "target_id" not in result:
            raise ValueError("FMB2 Hunt result lacks a target identity")
        if schema == "fmb3" and result["selected"] == 6 and "target_id" not in result:
            raise ValueError("FMB3 Hunt result lacks a target identity")
        if schema == "fmb3" and result["selected"] == 7 and "follow_id" not in result:
            raise ValueError("FMB3 Follow result lacks a target identity")
        if "session" in fields:
            result["session"] = fields["session"]
        if len(result["residuals"]) != len(goals):
            raise ValueError("wrong residual count")
        return result
    except (KeyError, ValueError) as error:
        raise ValueError("invalid brain result trace") from error


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="command", required=True)
    export = sub.add_parser("export", help="export a quantized JSON model")
    export.add_argument("model")
    export.add_argument("output")
    export.add_argument("--tree", help="require this behavior-tree profile in model metadata")
    zero = sub.add_parser("zero", help="write a zero-residual FMB1 or FMB2 model")
    zero.add_argument("output")
    zero.add_argument("--schema", choices=("fmb1", "fmb2", "fmb3"), default="fmb1")
    zero.add_argument("--id", type=int, default=0)
    zero.add_argument("--tree", choices=("rat", "cow", "bird", "predatory_bird",
                                          "predator", "homebound", "wander", "aquatic",
                                          "aquatic_predator", "amphibious", "npc", "generic"))
    inspect = sub.add_parser("evaluate", help="evaluate a JSON list of 12 quantized inputs")
    inspect.add_argument("model")
    inspect.add_argument("inputs")
    decision = sub.add_parser("select", help="evaluate and select a goal from a JSON snapshot")
    decision.add_argument("model")
    decision.add_argument("snapshot")
    replay = sub.add_parser("replay", help="replay brain_submitted trace lines as JSONL")
    replay.add_argument("model")
    replay.add_argument("log")
    replay.add_argument("--limit", type=int, default=1000)
    verify = sub.add_parser("verify-trace", help="compare recorded results with a model")
    verify.add_argument("model")
    verify.add_argument("log")
    verify.add_argument("--limit", type=int, default=1000)
    dataset = sub.add_parser("dataset", help="extract zero-residual teacher snapshots as JSONL")
    dataset.add_argument("log")
    dataset.add_argument("--scenario", required=True, help="world or scenario identifier for held-out splits")
    dataset.add_argument("--scenario-family",
                         help="scenario template family shared by related world seeds")
    dataset.add_argument("--limit", type=int, default=1000)
    metrics = sub.add_parser("evaluate-dataset", help="compare a model with baseline dataset labels")
    metrics.add_argument("model")
    metrics.add_argument("dataset")
    metrics.add_argument("--scenario", help="evaluate only this scenario")
    metrics.add_argument("--limit", type=int, default=100000)
    args = parser.parse_args()
    if args.command == "export":
        model = json.loads(Path(args.model).read_text())
        tree = model.get("tree") if isinstance(model, dict) else None
        if tree is not None and (not isinstance(tree, str) or not tree or len(tree) > 64):
            parser.error("model tree metadata must contain 1 to 64 characters")
        if args.tree is not None and tree != args.tree:
            parser.error(f"model tree {tree!r} does not match requested tree {args.tree!r}")
        output = Path(args.output)
        output.write_bytes(encode(model))
        tree_sidecar = Path(str(output) + ".tree")
        if tree is not None:
            tree_sidecar.write_text(tree + "\n", encoding="ascii")
        else:
            tree_sidecar.unlink(missing_ok=True)
    elif args.command == "zero":
        count = (PARAMETERS if args.schema == "fmb1" else
                 FMB2_PARAMETERS if args.schema == "fmb2" else FMB3_PARAMETERS)
        model = {"id": integer(args.id, 0, 0xFFFFFFFF, "model id"),
                 "parameters": [0] * count}
        if args.schema != "fmb1":
            model["schema"] = args.schema
        output = Path(args.output)
        output.write_bytes(encode(model))
        tree_sidecar = Path(str(output) + ".tree")
        if args.tree is None:
            tree_sidecar.unlink(missing_ok=True)
        else:
            tree_sidecar.write_text(args.tree + "\n", encoding="ascii")
    elif args.command == "evaluate":
        model = decode(Path(args.model).read_bytes())
        inputs = json.loads(Path(args.inputs).read_text())
        print(json.dumps({"id": model["id"], "residuals": evaluate(model["parameters"], inputs)}))
    elif args.command == "select":
        model = decode(Path(args.model).read_bytes())
        snapshot = json.loads(Path(args.snapshot).read_text())
        print(json.dumps({"id": model["id"], **select(model["parameters"], snapshot)}))
    elif args.command == "replay":
        if not 1 <= args.limit <= 100000:
            parser.error("--limit must be between 1 and 100000")
        model = decode(Path(args.model).read_bytes())
        count = 0
        with Path(args.log).open() as log:
            for line in log:
                parsed = trace_snapshot(line)
                if parsed is None:
                    continue
                identity, snapshot = parsed
                print(json.dumps({"id": model["id"], **identity, **select(model["parameters"], snapshot)}))
                count += 1
                if count >= args.limit:
                    break
    elif args.command == "verify-trace":
        if not 1 <= args.limit <= 100000:
            parser.error("--limit must be between 1 and 100000")
        model = decode(Path(args.model).read_bytes())
        pending = OrderedDict()
        count = mismatches = duplicates = evicted = unmatched = wrong_model = 0
        with Path(args.log).open() as log:
            for line in log:
                submission = trace_snapshot(line)
                if submission:
                    identity, snapshot = submission
                    key = (identity.get("session", "legacy"), identity["species"],
                           identity["guid"], identity["job"])
                    if key in pending:
                        # A reused ID can be from a reload or concatenated log.
                        # Neither submission can safely be paired with a result.
                        pending[key] = None
                        duplicates += 1
                    else:
                        pending[key] = (snapshot, identity["tree"], identity["schema"],
                                        identity.get("target_id"), identity.get("target_guid"),
                                        identity.get("follow_id"), identity.get("follow_guid"))
                    pending.move_to_end(key)
                    if len(pending) > 4096:
                        pending.popitem(last=False)
                        evicted += 1
                    continue
                result = trace_result(line)
                if not result:
                    continue
                key = (result.get("session", "legacy"), result["species"],
                       result["guid"], result["job"])
                submitted = pending.pop(key, None)
                if submitted is None:
                    unmatched += 1
                    continue
                (snapshot, submitted_tree, submitted_schema, submitted_target_id,
                 submitted_target_guid, submitted_follow_id,
                 submitted_follow_guid) = submitted
                if (result["model_id"] != model["id"] or
                        result["schema"] != model.get("schema", "fmb1") or
                        submitted_schema != model.get("schema", "fmb1")):
                    wrong_model += 1
                    continue
                expected = select(model["parameters"], snapshot)
                tree_matches = submitted_tree == "unknown" or result["tree"] == "unknown" or submitted_tree == result["tree"]
                hunt_target_matches = (
                    expected["selected"] != 6 or
                    (result.get("target_id") == submitted_target_id and
                     result.get("target_guid") == submitted_target_guid))
                follow_target_matches = (
                    expected["selected"] != 7 or
                    (result.get("follow_id") == submitted_follow_id and
                     result.get("follow_guid") == submitted_follow_guid))
                match = (tree_matches and hunt_target_matches and follow_target_matches and
                         expected["selected"] == result["selected"] and
                         expected["residuals"] == result["residuals"])
                print(json.dumps({"session": key[0], "species": key[1], "guid": key[2],
                                  "job": key[3], "tree": submitted_tree, "match": match}))
                count += 1
                mismatches += not match
                if count >= args.limit:
                    break
        print(f"compared={count} mismatches={mismatches} unmatched_results={unmatched} "
              f"other_model={wrong_model} duplicate_submissions={duplicates} "
              f"evicted={evicted} pending={len(pending)}", file=sys.stderr)
        if count == 0:
            raise SystemExit("no matching trace results")
        if mismatches:
            raise SystemExit(1)
    elif args.command == "dataset":
        if not 1 <= args.limit <= 100000:
            parser.error("--limit must be between 1 and 100000")
        if not args.scenario or len(args.scenario) > 128:
            parser.error("--scenario must contain 1 to 128 characters")
        scenario_family = args.scenario_family or args.scenario
        if not scenario_family or len(scenario_family) > 128:
            parser.error("--scenario-family must contain 1 to 128 characters")
        count = 0
        with Path(args.log).open() as log:
            for line in log:
                parsed = trace_snapshot(line)
                if parsed is None:
                    continue
                identity, snapshot = parsed
                schema = identity["schema"]
                parameters = (PARAMETERS if schema == "fmb1" else
                              FMB2_PARAMETERS if schema == "fmb2" else
                              FMB3_PARAMETERS)
                teacher = select([0] * parameters, snapshot)["selected"]
                # Dataset identities are stable within this species but do not
                # expose or correlate the persistent GUID across scenarios.
                agent_id = hashlib.sha256(
                    (args.scenario + "\0" + identity["species"] + "\0" +
                     identity["guid"]).encode("utf-8")
                ).hexdigest()[:24]
                print(json.dumps({"schema": 2, "scenario": args.scenario,
                                  "scenario_family": scenario_family,
                                  "model_schema": schema,
                                  "species": identity["species"],
                                  "tree": identity["tree"],
                                  "agent_id": agent_id,
                                  "snapshot": snapshot, "teacher_goal": teacher}))
                count += 1
                if count >= args.limit:
                    break
        if count == 0:
            raise SystemExit("no brain submissions found")
    else:
        if not 1 <= args.limit <= 1000000:
            parser.error("--limit must be between 1 and 1000000")
        model_bytes = Path(args.model).read_bytes()
        model = decode(model_bytes)
        outputs = len(evaluate(model["parameters"], [0] * INPUTS))
        parameter_count = (PARAMETERS if outputs == OUTPUTS else
                           FMB2_PARAMETERS if outputs == FMB2_OUTPUTS else
                           FMB3_PARAMETERS if model.get("schema") == "fmb3" else
                           FVN2_PARAMETERS)
        zero_parameters = [0] * parameter_count
        count = agreement = 0
        per_scenario = {}
        per_tree = {}
        confusion = [[0] * outputs for _ in range(outputs)]
        eligible_counts = [0] * outputs
        with Path(args.dataset).open() as dataset_file:
            for line in dataset_file:
                if not line.strip():
                    continue
                record = json.loads(line)
                if not isinstance(record, dict) or record.get("schema") != 2:
                    raise ValueError("invalid dataset schema")
                scenario = record.get("scenario")
                if not isinstance(scenario, str) or not scenario or len(scenario) > 128:
                    raise ValueError("invalid scenario")
                scenario_family = record.get("scenario_family")
                if not isinstance(scenario_family, str) or not scenario_family or len(scenario_family) > 128:
                    raise ValueError("invalid scenario family")
                if args.scenario and scenario != args.scenario:
                    continue
                if record.get("model_schema", "fmb1") != model.get("schema", "fmb1"):
                    raise ValueError("dataset model schema does not match model")
                snapshot = record.get("snapshot")
                baseline = select(zero_parameters, snapshot)["selected"]
                teacher = integer(record.get("teacher_goal"), 0, outputs - 1, "teacher goal")
                if teacher != baseline:
                    raise ValueError("dataset label does not match zero-residual baseline")
                selected = select(model["parameters"], snapshot)["selected"]
                tree = record.get("tree", "unknown")
                if not isinstance(tree, str) or not tree or len(tree) > 64:
                    raise ValueError("invalid tree profile")
                entry = per_scenario.setdefault(scenario, {"examples": 0, "agree": 0})
                entry["examples"] += 1
                entry["agree"] += selected == teacher
                tree_entry = per_tree.setdefault(tree, {"examples": 0, "agree": 0})
                tree_entry["examples"] += 1
                tree_entry["agree"] += selected == teacher
                confusion[teacher][selected] += 1
                for goal in range(outputs):
                    eligible_counts[goal] += bool(snapshot["eligible"] & (1 << goal))
                count += 1
                agreement += selected == teacher
                if count >= args.limit:
                    break
        if count == 0:
            raise SystemExit("no matching dataset examples")
        print(json.dumps({"id": model["id"], "sha256": hashlib.sha256(model_bytes).hexdigest(),
                          "examples": count, "agree": agreement, "scenarios": per_scenario,
                          "trees": per_tree, "eligible_counts": eligible_counts,
                          "confusion": confusion}, sort_keys=True))


if __name__ == "__main__":
    main()
