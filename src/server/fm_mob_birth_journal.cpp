// Freeminer
// SPDX-License-Identifier: GPL-3.0-or-later

#include "fm_mob_birth_journal.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <sstream>
#include <type_traits>

#include "constants.h"
#include "fm_mapblock_storage.h"
#include "mapnode.h"
#include "util/numeric.h"

#include "util/serialize.h"

namespace
{
constexpr char FRAME_MAGIC[] = "FMBIRTH1";
constexpr char END_MAGIC[] = "FMBEND01";
constexpr std::size_t MAGIC_SIZE = 8;
// Magic, two 16-bit header fields, and two 32-bit header fields.
constexpr std::size_t FRAME_HEADER =
		MAGIC_SIZE + 2 * sizeof(std::uint16_t) + 2 * sizeof(std::uint32_t);
constexpr std::size_t FRAME_FOOTER = 16;
constexpr std::size_t FRAME_OVERHEAD = FRAME_HEADER + FRAME_FOOTER;
constexpr std::uint16_t FORMAT_VERSION = 4;
constexpr std::uint16_t MIN_FORMAT_VERSION = 1;
constexpr std::size_t MAX_TRANSFER_OBJECT_DATA = 32768;
constexpr std::size_t MAX_NODE_FOOD_MOB_DATA = 32768;
constexpr std::uint16_t MAX_NODE_FOOD_PER_BLOCK = 128;

std::uint32_t checksum(const std::string &value)
{
	std::uint32_t result = 2166136261U;
	for (const unsigned char byte : value) {
		result ^= byte;
		result *= 16777619U;
	}
	return result;
}

std::uint64_t doubleBits(const double value)
{
	std::uint64_t bits = 0;
	static_assert(sizeof(bits) == sizeof(value), "64-bit doubles are required");
	std::memcpy(&bits, &value, sizeof(bits));
	return bits;
}

double fromDoubleBits(const std::uint64_t bits)
{
	double value = 0.0;
	static_assert(sizeof(bits) == sizeof(value), "64-bit doubles are required");
	std::memcpy(&value, &bits, sizeof(value));
	return value;
}

std::string boundedString(std::istream &is, const bool wide, const std::size_t maximum)
{
	const std::size_t size = wide ? readU16(is) : readU32(is);
	if (size > maximum)
		throw SerializationError("birth journal string exceeds its bound");
	std::string value(size, '\0');
	if (!is.read(value.data(), static_cast<std::streamsize>(size)))
		throw SerializationError("birth journal string is truncated");
	return value;
}

bool validBlock(const v3bpos_t value)
{
	using Coordinate = std::remove_reference_t<decltype(value.X)>;
	const s64 coordinates[] = {value.X, value.Y, value.Z};
	return std::all_of(std::begin(coordinates), std::end(coordinates), [](s64 component) {
		return component >= std::numeric_limits<Coordinate>::min() &&
			   component <= std::numeric_limits<Coordinate>::max();
	});
}

bool positionMatchesBlock(const v3opos_t position, const v3bpos_t block)
{
	const v3pos_t node_position = oposToPos(position, BS);
	const auto blockCoordinate = [](const pos_t component) -> bpos_t {
		pos_t quotient = component / MAP_BLOCKSIZE;
		if (component % MAP_BLOCKSIZE < 0)
			--quotient;
		return static_cast<bpos_t>(quotient);
	};
	return blockCoordinate(node_position.X) == block.X &&
		   blockCoordinate(node_position.Y) == block.Y &&
		   blockCoordinate(node_position.Z) == block.Z;
}

} // namespace

namespace fm_mob_birth_journal
{
bool valid(const FmMobBirthJournalEntry &entry)
{
	if (!entry.birth_id || entry.species.empty() || entry.species.size() > 256 ||
			entry.child_guid.empty() || entry.child_guid.size() > 128 ||
			entry.child_static_data.empty() ||
			entry.child_static_data.size() > MAX_CHILD_DATA ||
			!validBlock(entry.child_block) ||
			(entry.parent_count != 1 && entry.parent_count != 2) ||
			entry.remaining_attempts > MAX_WAITING_ATTEMPTS)
		return false;
	for (std::size_t i = 0; i < entry.parent_guids.size(); ++i) {
		if (entry.parent_guids[i].empty() || entry.parent_guids[i].size() > 128 ||
				!validBlock(entry.parent_blocks[i]))
			return false;
	}
	if (entry.parent_count == 2 && entry.parent_guids[0] == entry.parent_guids[1])
		return false;
	if (entry.parent_count == 1 &&
			(entry.parent_guids[0] != entry.parent_guids[1] ||
					entry.parent_blocks[0] != entry.parent_blocks[1] ||
					entry.parent_birth_counts[0] != entry.parent_birth_counts[1]))
		return false;
	const double coordinates[] = {
			entry.child_position.X, entry.child_position.Y, entry.child_position.Z};
	for (const double coordinate : coordinates)
		if (!std::isfinite(coordinate) || std::abs(coordinate) > 1000000.0)
			return false;
	if (!positionMatchesBlock(entry.child_position, entry.child_block))
		return false;
	switch (entry.phase) {
	case FmMobBirthJournalEntry::Phase::Waiting:
	case FmMobBirthJournalEntry::Phase::Prepared:
	case FmMobBirthJournalEntry::Phase::Completed:
	case FmMobBirthJournalEntry::Phase::Cancelling:
		return true;
	default:
		return false;
	}
}

bool valid(const FmMobFoodTransferJournalEntry &entry)
{
	if (!entry.transfer_id ||
			entry.phase != FmMobFoodTransferJournalEntry::Phase::Prepared ||
			entry.object_guids[0] == entry.object_guids[1])
		return false;
	for (std::size_t i = 0; i < entry.blocks.size(); ++i) {
		if (!validBlock(entry.blocks[i]) || entry.object_guids[i].empty() ||
				entry.object_guids[i].size() > 128 ||
				(entry.object_types[i] == 0) != entry.static_data[i].empty() ||
				entry.static_data[i].size() > MAX_TRANSFER_OBJECT_DATA)
			return false;
		const double coordinates[] = {
				entry.positions[i].X, entry.positions[i].Y, entry.positions[i].Z};
		for (const double coordinate : coordinates)
			if (!std::isfinite(coordinate) || std::abs(coordinate) > 1000000.0)
				return false;
		if (!positionMatchesBlock(entry.positions[i], entry.blocks[i]))
			return false;
	}
	return true;
}

bool valid(const FmMobNodeFoodJournalEntry &entry)
{
	if (!entry.transaction_id || !validBlock(entry.blocks[0]) ||
			!validBlock(entry.blocks[1]) || entry.blocks[0] == entry.blocks[1] ||
			entry.mob_guid.empty() || entry.mob_guid.size() > 128 || !entry.mob_type ||
			entry.node_content == CONTENT_IGNORE || entry.mob_static_data.empty() ||
			entry.mob_static_data.size() > MAX_NODE_FOOD_MOB_DATA ||
			!positionMatchesBlock(
					v3opos_t(entry.node_position.X * BS, entry.node_position.Y * BS,
							entry.node_position.Z * BS),
					entry.blocks[0]) ||
			!positionMatchesBlock(entry.mob_position, entry.blocks[1]))
		return false;
	for (const double coordinate :
			{entry.mob_position.X, entry.mob_position.Y, entry.mob_position.Z}) {
		if (!std::isfinite(coordinate) || std::abs(coordinate) > 1000000.0)
			return false;
	}
	return true;
}

bool decode(const std::string &raw, FmMobBirthJournal *journal)
{
	if (!journal)
		return false;
	journal->prefix = raw;
	journal->entries.clear();
	journal->food_transfers.clear();
	journal->node_food.clear();
	journal->recognized = false;
	if (raw.size() > MAX_BLOCK_DATA)
		return false;
	if (raw.size() < FRAME_OVERHEAD ||
			std::memcmp(raw.data() + raw.size() - MAGIC_SIZE, END_MAGIC, MAGIC_SIZE) != 0)
		return raw.find(FRAME_MAGIC) == std::string::npos;
	try {
		std::istringstream footer(
				raw.substr(raw.size() - FRAME_FOOTER), std::ios::binary);
		const std::uint32_t frame_size = readU32(footer);
		const std::uint32_t footer_checksum = readU32(footer);
		if (frame_size < FRAME_OVERHEAD || frame_size > raw.size())
			return false;
		const std::size_t frame_offset = raw.size() - frame_size;
		if (std::memcmp(raw.data() + frame_offset, FRAME_MAGIC, MAGIC_SIZE) != 0)
			return false;
		const std::string payload =
				raw.substr(frame_offset + FRAME_HEADER, frame_size - FRAME_OVERHEAD);
		if (checksum(payload) != footer_checksum)
			return false;
		std::istringstream header(
				raw.substr(frame_offset, FRAME_HEADER), std::ios::binary);
		char magic[MAGIC_SIZE];
		header.read(magic, MAGIC_SIZE);
		if (!header || std::memcmp(magic, FRAME_MAGIC, MAGIC_SIZE) != 0)
			return false;
		const std::uint16_t version = readU16(header);
		const std::uint16_t reserved = readU16(header);
		const std::uint32_t payload_size = readU32(header);
		const std::uint32_t payload_checksum = readU32(header);
		if (version < MIN_FORMAT_VERSION || version > FORMAT_VERSION || reserved != 0 ||
				!header || payload_size != frame_size - FRAME_OVERHEAD ||
				payload_checksum != footer_checksum)
			return false;

		std::istringstream is(payload, std::ios::binary);
		const std::uint16_t count = readU16(is);
		if (count > MAX_ENTRIES_PER_BLOCK)
			return false;
		std::vector<FmMobBirthJournalEntry> entries;
		for (std::uint16_t index = 0; index < count; ++index) {
			FmMobBirthJournalEntry entry;
			entry.birth_id = readU64(is);
			const std::uint8_t phase = readU8(is);
			entry.remaining_attempts = readU8(is);
			const std::uint16_t parent_count = readU16(is);
			if ((version < 3 && parent_count != 0) ||
					(version >= 3 && parent_count != 1 && parent_count != 2))
				return false;
			entry.parent_count =
					version < 3 ? 2 : static_cast<std::uint8_t>(parent_count);
			entry.species = boundedString(is, true, 256);
			for (std::size_t i = 0; i < entry.parent_guids.size(); ++i) {
				entry.parent_guids[i] = boundedString(is, true, 128);
				const s64 x = readS64(is);
				const s64 y = readS64(is);
				const s64 z = readS64(is);
				using Coordinate = std::remove_reference_t<decltype(entry.child_block.X)>;
				if (x < std::numeric_limits<Coordinate>::min() ||
						x > std::numeric_limits<Coordinate>::max() ||
						y < std::numeric_limits<Coordinate>::min() ||
						y > std::numeric_limits<Coordinate>::max() ||
						z < std::numeric_limits<Coordinate>::min() ||
						z > std::numeric_limits<Coordinate>::max())
					return false;
				entry.parent_blocks[i] = v3bpos_t(static_cast<Coordinate>(x),
						static_cast<Coordinate>(y), static_cast<Coordinate>(z));
			}
			entry.parent_birth_counts[0] = readU32(is);
			entry.parent_birth_counts[1] = readU32(is);
			entry.definition_hash = readU64(is);
			const s64 child_x = readS64(is);
			const s64 child_y = readS64(is);
			const s64 child_z = readS64(is);
			using BlockCoordinate =
					std::remove_reference_t<decltype(entry.child_block.X)>;
			if (child_x < std::numeric_limits<BlockCoordinate>::min() ||
					child_x > std::numeric_limits<BlockCoordinate>::max() ||
					child_y < std::numeric_limits<BlockCoordinate>::min() ||
					child_y > std::numeric_limits<BlockCoordinate>::max() ||
					child_z < std::numeric_limits<BlockCoordinate>::min() ||
					child_z > std::numeric_limits<BlockCoordinate>::max())
				return false;
			entry.child_block = v3bpos_t(static_cast<BlockCoordinate>(child_x),
					static_cast<BlockCoordinate>(child_y),
					static_cast<BlockCoordinate>(child_z));
			const double child_position_x = fromDoubleBits(readU64(is));
			const double child_position_y = fromDoubleBits(readU64(is));
			const double child_position_z = fromDoubleBits(readU64(is));
			entry.child_position =
					v3opos_t(child_position_x, child_position_y, child_position_z);
			entry.child_guid = boundedString(is, true, 128);
			entry.child_static_data = boundedString(is, false, MAX_CHILD_DATA);
			entry.phase = static_cast<FmMobBirthJournalEntry::Phase>(phase);
			if (!valid(entry))
				return false;
			if (std::any_of(entries.begin(), entries.end(), [&](const auto &existing) {
					return existing.birth_id == entry.birth_id;
				}))
				return false;
			entries.push_back(std::move(entry));
		}
		std::vector<FmMobFoodTransferJournalEntry> food_transfers;
		if (version >= 2) {
			const std::uint16_t transfer_count = readU16(is);
			if (transfer_count > MAX_FOOD_TRANSFERS_PER_BLOCK)
				return false;
			for (std::uint16_t index = 0; index < transfer_count; ++index) {
				FmMobFoodTransferJournalEntry entry;
				entry.transfer_id = readU64(is);
				entry.phase =
						static_cast<FmMobFoodTransferJournalEntry::Phase>(readU8(is));
				if (readU8(is) != 0 || readU16(is) != 0)
					return false;
				for (std::size_t i = 0; i < 2; ++i) {
					const s64 x = readS64(is), y = readS64(is), z = readS64(is);
					using Coordinate =
							std::remove_reference_t<decltype(entry.blocks[i].X)>;
					if (x < std::numeric_limits<Coordinate>::min() ||
							x > std::numeric_limits<Coordinate>::max() ||
							y < std::numeric_limits<Coordinate>::min() ||
							y > std::numeric_limits<Coordinate>::max() ||
							z < std::numeric_limits<Coordinate>::min() ||
							z > std::numeric_limits<Coordinate>::max())
						return false;
					entry.blocks[i] = v3bpos_t(static_cast<Coordinate>(x),
							static_cast<Coordinate>(y), static_cast<Coordinate>(z));
					entry.object_guids[i] = boundedString(is, true, 128);
					entry.object_types[i] = readU8(is);
					const double position_x = fromDoubleBits(readU64(is));
					const double position_y = fromDoubleBits(readU64(is));
					const double position_z = fromDoubleBits(readU64(is));
					entry.positions[i] = v3opos_t(position_x, position_y, position_z);
					entry.static_data[i] =
							boundedString(is, false, MAX_TRANSFER_OBJECT_DATA);
				}
				if (!valid(entry) ||
						std::any_of(food_transfers.begin(), food_transfers.end(),
								[&](const auto &existing) {
									return existing.transfer_id == entry.transfer_id;
								}))
					return false;
				food_transfers.push_back(std::move(entry));
			}
		}
		std::vector<FmMobNodeFoodJournalEntry> node_food;
		if (version >= 4) {
			const std::uint16_t node_food_count = readU16(is);
			if (node_food_count > MAX_NODE_FOOD_PER_BLOCK)
				return false;
			for (std::uint16_t index = 0; index < node_food_count; ++index) {
				FmMobNodeFoodJournalEntry entry;
				entry.transaction_id = readU64(is);
				for (std::size_t i = 0; i < 2; ++i) {
					const s64 x = readS64(is), y = readS64(is), z = readS64(is);
					using Coordinate =
							std::remove_reference_t<decltype(entry.blocks[i].X)>;
					if (x < std::numeric_limits<Coordinate>::min() ||
							x > std::numeric_limits<Coordinate>::max() ||
							y < std::numeric_limits<Coordinate>::min() ||
							y > std::numeric_limits<Coordinate>::max() ||
							z < std::numeric_limits<Coordinate>::min() ||
							z > std::numeric_limits<Coordinate>::max())
						return false;
					entry.blocks[i] = v3bpos_t(static_cast<Coordinate>(x),
							static_cast<Coordinate>(y), static_cast<Coordinate>(z));
				}
				const s64 node_x = readS64(is), node_y = readS64(is),
						  node_z = readS64(is);
				using NodeCoordinate =
						std::remove_reference_t<decltype(entry.node_position.X)>;
				if (node_x < std::numeric_limits<NodeCoordinate>::min() ||
						node_x > std::numeric_limits<NodeCoordinate>::max() ||
						node_y < std::numeric_limits<NodeCoordinate>::min() ||
						node_y > std::numeric_limits<NodeCoordinate>::max() ||
						node_z < std::numeric_limits<NodeCoordinate>::min() ||
						node_z > std::numeric_limits<NodeCoordinate>::max())
					return false;
				entry.node_position = v3pos_t(static_cast<NodeCoordinate>(node_x),
						static_cast<NodeCoordinate>(node_y),
						static_cast<NodeCoordinate>(node_z));
				entry.node_content = readU16(is);
				entry.node_param1 = readU8(is);
				entry.node_param2 = readU8(is);
				entry.mob_type = readU8(is);
				if (readU8(is) != 0 || readU16(is) != 0)
					return false;
				const double mob_position_x = fromDoubleBits(readU64(is));
				const double mob_position_y = fromDoubleBits(readU64(is));
				const double mob_position_z = fromDoubleBits(readU64(is));
				entry.mob_position =
						v3opos_t(mob_position_x, mob_position_y, mob_position_z);
				entry.mob_guid = boundedString(is, true, 128);
				entry.mob_static_data = boundedString(is, false, MAX_NODE_FOOD_MOB_DATA);
				if (!valid(entry) ||
						std::any_of(node_food.begin(), node_food.end(),
								[&](const auto &existing) {
									return existing.transaction_id ==
												   entry.transaction_id ||
										   existing.mob_guid == entry.mob_guid ||
										   existing.node_position == entry.node_position;
								}))
					return false;
				for (const auto &transfer : food_transfers)
					if (std::find(transfer.object_guids.begin(),
								transfer.object_guids.end(),
								entry.mob_guid) != transfer.object_guids.end())
						return false;
				node_food.push_back(std::move(entry));
			}
		}
		if (!is.good() || is.rdbuf()->in_avail() != 0)
			return false;
		journal->prefix = raw.substr(0, frame_offset);
		journal->entries = std::move(entries);
		journal->food_transfers = std::move(food_transfers);
		journal->node_food = std::move(node_food);
		journal->recognized = true;
		return true;
	} catch (const std::exception &) {
		return false;
	}
}

FmMobBirthJournalResult encode(const FmMobBirthJournal &journal, std::string *raw)
{
	if (!raw || journal.entries.size() > MAX_ENTRIES_PER_BLOCK ||
			journal.food_transfers.size() > MAX_FOOD_TRANSFERS_PER_BLOCK ||
			journal.node_food.size() > MAX_NODE_FOOD_PER_BLOCK ||
			journal.prefix.size() > MAX_BLOCK_DATA)
		return FmMobBirthJournalResult::TooLarge;
	for (std::size_t index = 0; index < journal.entries.size(); ++index) {
		const auto &entry = journal.entries[index];
		if (entry.species.size() > 256 || entry.child_guid.size() > 128 ||
				entry.child_static_data.size() > MAX_CHILD_DATA ||
				std::any_of(entry.parent_guids.begin(), entry.parent_guids.end(),
						[](const std::string &guid) { return guid.size() > 128; }))
			return FmMobBirthJournalResult::TooLarge;
		if (!valid(entry))
			return FmMobBirthJournalResult::Corrupt;
		for (std::size_t previous = 0; previous < index; ++previous)
			if (journal.entries[previous].birth_id == entry.birth_id)
				return FmMobBirthJournalResult::Corrupt;
	}
	try {
		std::ostringstream payload_stream(std::ios::binary);
		writeU16(payload_stream, static_cast<std::uint16_t>(journal.entries.size()));
		for (const auto &entry : journal.entries) {
			writeU64(payload_stream, entry.birth_id);
			writeU8(payload_stream, static_cast<std::uint8_t>(entry.phase));
			writeU8(payload_stream, entry.remaining_attempts);
			writeU16(payload_stream, entry.parent_count);
			payload_stream << serializeString16(entry.species);
			for (std::size_t i = 0; i < entry.parent_guids.size(); ++i) {
				payload_stream << serializeString16(entry.parent_guids[i]);
				writeS64(payload_stream, entry.parent_blocks[i].X);
				writeS64(payload_stream, entry.parent_blocks[i].Y);
				writeS64(payload_stream, entry.parent_blocks[i].Z);
			}
			for (const auto count : entry.parent_birth_counts)
				writeU32(payload_stream, count);
			writeU64(payload_stream, entry.definition_hash);
			writeS64(payload_stream, entry.child_block.X);
			writeS64(payload_stream, entry.child_block.Y);
			writeS64(payload_stream, entry.child_block.Z);
			for (const double component : {entry.child_position.X, entry.child_position.Y,
						 entry.child_position.Z})
				writeU64(payload_stream, doubleBits(component));
			payload_stream << serializeString16(entry.child_guid);
			payload_stream << serializeString32(entry.child_static_data);
		}
		writeU16(payload_stream,
				static_cast<std::uint16_t>(journal.food_transfers.size()));
		for (std::size_t index = 0; index < journal.food_transfers.size(); ++index) {
			const auto &entry = journal.food_transfers[index];
			if (!valid(entry))
				return FmMobBirthJournalResult::Corrupt;
			for (std::size_t previous = 0; previous < index; ++previous)
				if (journal.food_transfers[previous].transfer_id == entry.transfer_id)
					return FmMobBirthJournalResult::Corrupt;
			writeU64(payload_stream, entry.transfer_id);
			writeU8(payload_stream, static_cast<std::uint8_t>(entry.phase));
			writeU8(payload_stream, 0);
			writeU16(payload_stream, 0);
			for (std::size_t i = 0; i < 2; ++i) {
				writeS64(payload_stream, entry.blocks[i].X);
				writeS64(payload_stream, entry.blocks[i].Y);
				writeS64(payload_stream, entry.blocks[i].Z);
				payload_stream << serializeString16(entry.object_guids[i]);
				writeU8(payload_stream, entry.object_types[i]);
				for (const double component : {entry.positions[i].X, entry.positions[i].Y,
							 entry.positions[i].Z})
					writeU64(payload_stream, doubleBits(component));
				payload_stream << serializeString32(entry.static_data[i]);
			}
		}
		writeU16(payload_stream, static_cast<std::uint16_t>(journal.node_food.size()));
		for (std::size_t index = 0; index < journal.node_food.size(); ++index) {
			const auto &entry = journal.node_food[index];
			if (!valid(entry))
				return FmMobBirthJournalResult::Corrupt;
			for (std::size_t previous = 0; previous < index; ++previous)
				if (journal.node_food[previous].transaction_id == entry.transaction_id ||
						journal.node_food[previous].mob_guid == entry.mob_guid ||
						journal.node_food[previous].node_position == entry.node_position)
					return FmMobBirthJournalResult::Corrupt;
			for (const auto &transfer : journal.food_transfers)
				if (std::find(transfer.object_guids.begin(), transfer.object_guids.end(),
							entry.mob_guid) != transfer.object_guids.end())
					return FmMobBirthJournalResult::Corrupt;
			writeU64(payload_stream, entry.transaction_id);
			for (const auto &block : entry.blocks) {
				writeS64(payload_stream, block.X);
				writeS64(payload_stream, block.Y);
				writeS64(payload_stream, block.Z);
			}
			writeS64(payload_stream, entry.node_position.X);
			writeS64(payload_stream, entry.node_position.Y);
			writeS64(payload_stream, entry.node_position.Z);
			writeU16(payload_stream, entry.node_content);
			writeU8(payload_stream, entry.node_param1);
			writeU8(payload_stream, entry.node_param2);
			writeU8(payload_stream, entry.mob_type);
			writeU8(payload_stream, 0);
			writeU16(payload_stream, 0);
			for (const double component :
					{entry.mob_position.X, entry.mob_position.Y, entry.mob_position.Z})
				writeU64(payload_stream, doubleBits(component));
			payload_stream << serializeString16(entry.mob_guid);
			payload_stream << serializeString32(entry.mob_static_data);
		}
		const std::string payload = payload_stream.str();
		if (payload.size() > std::numeric_limits<std::uint32_t>::max() ||
				FRAME_OVERHEAD + payload.size() >
						std::numeric_limits<std::uint32_t>::max() ||
				journal.prefix.size() + FRAME_OVERHEAD + payload.size() > MAX_BLOCK_DATA)
			return FmMobBirthJournalResult::TooLarge;
		std::ostringstream encoded(journal.prefix, std::ios::binary | std::ios::ate);
		encoded.write(FRAME_MAGIC, MAGIC_SIZE);
		writeU16(encoded, FORMAT_VERSION);
		writeU16(encoded, 0);
		writeU32(encoded, payload.size());
		const std::uint32_t payload_checksum = checksum(payload);
		writeU32(encoded, payload_checksum);
		encoded.write(payload.data(), payload.size());
		writeU32(encoded, static_cast<std::uint32_t>(FRAME_OVERHEAD + payload.size()));
		writeU32(encoded, payload_checksum);
		encoded.write(END_MAGIC, MAGIC_SIZE);
		*raw = encoded.str();
		return FmMobBirthJournalResult::Ok;
	} catch (const std::exception &) {
		return FmMobBirthJournalResult::Corrupt;
	}
}
}
