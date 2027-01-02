// Freeminer
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <istream>
#include <string>
#include "util/serialize.h"

// Fixed-point inference for the first mob goal schema. The caller owns input
// normalization and masks ineligible goals before selecting an action.
namespace fm_mob_brain
{
constexpr std::int64_t SCALE = 4096;
constexpr std::size_t INPUTS = 12, HIDDEN = 16, OUTPUTS = 6;
constexpr std::size_t FMB2_OUTPUTS = 7;
constexpr std::size_t FMB3_OUTPUTS = 8;
constexpr std::size_t FIRST_MUTABLE_GOAL = 1;
template <std::size_t OUTPUT_COUNT>
constexpr std::size_t parameter_count =
		INPUTS * HIDDEN + HIDDEN + HIDDEN * OUTPUT_COUNT + OUTPUT_COUNT;
template <std::size_t OUTPUT_COUNT>
using ParametersFor = std::array<std::int16_t, parameter_count<OUTPUT_COUNT>>;
template <std::size_t OUTPUT_COUNT>
using OutputsFor = std::array<std::int16_t, OUTPUT_COUNT>;
template <std::size_t OUTPUT_COUNT>
inline bool validNetwork(const ParametersFor<OUTPUT_COUNT> &parameters);
template <std::size_t OUTPUT_COUNT>
struct SnapshotFor
{
	std::array<std::int16_t, INPUTS> inputs{};
	std::array<std::int16_t, OUTPUT_COUNT> base_scores{};
	std::uint32_t eligible = 0;
};
constexpr std::size_t PARAMETERS = INPUTS * HIDDEN + HIDDEN + HIDDEN * OUTPUTS + OUTPUTS;
using Parameters = std::array<std::int16_t, PARAMETERS>;
using Inputs = std::array<std::int16_t, INPUTS>;
using Outputs = std::array<std::int16_t, OUTPUTS>;
enum class Feature : std::uint8_t
{
	Health,
	Satiety,
	ThermalStress,
	Hazard,
	ThreatPresent,
	ThreatProximity,
	FoodPresent,
	FoodProximity,
	HomeDistance,
	PathFailure,
	GoalElapsed,
	GoalEligible
};
constexpr std::size_t THERMAL_STRESS_INPUT =
		static_cast<std::size_t>(Feature::ThermalStress);
enum class Goal : std::uint8_t
{
	Idle,
	Wander,
	Forage,
	ReturnHome,
	SeekShelter,
	Regroup
};
// FMB2 is a separate wildlife action schema. FMB1 and FVN1 retain their
// original six-output Goal/Activity IDs and serialized layouts.
enum class GoalV2 : std::uint8_t
{
	Idle,
	Wander,
	Forage,
	ReturnHome,
	SeekShelter,
	Regroup,
	Hunt
};
static_assert(static_cast<std::size_t>(GoalV2::Hunt) + 1 == FMB2_OUTPUTS);
enum class GoalV3 : std::uint8_t
{
	Idle,
	Wander,
	Forage,
	ReturnHome,
	SeekShelter,
	Regroup,
	Hunt,
	Follow
};
static_assert(static_cast<std::size_t>(GoalV3::Follow) + 1 == FMB3_OUTPUTS);
struct Snapshot
{
	Inputs inputs{};
	std::array<std::int16_t, OUTPUTS> base_scores{};
	std::uint8_t eligible = 0;
};
constexpr std::size_t HEADER_SIZE = 24;
constexpr std::size_t MODEL_SIZE = HEADER_SIZE + PARAMETERS * 2;
constexpr std::size_t INHERITED_HEADER_SIZE = 28;
constexpr std::size_t INHERITED_MODEL_SIZE = INHERITED_HEADER_SIZE + PARAMETERS * 4;
constexpr std::size_t FMB2_PARAMETERS = parameter_count<FMB2_OUTPUTS>;
constexpr std::size_t FMB2_MODEL_SIZE = HEADER_SIZE + FMB2_PARAMETERS * 2;
constexpr std::size_t FMB2_INHERITED_MODEL_SIZE =
		INHERITED_HEADER_SIZE + FMB2_PARAMETERS * 4;
constexpr std::size_t FMB3_PARAMETERS = parameter_count<FMB3_OUTPUTS>;
constexpr std::size_t FMB3_MODEL_SIZE = HEADER_SIZE + FMB3_PARAMETERS * 2;
struct Model
{
	std::uint32_t id = 0;
	Parameters parameters{};
	std::uint32_t founder_id = 0;
	Parameters founder_parameters{};
	bool has_founder = false;
};

struct ModelV2
{
	std::uint32_t id = 0;
	ParametersFor<FMB2_OUTPUTS> parameters{};
	std::uint32_t founder_id = 0;
	ParametersFor<FMB2_OUTPUTS> founder_parameters{};
	bool has_founder = false;
};

struct ModelV3
{
	std::uint32_t id = 0;
	ParametersFor<FMB3_OUTPUTS> parameters{};
};

inline bool encodeV3(const ModelV3 &model, std::string &data)
{
	if (!validNetwork<FMB3_OUTPUTS>(model.parameters))
		return false;
	data.assign(FMB3_MODEL_SIZE, '\0');
	auto *bytes = reinterpret_cast<u8 *>(data.data());
	bytes[0] = 'F';
	bytes[1] = 'M';
	bytes[2] = 'B';
	bytes[3] = '3';
	writeU16(bytes + 4, 3);
	writeU16(bytes + 6, 1);
	writeU16(bytes + 8, 3);
	writeU16(bytes + 10, INPUTS);
	writeU16(bytes + 12, HIDDEN);
	writeU16(bytes + 14, FMB3_OUTPUTS);
	writeU32(bytes + 16, SCALE);
	writeU32(bytes + 20, model.id);
	for (std::size_t i = 0; i < FMB3_PARAMETERS; ++i)
		writeS16(bytes + HEADER_SIZE + i * 2, model.parameters[i]);
	return true;
}

inline bool decodeV3(const std::string &data, ModelV3 &model)
{
	if (data.size() != FMB3_MODEL_SIZE)
		return false;
	const auto *bytes = reinterpret_cast<const u8 *>(data.data());
	if (data.compare(0, 4, "FMB3") != 0 || readU16(bytes + 4) != 3 ||
			readU16(bytes + 6) != 1 || readU16(bytes + 8) != 3 ||
			readU16(bytes + 10) != INPUTS || readU16(bytes + 12) != HIDDEN ||
			readU16(bytes + 14) != FMB3_OUTPUTS || readU32(bytes + 16) != SCALE)
		return false;
	ModelV3 candidate;
	candidate.id = readU32(bytes + 20);
	for (std::size_t i = 0; i < FMB3_PARAMETERS; ++i)
		candidate.parameters[i] = readS16(bytes + HEADER_SIZE + i * 2);
	if (!validNetwork<FMB3_OUTPUTS>(candidate.parameters))
		return false;
	model = candidate;
	return true;
}

inline bool loadV3(std::istream &stream, ModelV3 &model)
{
	std::array<char, FMB3_MODEL_SIZE + 1> bytes{};
	stream.read(bytes.data(), bytes.size());
	if (stream.bad() || stream.gcount() != static_cast<std::streamsize>(FMB3_MODEL_SIZE))
		return false;
	return decodeV3(std::string(bytes.data(), FMB3_MODEL_SIZE), model);
}

inline bool validInheritanceV2(const ModelV2 &model)
{
	if (!model.has_founder || !validNetwork<FMB2_OUTPUTS>(model.parameters) ||
			!validNetwork<FMB2_OUTPUTS>(model.founder_parameters))
		return false;
	std::int32_t total_drift = 0;
	for (std::size_t i = 0; i < FMB2_PARAMETERS; ++i) {
		const int current = model.parameters[i];
		const int founder = model.founder_parameters[i];
		if (std::abs(current - founder) > 256)
			return false;
		total_drift += std::abs(current - founder);
	}
	return total_drift <= 1024;
}

inline bool encodeV2(const ModelV2 &model, std::string &data)
{
	if (!validNetwork<FMB2_OUTPUTS>(model.parameters))
		return false;
	data.assign(FMB2_MODEL_SIZE, '\0');
	auto *bytes = reinterpret_cast<u8 *>(data.data());
	bytes[0] = 'F';
	bytes[1] = 'M';
	bytes[2] = 'B';
	bytes[3] = '2';
	writeU16(bytes + 4, 2);
	writeU16(bytes + 6, 1);
	writeU16(bytes + 8, 2);
	writeU16(bytes + 10, INPUTS);
	writeU16(bytes + 12, HIDDEN);
	writeU16(bytes + 14, FMB2_OUTPUTS);
	writeU32(bytes + 16, SCALE);
	writeU32(bytes + 20, model.id);
	for (std::size_t i = 0; i < FMB2_PARAMETERS; ++i)
		writeS16(bytes + HEADER_SIZE + i * 2, model.parameters[i]);
	return true;
}

inline bool decodeV2(const std::string &data, ModelV2 &model)
{
	if (data.size() != FMB2_MODEL_SIZE)
		return false;
	const auto *bytes = reinterpret_cast<const u8 *>(data.data());
	if (data.compare(0, 4, "FMB2") != 0 || readU16(bytes + 4) != 2 ||
			readU16(bytes + 6) != 1 || readU16(bytes + 8) != 2 ||
			readU16(bytes + 10) != INPUTS || readU16(bytes + 12) != HIDDEN ||
			readU16(bytes + 14) != FMB2_OUTPUTS || readU32(bytes + 16) != SCALE)
		return false;
	ModelV2 candidate;
	candidate.id = readU32(bytes + 20);
	for (std::size_t i = 0; i < FMB2_PARAMETERS; ++i)
		candidate.parameters[i] = readS16(bytes + HEADER_SIZE + i * 2);
	if (!validNetwork<FMB2_OUTPUTS>(candidate.parameters))
		return false;
	model = candidate;
	return true;
}

inline bool loadV2(std::istream &stream, ModelV2 &model)
{
	std::array<char, FMB2_MODEL_SIZE + 1> bytes{};
	stream.read(bytes.data(), bytes.size());
	if (stream.bad() || stream.gcount() != static_cast<std::streamsize>(FMB2_MODEL_SIZE))
		return false;
	return decodeV2(std::string(bytes.data(), FMB2_MODEL_SIZE), model);
}

struct MutationInfo
{
	bool applied = false;
	std::size_t index = 0;
	std::int16_t delta = 0;
};

Model mutate(const Model &donor, std::uint64_t birth_id,
		std::uint16_t chance_per_thousand, MutationInfo *mutation = nullptr);
ModelV2 mutateV2(const ModelV2 &donor, std::uint64_t birth_id,
		std::uint16_t chance_per_thousand, MutationInfo *mutation = nullptr);

// Inputs are normalized by the snapshot producer: thermal stress uses [-1,1]
// and every other slot uses [0,1]. Reject non-finite values before clipping.
inline bool quantize(const std::array<float, INPUTS> &normalized, Inputs &result)
{
	Inputs candidate{};
	for (std::size_t i = 0; i < INPUTS; ++i) {
		if (!std::isfinite(normalized[i]))
			return false;
		const float lower = i == THERMAL_STRESS_INPUT ? -1.0f : 0.0f;
		candidate[i] = static_cast<std::int16_t>(
				std::round(std::clamp(normalized[i], lower, 1.0f) * SCALE));
	}
	result = candidate;
	return true;
}

inline std::int64_t roundScaled(std::int64_t value)
{
	return value >= 0 ? (value + SCALE / 2) / SCALE : -((-value + SCALE / 2) / SCALE);
}

inline bool valid(const Parameters &parameters)
{
	return std::all_of(parameters.begin(), parameters.end(),
			[](std::int16_t value) { return value >= -8192 && value <= 8192; });
}

template <std::size_t OUTPUT_COUNT>
inline bool validNetwork(const ParametersFor<OUTPUT_COUNT> &parameters)
{
	return std::all_of(parameters.begin(), parameters.end(),
			[](std::int16_t value) { return value >= -8192 && value <= 8192; });
}

inline bool validInheritance(const Model &model)
{
	if (!model.has_founder || !valid(model.parameters) ||
			!valid(model.founder_parameters))
		return false;
	constexpr std::size_t output_weights = INPUTS * HIDDEN + HIDDEN;
	constexpr std::size_t output_bias = output_weights + HIDDEN * OUTPUTS;
	std::int32_t total_drift = 0;
	for (std::size_t i = 0; i < PARAMETERS; ++i) {
		const int drift =
				std::abs(int(model.parameters[i]) - model.founder_parameters[i]);
		if (!drift)
			continue;
		const bool output_layer =
				(i >= output_weights + FIRST_MUTABLE_GOAL * HIDDEN && i < output_bias) ||
				(i >= output_bias + FIRST_MUTABLE_GOAL && i < PARAMETERS);
		if (!output_layer || drift > 256)
			return false;
		total_drift += drift;
	}
	return total_drift <= 1024;
}

// Big-endian format: magic, version, feature schema, goal schema,
// dimensions, scale, model ID, then 310 signed coefficients.
inline bool encode(const Model &model, std::string &data)
{
	if (!valid(model.parameters))
		return false;
	data.assign(MODEL_SIZE, '\0');
	auto *bytes = reinterpret_cast<u8 *>(data.data());
	bytes[0] = 'F';
	bytes[1] = 'M';
	bytes[2] = 'B';
	bytes[3] = '1';
	writeU16(bytes + 4, 1);
	writeU16(bytes + 6, 1);
	writeU16(bytes + 8, 1);
	writeU16(bytes + 10, INPUTS);
	writeU16(bytes + 12, HIDDEN);
	writeU16(bytes + 14, OUTPUTS);
	writeU32(bytes + 16, SCALE);
	writeU32(bytes + 20, model.id);
	for (std::size_t i = 0; i < PARAMETERS; ++i)
		writeS16(bytes + HEADER_SIZE + i * 2, model.parameters[i]);
	return true;
}

inline bool decode(const std::string &data, Model &model)
{
	if (data.size() != MODEL_SIZE)
		return false;
	const auto *bytes = reinterpret_cast<const u8 *>(data.data());
	if (data.compare(0, 4, "FMB1") != 0 || readU16(bytes + 4) != 1 ||
			readU16(bytes + 6) != 1 || readU16(bytes + 8) != 1 ||
			readU16(bytes + 10) != INPUTS || readU16(bytes + 12) != HIDDEN ||
			readU16(bytes + 14) != OUTPUTS || readU32(bytes + 16) != SCALE)
		return false;
	Model candidate;
	candidate.id = readU32(bytes + 20);
	for (std::size_t i = 0; i < PARAMETERS; ++i)
		candidate.parameters[i] = readS16(bytes + HEADER_SIZE + i * 2);
	if (!valid(candidate.parameters))
		return false;
	candidate.founder_id = candidate.id;
	candidate.founder_parameters = candidate.parameters;
	candidate.has_founder = true;
	model = candidate;
	return true;
}

// Native mob static data retains both the current brain and its founder
// coefficients so later generations keep the same mutation bounds.
inline bool encodeInheritance(const Model &model, std::string &data)
{
	if (!validInheritance(model))
		return false;
	data.assign(INHERITED_MODEL_SIZE, '\0');
	auto *bytes = reinterpret_cast<u8 *>(data.data());
	bytes[0] = 'F';
	bytes[1] = 'M';
	bytes[2] = 'I';
	bytes[3] = '1';
	writeU16(bytes + 4, 1);
	writeU16(bytes + 6, 1);
	writeU16(bytes + 8, 1);
	writeU16(bytes + 10, INPUTS);
	writeU16(bytes + 12, HIDDEN);
	writeU16(bytes + 14, OUTPUTS);
	writeU32(bytes + 16, SCALE);
	writeU32(bytes + 20, model.id);
	writeU32(bytes + 24, model.founder_id);
	for (std::size_t i = 0; i < PARAMETERS; ++i) {
		writeS16(bytes + INHERITED_HEADER_SIZE + i * 2, model.parameters[i]);
		writeS16(bytes + INHERITED_HEADER_SIZE + PARAMETERS * 2 + i * 2,
				model.founder_parameters[i]);
	}
	return true;
}

inline bool decodeInheritance(const std::string &data, Model &model)
{
	if (data.size() != INHERITED_MODEL_SIZE || data.compare(0, 4, "FMI1") != 0)
		return false;
	const auto *bytes = reinterpret_cast<const u8 *>(data.data());
	if (readU16(bytes + 4) != 1 || readU16(bytes + 6) != 1 || readU16(bytes + 8) != 1 ||
			readU16(bytes + 10) != INPUTS || readU16(bytes + 12) != HIDDEN ||
			readU16(bytes + 14) != OUTPUTS || readU32(bytes + 16) != SCALE)
		return false;
	Model candidate;
	candidate.id = readU32(bytes + 20);
	candidate.founder_id = readU32(bytes + 24);
	candidate.has_founder = true;
	for (std::size_t i = 0; i < PARAMETERS; ++i) {
		candidate.parameters[i] = readS16(bytes + INHERITED_HEADER_SIZE + i * 2);
		candidate.founder_parameters[i] =
				readS16(bytes + INHERITED_HEADER_SIZE + PARAMETERS * 2 + i * 2);
	}
	if (!validInheritance(candidate))
		return false;
	model = candidate;
	return true;
}

inline bool encodeInheritanceV2(const ModelV2 &model, std::string &data)
{
	if (!validInheritanceV2(model))
		return false;
	data.assign(FMB2_INHERITED_MODEL_SIZE, '\0');
	auto *bytes = reinterpret_cast<u8 *>(data.data());
	bytes[0] = 'F';
	bytes[1] = 'M';
	bytes[2] = 'I';
	bytes[3] = '2';
	writeU16(bytes + 4, 2);
	writeU16(bytes + 6, 1);
	writeU16(bytes + 8, 2);
	writeU16(bytes + 10, INPUTS);
	writeU16(bytes + 12, HIDDEN);
	writeU16(bytes + 14, FMB2_OUTPUTS);
	writeU32(bytes + 16, SCALE);
	writeU32(bytes + 20, model.id);
	writeU32(bytes + 24, model.founder_id);
	for (std::size_t i = 0; i < FMB2_PARAMETERS; ++i) {
		writeS16(bytes + INHERITED_HEADER_SIZE + i * 2, model.parameters[i]);
		writeS16(bytes + INHERITED_HEADER_SIZE + FMB2_PARAMETERS * 2 + i * 2,
				model.founder_parameters[i]);
	}
	return true;
}

inline bool decodeInheritanceV2(const std::string &data, ModelV2 &model)
{
	if (data.size() != FMB2_INHERITED_MODEL_SIZE || data.compare(0, 4, "FMI2") != 0)
		return false;
	const auto *bytes = reinterpret_cast<const u8 *>(data.data());
	if (readU16(bytes + 4) != 2 || readU16(bytes + 6) != 1 || readU16(bytes + 8) != 2 ||
			readU16(bytes + 10) != INPUTS || readU16(bytes + 12) != HIDDEN ||
			readU16(bytes + 14) != FMB2_OUTPUTS || readU32(bytes + 16) != SCALE)
		return false;
	ModelV2 candidate;
	candidate.id = readU32(bytes + 20);
	candidate.founder_id = readU32(bytes + 24);
	candidate.has_founder = true;
	for (std::size_t i = 0; i < FMB2_PARAMETERS; ++i) {
		candidate.parameters[i] = readS16(bytes + INHERITED_HEADER_SIZE + i * 2);
		candidate.founder_parameters[i] =
				readS16(bytes + INHERITED_HEADER_SIZE + FMB2_PARAMETERS * 2 + i * 2);
	}
	if (!validInheritanceV2(candidate))
		return false;
	model = candidate;
	return true;
}

// Read at most one byte beyond the fixed format so malformed assets cannot
// force an unbounded allocation. Decode leaves the destination unchanged on failure.
inline bool load(std::istream &stream, Model &model)
{
	std::array<char, MODEL_SIZE + 1> bytes{};
	stream.read(bytes.data(), bytes.size());
	if (stream.bad() || stream.gcount() != static_cast<std::streamsize>(MODEL_SIZE))
		return false;
	return decode(std::string(bytes.data(), MODEL_SIZE), model);
}

// Parameter order: hidden weights (output-major), hidden biases, output
// weights (output-major), output biases. Inputs are already quantized.
template <std::size_t OUTPUT_COUNT>
inline bool evaluateNetwork(const ParametersFor<OUTPUT_COUNT> &parameters,
		const Inputs &inputs, OutputsFor<OUTPUT_COUNT> &outputs);
template <std::size_t OUTPUT_COUNT>
inline bool selectNetwork(const ParametersFor<OUTPUT_COUNT> &parameters,
		const SnapshotFor<OUTPUT_COUNT> &snapshot, int current,
		std::int16_t switch_margin, int &selected,
		const OutputsFor<OUTPUT_COUNT> *evaluated = nullptr);

inline bool evaluate(const Parameters &parameters, const Inputs &inputs, Outputs &outputs)
{
	return evaluateNetwork<OUTPUTS>(parameters, inputs, outputs);
}

// Output-count-generic network evaluation for later versioned wildlife schemas.
// Existing FMB1 and FVN1 callers retain their fixed six-output aliases above.
template <std::size_t OUTPUT_COUNT>
inline bool evaluateNetwork(const ParametersFor<OUTPUT_COUNT> &parameters,
		const Inputs &inputs, OutputsFor<OUTPUT_COUNT> &outputs)
{
	if (!validNetwork<OUTPUT_COUNT>(parameters))
		return false;
	std::array<std::int64_t, HIDDEN> hidden{};
	constexpr std::size_t hidden_bias = INPUTS * HIDDEN;
	constexpr std::size_t output_weights = hidden_bias + HIDDEN;
	constexpr std::size_t output_bias = output_weights + HIDDEN * OUTPUT_COUNT;
	for (std::size_t h = 0; h < HIDDEN; ++h) {
		std::int64_t sum = std::int64_t(parameters[hidden_bias + h]) * SCALE;
		for (std::size_t i = 0; i < INPUTS; ++i)
			sum += std::int64_t(inputs[i]) * parameters[h * INPUTS + i];
		hidden[h] = std::clamp(roundScaled(sum), std::int64_t(0), std::int64_t(16384));
	}
	for (std::size_t o = 0; o < OUTPUT_COUNT; ++o) {
		std::int64_t sum = std::int64_t(parameters[output_bias + o]) * SCALE;
		for (std::size_t h = 0; h < HIDDEN; ++h)
			sum += hidden[h] * parameters[output_weights + o * HIDDEN + h];
		outputs[o] =
				static_cast<std::int16_t>(std::clamp(roundScaled(sum), -SCALE, SCALE));
	}
	return true;
}

// Scores and residuals use SCALE units. A nonnegative current goal is kept
// unless another eligible goal exceeds it by the requested switch margin.
inline bool select(const Parameters &parameters, const Snapshot &snapshot, int current,
		std::int16_t switch_margin, int &selected, const Outputs *evaluated = nullptr)
{
	SnapshotFor<OUTPUTS> generic_snapshot;
	generic_snapshot.inputs = snapshot.inputs;
	generic_snapshot.base_scores = snapshot.base_scores;
	generic_snapshot.eligible = snapshot.eligible;
	return selectNetwork<OUTPUTS>(
			parameters, generic_snapshot, current, switch_margin, selected, evaluated);
}

template <std::size_t OUTPUT_COUNT>
inline bool selectNetwork(const ParametersFor<OUTPUT_COUNT> &parameters,
		const SnapshotFor<OUTPUT_COUNT> &snapshot, int current,
		std::int16_t switch_margin, int &selected,
		const OutputsFor<OUTPUT_COUNT> *evaluated)
{
	if ((snapshot.eligible & ~((1u << OUTPUT_COUNT) - 1)) != 0 ||
			snapshot.eligible == 0 || switch_margin < 0 || switch_margin > SCALE)
		return false;
	for (std::size_t i = 0; i < INPUTS; ++i) {
		const int minimum = i == THERMAL_STRESS_INPUT ? -SCALE : 0;
		if (snapshot.inputs[i] < minimum || snapshot.inputs[i] > SCALE)
			return false;
	}
	for (auto score : snapshot.base_scores)
		if (score < 0 || score > SCALE)
			return false;
	OutputsFor<OUTPUT_COUNT> residuals{};
	if (evaluated) {
		if (!validNetwork<OUTPUT_COUNT>(parameters))
			return false;
		residuals = *evaluated;
		for (auto value : residuals)
			if (value < -SCALE || value > SCALE)
				return false;
	} else if (!evaluateNetwork<OUTPUT_COUNT>(parameters, snapshot.inputs, residuals)) {
		return false;
	}
	std::array<std::int64_t, OUTPUT_COUNT> scores{};
	int best = -1;
	for (std::size_t i = 0; i < OUTPUT_COUNT; ++i) {
		if (!(snapshot.eligible & (1u << i)))
			continue;
		scores[i] =
				snapshot.base_scores[i] + roundScaled(std::int64_t(residuals[i]) * 409);
		if (best < 0 || scores[i] > scores[best])
			best = static_cast<int>(i);
	}
	if (current >= 0 && current < static_cast<int>(OUTPUT_COUNT) &&
			(snapshot.eligible & (1u << current)) &&
			scores[best] < scores[current] + switch_margin)
		best = current;
	selected = best;
	return true;
}
} // namespace fm_mob_brain
