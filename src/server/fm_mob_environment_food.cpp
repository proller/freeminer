// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "serverenvironment.h"
#include "server/fm_mob_environment.h"
#include "server/fm_mob_sao.h"
#include "mapblock.h"
#include "servermap.h"
#include "gamedef.h"
#include "settings.h"
#include "log.h"
#include "porting.h"
#include "scripting_server.h"
#include "server.h"
#include "remoteplayer.h"
#include "server/player_sao.h"
#include "server/luaentity_sao.h"
#include "nodedef.h"
#include "nodemetadata.h"
#include "util/numeric.h"
#include "profiler.h"
#include "server/fm_mob_birth_journal.h"
#include "server/fm_mob_limits.h"
#include "server/fm_mob_reproduction.h"
#include "server/fm_mob_path.h"
#include "contrib/itemsao.h"

#include <algorithm>
#include <cmath>
#include <exception>
#include <functional>
#include <iterator>

// fm:
bool FmMobEnvironment::saveMobMapBlock(MapBlock *block)
{
	if (!block)
		return false;
	try {
		if (m_env.m_map->saveBlock(block))
			return true;
		warningstream << "[fm_mob] mapblock checkpoint rejected at " << block->getPos()
					  << std::endl;
		return false;
	} catch (const std::exception &e) {
		warningstream << "[fm_mob] mapblock checkpoint failed at " << block->getPos()
					  << ": " << e.what() << std::endl;
		return false;
	}
}
// ===

// Keep the block's active static snapshot aligned with state changes that can
// affect item ownership before ordinary deactivation serializes the object.
void FmMobEnvironment::syncActiveObjectStaticState(ServerActiveObject *object)
{
	if (!object || !object->m_static_exists ||
			m_env.getActiveObject(object->getId(), true) != object)
		return;
	MapBlock *block = m_env.m_map->emergeBlock(object->m_static_block, false);
	if (!block)
		return;

	if (object->isPendingRemoval()) {
		block->m_static_objects.remove(object->getId());
		object->m_static_exists = false;
	} else {
		StaticObject current(object, object->getBasePosition());
		block->m_static_objects.setActive(object->getId(), current);
	}
	block->raiseModified(MOD_STATE_WRITE_NEEDED, MOD_REASON_STATIC_DATA_CHANGED, true);
}

bool FmMobEnvironment::checkpointActiveObjectPair(
		ServerActiveObject *first, ServerActiveObject *second)
{
	if (!first || !second || first == second ||
			m_env.getActiveObject(first->getId(), true) != first ||
			m_env.getActiveObject(second->getId(), true) != second)
		return false;
	const bool first_persisted = first->m_static_exists || first->isPendingRemoval();
	const bool second_persisted = second->m_static_exists || second->isPendingRemoval();
	if (!first_persisted || !second_persisted || !first->isStaticAllowed() ||
			!second->isStaticAllowed())
		return false;
	const v3bpos_t first_block(
			first->m_static_block.X, first->m_static_block.Y, first->m_static_block.Z);
	const v3bpos_t second_block(
			second->m_static_block.X, second->m_static_block.Y, second->m_static_block.Z);
	syncActiveObjectStaticState(first);
	syncActiveObjectStaticState(second);
	MapBlock *first_mapblock = m_env.m_map->emergeBlock(first_block, false);
	const bool first_saved = first_mapblock && saveMobMapBlock(first_mapblock);
	if (first_block == second_block)
		return first_saved;
	MapBlock *second_mapblock = m_env.m_map->emergeBlock(second_block, false);
	const bool second_saved = second_mapblock && saveMobMapBlock(second_mapblock);
	return first_saved && second_saved;
}

// fm:
void FmMobEnvironment::queueMobFoodTransferReplay(const v3bpos_t &block_pos)
{
	if (m_food_transfer_replay_blocks.insert(block_pos).second)
		m_food_transfer_replay_queue.push_back(block_pos);
}
// ===

std::uint64_t FmMobEnvironment::prepareMobFoodTransferPair(
		ServerActiveObject *first, ServerActiveObject *second, bool second_is_new)
{
	if (!first || !second || first == second ||
			m_env.getActiveObject(first->getId(), true) != first ||
			m_env.getActiveObject(second->getId(), true) != second)
		return 0;
	// fm:
	// Birth replay owns parent state until its prepared journal is cleared.
	auto has_pending_birth = [](ServerActiveObject *object) {
		auto *mob = dynamic_cast<FmMobSAO *>(object);
		return mob && mob->getDeferredBirthId() != 0;
	};
	if (has_pending_birth(first) || has_pending_birth(second))
		return 0;
	// ===
	auto ensureStatic = [&](ServerActiveObject *object) {
		if (!object->isStaticAllowed())
			return true;
		if (object->m_static_exists || object->isPendingRemoval())
			return true;
		const v3bpos_t block_pos =
				getNodeBlockPos(oposToPos(object->getBasePosition(), BS));
		auto *block = m_env.m_map->emergeBlock(block_pos, false);
		if (!block)
			return false;
		StaticObject snapshot(object, oposToV3f(object->getBasePosition()));
		block->m_static_objects.setActive(object->getId(), snapshot);
		block->raiseModified(
				MOD_STATE_WRITE_NEEDED, MOD_REASON_STATIC_DATA_CHANGED, true);
		object->m_static_exists = true;
		object->m_static_block = v3s16(block_pos.X, block_pos.Y, block_pos.Z);
		return true;
	};
	if (!ensureStatic(first) || !ensureStatic(second))
		return 0;
	syncActiveObjectStaticState(first);
	syncActiveObjectStaticState(second);

	static std::uint64_t next_transfer_id =
			static_cast<std::uint64_t>(
					std::chrono::steady_clock::now().time_since_epoch().count()) |
			1;
	FmMobFoodTransferJournalEntry entry;
	entry.object_guids = {{first->getGUID(), second->getGUID()}};
	ServerActiveObject *objects[] = {first, second};
	for (std::size_t i = 0; i < 2; ++i) {
		auto *object = objects[i];
		const v3opos_t position = object->getBasePosition();
		entry.blocks[i] =
				object->isStaticAllowed() && object->m_static_exists
						? v3bpos_t(object->m_static_block.X, object->m_static_block.Y,
								  object->m_static_block.Z)
						: getNodeBlockPos(oposToPos(position, BS));
		entry.positions[i] = position;
		if (object->isPendingRemoval() || !object->isStaticAllowed() ||
				(i == 1 && second_is_new))
			continue;
		auto *object_block = m_env.m_map->emergeBlock(entry.blocks[i], false);
		if (!object_block)
			return 0;
		auto snapshot =
				object_block->m_static_objects.getAllActives().find(object->getId());
		if (snapshot == object_block->m_static_objects.getAllActives().end())
			return 0;
		entry.object_types[i] = snapshot->second.type;
		entry.positions[i] = v3fToOpos(snapshot->second.pos);
		entry.static_data[i] = snapshot->second.data;
	}
	MapBlock *blocks[2] = {m_env.m_map->emergeBlock(entry.blocks[0], false),
			m_env.m_map->emergeBlock(entry.blocks[1], false)};
	if (!blocks[0] || !blocks[1])
		return false;
	FmMobBirthJournal existing_journals[2];
	if (!fm_mob_birth_journal::decode(
				blocks[0]->getStoredStaticData(), &existing_journals[0]) ||
			!fm_mob_birth_journal::decode(
					blocks[1]->getStoredStaticData(), &existing_journals[1]))
		return false;
	for (const auto &journal : existing_journals) {
		for (const auto &pending : journal.entries)
			for (const auto &guid : entry.object_guids)
				for (std::size_t parent = 0; parent < pending.parent_count; ++parent)
					if (pending.parent_guids[parent] == guid)
						return 0;
		for (const auto &pending : journal.food_transfers)
			for (const auto &existing_guid : pending.object_guids)
				for (const auto &guid : entry.object_guids)
					if (existing_guid == guid)
						return 0;
		for (const auto &pending : journal.node_food)
			for (const auto &guid : entry.object_guids)
				if (pending.mob_guid == guid)
					return 0;
	}
	auto idInUse = [&](std::uint64_t id) {
		for (const auto &journal : existing_journals)
			if (std::any_of(journal.food_transfers.begin(), journal.food_transfers.end(),
						[&](const auto &candidate) {
							return candidate.transfer_id == id;
						}))
				return true;
		return false;
	};
	do {
		entry.transfer_id = next_transfer_id++;
	} while (idInUse(entry.transfer_id));
	if (!fm_mob_birth_journal::valid(entry))
		return false;
	auto writeIntent = [&](MapBlock *block) {
		FmMobBirthJournal journal;
		if (!fm_mob_birth_journal::decode(block->getStoredStaticData(), &journal))
			return false;
		journal.food_transfers.push_back(entry);
		std::string encoded;
		if (fm_mob_birth_journal::encode(journal, &encoded) !=
				FmMobBirthJournalResult::Ok)
			return false;
		return block->setStoredStaticData(encoded);
	};
	// fm:
	// Track in-memory intent writes separately from durable checkpoints. A failed
	// save can leave the journal pending in the loaded MapBlock and needs replay.
	bool first_intent_written = false;
	bool second_intent_written = false;
	bool first_prepared = false;
	bool second_prepared = false;
	if (blocks[0] == blocks[1]) {
		first_intent_written = writeIntent(blocks[0]);
		first_prepared = first_intent_written && saveMobMapBlock(blocks[0]);
		second_intent_written = first_intent_written;
		second_prepared = first_prepared;
	} else {
		first_intent_written = writeIntent(blocks[0]);
		first_prepared = first_intent_written && saveMobMapBlock(blocks[0]);
		second_intent_written = writeIntent(blocks[1]);
		second_prepared = second_intent_written && saveMobMapBlock(blocks[1]);
	}
	if (!first_prepared || !second_prepared) {
		// No caller mutation has happened yet. If one block may have persisted
		// the intent, replay it now to release both participants when possible.
		if (first_intent_written || second_intent_written) {
			MapBlock *prepared_block = first_intent_written ? blocks[0] : blocks[1];
			if (!replayMobFoodTransfers(prepared_block)) {
				queueMobFoodTransferReplay(entry.blocks[0]);
				queueMobFoodTransferReplay(entry.blocks[1]);
				warningstream
						<< "[fm_mob] incomplete food transfer prepare needs replay id="
						<< entry.transfer_id << std::endl;
			}
		}
		return 0;
	}
	// ===
	return entry.transfer_id;
}

// fm:
std::uint64_t FmMobEnvironment::prepareMobNodeFoodMutation(FmMobSAO *mob,
		const v3pos_t &node_pos, const MapNode &node, const MapNode &replacement)
{
	if (!mob || m_env.getActiveObject(mob->getId(), true) != mob ||
			!mob->isStaticAllowed() || !mob->m_static_exists ||
			m_env.m_map->getNodeTry(node_pos) != node)
		return 0;
	const v3bpos_t node_block_pos = getNodeBlockPos(node_pos);
	const v3bpos_t mob_block_pos(
			mob->m_static_block.X, mob->m_static_block.Y, mob->m_static_block.Z);
	if (node_block_pos == mob_block_pos)
		return 0;
	auto node_block = m_env.m_map->emergeBlock(node_block_pos, false);
	auto mob_block = m_env.m_map->emergeBlock(mob_block_pos, false);
	if (!node_block || !mob_block)
		return 0;
	const auto &node_features = m_env.m_server->ndef()->get(node);
	const auto &replacement_features = m_env.m_server->ndef()->get(replacement);
	if (node_features.has_on_destruct || node_features.has_after_destruct ||
			replacement_features.has_on_construct)
		return 0;
	const v3pos_t relative_node = node_pos - node_block_pos * MAP_BLOCKSIZE;
	const v3s16 relative_metadata_position(static_cast<s16>(relative_node.X),
			static_cast<s16>(relative_node.Y), static_cast<s16>(relative_node.Z));
	if (node_block->m_node_metadata.get(relative_metadata_position))
		return 0;
	syncActiveObjectStaticState(mob);
	const auto active_snapshot =
			mob_block->m_static_objects.getAllActives().find(mob->getId());
	if (active_snapshot == mob_block->m_static_objects.getAllActives().end() ||
			active_snapshot->second.type != mob->getType())
		return 0;

	static std::uint64_t next_transaction_id =
			static_cast<std::uint64_t>(
					std::chrono::steady_clock::now().time_since_epoch().count()) |
			1;
	FmMobNodeFoodJournalEntry entry;
	entry.blocks = {{node_block_pos, mob_block_pos}};
	entry.node_position = node_pos;
	entry.node_content = node.getContent();
	entry.node_param1 = node.param1;
	entry.node_param2 = node.param2;
	entry.mob_type = active_snapshot->second.type;
	entry.mob_position = v3fToOpos(active_snapshot->second.pos);
	entry.mob_guid = mob->getGUID();
	entry.mob_static_data = active_snapshot->second.data;
	FmMobBirthJournal journals[2];
	MapBlock *blocks[2] = {node_block, mob_block};
	for (std::size_t i = 0; i < 2; ++i) {
		if (!fm_mob_birth_journal::decode(blocks[i]->getStoredStaticData(), &journals[i]))
			return 0;
		for (const auto &pending : journals[i].entries)
			for (std::size_t parent = 0; parent < pending.parent_count; ++parent)
				if (pending.parent_guids[parent] == entry.mob_guid)
					return 0;
		for (const auto &pending : journals[i].node_food)
			if (pending.mob_guid == entry.mob_guid || pending.node_position == node_pos)
				return 0;
		for (const auto &pending : journals[i].food_transfers)
			for (const auto &guid : pending.object_guids)
				if (guid == entry.mob_guid)
					return 0;
	}
	do {
		entry.transaction_id = next_transaction_id++;
	} while (std::any_of(journals[0].node_food.begin(), journals[0].node_food.end(),
					 [&](const auto &candidate) {
						 return candidate.transaction_id == entry.transaction_id;
					 }) ||
			 std::any_of(journals[1].node_food.begin(), journals[1].node_food.end(),
					 [&](const auto &candidate) {
						 return candidate.transaction_id == entry.transaction_id;
					 }));
	if (!fm_mob_birth_journal::valid(entry))
		return 0;
	bool written[2] = {};
	bool saved[2] = {};
	for (std::size_t i = 0; i < 2; ++i) {
		journals[i].node_food.push_back(entry);
		std::string encoded;
		written[i] = fm_mob_birth_journal::encode(journals[i], &encoded) ==
							 FmMobBirthJournalResult::Ok &&
					 blocks[i]->setStoredStaticData(encoded);
		saved[i] = written[i] && saveMobMapBlock(blocks[i]);
		if (!saved[i])
			break;
	}
	if (!saved[0] || !saved[1]) {
		if (written[0] || written[1]) {
			// No world mutation has happened yet. Replay clears whichever intent
			// copy reached storage and leaves the original node and mob state.
			queueMobFoodTransferReplay(node_block_pos);
			queueMobFoodTransferReplay(mob_block_pos);
		}
		return 0;
	}
	return entry.transaction_id;
}

bool FmMobEnvironment::finishMobNodeFoodMutation(
		std::uint64_t transaction_id, FmMobSAO *mob)
{
	if (!transaction_id || !mob || m_env.getActiveObject(mob->getId(), true) != mob)
		return false;
	std::vector<ServerActiveObjectPtr> active_objects;
	m_env.m_ao_manager.getAllObjects(active_objects);
	for (const auto &object : active_objects) {
		auto *candidate = dynamic_cast<FmMobSAO *>(object.get());
		if (!candidate || candidate->getGUID() != mob->getGUID())
			continue;
		const v3bpos_t mob_block_pos(candidate->m_static_block.X,
				candidate->m_static_block.Y, candidate->m_static_block.Z);
		auto block = m_env.m_map->emergeBlock(mob_block_pos, false);
		if (!block)
			return false;
		FmMobBirthJournal journal;
		if (!fm_mob_birth_journal::decode(block->getStoredStaticData(), &journal))
			return false;
		auto entry = std::find_if(journal.node_food.begin(), journal.node_food.end(),
				[&](const auto &pending) {
					return pending.transaction_id == transaction_id &&
						   pending.mob_guid == mob->getGUID();
				});
		if (entry == journal.node_food.end())
			continue;
		MapBlock *blocks[2] = {m_env.m_map->emergeBlock(entry->blocks[0], false),
				m_env.m_map->emergeBlock(entry->blocks[1], false)};
		if (!blocks[0] || !blocks[1]) {
			queueMobFoodTransferReplay(entry->blocks[0]);
			queueMobFoodTransferReplay(entry->blocks[1]);
			return false;
		}
		if (!mob->persistStaticState()) {
			queueMobFoodTransferReplay(entry->blocks[0]);
			queueMobFoodTransferReplay(entry->blocks[1]);
			return false;
		}
		if (!saveMobMapBlock(blocks[0]) ||
				(blocks[0] != blocks[1] && !saveMobMapBlock(blocks[1]))) {
			queueMobFoodTransferReplay(entry->blocks[0]);
			queueMobFoodTransferReplay(entry->blocks[1]);
			return false;
		}
		// Once both final states are checkpointed, clear the prepare record.
		// A failed cleanup save is safe: an in-session replay recognizes the
		// active mob and completes this committed state; a restart rolls it back.
		for (MapBlock *target : blocks) {
			FmMobBirthJournal target_journal;
			if (!fm_mob_birth_journal::decode(
						target->getStoredStaticData(), &target_journal)) {
				queueMobFoodTransferReplay(entry->blocks[0]);
				queueMobFoodTransferReplay(entry->blocks[1]);
				return false;
			}
			target_journal.node_food.erase(
					std::remove_if(target_journal.node_food.begin(),
							target_journal.node_food.end(),
							[&](const auto &pending) {
								return pending.transaction_id == transaction_id;
							}),
					target_journal.node_food.end());
			std::string encoded;
			if (fm_mob_birth_journal::encode(target_journal, &encoded) !=
							FmMobBirthJournalResult::Ok ||
					!target->setStoredStaticData(encoded) || !saveMobMapBlock(target)) {
				queueMobFoodTransferReplay(entry->blocks[0]);
				queueMobFoodTransferReplay(entry->blocks[1]);
				return false;
			}
		}
		return true;
	}
	return false;
}
// ===

bool FmMobEnvironment::finishMobFoodTransferPair(
		std::uint64_t transfer_id, ServerActiveObject *first, ServerActiveObject *second)
{
	if (!transfer_id || !first || !second || first == second ||
			m_env.getActiveObject(first->getId(), true) != first ||
			m_env.getActiveObject(second->getId(), true) != second)
		return false;
	// fm:
	// The caller has already changed the participants after durable prepare.
	// Record them before any fallible block lookup so every failure retries forward.
	FmMobEnvironment::FmMobFoodTransferCommitRetry &commit =
			m_food_transfer_commit_retries[transfer_id];
	commit.object_ids = {{first->getId(), second->getId()}};
	commit.object_guids = {{first->getGUID(), second->getGUID()}};
	m_food_transfer_commit_guids.insert(commit.object_guids[0]);
	m_food_transfer_commit_guids.insert(commit.object_guids[1]);
	auto clearCommitRetry = [&]() {
		m_food_transfer_commit_guids.erase(commit.object_guids[0]);
		m_food_transfer_commit_guids.erase(commit.object_guids[1]);
		m_food_transfer_commit_retries.erase(transfer_id);
	};
	// ===
	const v3bpos_t block_positions[2] = {
			first->isStaticAllowed() && first->m_static_exists
					? v3bpos_t(first->m_static_block.X, first->m_static_block.Y,
							  first->m_static_block.Z)
					: getNodeBlockPos(oposToPos(first->getBasePosition(), BS)),
			second->isStaticAllowed() && second->m_static_exists
					? v3bpos_t(second->m_static_block.X, second->m_static_block.Y,
							  second->m_static_block.Z)
					: getNodeBlockPos(oposToPos(second->getBasePosition(), BS))};
	MapBlock *blocks[2] = {m_env.m_map->emergeBlock(block_positions[0], false),
			m_env.m_map->emergeBlock(block_positions[1], false)};
	// fm:
	if (!blocks[0] || !blocks[1]) {
		queueMobFoodTransferReplay(block_positions[0]);
		queueMobFoodTransferReplay(block_positions[1]);
		return false;
	}
	// ===
	bool journal_found = false;
	for (MapBlock *block : {blocks[0], blocks[1]}) {
		FmMobBirthJournal journal;
		if (!fm_mob_birth_journal::decode(block->getStoredStaticData(), &journal)) {
			clearCommitRetry();
			queueMobFoodTransferReplay(block_positions[0]);
			queueMobFoodTransferReplay(block_positions[1]);
			return false;
		}
		for (const auto &candidate : journal.food_transfers) {
			if (candidate.transfer_id != transfer_id)
				continue;
			if (candidate.object_guids[0] != first->getGUID() ||
					candidate.object_guids[1] != second->getGUID()) {
				clearCommitRetry();
				queueMobFoodTransferReplay(block_positions[0]);
				queueMobFoodTransferReplay(block_positions[1]);
				return false;
			}
			journal_found = true;
		}
	}
	// fm:
	if (!journal_found) {
		clearCommitRetry();
		queueMobFoodTransferReplay(block_positions[0]);
		queueMobFoodTransferReplay(block_positions[1]);
		return false;
	}
	syncActiveObjectStaticState(first);
	syncActiveObjectStaticState(second);
	// fm:
	if (!saveMobMapBlock(blocks[0]) ||
			(blocks[0] != blocks[1] && !saveMobMapBlock(blocks[1]))) {
		queueMobFoodTransferReplay(block_positions[0]);
		queueMobFoodTransferReplay(block_positions[1]);
		return false;
	}
	// ===

	auto clearIntent = [&](MapBlock *block) {
		FmMobBirthJournal journal;
		if (!fm_mob_birth_journal::decode(block->getStoredStaticData(), &journal))
			return false;
		journal.food_transfers.erase(std::remove_if(journal.food_transfers.begin(),
											 journal.food_transfers.end(),
											 [&](const auto &candidate) {
												 return candidate.transfer_id ==
														transfer_id;
											 }),
				journal.food_transfers.end());
		std::string encoded;
		return fm_mob_birth_journal::encode(journal, &encoded) ==
					   FmMobBirthJournalResult::Ok &&
			   block->setStoredStaticData(encoded);
	};
	const bool first_cleared = clearIntent(blocks[0]) && saveMobMapBlock(blocks[0]);
	const bool second_cleared =
			blocks[0] == blocks[1] ? first_cleared
								   : clearIntent(blocks[1]) && saveMobMapBlock(blocks[1]);
	// fm:
	if (!first_cleared || !second_cleared) {
		queueMobFoodTransferReplay(block_positions[0]);
		queueMobFoodTransferReplay(block_positions[1]);
		return false;
	}
	// ===
	clearCommitRetry();
	return true;
}

bool FmMobEnvironment::isMobFoodTransferCommitPending(const std::string &guid) const
{
	return m_food_transfer_commit_guids.find(guid) != m_food_transfer_commit_guids.end();
}

void FmMobEnvironment::deferMobFoodTransferAteCallback(
		std::uint64_t transfer_id, FmMobSAO *mob, const std::string &food_name)
{
	if (!transfer_id || !mob || food_name.empty() || food_name.size() > 256)
		return;
	auto retry = m_food_transfer_commit_retries.find(transfer_id);
	if (retry == m_food_transfer_commit_retries.end())
		return;
	const bool participant = std::any_of(retry->second.object_guids.begin(),
			retry->second.object_guids.end(),
			[&](const std::string &guid) { return guid == mob->getGUID(); });
	if (!participant)
		return;
	retry->second.eat_callback_object_id = mob->getId();
	retry->second.eat_callback_guid = mob->getGUID();
	retry->second.eat_callback_food = food_name;
}

bool FmMobEnvironment::abortMobFoodTransferPair(std::uint64_t transfer_id,
		ServerActiveObject *first, const std::string &second_guid)
{
	if (!transfer_id || !first || second_guid.empty() ||
			m_env.getActiveObject(first->getId(), true) != first)
		return false;
	const v3bpos_t block_pos =
			first->isStaticAllowed() && first->m_static_exists
					? v3bpos_t(first->m_static_block.X, first->m_static_block.Y,
							  first->m_static_block.Z)
					: getNodeBlockPos(oposToPos(first->getBasePosition(), BS));
	MapBlock *block = m_env.m_map->emergeBlock(block_pos, false);
	// fm:
	if (!block) {
		queueMobFoodTransferReplay(block_pos);
		return false;
	}
	// ===
	FmMobBirthJournal journal;
	if (!fm_mob_birth_journal::decode(block->getStoredStaticData(), &journal))
		return false;
	const bool matches = std::any_of(journal.food_transfers.begin(),
			journal.food_transfers.end(), [&](const auto &entry) {
				return entry.transfer_id == transfer_id &&
					   entry.object_guids[0] == first->getGUID() &&
					   entry.object_guids[1] == second_guid;
			});
	if (!matches)
		return false;
	if (replayMobFoodTransfers(block))
		return true;
	// fm:
	queueMobFoodTransferReplay(block_pos);
	for (const auto &entry : journal.food_transfers) {
		if (entry.transfer_id == transfer_id &&
				entry.object_guids[0] == first->getGUID() &&
				entry.object_guids[1] == second_guid) {
			queueMobFoodTransferReplay(entry.blocks[0]);
			queueMobFoodTransferReplay(entry.blocks[1]);
			break;
		}
	}
	// ===
	return false;
}

bool FmMobEnvironment::checkpointMobFoodTransferPair(
		ServerActiveObject *first, ServerActiveObject *second)
{
	const std::uint64_t transfer_id = prepareMobFoodTransferPair(first, second);
	return transfer_id && finishMobFoodTransferPair(transfer_id, first, second);
}

bool FmMobEnvironment::replayMobFoodTransfers(MapBlock *block)
{
	if (!block)
		return true;
	FmMobBirthJournal journal;
	if (!fm_mob_birth_journal::decode(block->getStoredStaticData(), &journal))
		return false;
	if (!journal.recognized ||
			(journal.food_transfers.empty() && journal.node_food.empty()))
		return true;
	// An unresolved transfer owns both participants. Replaying overlapping
	// transfers in different block orders could restore an older snapshot over
	// a newer one, so leave ambiguous records intact for recovery.
	for (std::size_t i = 0; i < journal.food_transfers.size(); ++i)
		for (std::size_t j = i + 1; j < journal.food_transfers.size(); ++j)
			for (const auto &left : journal.food_transfers[i].object_guids)
				for (const auto &right : journal.food_transfers[j].object_guids)
					if (left == right)
						return false;
	for (const auto &entry : journal.food_transfers) {
		if (!fm_mob_birth_journal::valid(entry))
			return false;
		if (block->getPos() != entry.blocks[0] && block->getPos() != entry.blocks[1])
			return false;
		MapBlock *targets[2] = {m_env.m_map->emergeBlock(entry.blocks[0], false),
				m_env.m_map->emergeBlock(entry.blocks[1], false)};
		if (!targets[0] || !targets[1])
			return false;
		for (MapBlock *target : targets) {
			FmMobBirthJournal other;
			if (!fm_mob_birth_journal::decode(target->getStoredStaticData(), &other))
				return false;
			for (const auto &candidate : other.food_transfers) {
				if (candidate.transfer_id != entry.transfer_id) {
					for (const auto &left : candidate.object_guids)
						for (const auto &right : entry.object_guids)
							if (left == right)
								return false;
					continue;
				}
				if (candidate.phase != entry.phase || candidate.blocks != entry.blocks ||
						candidate.object_guids != entry.object_guids ||
						candidate.object_types != entry.object_types ||
						candidate.positions != entry.positions ||
						candidate.static_data != entry.static_data)
					return false;
			}
		}
		std::vector<StaticObject> updated[2];
		for (std::size_t i = 0; i < 2; ++i) {
			MapBlock *target = targets[i];
			const auto active = target->m_static_objects.getAllActives();
			bool already_active = false;
			for (const auto &active_entry : active) {
				auto *object = m_env.getActiveObject(active_entry.first, true);
				if (!object || object->getGUID() != entry.object_guids[i])
					continue;
				if (already_active)
					return false;
				if (!entry.object_types[i] && object->isStaticAllowed()) {
					// A prepared transfer can describe an object that did not exist
					// before the transaction (for example, a newly spawned food drop).
					// A non-persistent live participant is not part of the durable
					// snapshot and must remain active during same-session recovery.
					if (!object->isPendingRemoval())
						object->markForRemoval();
				} else if (entry.object_types[i]) {
					std::string current_data;
					object->getStaticData(&current_data);
					if (object->getType() != entry.object_types[i] ||
							current_data != entry.static_data[i] ||
							object->getBasePosition() != entry.positions[i])
						return false;
				}
				already_active = true;
			}
			auto &result = updated[i];
			bool found = false;
			const auto &stored = i == 1 && targets[0] == targets[1]
										 ? updated[0]
										 : target->m_static_objects.getAllStored();
			for (const auto &snapshot : stored) {
				bool matches = false;
				try {
					auto existing =
							m_env.createSAO(static_cast<ActiveObjectType>(snapshot.type),
									snapshot.pos, snapshot.data);
					if (existing)
						matches = existing->getGUID() == entry.object_guids[i];
				} catch (const std::exception &) {
					return false;
				}
				if (!matches) {
					result.push_back(snapshot);
					continue;
				}
				if (found)
					return false;
				found = true;
				if (entry.object_types[i] && !already_active)
					result.emplace_back();
				if (entry.object_types[i] && !already_active) {
					auto &replacement = result.back();
					replacement.type = entry.object_types[i];
					replacement.pos = oposToV3f(entry.positions[i]);
					replacement.data = entry.static_data[i];
				}
			}
			if (!found && entry.object_types[i] && !already_active) {
				StaticObject replacement;
				replacement.type = entry.object_types[i];
				replacement.pos = oposToV3f(entry.positions[i]);
				replacement.data = entry.static_data[i];
				result.push_back(std::move(replacement));
			}
		}
		for (std::size_t i = 0; i < 2; ++i) {
			if (i == 0 && targets[0] == targets[1])
				continue;
			targets[i]->m_static_objects.clearStored();
			for (const auto &snapshot : updated[i])
				targets[i]->m_static_objects.pushStored(snapshot);
		}
		if (!saveMobMapBlock(targets[0]) ||
				(targets[0] != targets[1] && !saveMobMapBlock(targets[1])))
			return false;
	}
	for (const auto &entry : journal.food_transfers) {
		for (const auto &position : entry.blocks) {
			MapBlock *target = m_env.m_map->emergeBlock(position, false);
			if (!target)
				return false;
			FmMobBirthJournal target_journal;
			if (!fm_mob_birth_journal::decode(
						target->getStoredStaticData(), &target_journal))
				return false;
			if (!target_journal.recognized)
				continue;
			target_journal.food_transfers.erase(
					std::remove_if(target_journal.food_transfers.begin(),
							target_journal.food_transfers.end(),
							[&](const auto &candidate) {
								return candidate.transfer_id == entry.transfer_id;
							}),
					target_journal.food_transfers.end());
			std::string encoded;
			if (fm_mob_birth_journal::encode(target_journal, &encoded) !=
							FmMobBirthJournalResult::Ok ||
					!target->setStoredStaticData(encoded) || !saveMobMapBlock(target))
				return false;
		}
	}
	for (const auto &entry : journal.node_food) {
		const v3bpos_t owner(block->getPos().X, block->getPos().Y, block->getPos().Z);
		if (owner != entry.blocks[0] && owner != entry.blocks[1])
			return false;
		MapBlock *targets[2] = {m_env.m_map->emergeBlock(entry.blocks[0], false),
				m_env.m_map->emergeBlock(entry.blocks[1], false)};
		if (!targets[0] || !targets[1])
			return false;
		for (MapBlock *target : targets) {
			FmMobBirthJournal other;
			if (!fm_mob_birth_journal::decode(target->getStoredStaticData(), &other))
				return false;
			for (const auto &candidate : other.node_food) {
				if (candidate.transaction_id != entry.transaction_id)
					continue;
				if (candidate.blocks != entry.blocks ||
						candidate.node_position != entry.node_position ||
						candidate.node_content != entry.node_content ||
						candidate.node_param1 != entry.node_param1 ||
						candidate.node_param2 != entry.node_param2 ||
						candidate.mob_type != entry.mob_type ||
						candidate.mob_position != entry.mob_position ||
						candidate.mob_guid != entry.mob_guid ||
						candidate.mob_static_data != entry.mob_static_data)
					return false;
			}
		}
		std::vector<ServerActiveObjectPtr> active_objects;
		m_env.m_ao_manager.getAllObjects(active_objects);
		FmMobSAO *active_mob = nullptr;
		for (const auto &object : active_objects) {
			if (!object || object->getGUID() != entry.mob_guid)
				continue;
			auto *candidate = dynamic_cast<FmMobSAO *>(object.get());
			if (!candidate || object->getType() != entry.mob_type || active_mob)
				return false;
			active_mob = candidate;
			// An active matching mob means this is an in-session retry after the
			// bite changed its state. Keep that live state and checkpoint it below.
			// After restart there is no active object yet, so replay restores the
			// prepared pre-bite snapshot instead.
		}
		MapBlock *mob_block = targets[1];
		if (!active_mob) {
			std::vector<StaticObject> updated;
			updated.reserve(mob_block->m_static_objects.getAllStored().size() + 1);
			bool found = false;
			for (const auto &stored : mob_block->m_static_objects.getAllStored()) {
				bool matches = false;
				try {
					auto existing =
							m_env.createSAO(static_cast<ActiveObjectType>(stored.type),
									stored.pos, stored.data);
					matches = existing && existing->getGUID() == entry.mob_guid;
				} catch (const std::exception &) {
					return false;
				}
				if (!matches) {
					updated.push_back(stored);
					continue;
				}
				if (found || stored.type != entry.mob_type)
					return false;
				found = true;
			}
			StaticObject restored;
			restored.type = entry.mob_type;
			restored.pos = oposToV3f(entry.mob_position);
			restored.data = entry.mob_static_data;
			updated.push_back(std::move(restored));
			mob_block->m_static_objects.clearStored();
			for (const auto &stored : updated)
				mob_block->m_static_objects.pushStored(stored);
		}
		const MapNode old_node(entry.node_content, entry.node_param1, entry.node_param2);
		if (!active_mob && m_env.m_map->getNodeTry(entry.node_position) != old_node &&
				!m_env.setNode(entry.node_position, old_node, -1, true))
			return false;
		if (active_mob && !active_mob->persistStaticState())
			return false;
		if (!saveMobMapBlock(targets[0]) ||
				(targets[0] != targets[1] && !saveMobMapBlock(targets[1])))
			return false;
		for (MapBlock *target : targets) {
			FmMobBirthJournal target_journal;
			if (!fm_mob_birth_journal::decode(
						target->getStoredStaticData(), &target_journal))
				return false;
			target_journal.node_food.erase(
					std::remove_if(target_journal.node_food.begin(),
							target_journal.node_food.end(),
							[&](const auto &candidate) {
								return candidate.transaction_id == entry.transaction_id;
							}),
					target_journal.node_food.end());
			std::string encoded;
			if (fm_mob_birth_journal::encode(target_journal, &encoded) !=
							FmMobBirthJournalResult::Ok ||
					!target->setStoredStaticData(encoded) || !saveMobMapBlock(target))
				return false;
		}
	}
	return true;
}

void FmMobEnvironment::retryMobFoodTransferActivations()
{
	static constexpr std::size_t RETRIES_PER_STEP = 4;
	const std::size_t pending =
			std::min(RETRIES_PER_STEP, m_food_transfer_replay_queue.size());
	for (std::size_t attempt = 0; attempt < pending; ++attempt) {
		const v3bpos_t block_pos = m_food_transfer_replay_queue.front();
		m_food_transfer_replay_queue.pop_front();
		if (!m_env.isActiveBlock(block_pos)) {
			// Keep deferred recovery scheduled until the owning block is active.
			// Rotating only the queue length captured at step start prevents an
			// inactive block from consuming the whole retry budget in one step.
			m_food_transfer_replay_queue.push_back(block_pos);
			continue;
		}
		MapBlock *block = m_env.m_map->getBlockNoCreateNoEx(block_pos);
		if (!block) {
			m_food_transfer_replay_queue.push_back(block_pos);
			continue;
		}
		FmMobBirthJournal journal;
		if (!fm_mob_birth_journal::decode(block->getStoredStaticData(), &journal)) {
			// fm:
			// An unreadable journal cannot be completed in this process. Release
			// any matching in-memory freezes so live objects are not stranded.
			for (auto retry = m_food_transfer_commit_retries.begin();
					retry != m_food_transfer_commit_retries.end();) {
				bool owns_block = false;
				for (u16 object_id : retry->second.object_ids) {
					auto *object = m_env.getActiveObject(object_id, true);
					if (!object)
						continue;
					const v3bpos_t object_block =
							object->isStaticAllowed() && object->m_static_exists
									? v3bpos_t(object->m_static_block.X,
											  object->m_static_block.Y,
											  object->m_static_block.Z)
									: getNodeBlockPos(
											  oposToPos(object->getBasePosition(), BS));
					owns_block = owns_block || object_block == block_pos;
				}
				if (!owns_block) {
					++retry;
					continue;
				}
				m_food_transfer_commit_guids.erase(retry->second.object_guids[0]);
				m_food_transfer_commit_guids.erase(retry->second.object_guids[1]);
				retry = m_food_transfer_commit_retries.erase(retry);
			}
			// ===
			m_food_transfer_replay_blocks.erase(block_pos);
			m_env.activateObjects(block, 0);
			continue;
		}
		bool commit_retry_pending = false;
		for (const auto &entry : journal.food_transfers) {
			auto retry = m_food_transfer_commit_retries.find(entry.transfer_id);
			if (retry == m_food_transfer_commit_retries.end())
				continue;
			auto *first = m_env.getActiveObject(retry->second.object_ids[0], true);
			auto *second = m_env.getActiveObject(retry->second.object_ids[1], true);
			if (!first || !second || first->getGUID() != retry->second.object_guids[0] ||
					second->getGUID() != retry->second.object_guids[1]) {
				m_food_transfer_commit_guids.erase(retry->second.object_guids[0]);
				m_food_transfer_commit_guids.erase(retry->second.object_guids[1]);
				m_food_transfer_commit_retries.erase(retry);
				continue;
			}
			const u16 eat_callback_object_id = retry->second.eat_callback_object_id;
			const std::string eat_callback_guid = retry->second.eat_callback_guid;
			const std::string eat_callback_food = retry->second.eat_callback_food;
			if (!finishMobFoodTransferPair(entry.transfer_id, first, second)) {
				queueMobFoodTransferReplay(block_pos);
				commit_retry_pending = true;
				break;
			}
			// finishMobFoodTransferPair clears the journal in both participant blocks.
			if (!eat_callback_food.empty()) {
				auto *mob = dynamic_cast<FmMobSAO *>(
						m_env.getActiveObject(eat_callback_object_id, true));
				// fm: Deliver the deferred Lua event only for mobs that define the hook.
				if (mob && mob->getGUID() == eat_callback_guid && !mob->isGone() &&
						mob->getDefinition().has_on_eat_callback)
					m_env.getScriptIface()->fm_mob_Ate(
							eat_callback_object_id, eat_callback_food);
				// ===
			}
			break;
		}
		if (commit_retry_pending)
			continue;
		m_food_transfer_replay_blocks.erase(block_pos);
		m_env.activateObjects(block, 0);
	}
}
// ===
