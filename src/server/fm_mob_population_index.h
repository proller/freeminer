// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "server/fm_mob_population.h"
#include "util/numeric.h"

struct FmMobPopulationRegionCounts
{
	size_t species = 0;
	size_t region = 0;
	size_t rule_region = 0;
	size_t block = 0;
};

struct FmMobActiveBlockKey
{
	pos_t x = 0;
	pos_t y = 0;
	pos_t z = 0;
	bool operator==(const FmMobActiveBlockKey &) const = default;
};

struct FmMobActiveBlockKeyHash
{
	std::size_t operator()(const FmMobActiveBlockKey &key) const
	{
		std::size_t value = std::hash<pos_t>{}(key.x);
		value ^= std::hash<pos_t>{}(key.y) + 0x9e3779b9 + (value << 6) + (value >> 2);
		value ^= std::hash<pos_t>{}(key.z) + 0x9e3779b9 + (value << 6) + (value >> 2);
		return value;
	}
};

// Lazily cache parsed native-mob membership for each loaded block. Stored-list
// generations change at every supported mutation, so unchanged blocks are not
// re-parsed on subsequent admission checks.
class FmMobPopulationIndex
{
public:
	using SpeciesCategories = std::unordered_map<std::string, std::string>;

	bool hasSpeciesCategoryCache() const { return m_species_category_cache_ready; }
	const SpeciesCategories &spawnCategories() const { return m_spawn_categories; }
	const SpeciesCategories &managedCategories() const { return m_managed_categories; }
	void cacheSpeciesCategories(SpeciesCategories spawn, SpeciesCategories managed)
	{
		if (m_species_category_cache_ready)
			return;
		m_spawn_categories = std::move(spawn);
		m_managed_categories = std::move(managed);
		m_species_category_cache_ready = true;
		rebuildCategoryCounts();
	}
	size_t spawnCategoryPopulationCount(const std::string &category) const
	{
		return findCount(m_stored_spawn_category_counts, category) +
			   findCount(m_active_spawn_category_counts, category);
	}
	size_t managedCategoryPopulationCount(const std::string &category) const
	{
		return findCount(m_stored_managed_category_counts, category) +
			   findCount(m_active_managed_category_counts, category);
	}

	void addActive(u16 id, const std::string &species, const std::string &guid, bool wild,
			const v3opos_t &position, bool restored_from_static = false,
			const v3bpos_t &static_block = v3bpos_t(),
			const v3opos_t &static_position = v3opos_t(), u8 distance_tier = 2,
			const std::string &legacy_source_guid = {})
	{
		removeActive(id);
		distance_tier = std::min<u8>(distance_tier, 2);
		ActiveRecord record{species, guid, legacy_source_guid, wild, distance_tier,
				position, blockKey(position), restored_from_static,
				blockKey(static_block), static_position};
		m_active.emplace(id, record);
		m_active_blocks[record.block].insert(id);
		if (!guid.empty())
			m_active_guids[guid].insert(id);
		if (!legacy_source_guid.empty())
			m_active_legacy_source_guids[legacy_source_guid].insert(id);
		if (restored_from_static && !guid.empty())
			++m_active_static_guids[guid][record.static_block];
		if (restored_from_static) {
			m_active_static_blocks[record.static_block].insert(id);
			markStaticBlockDirty(record.static_block);
		}
		++m_active_species[species];
		if (wild) {
			++m_active_wild_species[species];
			++m_active_wild_count;
		}
		if (m_species_category_cache_ready)
			adjustActiveCategoryCounts(record, true);
		++m_active_count;
		++m_active_distance_tiers[distance_tier];
	}

	void removeActive(u16 id)
	{
		auto found = m_active.find(id);
		if (found == m_active.end())
			return;
		const ActiveRecord &record = found->second;
		if (m_species_category_cache_ready)
			adjustActiveCategoryCounts(record, false);
		removeCount(m_active_species, record.species);
		if (record.wild) {
			removeCount(m_active_wild_species, record.species);
			if (m_active_wild_count)
				--m_active_wild_count;
		}
		if (m_active_distance_tiers[record.distance_tier])
			--m_active_distance_tiers[record.distance_tier];
		if (record.restored_from_static) {
			markStaticBlockDirty(record.static_block);
			auto static_block = m_active_static_blocks.find(record.static_block);
			if (static_block != m_active_static_blocks.end()) {
				static_block->second.erase(id);
				if (static_block->second.empty())
					m_active_static_blocks.erase(static_block);
			}
		}
		if (!record.guid.empty()) {
			auto guid_ids = m_active_guids.find(record.guid);
			if (guid_ids != m_active_guids.end()) {
				guid_ids->second.erase(id);
				if (guid_ids->second.empty())
					m_active_guids.erase(guid_ids);
			}
			if (record.restored_from_static) {
				auto mirrors = m_active_static_guids.find(record.guid);
				if (mirrors != m_active_static_guids.end()) {
					auto block_count = mirrors->second.find(record.static_block);
					if (block_count != mirrors->second.end()) {
						if (block_count->second <= 1)
							mirrors->second.erase(block_count);
						else
							--block_count->second;
					}
					if (mirrors->second.empty())
						m_active_static_guids.erase(mirrors);
				}
			}
		}
		if (!record.legacy_source_guid.empty()) {
			auto source_ids =
					m_active_legacy_source_guids.find(record.legacy_source_guid);
			if (source_ids != m_active_legacy_source_guids.end()) {
				source_ids->second.erase(id);
				if (source_ids->second.empty())
					m_active_legacy_source_guids.erase(source_ids);
			}
		}
		if (m_active_count)
			--m_active_count;
		auto bucket = m_active_blocks.find(record.block);
		if (bucket != m_active_blocks.end()) {
			bucket->second.erase(id);
			if (bucket->second.empty())
				m_active_blocks.erase(bucket);
		}
		m_active.erase(found);
	}

	void updateActivePosition(u16 id, const v3opos_t &position)
	{
		auto found = m_active.find(id);
		if (found == m_active.end())
			return;
		const FmMobActiveBlockKey new_block = blockKey(position);
		if (!(found->second.block == new_block)) {
			auto old_bucket = m_active_blocks.find(found->second.block);
			if (old_bucket != m_active_blocks.end()) {
				old_bucket->second.erase(id);
				if (old_bucket->second.empty())
					m_active_blocks.erase(old_bucket);
			}
			m_active_blocks[new_block].insert(id);
			found->second.block = new_block;
		}
		found->second.position = position;
	}

	size_t activeCount() const { return m_active_count; }
	size_t activeWildCount() const { return m_active_wild_count; }
	size_t activeManagedCount() const { return m_active_count - m_active_wild_count; }
	const std::array<size_t, 3> &activeDistanceTierCounts() const
	{
		return m_active_distance_tiers;
	}

	void updateActiveDistanceTier(u16 id, u8 distance_tier)
	{
		auto found = m_active.find(id);
		if (found == m_active.end())
			return;
		distance_tier = std::min<u8>(distance_tier, 2);
		if (found->second.distance_tier == distance_tier)
			return;
		if (m_active_distance_tiers[found->second.distance_tier])
			--m_active_distance_tiers[found->second.distance_tier];
		++m_active_distance_tiers[distance_tier];
		found->second.distance_tier = distance_tier;
	}

	size_t activeSpeciesCount(const std::string &species) const
	{
		return findCount(m_active_species, species);
	}

	std::pair<size_t, u16> activeGuidMatch(const std::string &guid) const
	{
		auto found = m_active_guids.find(guid);
		if (found == m_active_guids.end() || found->second.empty())
			return {0, 0};
		return {std::min<size_t>(2, found->second.size()), *found->second.begin()};
	}

	std::pair<size_t, u16> activeLegacySourceGUIDMatch(const std::string &guid) const
	{
		auto found = m_active_legacy_source_guids.find(guid);
		if (found == m_active_legacy_source_guids.end() || found->second.empty())
			return {0, 0};
		return {std::min<size_t>(2, found->second.size()), *found->second.begin()};
	}

	size_t activeCategoryCount(const std::string &category,
			const std::unordered_map<std::string, std::string> &categories,
			bool wild_only) const
	{
		const auto &counts = wild_only ? m_active_wild_species : m_active_species;
		size_t count = 0;
		for (const auto &entry : counts) {
			auto category_it = categories.find(entry.first);
			if (category_it == categories.end() || category_it->second != category)
				continue;
			if (wild_only) {
				count += entry.second;
			} else {
				const size_t wild_count = findCount(m_active_wild_species, entry.first);
				count += entry.second - wild_count;
			}
		}
		return count;
	}

	FmMobPopulationRegionCounts countActiveSpecies(const std::string &species,
			const v3opos_t &center, float radius, float rule_radius,
			const v3bpos_t &block_position) const
	{
		FmMobPopulationRegionCounts result;
		result.species = activeSpeciesCount(species);
		const double radius_sq = static_cast<double>(radius) * radius;
		const double rule_radius_sq = static_cast<double>(rule_radius) * rule_radius;
		const double block_extent = static_cast<double>(MAP_BLOCKSIZE) * BS;
		const v3opos_t margin(BS, BS, BS);
		const FmMobActiveBlockKey target_block{static_cast<pos_t>(block_position.X),
				static_cast<pos_t>(block_position.Y),
				static_cast<pos_t>(block_position.Z)};
		auto block_bucket = m_active_blocks.find(target_block);
		if (block_bucket != m_active_blocks.end()) {
			for (u16 id : block_bucket->second) {
				auto record = m_active.find(id);
				if (record != m_active.end() && record->second.species == species)
					++result.block;
			}
		}
		if (radius <= 0.0f && rule_radius <= 0.0f)
			return result;
		const double search_radius = std::max(radius, rule_radius) + BS;
		const FmMobActiveBlockKey minimum_block =
				blockKey(center - v3opos_t(search_radius, search_radius, search_radius));
		const FmMobActiveBlockKey maximum_block =
				blockKey(center + v3opos_t(search_radius, search_radius, search_radius));
		const std::uint64_t block_x_count =
				static_cast<std::uint64_t>(maximum_block.x - minimum_block.x) + 1;
		const std::uint64_t block_y_count =
				static_cast<std::uint64_t>(maximum_block.y - minimum_block.y) + 1;
		const std::uint64_t block_z_count =
				static_cast<std::uint64_t>(maximum_block.z - minimum_block.z) + 1;
		const std::uint64_t query_bucket_count =
				block_x_count * block_y_count * block_z_count;
		auto count_bucket = [&](const auto &bucket) {
			for (u16 id : bucket) {
				auto found = m_active.find(id);
				if (found == m_active.end() || found->second.species != species)
					continue;
				const v3opos_t delta = found->second.position - center;
				const double distance_sq = delta.getLengthSQ();
				if (radius > 0.0f && distance_sq <= radius_sq)
					++result.region;
				if (rule_radius > 0.0f && distance_sq <= rule_radius_sq)
					++result.rule_region;
			}
		};
		if (query_bucket_count < m_active_blocks.size()) {
			for (pos_t x = minimum_block.x; x <= maximum_block.x; ++x) {
				for (pos_t y = minimum_block.y; y <= maximum_block.y; ++y) {
					for (pos_t z = minimum_block.z; z <= maximum_block.z; ++z) {
						auto bucket = m_active_blocks.find({x, y, z});
						if (bucket != m_active_blocks.end())
							count_bucket(bucket->second);
					}
				}
			}
		} else {
			for (const auto &entry : m_active_blocks) {
				const FmMobActiveBlockKey &block = entry.first;
				const v3opos_t minimum(block.x * block_extent, block.y * block_extent,
						block.z * block_extent);
				const v3opos_t maximum =
						minimum + v3opos_t(block_extent, block_extent, block_extent);
				if (!blockOverlapsSphere(minimum - margin, maximum + margin, center,
							std::max(radius, rule_radius)))
					continue;
				count_bucket(entry.second);
			}
		}
		return result;
	}

	template <typename Callback>
	bool visitActiveSpeciesNear(const std::unordered_set<std::string> &species,
			const v3opos_t &center, float radius, Callback &&callback) const
	{
		if (species.empty() || !std::isfinite(radius) || radius < 0.0f)
			return false;
		return visitActiveMatchingSpeciesNear(
				[&species](const std::string &candidate) {
					return species.contains(candidate);
				},
				center, radius, std::forward<Callback>(callback));
	}

	template <typename Callback>
	bool visitActiveSpeciesNear(const std::string &species, const v3opos_t &center,
			float radius, Callback &&callback) const
	{
		if (species.empty() || !std::isfinite(radius) || radius < 0.0f)
			return false;
		return visitActiveMatchingSpeciesNear(
				[&species](const std::string &candidate) { return candidate == species; },
				center, radius, std::forward<Callback>(callback));
	}

	template <typename SpeciesMatches, typename Callback>
	bool visitActiveMatchingSpeciesNear(SpeciesMatches &&species_matches,
			const v3opos_t &center, float radius, Callback &&callback) const
	{
		if (!std::isfinite(radius) || radius < 0.0f)
			return false;
		const double radius_sq = static_cast<double>(radius) * radius;
		const double block_extent = static_cast<double>(MAP_BLOCKSIZE) * BS;
		const v3opos_t margin(BS, BS, BS);
		const double search_radius = static_cast<double>(radius) + BS;
		const FmMobActiveBlockKey minimum_block =
				blockKey(center - v3opos_t(search_radius, search_radius, search_radius));
		const FmMobActiveBlockKey maximum_block =
				blockKey(center + v3opos_t(search_radius, search_radius, search_radius));
		const std::uint64_t block_x_count =
				static_cast<std::uint64_t>(maximum_block.x - minimum_block.x) + 1;
		const std::uint64_t block_y_count =
				static_cast<std::uint64_t>(maximum_block.y - minimum_block.y) + 1;
		const std::uint64_t block_z_count =
				static_cast<std::uint64_t>(maximum_block.z - minimum_block.z) + 1;
		const std::uint64_t query_bucket_count =
				block_x_count * block_y_count * block_z_count;
		auto visit_bucket = [&](const auto &bucket) {
			for (u16 id : bucket) {
				auto found = m_active.find(id);
				if (found == m_active.end() || !species_matches(found->second.species))
					continue;
				const v3pos_t node_position = oposToPos(found->second.position, BS);
				const v3opos_t rounded_position(
						node_position.X * BS, node_position.Y * BS, node_position.Z * BS);
				if ((rounded_position - center).getLengthSQ() <= radius_sq &&
						callback(id))
					return true;
			}
			return false;
		};
		if (query_bucket_count < m_active_blocks.size()) {
			for (pos_t x = minimum_block.x; x <= maximum_block.x; ++x) {
				for (pos_t y = minimum_block.y; y <= maximum_block.y; ++y) {
					for (pos_t z = minimum_block.z; z <= maximum_block.z; ++z) {
						auto bucket = m_active_blocks.find({x, y, z});
						if (bucket != m_active_blocks.end() &&
								visit_bucket(bucket->second))
							return true;
					}
				}
			}
		} else {
			for (const auto &entry : m_active_blocks) {
				const FmMobActiveBlockKey &block = entry.first;
				const v3opos_t minimum(block.x * block_extent, block.y * block_extent,
						block.z * block_extent);
				const v3opos_t maximum =
						minimum + v3opos_t(block_extent, block_extent, block_extent);
				if (!blockOverlapsSphere(
							minimum - margin, maximum + margin, center, radius))
					continue;
				if (visit_bucket(entry.second))
					return true;
			}
		}
		return false;
	}

	template <typename Callback>
	bool visitStoredSpeciesNear(ServerMap &map,
			const std::unordered_set<std::string> &species, const v3opos_t &center,
			float radius, Callback &&callback) const
	{
		if (species.empty() || !std::isfinite(radius) || radius < 0.0f)
			return false;
		const double center_x = center.X / BS;
		const double center_y = center.Y / BS;
		const double center_z = center.Z / BS;
		const double node_radius = static_cast<double>(radius) / BS;
		const double radius_sq = static_cast<double>(radius) * radius;
		const auto block_coordinate = [](double node) {
			return static_cast<pos_t>(std::floor(node / MAP_BLOCKSIZE));
		};
		const pos_t min_x = block_coordinate(center_x - node_radius);
		const pos_t max_x = block_coordinate(center_x + node_radius);
		const pos_t min_y = block_coordinate(center_y - node_radius);
		const pos_t max_y = block_coordinate(center_y + node_radius);
		const pos_t min_z = block_coordinate(center_z - node_radius);
		const pos_t max_z = block_coordinate(center_z + node_radius);
		const auto lock = map.m_blocks.lock_shared_rec();
		for (pos_t bx = min_x; bx <= max_x; ++bx) {
			for (pos_t by = min_y; by <= max_y; ++by) {
				for (pos_t bz = min_z; bz <= max_z; ++bz) {
					auto block = m_blocks_by_position.find({bx, by, bz});
					if (block == m_blocks_by_position.end())
						continue;
					auto cached = m_blocks.find(block->second);
					if (cached == m_blocks.end())
						continue;
					for (const Record &record : cached->second.records) {
						if (!species.contains(record.species) ||
								(record.position - center).getLengthSQ() > radius_sq)
							continue;
						if (callback(record.species, record.position))
							return true;
					}
				}
			}
		}
		return false;
	}

	void refresh(ServerMap &map)
	{
		std::vector<FmMapBlockChange> changed_map_blocks;
		u64 latest_map_change_sequence = m_map_change_sequence;
		std::vector<const StaticObjectList *> changed_lists;
		u64 latest_change_sequence = m_static_change_sequence;
		const auto lock = map.m_blocks.lock_shared_rec();
		const bool map_change_log_available = map.m_fm_block_journal.changesSince(
				m_map_change_sequence, changed_map_blocks, latest_map_change_sequence);
		const bool change_log_available = StaticObjectList::getFmChangesSince(
				m_static_change_sequence, changed_lists, latest_change_sequence);
		const bool full_reconcile =
				m_last_map != &map || !map_change_log_available || !change_log_available;
		if (!full_reconcile && changed_map_blocks.empty() && changed_lists.empty() &&
				m_dirty_blocks.empty())
			return;
		if (full_reconcile) {
			reconcileAllBlocks(map);
		} else {
			std::unordered_set<const MapBlock *> changed_blocks;
			for (const FmMapBlockChange &change : changed_map_blocks) {
				const FmMobActiveBlockKey key{static_cast<pos_t>(change.position.X),
						static_cast<pos_t>(change.position.Y),
						static_cast<pos_t>(change.position.Z)};
				removeStoredBlockAt(key);
				auto current = map.m_blocks.find(change.position);
				if (current != map.m_blocks.end() && current->second)
					changed_blocks.insert(current->second.get());
			}
			for (const StaticObjectList *list : changed_lists) {
				auto found = m_blocks_by_static_list.find(list);
				if (found != m_blocks_by_static_list.end())
					changed_blocks.insert(found->second);
			}
			changed_blocks.insert(m_dirty_blocks.begin(), m_dirty_blocks.end());
			for (const MapBlock *block : changed_blocks)
				refreshStoredBlock(block);
			m_dirty_blocks.clear();
		}
		m_last_map = &map;
		m_map_change_sequence = latest_map_change_sequence;
		m_static_change_sequence = latest_change_sequence;
	}

	size_t speciesCount(const std::string &species) const
	{
		return findCount(m_species, species);
	}

	size_t categoryCount(const std::string &category,
			const std::unordered_map<std::string, std::string> &categories) const
	{
		size_t count = 0;
		for (const auto &entry : m_wild_species) {
			auto category_it = categories.find(entry.first);
			if (category_it != categories.end() && category_it->second == category)
				count += entry.second;
		}
		return count;
	}

	size_t managedCategoryCount(const std::string &category,
			const std::unordered_map<std::string, std::string> &categories) const
	{
		size_t count = 0;
		for (const auto &entry : m_species) {
			auto category_it = categories.find(entry.first);
			if (category_it != categories.end() && category_it->second == category) {
				const auto wild = m_wild_species.find(entry.first);
				const size_t wild_count = wild == m_wild_species.end() ? 0 : wild->second;
				count += entry.second - wild_count;
			}
		}
		return count;
	}

	FmMobPopulationRegionCounts countSpecies(const std::string &species,
			const v3opos_t &center, float radius, float rule_radius,
			const v3bpos_t &block_position) const
	{
		FmMobPopulationRegionCounts result;
		result.species = speciesCount(species);
		const FmMobActiveBlockKey target_block{static_cast<pos_t>(block_position.X),
				static_cast<pos_t>(block_position.Y),
				static_cast<pos_t>(block_position.Z)};
		auto block_bucket = m_blocks_by_position.find(target_block);
		if (block_bucket != m_blocks_by_position.end()) {
			auto cached = m_blocks.find(block_bucket->second);
			if (cached != m_blocks.end())
				result.block = findCount(cached->second.species, species);
		}
		const bool count_region = radius > 0.0f && !std::isnan(radius);
		const bool count_rule_region = rule_radius > 0.0f && !std::isnan(rule_radius);
		if (!count_region && !count_rule_region)
			return result;
		if (!std::isfinite(center.X) || !std::isfinite(center.Y) ||
				!std::isfinite(center.Z))
			return result;
		const double effective_radius =
				std::max(count_region ? static_cast<double>(radius) : 0.0,
						count_rule_region ? static_cast<double>(rule_radius) : 0.0);
		const double search_radius = effective_radius + BS;
		const double radius_sq = static_cast<double>(radius) * radius;
		const double rule_radius_sq = static_cast<double>(rule_radius) * rule_radius;
		const double block_extent = static_cast<double>(MAP_BLOCKSIZE) * BS;
		const v3opos_t margin(BS, BS, BS);
		auto count_block = [&](const CachedBlock &block) {
			for (const Record &record : block.records) {
				if (record.species != species)
					continue;
				const double distance_sq = (record.position - center).getLengthSQ();
				if (count_region && distance_sq <= radius_sq)
					++result.region;
				if (count_rule_region && distance_sq <= rule_radius_sq)
					++result.rule_region;
			}
		};
		if (!std::isfinite(search_radius)) {
			for (const auto &entry : m_blocks_by_position) {
				auto cached = m_blocks.find(entry.second);
				if (cached != m_blocks.end())
					count_block(cached->second);
			}
			return result;
		}
		const FmMobActiveBlockKey minimum_block =
				blockKey(center - v3opos_t(search_radius, search_radius, search_radius));
		const FmMobActiveBlockKey maximum_block =
				blockKey(center + v3opos_t(search_radius, search_radius, search_radius));
		const std::uint64_t block_x_count =
				static_cast<std::uint64_t>(maximum_block.x - minimum_block.x) + 1;
		const std::uint64_t block_y_count =
				static_cast<std::uint64_t>(maximum_block.y - minimum_block.y) + 1;
		const std::uint64_t block_z_count =
				static_cast<std::uint64_t>(maximum_block.z - minimum_block.z) + 1;
		const std::uint64_t query_bucket_count =
				block_x_count * block_y_count * block_z_count;
		if (query_bucket_count < m_blocks_by_position.size()) {
			for (pos_t x = minimum_block.x; x <= maximum_block.x; ++x) {
				for (pos_t y = minimum_block.y; y <= maximum_block.y; ++y) {
					for (pos_t z = minimum_block.z; z <= maximum_block.z; ++z) {
						auto block = m_blocks_by_position.find({x, y, z});
						if (block == m_blocks_by_position.end())
							continue;
						auto cached = m_blocks.find(block->second);
						if (cached != m_blocks.end())
							count_block(cached->second);
					}
				}
			}
		} else {
			for (const auto &entry : m_blocks_by_position) {
				auto cached = m_blocks.find(entry.second);
				if (cached == m_blocks.end())
					continue;
				const CachedBlock &block = cached->second;
				const v3opos_t minimum(
						static_cast<double>(block.position.X) * block_extent,
						static_cast<double>(block.position.Y) * block_extent,
						static_cast<double>(block.position.Z) * block_extent);
				const v3opos_t maximum =
						minimum + v3opos_t(block_extent, block_extent, block_extent);
				if (blockOverlapsSphere(
							minimum - margin, maximum + margin, center, effective_radius))
					count_block(block);
			}
		}
		return result;
	}

private:
	struct ActiveRecord
	{
		std::string species;
		std::string guid;
		std::string legacy_source_guid;
		bool wild = false;
		u8 distance_tier = 2;
		v3opos_t position;
		FmMobActiveBlockKey block;
		bool restored_from_static = false;
		FmMobActiveBlockKey static_block;
		v3opos_t static_position;
	};

	static FmMobActiveBlockKey blockKey(const v3opos_t &position)
	{
		const v3pos_t node = oposToPos(position, BS);
		const auto block_coordinate = [](pos_t value) {
			const pos_t quotient = value / MAP_BLOCKSIZE;
			return static_cast<pos_t>(
					value < 0 && value % MAP_BLOCKSIZE != 0 ? quotient - 1 : quotient);
		};
		return {block_coordinate(node.X), block_coordinate(node.Y),
				block_coordinate(node.Z)};
	}

	static FmMobActiveBlockKey blockKey(const v3bpos_t &position)
	{
		return {static_cast<pos_t>(position.X), static_cast<pos_t>(position.Y),
				static_cast<pos_t>(position.Z)};
	}

	size_t activeStaticMirrorCount(
			const std::string &guid, const FmMobActiveBlockKey &block) const
	{
		auto found = m_active_static_guids.find(guid);
		if (found == m_active_static_guids.end())
			return 0;
		auto block_count = found->second.find(block);
		return block_count == found->second.end() ? 0 : block_count->second;
	}

	void markStaticBlockDirty(const FmMobActiveBlockKey &key)
	{
		auto found = m_blocks_by_position.find(key);
		if (found != m_blocks_by_position.end())
			m_dirty_blocks.insert(found->second);
	}

	static void removeCount(
			std::unordered_map<std::string, size_t> &counts, const std::string &key)
	{
		auto found = counts.find(key);
		if (found == counts.end())
			return;
		if (found->second <= 1)
			counts.erase(found);
		else
			--found->second;
	}

	struct Record
	{
		std::string species;
		v3opos_t position;
		bool wild = false;
	};
	struct CachedBlock
	{
		u64 generation = 0;
		v3bpos_t position;
		std::vector<Record> records;
		std::unordered_map<std::string, size_t> species;
		std::unordered_map<std::string, size_t> wild_species;
	};

	void refreshStoredBlock(const MapBlock *block)
	{
		if (!block)
			return;
		m_blocks_by_position.insert_or_assign(blockKey(block->getPos()), block);
		m_blocks_by_static_list.insert_or_assign(&block->m_static_objects, block);
		auto cached = m_blocks.find(block);
		const u64 generation = block->m_static_objects.getFmGeneration();
		const bool dirty = m_dirty_blocks.erase(block) != 0;
		if (cached != m_blocks.end() && cached->second.generation == generation && !dirty)
			return;
		if (cached != m_blocks.end())
			removeCounts(cached->second);
		CachedBlock replacement;
		replacement.generation = generation;
		replacement.position = block->getPos();
		std::unordered_map<std::string, size_t> skipped_active_mirrors;
		std::unordered_set<u16> skipped_active_mirror_ids;
		const FmMobActiveBlockKey block_key = blockKey(block->getPos());
		for (const StaticObject &object : block->m_static_objects.getAllStored()) {
			Record record;
			if (!fm_mob_static_object_species(object, record.species, record.wild))
				continue;
			std::string guid;
			const bool has_guid = fm_mob_static_object_guid(object, &guid);
			if (has_guid) {
				const size_t mirror_count = activeStaticMirrorCount(guid, block_key);
				size_t &skipped = skipped_active_mirrors[guid];
				if (skipped < mirror_count) {
					bool guid_mirror = false;
					auto active_guid = m_active_guids.find(guid);
					if (active_guid != m_active_guids.end()) {
						for (u16 id : active_guid->second) {
							if (skipped_active_mirror_ids.contains(id))
								continue;
							auto active = m_active.find(id);
							if (active == m_active.end())
								continue;
							const ActiveRecord &candidate = active->second;
							if (!candidate.restored_from_static ||
									candidate.static_block != block_key)
								continue;
							++skipped;
							skipped_active_mirror_ids.insert(id);
							guid_mirror = true;
							break;
						}
					}
					if (guid_mirror)
						continue;
				}
			}
			const v3opos_t stored_position = v3opos_t::from(object.pos);
			if (!has_guid) {
				bool active_mirror = false;
				auto active_static_block = m_active_static_blocks.find(block_key);
				if (active_static_block != m_active_static_blocks.end()) {
					for (u16 id : active_static_block->second) {
						if (skipped_active_mirror_ids.contains(id))
							continue;
						auto active = m_active.find(id);
						if (active == m_active.end())
							continue;
						const ActiveRecord &candidate = active->second;
						if (candidate.species == record.species &&
								candidate.static_position == stored_position) {
							skipped_active_mirror_ids.insert(id);
							active_mirror = true;
							break;
						}
					}
				}
				if (active_mirror)
					continue;
			}
			record.position = stored_position;
			++replacement.species[record.species];
			if (record.wild)
				++replacement.wild_species[record.species];
			replacement.records.push_back(std::move(record));
		}
		addCounts(replacement);
		m_blocks.insert_or_assign(block, std::move(replacement));
	}

	void removeStoredBlockAt(const FmMobActiveBlockKey &key)
	{
		auto position = m_blocks_by_position.find(key);
		if (position == m_blocks_by_position.end())
			return;
		const MapBlock *block = position->second;
		auto cached = m_blocks.find(block);
		if (cached != m_blocks.end()) {
			removeCounts(cached->second);
			m_blocks.erase(cached);
		}
		m_blocks_by_static_list.erase(&block->m_static_objects);
		m_dirty_blocks.erase(block);
		m_blocks_by_position.erase(position);
	}

	void reconcileAllBlocks(ServerMap &map)
	{
		std::unordered_set<const MapBlock *> seen;
		seen.reserve(map.m_blocks.size());
		for (const auto &entry : map.m_blocks) {
			const MapBlock *block = entry.second.get();
			if (!block)
				continue;
			seen.insert(block);
			refreshStoredBlock(block);
		}
		for (auto it = m_blocks.begin(); it != m_blocks.end();) {
			if (!seen.contains(it->first)) {
				removeCounts(it->second);
				it = m_blocks.erase(it);
			} else {
				++it;
			}
		}
		for (auto it = m_blocks_by_position.begin(); it != m_blocks_by_position.end();) {
			if (!seen.contains(it->second))
				it = m_blocks_by_position.erase(it);
			else
				++it;
		}
		for (auto it = m_blocks_by_static_list.begin();
				it != m_blocks_by_static_list.end();) {
			if (!seen.contains(it->second))
				it = m_blocks_by_static_list.erase(it);
			else
				++it;
		}
		m_dirty_blocks.clear();
	}

	template <typename Map>
	static size_t findCount(const Map &counts, const std::string &key)
	{
		auto found = counts.find(key);
		return found == counts.end() ? 0 : found->second;
	}

	static bool blockOverlapsSphere(const v3opos_t &minimum, const v3opos_t &maximum,
			const v3opos_t &center, double radius)
	{
		double distance_sq = 0.0;
		for (int axis = 0; axis < 3; ++axis) {
			const double value = axis == 0 ? center.X : axis == 1 ? center.Y : center.Z;
			const double low = axis == 0 ? minimum.X : axis == 1 ? minimum.Y : minimum.Z;
			const double high = axis == 0 ? maximum.X : axis == 1 ? maximum.Y : maximum.Z;
			const double delta = value < low	? low - value
								 : value > high ? value - high
												: 0.0;
			distance_sq += delta * delta;
		}
		return distance_sq <= radius * radius;
	}

	static void addTo(std::unordered_map<std::string, size_t> &counts,
			const std::unordered_map<std::string, size_t> &values)
	{
		for (const auto &entry : values)
			counts[entry.first] += entry.second;
	}
	static void removeFrom(std::unordered_map<std::string, size_t> &counts,
			const std::unordered_map<std::string, size_t> &values)
	{
		for (const auto &entry : values) {
			auto found = counts.find(entry.first);
			if (found == counts.end())
				continue;
			if (found->second <= entry.second)
				counts.erase(found);
			else
				found->second -= entry.second;
		}
	}
	void addCounts(const CachedBlock &block)
	{
		addTo(m_species, block.species);
		addTo(m_wild_species, block.wild_species);
		if (m_species_category_cache_ready)
			adjustStoredCategoryCounts(block, true);
	}
	void removeCounts(const CachedBlock &block)
	{
		removeFrom(m_species, block.species);
		removeFrom(m_wild_species, block.wild_species);
		if (m_species_category_cache_ready)
			adjustStoredCategoryCounts(block, false);
	}
	static void adjustCategoryCount(std::unordered_map<std::string, size_t> &counts,
			const SpeciesCategories &categories, const std::string &species,
			size_t amount, bool add)
	{
		if (amount == 0)
			return;
		auto category = categories.find(species);
		if (category == categories.end())
			return;
		if (add) {
			counts[category->second] += amount;
			return;
		}
		auto count = counts.find(category->second);
		if (count == counts.end())
			return;
		if (count->second <= amount)
			counts.erase(count);
		else
			count->second -= amount;
	}
	void adjustStoredCategoryCounts(const CachedBlock &block, bool add)
	{
		for (const auto &entry : block.wild_species)
			adjustCategoryCount(m_stored_spawn_category_counts, m_spawn_categories,
					entry.first, entry.second, add);
		for (const auto &entry : block.species) {
			const size_t wild_count = findCount(block.wild_species, entry.first);
			adjustCategoryCount(m_stored_managed_category_counts, m_managed_categories,
					entry.first, entry.second - wild_count, add);
		}
	}
	void adjustActiveCategoryCounts(const ActiveRecord &record, bool add)
	{
		if (record.wild)
			adjustCategoryCount(m_active_spawn_category_counts, m_spawn_categories,
					record.species, 1, add);
		else
			adjustCategoryCount(m_active_managed_category_counts, m_managed_categories,
					record.species, 1, add);
	}
	void rebuildCategoryCounts()
	{
		m_stored_spawn_category_counts.clear();
		m_stored_managed_category_counts.clear();
		m_active_spawn_category_counts.clear();
		m_active_managed_category_counts.clear();
		for (const auto &entry : m_wild_species)
			adjustCategoryCount(m_stored_spawn_category_counts, m_spawn_categories,
					entry.first, entry.second, true);
		for (const auto &entry : m_species) {
			const size_t wild_count = findCount(m_wild_species, entry.first);
			adjustCategoryCount(m_stored_managed_category_counts, m_managed_categories,
					entry.first, entry.second - wild_count, true);
		}
		for (const auto &entry : m_active_wild_species)
			adjustCategoryCount(m_active_spawn_category_counts, m_spawn_categories,
					entry.first, entry.second, true);
		for (const auto &entry : m_active_species) {
			const size_t wild_count = findCount(m_active_wild_species, entry.first);
			adjustCategoryCount(m_active_managed_category_counts, m_managed_categories,
					entry.first, entry.second - wild_count, true);
		}
	}

	std::unordered_map<const MapBlock *, CachedBlock> m_blocks;
	std::unordered_map<FmMobActiveBlockKey, const MapBlock *, FmMobActiveBlockKeyHash>
			m_blocks_by_position;
	std::unordered_map<const StaticObjectList *, const MapBlock *>
			m_blocks_by_static_list;
	std::unordered_set<const MapBlock *> m_dirty_blocks;
	std::unordered_map<std::string, size_t> m_species;
	std::unordered_map<std::string, size_t> m_wild_species;
	std::unordered_map<u16, ActiveRecord> m_active;
	std::unordered_map<std::string, std::unordered_set<u16>> m_active_guids;
	std::unordered_map<std::string, std::unordered_set<u16>> m_active_legacy_source_guids;
	std::unordered_map<std::string,
			std::unordered_map<FmMobActiveBlockKey, size_t, FmMobActiveBlockKeyHash>>
			m_active_static_guids;
	std::unordered_map<FmMobActiveBlockKey, std::unordered_set<u16>,
			FmMobActiveBlockKeyHash>
			m_active_static_blocks;
	const ServerMap *m_last_map = nullptr;
	u64 m_map_change_sequence = 0;
	u64 m_static_change_sequence = 0;
	std::unordered_map<FmMobActiveBlockKey, std::unordered_set<u16>,
			FmMobActiveBlockKeyHash>
			m_active_blocks;
	std::unordered_map<std::string, size_t> m_active_species;
	std::unordered_map<std::string, size_t> m_active_wild_species;
	SpeciesCategories m_spawn_categories;
	SpeciesCategories m_managed_categories;
	std::unordered_map<std::string, size_t> m_stored_spawn_category_counts;
	std::unordered_map<std::string, size_t> m_stored_managed_category_counts;
	std::unordered_map<std::string, size_t> m_active_spawn_category_counts;
	std::unordered_map<std::string, size_t> m_active_managed_category_counts;
	bool m_species_category_cache_ready = false;
	size_t m_active_count = 0;
	size_t m_active_wild_count = 0;
	std::array<size_t, 3> m_active_distance_tiers{};
};
