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
// Avoid repeating the same corrupt native-mob static-data diagnostic every
// time its block is activated. Keep only a bounded set of recent signatures.
bool FmMobEnvironment::shouldLogFmMobActivationFailure(const StaticObject &object)
{
	static constexpr std::size_t MAX_SIGNATURES = 256;
	static std::deque<std::size_t> recent;
	static std::unordered_set<std::size_t> known;

	const auto signature = std::hash<std::string>{}(object.data);
	if (known.count(signature))
		return false;
	if (recent.size() == MAX_SIGNATURES) {
		known.erase(recent.front());
		recent.pop_front();
	}
	recent.push_back(signature);
	known.insert(signature);
	return true;
}
// ===

// fm:
// Keep corrupt birth journals visible without logging the same payload on
// every bounded replay retry.
static bool shouldLogFmMobBirthJournalFailure(const std::string &payload)
{
	static constexpr std::size_t MAX_SIGNATURES = 256;
	static std::deque<std::size_t> recent;
	static std::unordered_set<std::size_t> known;
	const auto signature = std::hash<std::string>{}(payload);
	if (known.count(signature))
		return false;
	if (recent.size() == MAX_SIGNATURES) {
		known.erase(recent.front());
		recent.pop_front();
	}
	recent.push_back(signature);
	known.insert(signature);
	return true;
}
// ===

// fm:
// Prepared intents are written before parent costs. Reconcile only exact saved
// identities and counts; mismatches stay journaled for inspection or repair.
void FmMobEnvironment::replayMobBirths(MapBlock *block)
{
	if (!block)
		return;
	FmMobBirthJournal journal;
	const std::string journal_data = block->getStoredStaticData();
	if (!fm_mob_birth_journal::decode(journal_data, &journal)) {
		if (shouldLogFmMobBirthJournalFailure(journal_data))
			errorstream << "[fm_mob] event=birth_journal_unreadable block="
						<< block->getPos() << " bytes=" << journal_data.size()
						<< "; preserving payload and leaving parent locks for recovery"
						<< std::endl;
		return;
	}
	if (!journal.recognized || journal.entries.empty())
		return;
	for (std::size_t i = 0; i < journal.entries.size(); ++i) {
		const auto &left = journal.entries[i];
		for (std::size_t j = i + 1; j < journal.entries.size(); ++j) {
			const auto &right = journal.entries[j];
			bool conflict = left.birth_id == right.birth_id ||
							left.child_guid == right.child_guid;
			for (std::size_t left_id = 0; left_id <= left.parent_count && !conflict;
					++left_id) {
				const std::string &left_guid = left_id == left.parent_count
													   ? left.child_guid
													   : left.parent_guids[left_id];
				for (std::size_t right_id = 0; right_id <= right.parent_count;
						++right_id) {
					const std::string &right_guid =
							right_id == right.parent_count ? right.child_guid
														   : right.parent_guids[right_id];
					if (left_guid == right_guid) {
						conflict = true;
						break;
					}
				}
			}
			if (conflict) {
				errorstream << "[fm_mob] event=birth_journal_conflict block="
							<< block->getPos() << " birth_a=" << left.birth_id
							<< " birth_b=" << right.birth_id << std::endl;
				return;
			}
		}
	}
	const std::string original_journal_data = block->getStoredStaticData();
	struct MobGuidReferences
	{
		FmMobSAO *active = nullptr;
		size_t active_count = 0;
		size_t stored_count = 0;
	};
	auto readStoredMobGuid = [](const std::string &data, std::string *guid) {
		const auto *bytes = reinterpret_cast<const u8 *>(data.data());
		const size_t size = data.size();
		if (size < 1 || readU8(bytes) < 1)
			return false;
		size_t offset = 1;
		if (size - offset < 2)
			return false;
		const size_t name_size = readU16(bytes + offset);
		offset += 2;
		if (name_size > size - offset)
			return false;
		offset += name_size;
		if (size - offset < 4)
			return false;
		const size_t state_size = readU32(bytes + offset);
		offset += 4;
		if (state_size > size - offset)
			return false;
		offset += state_size;
		// HP, velocity, yaw, and the static-data extension version.
		constexpr size_t STATIC_PREFIX_SIZE = 2 + 12 + 4 + 1;
		if (size - offset < STATIC_PREFIX_SIZE ||
				readU8(bytes + offset + STATIC_PREFIX_SIZE - 1) < 2)
			return false;
		offset += STATIC_PREFIX_SIZE;
		// Pitch and roll precede the 16-byte GUID in extension version 2.
		constexpr size_t ROTATION_SIZE = 2 * 4;
		constexpr size_t GUID_SIZE = 16;
		if (size - offset < ROTATION_SIZE + GUID_SIZE)
			return false;
		MyGUID parsed_guid;
		std::copy_n(reinterpret_cast<const char *>(bytes + offset + ROTATION_SIZE),
				GUID_SIZE, parsed_guid.bytes.begin());
		*guid = parsed_guid.base64();
		return !guid->empty();
	};
	std::unordered_map<std::string, MobGuidReferences> mob_guid_references;
	for (const auto &entry : journal.entries) {
		if (entry.phase != FmMobBirthJournalEntry::Phase::Prepared)
			continue;
		mob_guid_references.try_emplace(entry.child_guid);
		for (std::size_t parent = 0; parent < entry.parent_count; ++parent)
			mob_guid_references.try_emplace(entry.parent_guids[parent]);
	}
	if (!mob_guid_references.empty()) {
		// fm: Resolve journal participants through the maintained native-mob GUID index.
		for (auto &entry : mob_guid_references) {
			const auto [active_count, active_id] =
					m_mob_population_index.activeGuidMatch(entry.first);
			entry.second.active_count = active_count;
			if (active_count == 1) {
				auto *mob = dynamic_cast<FmMobSAO *>(m_env.getActiveObject(active_id));
				if (mob)
					entry.second.active = mob;
			}
		}
		// ===

		// A second durable copy in any currently loaded block is just as
		// ambiguous as a second active object. Do not apply a receipt to the
		// active instance while leaving a stale stored copy that can reactivate.
		std::vector<MapBlockPtr> loaded_blocks;
		{
			const auto blocks_lock = m_env.getMap().m_blocks.lock_shared_rec();
			loaded_blocks.reserve(m_env.getMap().m_blocks.size());
			for (const auto &block_entry : m_env.getMap().m_blocks)
				loaded_blocks.push_back(block_entry.second);
		}
		for (const MapBlockPtr &loaded_block : loaded_blocks) {
			if (!loaded_block)
				continue;
			for (const StaticObject &stored :
					loaded_block->m_static_objects.getAllStored()) {
				if (stored.type != ACTIVEOBJECT_TYPE_FM_MOB)
					continue;
				std::string guid;
				if (!readStoredMobGuid(stored.data, &guid))
					continue;
				auto found = mob_guid_references.find(guid);
				if (found != mob_guid_references.end())
					found->second.stored_count =
							std::min<size_t>(2, found->second.stored_count + 1);
			}
		}
	}
	auto activeMobByGuid = [&](const std::string &guid, bool *duplicate) -> FmMobSAO * {
		if (duplicate)
			*duplicate = false;
		auto found = mob_guid_references.find(guid);
		if (found == mob_guid_references.end())
			return nullptr;
		const MobGuidReferences &references = found->second;
		const size_t total = references.active_count + references.stored_count;
		if (total > 1) {
			if (duplicate)
				*duplicate = true;
			return nullptr;
		}
		return references.active_count == 1 ? references.active : nullptr;
	};
	auto logBirthReplayRejected = [&](const FmMobBirthJournalEntry &entry,
										  const char *reason) {
		warningstream << "[fm_mob] event=birth_replay_rejected block=" << block->getPos()
					  << " birth=" << entry.birth_id << " reason=" << reason << std::endl;
	};
	std::vector<FmMobBirthJournalEntry> completed;
	for (const auto &entry : journal.entries) {
		if (entry.phase != FmMobBirthJournalEntry::Phase::Prepared)
			continue;
		if (!fm_mob_birth_journal::valid(entry)) {
			logBirthReplayRejected(entry, "invalid_entry");
			continue;
		}
		if (entry.child_block != block->getPos()) {
			logBirthReplayRejected(entry, "wrong_journal_block");
			continue;
		}

		bool duplicate_guid = false;
		FmMobSAO *child = activeMobByGuid(entry.child_guid, &duplicate_guid);
		// The child must have been present in the prepared block checkpoint and
		// activated normally. Never recreate it if activation failed: its record
		// may have moved to another block since the last durable checkpoint.
		if (!child) {
			if (duplicate_guid) {
				errorstream << "[fm_mob] event=birth_duplicate_active_guid guid="
							<< entry.child_guid << " block=" << block->getPos()
							<< std::endl;
			} else {
				queueMobBirthReplay(block->getPos());
			}
			continue;
		}
		if (child->getBirthIdentity() != entry.birth_id ||
				child->getName() != entry.species) {
			logBirthReplayRejected(entry, "child_identity_mismatch");
			continue;
		}
		if (!child->m_static_exists) {
			queueMobBirthReplay(block->getPos());
			continue;
		}
		const v3bpos_t child_static_block(child->m_static_block.X,
				child->m_static_block.Y, child->m_static_block.Z);

		bool first_parent_duplicate = false;
		bool second_parent_duplicate = false;
		FmMobSAO *first = activeMobByGuid(entry.parent_guids[0], &first_parent_duplicate);
		FmMobSAO *second = entry.parent_count == 1
								   ? first
								   : activeMobByGuid(entry.parent_guids[1],
											 &second_parent_duplicate);
		duplicate_guid = first_parent_duplicate || second_parent_duplicate;
		if (!first || !second) {
			if (duplicate_guid) {
				errorstream << "[fm_mob] event=birth_duplicate_active_parent block="
							<< block->getPos() << " birth=" << entry.birth_id
							<< std::endl;
			} else {
				queueMobBirthReplay(block->getPos());
			}
			continue;
		}
		if (!first->m_static_exists ||
				(entry.parent_count == 2 && !second->m_static_exists)) {
			queueMobBirthReplay(block->getPos());
			continue;
		}
		if ((entry.parent_count == 2 && first == second) ||
				(entry.parent_count == 1 && first != second) ||
				first->getName() != entry.species || second->getName() != entry.species) {
			logBirthReplayRejected(entry, "parent_identity_mismatch");
			continue;
		}
		if (!first->canDeferBirth(entry.birth_id) ||
				(entry.parent_count == 2 && !second->canDeferBirth(entry.birth_id))) {
			logBirthReplayRejected(entry, "parent_birth_lock_mismatch");
			continue;
		}
		if (!first->canApplyBirthReceipt(entry.birth_id, entry.parent_birth_counts[0]) ||
				(entry.parent_count == 2 && !second->canApplyBirthReceipt(entry.birth_id,
													entry.parent_birth_counts[1]))) {
			logBirthReplayRejected(entry, "parent_receipt_mismatch");
			continue;
		}
		if (fm_mob_birth_definition_hash(*first, *second, entry.parent_count) !=
				entry.definition_hash) {
			logBirthReplayRejected(entry, "definition_hash_mismatch");
			continue;
		}
		const v3bpos_t first_static_block(first->m_static_block.X,
				first->m_static_block.Y, first->m_static_block.Z);
		const v3bpos_t second_static_block(second->m_static_block.X,
				second->m_static_block.Y, second->m_static_block.Z);
		first->deferBirth(entry.birth_id, entry.child_block);
		if (entry.parent_count == 2)
			second->deferBirth(entry.birth_id, entry.child_block);
		if (!first->applyBirthReceipt(entry.birth_id, entry.parent_birth_counts[0])) {
			queueMobBirthReplay(block->getPos());
			continue;
		}
		// Applying the first receipt may succeed before the second one fails.
		// Receipts are idempotent, so retrying the prepared journal safely
		// finishes the second parent without charging the first parent twice.
		if (entry.parent_count == 2 && !second->applyBirthReceipt(entry.birth_id,
											   entry.parent_birth_counts[1])) {
			queueMobBirthReplay(block->getPos());
			continue;
		}
		first->syncStaticState();
		if (entry.parent_count == 2)
			second->syncStaticState();
		child->syncStaticState();
		std::vector<std::shared_ptr<MapBlock>> checkpoint_blocks;
		bool checkpoint_ready = true;
		for (const v3bpos_t &position :
				{entry.parent_blocks[0], entry.parent_blocks[1], entry.child_block,
						child_static_block, first_static_block, second_static_block}) {
			auto participant = m_env.getMap().getBlock(position, false, true);
			if (!participant) {
				checkpoint_ready = false;
				break;
			}
			if (std::none_of(checkpoint_blocks.begin(), checkpoint_blocks.end(),
						[&](const auto &existing) {
							return existing->getPos() == position;
						}))
				checkpoint_blocks.push_back(std::move(participant));
		}
		if (!checkpoint_ready) {
			queueMobBirthReplay(block->getPos());
			continue;
		}
		bool checkpoint_saved = true;
		for (const auto &participant : checkpoint_blocks) {
			if (!saveMobMapBlock(participant.get())) {
				checkpoint_saved = false;
				break;
			}
		}
		if (!checkpoint_saved) {
			queueMobBirthReplay(block->getPos());
			continue;
		}
		completed.push_back(entry);
	}

	if (completed.empty())
		return;
	if (!saveMobMapBlock(block)) {
		queueMobBirthReplay(block->getPos());
		return;
	}
	journal.entries.erase(std::remove_if(journal.entries.begin(), journal.entries.end(),
								  [&](const auto &entry) {
									  return std::any_of(completed.begin(),
											  completed.end(), [&](const auto &done) {
												  return done.birth_id == entry.birth_id;
											  });
								  }),
			journal.entries.end());
	std::string encoded;
	if (fm_mob_birth_journal::encode(journal, &encoded) != FmMobBirthJournalResult::Ok ||
			!block->setStoredStaticData(encoded) || !saveMobMapBlock(block)) {
		block->setStoredStaticData(original_journal_data);
		queueMobBirthReplay(block->getPos());
		errorstream << "[fm_mob] event=birth_journal_clear_failed block="
					<< block->getPos() << std::endl;
		return;
	}
	reconcileMobBirthDeferrals(block);
	for (const auto &entry : completed) {
		for (std::size_t parent = 0; parent < entry.parent_count; ++parent) {
			std::array<v3bpos_t, 2> parent_blocks = {
					entry.parent_blocks[parent], entry.parent_blocks[parent]};
			bool duplicate_parent = false;
			if (FmMobSAO *mob = activeMobByGuid(
						entry.parent_guids[parent], &duplicate_parent)) {
				if (mob->m_static_exists)
					parent_blocks[1] = v3bpos_t(mob->m_static_block.X,
							mob->m_static_block.Y, mob->m_static_block.Z);
			} else if (duplicate_parent) {
				errorstream
						<< "[fm_mob] event=birth_duplicate_active_parent_reconcile block="
						<< block->getPos() << " birth=" << entry.birth_id << std::endl;
			}
			for (std::size_t index = 0; index < parent_blocks.size(); ++index) {
				if (index == 1 && parent_blocks[1] == parent_blocks[0])
					continue;
				if (MapBlock *parent_block =
								m_env.m_map->getBlockNoCreateNoEx(parent_blocks[index])) {
					reconcileMobBirthDeferrals(parent_block);
				} else {
					queueMobBirthReplay(parent_blocks[index]);
				}
			}
		}
	}
}
// ===

void FmMobEnvironment::reconcileMobBirthDeferrals(MapBlock *mob_block)
{
	if (!mob_block)
		return;
	const v3bpos_t mob_block_pos(
			mob_block->getPos().X, mob_block->getPos().Y, mob_block->getPos().Z);
	std::vector<ServerActiveObjectPtr> objects;
	getAllActiveObjects(objects);
	for (const auto &object : objects) {
		auto *mob = dynamic_cast<FmMobSAO *>(object.get());
		if (!mob || mob->isGone() || !mob->m_static_exists ||
				v3bpos_t(mob->m_static_block.X, mob->m_static_block.Y,
						mob->m_static_block.Z) != mob_block_pos ||
				!mob->getDeferredBirthId())
			continue;
		auto owner = m_env.getMap().getBlock(mob->getDeferredBirthOwner(), false, true);
		if (!owner)
			continue;
		FmMobBirthJournal journal;
		if (!fm_mob_birth_journal::decode(owner->getStoredStaticData(), &journal) ||
				!journal.recognized)
			continue;
		const auto birth_id = mob->getDeferredBirthId();
		const bool pending = std::any_of(
				journal.entries.begin(), journal.entries.end(), [&](const auto &entry) {
					if (entry.birth_id != birth_id ||
							entry.child_block != mob->getDeferredBirthOwner())
						return false;
					for (std::size_t parent = 0; parent < entry.parent_count; ++parent) {
						if (entry.parent_guids[parent] == mob->getGUID())
							return true;
					}
					return false;
				});
		if (pending) {
			// The child journal may have been queued while its block was active,
			// then deferred because a participant was unavailable. Requeue it when
			// this locked parent becomes active so replay is retried after unloads
			// or other transient activation failures.
			queueMobBirthReplay(mob->getDeferredBirthOwner());
			continue;
		}
		const auto owner_pos = mob->getDeferredBirthOwner();
		if (!mob->clearDeferredBirth(birth_id))
			continue;
		mob->syncStaticState();
		if (!saveMobMapBlock(mob_block)) {
			mob->deferBirth(birth_id, owner_pos);
			mob->syncStaticState();
			queueMobBirthReplay(mob_block_pos);
		}
	}
}

void FmMobEnvironment::queueMobBirthReplay(const v3bpos_t &block_pos)
{
	if (m_mob_birth_replay_blocks.insert(block_pos).second)
		m_mob_birth_replay_queue.push_back(block_pos);
}

bool FmMobEnvironment::requestMobBirthReplay(const v3bpos_t &block_pos)
{
	MapBlock *block = m_env.m_map->getBlockNoCreateNoEx(block_pos);
	if (!block || !m_env.isActiveBlock(block_pos))
		return false;
	FmMobBirthJournal journal;
	if (!fm_mob_birth_journal::decode(block->getStoredStaticData(), &journal) ||
			!journal.recognized || journal.entries.empty())
		return false;
	queueMobBirthReplay(block_pos);
	return true;
}

// fm:
// Retry failed native records after the mapblock's one-time activation pass.
bool FmMobEnvironment::retryStoredNativeMobActivations(MapBlock *block)
{
	if (!block || block->isOrphan())
		return false;
	std::vector<StaticObject> retained;
	bool has_pending_native_mob = false;
	for (const StaticObject &stored : block->m_static_objects.getAllStored()) {
		if (stored.type != ACTIVEOBJECT_TYPE_FM_MOB) {
			retained.push_back(stored);
			continue;
		}
		if (!validStoredMobPosition(stored)) {
			if (shouldLogFmMobActivationFailure(stored))
				errorstream << "native mob activation retry rejected position: blockpos="
							<< block->getPos() << " p=" << stored.pos << std::endl;
			has_pending_native_mob = true;
			retained.push_back(stored);
			continue;
		}
		auto object = m_env.createSAO(
				static_cast<ActiveObjectType>(stored.type), stored.pos, stored.data);
		if (!object) {
			if (shouldLogFmMobActivationFailure(stored))
				errorstream
						<< "native mob activation retry could not construct object: blockpos="
						<< block->getPos() << " p=" << stored.pos << std::endl;
			has_pending_native_mob = true;
			retained.push_back(stored);
			continue;
		}
		object->m_static_exists = true;
		object->m_static_block = block->getPos();
		if (!m_env.addActiveObjectRaw(std::move(object), &stored, 0)) {
			if (shouldLogFmMobActivationFailure(stored))
				errorstream
						<< "native mob activation retry could not register object: blockpos="
						<< block->getPos() << " p=" << stored.pos << std::endl;
			has_pending_native_mob = true;
			retained.push_back(stored);
		}
		if (block->isOrphan())
			return has_pending_native_mob;
	}
	block->m_static_objects.clearStored();
	for (const StaticObject &stored : retained)
		block->m_static_objects.pushStored(stored);
	return has_pending_native_mob;
}
// ===

void FmMobEnvironment::retryMobBirthActivations(float dtime)
{
	m_mob_birth_replay_elapsed += std::clamp(dtime, 0.0f, 1.0f);
	if (m_mob_birth_replay_elapsed < 1.0f)
		return;
	const float elapsed = m_mob_birth_replay_elapsed;
	m_mob_birth_replay_elapsed = 0.0f;
	static constexpr std::size_t RETRIES_PER_STEP = 4;
	const std::size_t attempts =
			std::min(RETRIES_PER_STEP, m_mob_birth_replay_queue.size());
	for (auto it = m_mob_activation_retry_state.begin();
			it != m_mob_activation_retry_state.end();) {
		it->second.elapsed += elapsed;
		const float retry_delay = std::min(300.0f,
				1.0f + static_cast<float>(1u << std::min(it->second.failures, 8u)));
		if (it->second.elapsed >= retry_delay) {
			it->second.elapsed = 0.0f;
			queueMobBirthReplay(it->first);
		}
		++it;
	}
	for (std::size_t attempt = 0; attempt < attempts; ++attempt) {
		const v3bpos_t block_pos = m_mob_birth_replay_queue.front();
		m_mob_birth_replay_queue.pop_front();
		m_mob_birth_replay_blocks.erase(block_pos);
		if (!m_env.isActiveBlock(block_pos)) {
			queueMobBirthReplay(block_pos);
			continue;
		}
		MapBlock *block = m_env.m_map->getBlockNoCreateNoEx(block_pos);
		if (block) {
			const bool pending_activation = retryStoredNativeMobActivations(block);
			replayMobBirths(block);
			reconcileMobBirthDeferrals(block);
			if (pending_activation) {
				auto retry_it = m_mob_activation_retry_state.find(block_pos);
				if (retry_it != m_mob_activation_retry_state.end()) {
					retry_it->second.failures =
							std::min(retry_it->second.failures + 1, 8u);
					retry_it->second.elapsed = 0.0f;
				} else if (m_mob_activation_retry_state.size() < 4096) {
					FmMobEnvironment::FmMobActivationRetryState retry;
					retry.failures = 1;
					m_mob_activation_retry_state.emplace(block_pos, retry);
				}
			} else {
				m_mob_activation_retry_state.erase(block_pos);
			}
		} else {
			queueMobBirthReplay(block_pos);
		}
	}
}

bool FmMobEnvironment::validStoredMobPosition(const StaticObject &stored)
{
	const float max_pos = MAX_MAP_GENERATION_LIMIT * BS;
	const auto &pos = stored.pos;
	return std::isfinite(pos.X) && std::isfinite(pos.Y) && std::isfinite(pos.Z) &&
		   std::abs(pos.X) <= max_pos && std::abs(pos.Y) <= max_pos &&
		   std::abs(pos.Z) <= max_pos &&
		   std::abs(pos.X) <= fm_mob_limits::max_position_world &&
		   std::abs(pos.Y) <= fm_mob_limits::max_position_world &&
		   std::abs(pos.Z) <= fm_mob_limits::max_position_world;
}

bool FmMobEnvironment::retainInvalidStoredMob(
		MapBlock *block, const StaticObject &stored, std::vector<StaticObject> &retained)
{
	if (stored.type != ACTIVEOBJECT_TYPE_FM_MOB || validStoredMobPosition(stored))
		return false;
	if (shouldLogFmMobActivationFailure(stored))
		errorstream << "activateObjects rejected native mob static position: blockpos="
					<< block->getPos() << " p=" << stored.pos << std::endl;
	retained.push_back(stored);
	return true;
}

bool FmMobEnvironment::shouldLogStaticActivationFailure(const StaticObject &stored)
{
	return stored.type != ACTIVEOBJECT_TYPE_FM_MOB ||
		   shouldLogFmMobActivationFailure(stored);
}

void FmMobEnvironment::retainUnregisteredMob(
		MapBlock *block, const StaticObject &stored, std::vector<StaticObject> &retained)
{
	if (stored.type != ACTIVEOBJECT_TYPE_FM_MOB)
		return;
	if (shouldLogFmMobActivationFailure(stored))
		errorstream << "activateObjects could not register native mob: blockpos="
					<< block->getPos() << " p=" << stored.pos << std::endl;
	retained.push_back(stored);
}

void FmMobEnvironment::finishBlockActivation(
		MapBlock *block, const std::vector<StaticObject> &retained)
{
	if (std::any_of(retained.begin(), retained.end(), [](const auto &stored) {
			return stored.type == ACTIVEOBJECT_TYPE_FM_MOB;
		})) {
		const auto pos = block->getPos();
		queueMobBirthReplay(v3bpos_t(pos.X, pos.Y, pos.Z));
	}
	replayMobBirths(block);
	reconcileMobBirthDeferrals(block);
}
