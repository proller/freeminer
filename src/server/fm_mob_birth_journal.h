// Freeminer
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "fm_mapblock_storage.h"
#include "irrlichttypes_bloated.h"

// The child is serialized once, before either parent is charged. The journal
// must never derive a second genome, brain model, GUID, or spawn recipe.
struct FmMobBirthJournalEntry
{
	enum class Phase : std::uint8_t
	{
		Waiting = 0,
		Prepared = 1,
		Completed = 2,
		Cancelling = 3,
	};

	std::uint64_t birth_id = 0;
	Phase phase = Phase::Waiting;
	std::uint8_t remaining_attempts = 32;
	std::uint8_t parent_count = 2;
	std::string species;
	std::array<std::string, 2> parent_guids;
	std::array<v3bpos_t, 2> parent_blocks;
	std::array<std::uint32_t, 2> parent_birth_counts{};
	std::uint64_t definition_hash = 0;
	v3bpos_t child_block;
	v3opos_t child_position;
	std::string child_guid;
	std::string child_static_data;
};

// Exact object snapshots for an item transfer. The prepared record is kept
// until both snapshots have been durably written to their owning blocks.
struct FmMobFoodTransferJournalEntry
{
	enum class Phase : std::uint8_t
	{
		Prepared = 1
	};

	std::uint64_t transfer_id = 0;
	Phase phase = Phase::Prepared;
	std::array<v3bpos_t, 2> blocks;
	std::array<std::string, 2> object_guids;
	std::array<std::uint8_t, 2> object_types{};
	std::array<v3opos_t, 2> positions;
	std::array<std::string, 2> static_data;
};

// Roll back a node bite and its mob effects together if the cross-block
// checkpoint does not finish. The intent is stored in both participant blocks.
struct FmMobNodeFoodJournalEntry
{
	std::uint64_t transaction_id = 0;
	std::array<v3bpos_t, 2> blocks;
	v3pos_t node_position;
	std::uint16_t node_content = 0;
	std::uint8_t node_param1 = 0;
	std::uint8_t node_param2 = 0;
	std::uint8_t mob_type = 0;
	v3opos_t mob_position;
	std::string mob_guid;
	std::string mob_static_data;
};

struct FmMobBirthJournal
{
	// Unrelated pre-existing raw block data is retained verbatim.
	std::string prefix;
	std::vector<FmMobBirthJournalEntry> entries;
	std::vector<FmMobFoodTransferJournalEntry> food_transfers;
	std::vector<FmMobNodeFoodJournalEntry> node_food;
	bool recognized = false;
};

enum class FmMobBirthJournalResult
{
	Ok,
	Unsupported,
	Corrupt,
	TooLarge,
};

namespace fm_mob_birth_journal
{
constexpr std::size_t MAX_ENTRIES_PER_BLOCK = 16;
constexpr std::size_t MAX_FOOD_TRANSFERS_PER_BLOCK = 8;
constexpr std::size_t MAX_CHILD_DATA = 32768;
constexpr std::size_t MAX_BLOCK_DATA = fm_mapblock_storage::MAX_STATIC_DATA_SIZE;
constexpr std::uint8_t MAX_WAITING_ATTEMPTS = 32;

// Decode and encode an explicitly framed, checksummed journal at the end of
// a raw block-storage string. Unknown data without a valid frame is preserved
// but is not mistaken for a pending birth.
bool decode(const std::string &raw, FmMobBirthJournal *journal);
FmMobBirthJournalResult encode(const FmMobBirthJournal &journal, std::string *raw);
bool valid(const FmMobBirthJournalEntry &entry);
bool valid(const FmMobFoodTransferJournalEntry &entry);
bool valid(const FmMobNodeFoodJournalEntry &entry);
}
