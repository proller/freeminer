#!/usr/bin/env python3
"""Create and inspect quantized FVN1 activity and FVN2 job models.

This utility exports coefficients; it does not train a model. The zero model
preserves the current work preference in the initial work/rest pilot.
"""

import argparse
import hashlib
import json
from pathlib import Path
import struct

import fm_mob_brain_tool as base

ACTIVITIES = ("rest", "work", "deliver", "eat", "sleep", "social")
JOB_CATEGORIES = ("farm", "build", "gather", "craft", "deliver", "visit", "other", "any")


def encode(model):
    if model.get("schema", "fvn1") == "fvn2":
        return base.encode(model)
    data = bytearray(base.encode(model))
    data[:4] = b"FVN1"
    struct.pack_into(">HH", data, 6, 2, 2)
    return bytes(data)


def decode(data):
    if data[:4] == b"FVN2":
        return base.decode(data)
    if len(data) != base.MODEL_SIZE or data[:4] != b"FVN1":
        raise ValueError("invalid NPC model header or size")
    if struct.unpack_from(">HH", data, 6) != (2, 2):
        raise ValueError("unsupported NPC feature or activity schema")
    converted = bytearray(data)
    converted[:4] = b"FMB1"
    struct.pack_into(">HH", converted, 6, 1, 1)
    model = base.decode(converted)
    model["schema"] = "fvn1"
    return model


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    zero = commands.add_parser("zero", help="create a zero-residual FVN1 or FVN2 model")
    zero.add_argument("output", type=Path)
    zero.add_argument("--id", type=int, default=1)
    zero.add_argument("--schema", choices=("fvn1", "fvn2"), default="fvn1")
    zero.add_argument("--tree", choices=("npc", "villager", "earth_citizen", "farmer",
                                          "lumberjack", "guard", "builder", "miner",
                                          "gatherer"))
    export = commands.add_parser("export", help="export quantized coefficients from JSON")
    export.add_argument("model", type=Path)
    export.add_argument("output", type=Path)
    export.add_argument("--tree", choices=("npc", "villager", "earth_citizen", "farmer",
                                             "lumberjack", "guard", "builder", "miner",
                                             "gatherer"),
                        help="require and record the intended NPC behavior-tree profile")
    inspect = commands.add_parser("inspect", help="print a decoded model as JSON")
    inspect.add_argument("model", type=Path)
    select = commands.add_parser("select", help="score a quantized NPC snapshot from JSON")
    select.add_argument("model", type=Path)
    select.add_argument("snapshot", type=Path)
    job = commands.add_parser("job-snapshot", help="inspect FVN2 job-category inputs")
    job.add_argument("jobs", type=Path, help="JSON array of queued job kinds")
    job.add_argument("--tree", choices=("villager", "farmer", "lumberjack", "guard",
                                         "builder", "miner", "gatherer", "earth_citizen"),
                     default="villager")
    job.add_argument("--fatigue-units", type=int, default=0)
    dataset = commands.add_parser("dataset", help="extract FVN2 job decision traces")
    dataset.add_argument("log", type=Path)
    dataset.add_argument("--scenario", required=True)
    dataset.add_argument("--scenario-family")
    dataset.add_argument("--tree", choices=("villager", "earth_citizen", "farmer",
                                             "lumberjack", "guard", "builder", "miner",
                                             "gatherer"))
    dataset.add_argument("--job-model-id", type=int,
                         help="keep traces produced by this FVN2 job-model ID")
    dataset.add_argument("--activity-model-id", type=int,
                         help="keep traces produced with this FVN1 activity-model ID")
    dataset.add_argument("--teacher", choices=("baseline", "proposal", "preference"),
                         default="baseline",
                         help="label from the rule baseline, neural proposal, or category preference")
    dataset.add_argument("--limit", type=int, default=10000)
    activity_dataset = commands.add_parser(
        "activity-dataset", help="extract FVN1 activity decision traces")
    activity_dataset.add_argument("log", type=Path)
    activity_dataset.add_argument("--scenario", required=True)
    activity_dataset.add_argument("--scenario-family")
    activity_dataset.add_argument("--tree", choices=("villager", "earth_citizen", "farmer",
                                                       "lumberjack", "guard", "builder", "miner",
                                                       "gatherer"))
    activity_dataset.add_argument("--model-id", type=int,
                                  help="keep traces produced by this FVN1 activity model ID")
    activity_dataset.add_argument("--teacher", choices=("baseline", "proposal", "preference"),
                                  default="baseline")
    activity_dataset.add_argument("--limit", type=int, default=10000)
    pilot = commands.add_parser("pilot-snapshot", help="print a live FVN1 activity snapshot")
    pilot.add_argument("jobs", type=int, help="queued job count, from 1 to 512")
    pilot.add_argument("--tree", choices=("villager", "earth_citizen", "farmer",
                                            "lumberjack", "guard", "builder", "miner",
                                            "gatherer"),
                       default="villager")
    pilot.add_argument("--fatigue-units", type=int, default=0,
                       help="normalized C++ work-load input, 0 to 4096")
    pilot.add_argument("--activity-elapsed-units", type=int, default=0,
                       help="normalized current-activity duration, 0 to 4096")
    pilot.add_argument("--current", choices=("none",) + ACTIVITIES, default="none")
    pilot.add_argument("--eat-available", action="store_true",
                       help="include an eligible Earth citizen meal")
    pilot.add_argument("--sleep-available", action="store_true",
                       help="include Earth citizen sleep at the fatigue threshold")
    pilot.add_argument("--social-available", action="store_true",
                       help="include an Earth citizen social visit")
    args = parser.parse_args()
    if args.command == "zero":
        count = base.PARAMETERS if args.schema == "fvn1" else base.FVN2_PARAMETERS
        model = {"id": args.id, "parameters": [0] * count}
        if args.schema == "fvn2":
            model["schema"] = "fvn2"
        args.output.write_bytes(encode(model))
        sidecar = args.output.with_name(args.output.name + ".tree")
        if args.tree is None:
            sidecar.unlink(missing_ok=True)
        else:
            sidecar.write_text(args.tree + "\n", encoding="ascii")
    elif args.command == "export":
        model = json.loads(args.model.read_text())
        tree = model.get("tree") if isinstance(model, dict) else None
        if args.tree is not None and tree != args.tree:
            parser.error("model tree metadata does not match --tree")
        if tree is not None and (not isinstance(tree, str) or not tree or len(tree) > 64):
            parser.error("model tree metadata must contain 1 to 64 characters")
        args.output.write_bytes(encode(model))
        sidecar = args.output.with_name(args.output.name + ".tree")
        if tree is None:
            sidecar.unlink(missing_ok=True)
        else:
            sidecar.write_text(tree + "\n")
    elif args.command == "inspect":
        print(json.dumps(decode(args.model.read_bytes())))
    elif args.command == "select":
        model = decode(args.model.read_bytes())
        decision = base.select(model["parameters"], json.loads(args.snapshot.read_text()))
        names = JOB_CATEGORIES if model.get("schema") == "fvn2" else ACTIVITIES
        decision["action"] = names[decision["selected"]]
        print(json.dumps(decision))
    elif args.command == "job-snapshot":
        jobs = json.loads(args.jobs.read_text())
        if not isinstance(jobs, list) or len(jobs) > 512 or any(not isinstance(k, str) for k in jobs):
            raise ValueError("jobs must be an array of at most 512 kind strings")
        category_for = {
            "plant_crop": "farm", "plant_wheat": "farm", "prepare_soil": "farm",
            "fetch_crop_seed": "farm", "fetch_wheat_seed": "farm", "replant": "farm",
            "build": "build", "path_repair_fill": "build", "gather": "gather",
            "clear_water": "gather", "process": "craft", "cook": "craft",
            "return_fuel": "craft", "fetch_tool": "craft", "deliver": "deliver",
            "visit": "visit",
        }
        available = {category_for.get(kind, "other") for kind in jobs}
        if jobs:
            available.add("any")
        mask = sum(1 << JOB_CATEGORIES.index(name) for name in available)
        inputs = [0] * base.INPUTS
        inputs[2] = base.integer(args.fatigue_units, 0, base.SCALE, "fatigue units")
        inputs[6] = base.SCALE if jobs else 0
        inputs[7] = len(jobs) * base.SCALE // 512
        tree_order = {
            "farmer": ("farm", "gather", "deliver", "craft", "build", "visit", "other", "any"),
            "lumberjack": ("gather", "craft", "deliver", "build", "farm", "visit", "other", "any"),
            "guard": ("visit", "deliver", "gather", "build", "craft", "farm", "other", "any"),
            "builder": ("build", "gather", "deliver", "craft", "visit", "farm", "other", "any"),
            "miner": ("gather", "deliver", "build", "craft", "visit", "farm", "other", "any"),
            "gatherer": ("gather", "deliver", "visit", "build", "craft", "farm", "other", "any"),
        }.get(args.tree, ("deliver", "gather", "build", "visit", "craft", "farm", "other", "any"))
        scores = [max(0, 204 - tree_order.index(category) * 10) for category in JOB_CATEGORIES]
        print(json.dumps({"inputs": inputs, "base_scores": scores,
                          "eligible": mask, "current": -1,
                          "switch_margin": 0, "tree": args.tree,
                          "categories": [name for name in JOB_CATEGORIES if mask &
                                         (1 << JOB_CATEGORIES.index(name))]}))
    elif args.command == "dataset":
        if not args.scenario or len(args.scenario) > 128 or not 1 <= args.limit <= 100000:
            parser.error("invalid scenario or --limit")
        family = args.scenario_family or args.scenario
        if not family or len(family) > 128:
            parser.error("invalid --scenario-family")
        if args.job_model_id is not None and not 0 <= args.job_model_id <= 0xFFFFFFFF:
            parser.error("--job-model-id must be an unsigned 32-bit integer")
        if (args.activity_model_id is not None and
                not 0 <= args.activity_model_id <= 0xFFFFFFFF):
            parser.error("--activity-model-id must be an unsigned 32-bit integer")
        count = 0
        matched_traces = 0
        with args.log.open() as log:
            for line in log:
                marker = "[fm_mob] event=npc_job_brain_decision "
                if marker not in line:
                    continue
                fields = dict(token.split("=", 1) for token in line.split()
                              if "=" in token)
                if fields.get("schema") != "fvn2":
                    continue
                if args.tree and fields.get("tree") != args.tree:
                    continue
                if (args.job_model_id is not None and
                        int(fields.get("job_model_id", "0")) != args.job_model_id):
                    continue
                if (args.activity_model_id is not None and
                        int(fields.get("activity_model_id", "0")) !=
                        args.activity_model_id):
                    continue
                matched_traces += 1
                inputs = [int(value) for value in fields["inputs"].strip(",").split(",")
                          if value]
                scores = [int(value) for value in fields["scores"].strip(",").split(",")
                          if value]
                snapshot = {"inputs": inputs, "base_scores": scores,
                            "eligible": int(fields["eligible"]), "current": -1,
                            "switch_margin": 0}
                if args.teacher == "baseline":
                    teacher = base.select([0] * base.FVN2_PARAMETERS, snapshot)["selected"]
                    teacher_source = "rule_baseline"
                else:
                    if args.teacher == "preference" and fields.get("mode") != "active":
                        continue
                    preference = fields.get("preference", fields.get("selected", "none"))
                    label = fields.get("proposed", "none") if args.teacher == "proposal" else preference
                    if label not in JOB_CATEGORIES:
                        continue
                    teacher = JOB_CATEGORIES.index(label)
                    if not snapshot["eligible"] & (1 << teacher):
                        continue
                    teacher_source = ("neural_proposal" if args.teacher == "proposal"
                                      else "neural_preference")
                guid = fields.get("guid", "")
                agent_id = hashlib.sha256((args.scenario + "\0" + guid).encode()).hexdigest()[:24]
                print(json.dumps({"schema": 2, "model_schema": "fvn2",
                                  "scenario": args.scenario, "scenario_family": family,
                                  "mode": fields.get("mode", "unknown"),
                                  "model_ids": {
                                      "activity": int(fields.get("activity_model_id", "0")),
                                      "job": int(fields.get("job_model_id", "0")),
                                  },
                                  "category_preference": fields.get(
                                      "preference", fields.get("selected", "none")),
                                  "neural_proposal": fields.get("proposed", "none"),
                                  "teacher_source": teacher_source,
                                  "tree": fields.get("tree", "unknown"),
                                  "agent_id": agent_id, "snapshot": snapshot,
                                  "teacher_goal": teacher}))
                count += 1
                if count >= args.limit:
                    break
        if count == 0:
            if matched_traces:
                raise SystemExit("matching FVN2 traces had no eligible labels for teacher " +
                                 repr(args.teacher))
            raise SystemExit("no FVN2 job decision traces matched the selected filters")
    elif args.command == "activity-dataset":
        if not args.scenario or len(args.scenario) > 128 or not 1 <= args.limit <= 100000:
            parser.error("invalid scenario or --limit")
        family = args.scenario_family or args.scenario
        if not family or len(family) > 128:
            parser.error("invalid --scenario-family")
        if args.model_id is not None and not 0 <= args.model_id <= 0xFFFFFFFF:
            parser.error("--model-id must be an unsigned 32-bit integer")
        count = 0
        matched_traces = 0
        with args.log.open() as log:
            for line in log:
                marker = "[fm_mob] event=npc_brain_decision "
                if marker not in line:
                    continue
                fields = dict(token.split("=", 1) for token in line.split() if "=" in token)
                if fields.get("schema") != "fvn1":
                    continue
                if args.tree and fields.get("tree") != args.tree:
                    continue
                if args.model_id is not None and int(fields.get("activity_model_id", "0")) != args.model_id:
                    continue
                matched_traces += 1
                inputs = [int(value) for value in fields["inputs"].strip(",").split(",") if value]
                scores = [int(value) for value in fields["scores"].strip(",").split(",") if value]
                current_name = fields.get("current", "none")
                current = -1 if current_name == "none" else ACTIVITIES.index(current_name)
                rule_name = fields.get("rule", "none")
                if rule_name not in ACTIVITIES:
                    continue
                rule_choice = ACTIVITIES.index(rule_name)
                snapshot = {"inputs": inputs, "base_scores": scores,
                            "eligible": int(fields["eligible"]), "current": current,
                            "switch_margin": int(fields.get("switch_margin", "0")),
                            "rule_choice": rule_choice}
                if args.teacher == "baseline":
                    teacher = rule_choice
                    teacher_source = "rule_baseline"
                else:
                    if args.teacher == "preference" and (
                            fields.get("mode") != "active" or
                            fields.get("committed") != "1"):
                        continue
                    label = fields.get("proposed", "none") if args.teacher == "proposal" \
                        else fields.get("selected", "none")
                    if label not in ACTIVITIES:
                        continue
                    teacher = ACTIVITIES.index(label)
                    if not snapshot["eligible"] & (1 << teacher):
                        continue
                    teacher_source = "neural_proposal" if args.teacher == "proposal" \
                        else "neural_preference"
                guid = fields.get("guid", "")
                agent_id = hashlib.sha256((args.scenario + "\0" + guid).encode()).hexdigest()[:24]
                print(json.dumps({"schema": 2, "model_schema": "fvn1",
                                  "scenario": args.scenario, "scenario_family": family,
                                  "mode": fields.get("mode", "unknown"),
                                  "model_ids": {"activity": int(fields.get("activity_model_id", "0")),
                                                "job": 0},
                                  "activity_preference": fields.get("selected", "none"),
                                  "neural_proposal": fields.get("proposed", "none"),
                                  "teacher_source": teacher_source,
                                  "tree": fields.get("tree", "unknown"),
                                  "agent_id": agent_id, "snapshot": snapshot,
                                  "teacher_goal": teacher}))
                count += 1
                if count >= args.limit:
                    break
        if count == 0:
            if matched_traces:
                raise SystemExit("matching FVN1 traces had no eligible labels for teacher " +
                                 repr(args.teacher))
            raise SystemExit("no FVN1 activity decision traces matched the selected filters")
    else:
        jobs = base.integer(args.jobs, 1, 512, "job count")
        inputs = [0] * base.INPUTS
        inputs[2] = base.integer(args.fatigue_units, 0, base.SCALE, "fatigue units")
        inputs[6] = base.SCALE
        inputs[7] = jobs * base.SCALE // 512
        inputs[10] = base.integer(args.activity_elapsed_units, 0, base.SCALE,
                                  "activity elapsed units")
        scores = [0] * base.OUTPUTS
        leaves = {
            "villager": ("rest", "work", "deliver", "eat", "sleep", "social"),
            "earth_citizen": ("sleep", "eat", "social", "work", "rest", "deliver"),
            "farmer": ("work", "rest", "deliver", "eat", "sleep", "social"),
            "lumberjack": ("work", "deliver", "rest", "sleep", "eat", "social"),
            "guard": ("rest", "work", "deliver", "sleep", "eat", "social"),
            "builder": ("work", "deliver", "rest", "eat", "sleep", "social"),
            "miner": ("rest", "work", "deliver", "sleep", "social", "eat"),
            "gatherer": ("rest", "deliver", "work", "eat", "sleep", "social"),
        }[args.tree]
        priority_bias = {
            activity: (len(leaves) - index - 1) * (base.SCALE // 100)
            for index, activity in enumerate(leaves)
        }
        rest_base = int(base.SCALE * 0.55)
        work_base = int(base.SCALE * (0.65 if args.tree == "earth_citizen" else 0.6))
        scores[0] = rest_base + priority_bias["rest"]
        scores[1] = work_base + priority_bias["work"]
        fatigue_units = inputs[2]
        rest_threshold_units = 3277 if args.tree == "earth_citizen" else 3072
        eligible = 1 if fatigue_units >= rest_threshold_units else 3
        if args.tree == "earth_citizen" and args.eat_available:
            eligible |= 1 << ACTIVITIES.index("eat")
            scores[ACTIVITIES.index("eat")] = work_base + priority_bias["eat"]
        if args.tree == "earth_citizen" and args.sleep_available and \
                fatigue_units >= rest_threshold_units:
            eligible |= 1 << ACTIVITIES.index("sleep")
            scores[ACTIVITIES.index("sleep")] = rest_base + priority_bias["sleep"]
        if args.tree == "earth_citizen" and args.social_available and eligible & (1 << 1):
            eligible &= ~(1 << 0)
            eligible |= 1 << ACTIVITIES.index("social")
            scores[ACTIVITIES.index("social")] = work_base + priority_bias["social"]
        current = -1 if args.current == "none" else ACTIVITIES.index(args.current)
        if current >= 0 and eligible & (1 << current):
            inputs[11] = base.SCALE
        print(json.dumps({"inputs": inputs, "base_scores": scores,
                          "eligible": eligible, "current": current,
                          "switch_margin": base.SCALE // 32,
                          "tree": args.tree}))


if __name__ == "__main__":
    main()
