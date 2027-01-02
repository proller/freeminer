#!/usr/bin/env python3
"""Train and quantize optional fixed-width mob brains from JSONL traces.

Training uses teacher labels from util/fm_mob_brain_tool.py's dataset command.
Whole scenario IDs are assigned explicitly to training or validation to prevent
splitting adjacent observations from one scenario across both sets.
"""
import argparse
import hashlib
import json
import math
import os
import platform
import random
import struct
import tempfile
from pathlib import Path

import fm_mob_brain_tool as brain

TRAINER_SCHEMA = 5
NPC_ROLE_TREES = {"villager", "farmer", "lumberjack", "guard", "builder", "miner",
		"gatherer"}


def write_atomic(path, data, binary=False):
	"""Replace one artifact only after its complete contents are written."""
	path.parent.mkdir(parents=True, exist_ok=True)
	mode = "wb" if binary else "w"
	kwargs = {} if binary else {"encoding": "utf-8", "newline": "\n"}
	temporary_path = None
	try:
		with tempfile.NamedTemporaryFile(mode, dir=path.parent, prefix=path.name + ".",
				delete=False, **kwargs) as temporary:
			temporary_path = Path(temporary.name)
			temporary.write(data)
			temporary.flush()
			os.fsync(temporary.fileno())
		temporary_path.replace(path)
	finally:
		if temporary_path is not None:
			temporary_path.unlink(missing_ok=True)


def load_records(path, train_scenarios, validation_scenarios, schema, outputs,
		parameter_count, tree_filter=None):
	if train_scenarios & validation_scenarios:
		raise ValueError("training and validation scenarios must be disjoint")
	assigned = train_scenarios | validation_scenarios
	sets = {"train": [], "validation": []}
	seen = set()
	families = {"train": set(), "validation": set()}
	model_pairs = {"train": set(), "validation": set()}
	teacher_sources = {"train": set(), "validation": set()}
	all_teacher_sources = set()
	scenario_families = {}
	with path.open() as source:
		for line_number, line in enumerate(source, 1):
			if not line.strip():
				continue
			record = json.loads(line)
			if not isinstance(record, dict) or record.get("schema") != 2:
				raise ValueError(f"line {line_number}: unsupported dataset schema")
			if record.get("model_schema", "fmb1") != schema:
				raise ValueError(f"line {line_number}: dataset model schema mismatch")
			scenario = record.get("scenario")
			if not isinstance(scenario, str) or not scenario or len(scenario) > 128:
				raise ValueError(f"line {line_number}: invalid scenario")
			family = record.get("scenario_family")
			if not isinstance(family, str) or not family or len(family) > 128:
				raise ValueError(f"line {line_number}: invalid scenario family")
			if scenario not in assigned:
				raise ValueError(f"line {line_number}: unassigned scenario {scenario!r}")
			tree = record.get("tree", "unknown")
			if not isinstance(tree, str) or not tree or len(tree) > 64:
				raise ValueError(f"line {line_number}: invalid tree profile")
			if tree_filter == "npc":
				if tree not in NPC_ROLE_TREES:
					continue
			elif tree_filter is not None and tree != tree_filter:
				continue
			previous_family = scenario_families.setdefault(scenario, family)
			if previous_family != family:
				raise ValueError(f"line {line_number}: scenario has conflicting families")
			seen.add(scenario)
			snapshot = record.get("snapshot")
			model_ids = record.get("model_ids", {})
			if not isinstance(model_ids, dict):
				raise ValueError(f"line {line_number}: invalid model IDs")
			activity_model_id = brain.integer(model_ids.get("activity", 0), 0,
					0xFFFFFFFF, "activity model ID")
			job_model_id = brain.integer(model_ids.get("job", 0), 0,
					0xFFFFFFFF, "job model ID")
			teacher = brain.integer(record.get("teacher_goal"), 0,
					outputs - 1, "teacher goal")
			teacher_source = record.get("teacher_source", "rule_baseline")
			if teacher_source not in ("rule_baseline", "neural_proposal", "neural_preference"):
				raise ValueError(f"line {line_number}: invalid teacher source")
			all_teacher_sources.add(teacher_source)
			baseline = brain.select([0] * parameter_count, snapshot)["selected"]
			if schema == "fvn1" and teacher_source == "rule_baseline":
				baseline = brain.integer(snapshot.get("rule_choice"), 0,
						outputs - 1, "FVN1 rule choice")
			if teacher_source == "rule_baseline" and baseline != teacher:
				raise ValueError(f"line {line_number}: teacher label differs from rule baseline")
			if not snapshot["eligible"] & (1 << teacher):
				raise ValueError(f"line {line_number}: teacher goal is masked")
			key = "train" if scenario in train_scenarios else "validation"
			families[key].add(family)
			model_pairs[key].add((tree, activity_model_id, job_model_id))
			teacher_sources[key].add(teacher_source)
			sets[key].append({"scenario": scenario, "tree": tree, "snapshot": snapshot,
				"teacher_goal": teacher, "teacher_source": teacher_source})
	if families["train"] & families["validation"]:
		raise ValueError("training and validation scenario families must be disjoint")
	if not sets["train"] or not sets["validation"]:
		if tree_filter is not None:
			missing_split = "training" if not sets["train"] else "validation"
			raise ValueError(
				f"tree profile {tree_filter!r} has no {missing_split} examples")
		raise ValueError("dataset must contain training and validation examples")
	if len(all_teacher_sources) != 1:
		raise ValueError("dataset must use exactly one teacher source")
	missing = assigned - seen
	if missing and tree_filter is None:
		raise ValueError("dataset has no examples for assigned scenarios: " +
			", ".join(sorted(missing)))
	sets["train_families"] = sorted(families["train"])
	sets["validation_families"] = sorted(families["validation"])
	sets["tree_counts"] = {}
	sets["tree_model_pairs"] = {}
	sets["teacher_sources"] = {}
	for key in ("train", "validation"):
		counts = {}
		for record in sets[key]:
			counts[record["tree"]] = counts.get(record["tree"], 0) + 1
		sets["tree_counts"][key] = dict(sorted(counts.items()))
		sets["tree_model_pairs"][key] = [
			{"tree": tree, "activity_model_id": activity_id, "job_model_id": job_id}
			for tree, activity_id, job_id in sorted(model_pairs[key])]
		sets["teacher_sources"][key] = sorted(teacher_sources[key])
	return sets


def quantize(value):
	scaled = float(value) * brain.SCALE
	rounded = math.floor(scaled + 0.5) if scaled >= 0 else math.ceil(scaled - 0.5)
	return max(-8192, min(8192, rounded))


def flatten_model(module, outputs):
	values = []
	for parameter in (module.hidden.weight, module.hidden.bias,
			module.output.weight, module.output.bias):
		values.extend(quantize(value) for value in parameter.detach().cpu().reshape(-1).tolist())
	if len(values) != brain.INPUTS * brain.HIDDEN + brain.HIDDEN + brain.HIDDEN * outputs + outputs:
		raise ValueError("trained model has an unexpected parameter layout")
	return values


def exact_accuracy(parameters, records):
	correct = 0
	for record in records:
		selected = brain.select(parameters, record["snapshot"])["selected"]
		correct += selected == record["teacher_goal"]
	return correct, len(records)


def train_numpy(records, outputs, args):
	"""Train the fixed-size residual scorer with deterministic NumPy/Adam."""
	try:
		import numpy as np
	except ImportError as error:
		raise SystemExit("training requires NumPy or --backend torch") from error

	rng = np.random.default_rng(args.seed)
	train_records = records["train"]
	validation_records = records["validation"]
	def arrays(items):
		inputs = np.asarray([[v / brain.SCALE for v in r["snapshot"]["inputs"]]
				for r in items], dtype=np.float64)
		base = np.asarray([[v / brain.SCALE for v in r["snapshot"]["base_scores"]]
				for r in items], dtype=np.float64)
		masks = np.asarray([[bool(r["snapshot"]["eligible"] & (1 << i))
				for i in range(outputs)] for r in items], dtype=bool)
		current = np.asarray([r["snapshot"].get("current", -1) for r in items],
				dtype=np.int64)
		margins = np.asarray([r["snapshot"].get("switch_margin", 0) / brain.SCALE
				for r in items], dtype=np.float64)
		teachers = np.asarray([r["teacher_goal"] for r in items], dtype=np.int64)
		return inputs, base, masks, current, margins, teachers

	train = arrays(train_records)
	validation = arrays(validation_records)
	limit1 = 1.0 / math.sqrt(brain.INPUTS)
	limit2 = 1.0 / math.sqrt(brain.HIDDEN)
	state = {
		"w1": rng.uniform(-limit1, limit1, (brain.HIDDEN, brain.INPUTS)),
		"b1": rng.uniform(-limit1, limit1, brain.HIDDEN),
		"w2": rng.uniform(-limit2, limit2, (outputs, brain.HIDDEN)),
		"b2": rng.uniform(-limit2, limit2, outputs),
	}
	moments = {k: np.zeros_like(v) for k, v in state.items()}
	variances = {k: np.zeros_like(v) for k, v in state.items()}
	best_state = None
	best_loss = float("inf")
	best_correct = -1
	epsilon = 1.0 / brain.SCALE
	goal_ids = np.arange(outputs)[None, :]
	for epoch in range(1, args.epochs + 1):
		x, base, mask, current, margin, teacher = train
		z1 = x @ state["w1"].T + state["b1"]
		hidden = np.clip(z1, 0.0, 4.0)
		raw = hidden @ state["w2"].T + state["b2"]
		residual = np.clip(raw, -1.0, 1.0)
		scores = base + (409.0 / brain.SCALE) * residual
		rows = np.arange(len(teacher))
		teacher_score = scores[rows, teacher]
		valid_current = ((current >= 0) & (current < outputs) &
				mask[rows, np.clip(current, 0, outputs - 1)])
		is_current = valid_current & (teacher == current)
		rivals = mask & (goal_ids != teacher[:, None])
		other = rivals & ~((goal_ids == current[:, None]) & valid_current[:, None])
		other_scores = np.where(other, scores, -10000.0)
		other_index = np.argmax(other_scores, axis=1)
		other_best = other_scores[rows, other_index]
		ordinary_active = (~is_current) & (other_best - teacher_score + epsilon > 0)
		challenger = np.where(rivals, scores, -10000.0)
		challenger_index = np.argmax(challenger, axis=1)
		challenger_best = challenger[rows, challenger_index]
		stay_active = is_current & (challenger_best - teacher_score - margin + epsilon > 0)
		current_index = np.clip(current, 0, outputs - 1)
		current_score = scores[rows, current_index]
		switch_active = valid_current & (~is_current) & (
				current_score + margin - teacher_score + epsilon > 0)
		gradient_scores = np.zeros_like(scores)
		ordinary_rows = np.flatnonzero(ordinary_active)
		gradient_scores[ordinary_rows, other_index[ordinary_rows]] += 1.0
		gradient_scores[ordinary_rows, teacher[ordinary_rows]] -= 1.0
		stay_rows = np.flatnonzero(stay_active)
		gradient_scores[stay_rows, challenger_index[stay_rows]] += 1.0
		gradient_scores[stay_rows, teacher[stay_rows]] -= 1.0
		switch_rows = np.flatnonzero(switch_active)
		gradient_scores[switch_rows, current_index[switch_rows]] += 1.0
		gradient_scores[switch_rows, teacher[switch_rows]] -= 1.0
		gradient_scores /= max(1, len(teacher))
		gradient_residual = gradient_scores * (409.0 / brain.SCALE)
		gradient_residual += 0.002 * residual / (len(teacher) * outputs)
		gradient_raw = gradient_residual * ((raw >= -1.0) & (raw <= 1.0))
		gradient_w2 = gradient_raw.T @ hidden
		gradient_b2 = gradient_raw.sum(axis=0)
		gradient_hidden = gradient_raw @ state["w2"]
		gradient_z1 = gradient_hidden * ((z1 > 0.0) & (z1 <= 4.0))
		gradients = {
			"w1": gradient_z1.T @ x,
			"b1": gradient_z1.sum(axis=0),
			"w2": gradient_w2,
			"b2": gradient_b2,
		}
		for key, gradient in gradients.items():
			moments[key] = 0.9 * moments[key] + 0.1 * gradient
			variances[key] = 0.999 * variances[key] + 0.001 * gradient * gradient
			mhat = moments[key] / (1.0 - 0.9 ** epoch)
			vhat = variances[key] / (1.0 - 0.999 ** epoch)
			state[key] -= args.learning_rate * mhat / (np.sqrt(vhat) + 1e-8)

		vx, vb, vm, vc, vmargin, vt = validation
		vz1 = vx @ state["w1"].T + state["b1"]
		vh = np.clip(vz1, 0.0, 4.0)
		vraw = vh @ state["w2"].T + state["b2"]
		vresidual = np.clip(vraw, -1.0, 1.0)
		vscores = vb + (409.0 / brain.SCALE) * vresidual
		vrows = np.arange(len(vt))
		vteacher_score = vscores[vrows, vt]
		vcurrent_valid = ((vc >= 0) & (vc < outputs) &
				vm[vrows, np.clip(vc, 0, outputs - 1)])
		vis_current = vcurrent_valid & (vt == vc)
		vrivals = vm & (goal_ids != vt[:, None])
		vother = vrivals & ~((goal_ids == vc[:, None]) & vcurrent_valid[:, None])
		vother_best = np.max(np.where(vother, vscores, -10000.0), axis=1)
		vordinary = np.where(vis_current, 0.0,
				np.maximum(vother_best - vteacher_score + epsilon, 0.0))
		vchallenger = np.max(np.where(vrivals, vscores, -10000.0), axis=1)
		vcurrent_score = vscores[vrows, np.clip(vc, 0, outputs - 1)]
		vstay = np.maximum(vchallenger - vteacher_score - vmargin + epsilon, 0.0)
		vswitch = np.maximum(vcurrent_score + vmargin - vteacher_score + epsilon, 0.0)
		vcurrent_loss = np.where(vis_current, vstay,
				np.where(vcurrent_valid, vswitch, 0.0))
		value = float(np.mean(vordinary + vcurrent_loss) +
				0.001 * np.mean(vresidual * vresidual))
		parameters = []
		for key in ("w1", "b1", "w2", "b2"):
			parameters.extend(quantize(v) for v in state[key].reshape(-1))
		correct, _ = exact_accuracy(parameters, validation_records)
		if correct > best_correct or (correct == best_correct and value < best_loss):
			best_state = {key: value.copy() for key, value in state.items()}
			best_loss = value
			best_correct = correct
	if best_state is None:
		raise SystemExit("training produced no checkpoint")
	parameters = []
	for key in ("w1", "b1", "w2", "b2"):
		parameters.extend(quantize(v) for v in best_state[key].reshape(-1))
	return parameters, best_loss, best_correct, np.__version__


def main():
	parser = argparse.ArgumentParser(description=__doc__)
	parser.add_argument("dataset", type=Path)
	parser.add_argument("output", type=Path,
			help="destination FMB1, FMB2, FMB3, FVN1, or FVN2 binary model")
	parser.add_argument("--schema", choices=("fmb1", "fmb2", "fmb3", "fvn1", "fvn2"), default="fmb1")
	parser.add_argument("--train-scenario", action="append", required=True)
	parser.add_argument("--validation-scenario", action="append", required=True)
	parser.add_argument("--tree", help="train only this recorded behavior-tree profile")
	parser.add_argument("--seed", type=int, required=True)
	parser.add_argument("--epochs", type=int, default=100)
	parser.add_argument("--learning-rate", type=float, default=0.001)
	parser.add_argument("--backend", choices=("numpy", "torch"), default="numpy",
			help="training implementation (NumPy is the default; PyTorch is optional)")
	parser.add_argument("--torch-version",
			help="exact installed PyTorch version to pin this run")
	args = parser.parse_args()
	dataset_path = args.dataset.resolve()
	artifact_paths = [args.output] + [Path(str(args.output) + suffix) for suffix in
		(".json", ".manifest.json", ".fixtures.json", ".tree")]
	if dataset_path in {path.resolve() for path in artifact_paths}:
		parser.error("dataset path must differ from every model artifact path")
	if args.seed < 0 or args.seed > 0xFFFFFFFF or not 1 <= args.epochs <= 10000 or \
			not math.isfinite(args.learning_rate) or not 1e-6 <= args.learning_rate <= 1.0:
		parser.error("seed, epochs, or learning rate is outside the supported range")
	if args.tree is not None and (
			not args.tree or len(args.tree) > 64 or not args.tree.isascii() or
			any(not (character.isalnum() or character in "_-") for character in args.tree)):
		parser.error("tree profile must contain 1 to 64 ASCII letters, digits, '_' or '-'")
	if args.tree == "npc" and args.schema not in ("fvn1", "fvn2"):
		parser.error("the shared npc tree profile is only valid for FVN1 or FVN2 models")
	if args.backend == "torch" and not args.torch_version:
		parser.error("--torch-version is required with --backend torch")
	if args.backend == "numpy" and args.torch_version:
		parser.error("--torch-version can only be used with --backend torch")

	train_scenarios = set(args.train_scenario)
	validation_scenarios = set(args.validation_scenario)
	if any(not value or len(value) > 128 for value in train_scenarios | validation_scenarios):
		parser.error("scenario IDs must contain 1 to 128 characters")
	outputs = (brain.OUTPUTS if args.schema in ("fmb1", "fvn1") else
			brain.FMB2_OUTPUTS if args.schema == "fmb2" else
			brain.FMB3_OUTPUTS if args.schema == "fmb3" else brain.FVN2_OUTPUTS)
	parameter_count = (brain.PARAMETERS if args.schema in ("fmb1", "fvn1") else
			brain.FMB2_PARAMETERS if args.schema == "fmb2" else
			brain.FMB3_PARAMETERS if args.schema == "fmb3" else brain.FVN2_PARAMETERS)
	records = load_records(args.dataset, train_scenarios, validation_scenarios,
			args.schema, outputs, parameter_count, args.tree)
	if args.backend == "numpy":
		parameters, best_loss, best_quantized_correct, backend_version = train_numpy(
			records, outputs, args)
		torch_version = None
	else:
		try:
			import torch
			from torch import nn
			from torch.nn import functional as functional
		except ImportError as error:
			raise SystemExit("training requires optional PyTorch; see the neural training guide") from error
		if torch.__version__ != args.torch_version:
			raise SystemExit(f"PyTorch version mismatch: expected {args.torch_version}, found {torch.__version__}")

		random.seed(args.seed)
		torch.manual_seed(args.seed)
		torch.set_num_threads(1)
		torch.use_deterministic_algorithms(True)

		class BrainNetwork(nn.Module):
			def __init__(self):
				super().__init__()
				self.hidden = nn.Linear(brain.INPUTS, brain.HIDDEN)
				self.output = nn.Linear(brain.HIDDEN, outputs)

			def forward(self, inputs):
				hidden = functional.relu(self.hidden(inputs)).clamp(max=4.0)
				return self.output(hidden).clamp(-1.0, 1.0)

		def tensors(items):
			inputs, base, masks, current, margins, teachers = [], [], [], [], [], []
			for record in items:
				snapshot = record["snapshot"]
				inputs.append([value / brain.SCALE for value in snapshot["inputs"]])
				base.append([value / brain.SCALE for value in snapshot["base_scores"]])
				masks.append([bool(snapshot["eligible"] & (1 << i)) for i in range(outputs)])
				current.append(snapshot.get("current", -1))
				margins.append(snapshot.get("switch_margin", 0) / brain.SCALE)
				teachers.append(record["teacher_goal"])
			return (torch.tensor(inputs, dtype=torch.float32), torch.tensor(base, dtype=torch.float32),
				torch.tensor(masks, dtype=torch.bool), torch.tensor(current, dtype=torch.long),
				torch.tensor(margins, dtype=torch.float32), torch.tensor(teachers, dtype=torch.long))

		train = tensors(records["train"])
		validation = tensors(records["validation"])
		model = BrainNetwork()
		optimizer = torch.optim.Adam(model.parameters(), lr=args.learning_rate)
		best_state = None
		best_loss = float("inf")
		best_quantized_correct = -1
		for _ in range(args.epochs):
			model.train()
			optimizer.zero_grad(set_to_none=True)
			residuals = model(train[0])
			scores = (train[1] + (409 / brain.SCALE) * residuals).masked_fill(~train[2], -10000.0)
			teacher_scores = scores.gather(1, train[5].unsqueeze(1)).squeeze(1)
			rivals = scores.masked_fill(~train[2], -10000.0).scatter(
				1, train[5].unsqueeze(1), -10000.0)
			# A current-goal teacher needs every challenger to stay below its
			# switch threshold. A different teacher must beat the current goal by
			# that margin, and beat every other eligible goal outright.
			epsilon = 1.0 / brain.SCALE
			goal_ids = torch.arange(outputs).unsqueeze(0)
			current_ids = train[3].clamp(0, outputs - 1).unsqueeze(1)
			teacher_ids = train[5].unsqueeze(1)
			valid_current = ((train[3] >= 0) & (train[3] < outputs) &
				train[2].gather(1, current_ids).squeeze(1))
			is_current = valid_current & (train[5] == train[3])
			other_mask = train[2] & (goal_ids != teacher_ids) & ~(
				(goal_ids == current_ids) & valid_current.unsqueeze(1))
			other_best = scores.masked_fill(~other_mask, -10000.0).max(dim=1).values
			ordinary_loss = torch.where(is_current, torch.zeros_like(teacher_scores),
				torch.relu(other_best - teacher_scores + epsilon))
			current_scores = scores.gather(1, current_ids).squeeze(1)
			challenger_best = rivals.max(dim=1).values
			stay_loss = torch.relu(challenger_best - teacher_scores - train[4] + epsilon)
			switch_loss = torch.relu(current_scores + train[4] - teacher_scores + epsilon)
			current_loss = torch.where(is_current, stay_loss,
				torch.where(valid_current, switch_loss, torch.zeros_like(teacher_scores)))
			hinge = ordinary_loss + current_loss
			loss = hinge.mean() + 0.001 * residuals.square().mean()
			loss.backward()
			optimizer.step()

			model.eval()
			with torch.no_grad():
				residuals = model(validation[0])
				scores = (validation[1] + (409 / brain.SCALE) * residuals).masked_fill(~validation[2], -10000.0)
				teacher_scores = scores.gather(1, validation[5].unsqueeze(1)).squeeze(1)
				rivals = scores.masked_fill(~validation[2], -10000.0).scatter(
					1, validation[5].unsqueeze(1), -10000.0)
				goal_ids = torch.arange(outputs).unsqueeze(0)
				current_ids = validation[3].clamp(0, outputs - 1).unsqueeze(1)
				teacher_ids = validation[5].unsqueeze(1)
				valid_current = ((validation[3] >= 0) & (validation[3] < outputs) &
					validation[2].gather(1, current_ids).squeeze(1))
				is_current = valid_current & (validation[5] == validation[3])
				other_mask = validation[2] & (goal_ids != teacher_ids) & ~(
					(goal_ids == current_ids) & valid_current.unsqueeze(1))
				other_best = scores.masked_fill(~other_mask, -10000.0).max(dim=1).values
				ordinary_loss = torch.where(is_current, torch.zeros_like(teacher_scores),
					torch.relu(other_best - teacher_scores + epsilon))
				current_scores = scores.gather(1, current_ids).squeeze(1)
				challenger_best = rivals.max(dim=1).values
				stay_loss = torch.relu(challenger_best - teacher_scores - validation[4] + epsilon)
				switch_loss = torch.relu(current_scores + validation[4] - teacher_scores + epsilon)
				current_loss = torch.where(is_current, stay_loss,
					torch.where(valid_current, switch_loss, torch.zeros_like(teacher_scores)))
				validation_loss = (ordinary_loss + current_loss).mean()
				validation_loss += 0.001 * residuals.square().mean()
				value = float(validation_loss.item())
			quantized_correct, _ = exact_accuracy(flatten_model(model, outputs), records["validation"])
			if quantized_correct > best_quantized_correct or (
					quantized_correct == best_quantized_correct and value < best_loss):
				best_quantized_correct = quantized_correct
				best_loss = value
				best_state = {key: value.detach().clone() for key, value in model.state_dict().items()}
		if best_state is None:
			raise SystemExit("training produced no checkpoint")
		model.load_state_dict(best_state)
		parameters = flatten_model(model, outputs)
		backend_version = torch.__version__
		torch_version = torch.__version__
	parameter_bytes = struct.pack(f">{len(parameters)}h", *parameters)
	model_identity = (parameter_bytes if args.schema == "fmb1" else
			args.schema.encode("ascii") + b"\0" + parameter_bytes)
	model_id = int.from_bytes(hashlib.sha256(model_identity).digest()[:4], "big")
	model_json = {"id": model_id, "parameters": parameters}
	if args.tree is not None:
		model_json["tree"] = args.tree
	if args.schema != "fmb1":
		model_json["schema"] = args.schema
	model_bytes = brain.encode(model_json)
	args.output.parent.mkdir(parents=True, exist_ok=True)
	json_path = Path(str(args.output) + ".json")
	tree_path = Path(str(args.output) + ".tree")
	correct, total = exact_accuracy(parameters, records["validation"])
	dataset_hash = hashlib.sha256(args.dataset.read_bytes()).hexdigest()
	tool_path = Path(__file__).with_name("fm_mob_brain_tool.py")
	manifest = {
		"schema": TRAINER_SCHEMA, "model_schema": args.schema, "model_id": model_id,
		"model_sha256": hashlib.sha256(model_bytes).hexdigest(),
		"tree": args.tree,
		"tree_sidecar_sha256": (hashlib.sha256((args.tree + "\n").encode("ascii")).hexdigest()
				if args.tree is not None else None),
		"parameters_sha256": "",
		"fixtures_sha256": "",
		"dataset_sha256": dataset_hash, "python": platform.python_version(),
		"backend": args.backend, "backend_version": backend_version,
		"torch": torch_version, "seed": args.seed, "epochs": args.epochs,
		"trainer_schema": TRAINER_SCHEMA,
		"trainer_sha256": hashlib.sha256(Path(__file__).read_bytes()).hexdigest(),
		"exporter_sha256": hashlib.sha256(tool_path.read_bytes()).hexdigest(),
		"learning_rate": args.learning_rate,
		"train_scenarios": sorted(train_scenarios),
		"validation_scenarios": sorted(validation_scenarios),
		"train_scenario_families": records["train_families"],
		"validation_scenario_families": records["validation_families"],
		"train_examples": len(records["train"]),
		"validation_examples": total, "validation_hinge_loss": best_loss,
		"tree_counts": records["tree_counts"],
		"tree_model_pairs": records["tree_model_pairs"],
		"tree_filter": args.tree,
		"teacher_sources": records["teacher_sources"],
		"teacher_source": records["teacher_sources"]["train"][0],
		"quantized_teacher_agreement": correct / total,
		"quantized_teacher_agreement_count": correct,
	}
	fixtures = []
	for record in records["validation"][:100]:
		snapshot = record["snapshot"]
		fixtures.append({"snapshot": snapshot, "teacher_goal": record["teacher_goal"],
			"expected": brain.select(parameters, snapshot)})
	fixtures_text = json.dumps(fixtures, indent=2) + "\n"
	parameters_text = json.dumps(model_json, separators=(",", ":")) + "\n"
	manifest["parameters_sha256"] = hashlib.sha256(parameters_text.encode()).hexdigest()
	manifest["fixtures_sha256"] = hashlib.sha256(fixtures_text.encode()).hexdigest()
	manifest_text = json.dumps(manifest, indent=2) + "\n"
	# Install the manifest last. Its hashes identify the complete artifact set.
	write_atomic(json_path, parameters_text)
	write_atomic(Path(str(args.output) + ".fixtures.json"), fixtures_text)
	write_atomic(args.output, model_bytes, binary=True)
	if args.tree is not None:
		write_atomic(tree_path, args.tree + "\n")
	else:
		tree_path.unlink(missing_ok=True)
	write_atomic(Path(str(args.output) + ".manifest.json"), manifest_text)
	print(json.dumps(manifest, sort_keys=True))


if __name__ == "__main__":
	main()
