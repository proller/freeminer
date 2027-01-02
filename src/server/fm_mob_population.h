// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#pragma once

#include <cstddef>
#include <exception>
#include <algorithm>
#include <sstream>
#include <string>

#include "activeobject.h"
#include "mapblock.h"
#include "servermap.h"
#include "staticobject.h"
#include "util/guid.h"
#include "util/serialize.h"

inline bool fm_mob_static_object_is_species(
		const StaticObject &object, const std::string &species)
{
	if (object.type != ACTIVEOBJECT_TYPE_FM_MOB)
		return false;
	try {
		std::istringstream input(object.data, std::ios::binary);
		readU8(input);
		return deSerializeString16(input) == species;
	} catch (const std::exception &) {
		return false;
	}
}

inline bool fm_mob_static_object_is_wild(const StaticObject &object)
{
	if (object.type != ACTIVEOBJECT_TYPE_FM_MOB)
		return false;
	try {
		std::istringstream input(object.data, std::ios::binary);
		const u8 object_version = readU8(input);
		if (object_version < 1 || object_version > 2)
			return false;
		(void)deSerializeString16(input);
		const std::string state = deSerializeString32(input);
		std::istringstream state_input(state, std::ios::binary);
		const u8 state_version = readU8(state_input);
		if (state_version < 4)
			return false;
		(void)readU16(state_input); // hp
		(void)readU32(state_input); // rng state
		if (state_version >= 2) {
			(void)readU16(state_input); // level
			(void)readU16(state_input); // hunger
			(void)readS64(state_input);
			(void)readS64(state_input);
			(void)readS64(state_input);
			(void)deSerializeString32(state_input);
		}
		if (state_version >= 3) {
			(void)readF1000(state_input);
			(void)readF1000(state_input);
		}
		return readU8(state_input) == 1;
	} catch (const std::exception &) {
		return false;
	}
}

inline bool fm_mob_static_object_species(
		const StaticObject &object, std::string &species, bool &wild)
{
	if (object.type != ACTIVEOBJECT_TYPE_FM_MOB)
		return false;
	try {
		std::istringstream input(object.data, std::ios::binary);
		const u8 object_version = readU8(input);
		if (object_version < 1 || object_version > 2)
			return false;
		species = deSerializeString16(input);
		wild = fm_mob_static_object_is_wild(object);
		return !species.empty();
	} catch (const std::exception &) {
		return false;
	}
}

inline bool fm_mob_static_object_guid(const StaticObject &object, std::string *guid)
{
	if (object.type != ACTIVEOBJECT_TYPE_FM_MOB || !guid)
		return false;
	const auto *bytes = reinterpret_cast<const u8 *>(object.data.data());
	const size_t size = object.data.size();
	if (size < 1)
		return false;
	const u8 object_version = readU8(bytes);
	if (object_version < 1 || object_version > 2)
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
	constexpr size_t STATIC_PREFIX_SIZE = 2 + 12 + 4 + 1;
	if (size - offset < STATIC_PREFIX_SIZE ||
			readU8(bytes + offset + STATIC_PREFIX_SIZE - 1) < 2)
		return false;
	offset += STATIC_PREFIX_SIZE;
	constexpr size_t ROTATION_SIZE = 2 * 4;
	constexpr size_t GUID_SIZE = 16;
	if (size - offset < ROTATION_SIZE + GUID_SIZE)
		return false;
	MyGUID parsed_guid;
	std::copy_n(reinterpret_cast<const char *>(bytes + offset + ROTATION_SIZE), GUID_SIZE,
			parsed_guid.bytes.begin());
	*guid = parsed_guid.base64();
	return !guid->empty();
}

inline std::size_t fm_mob_count_stored_species(ServerMap &map, const std::string &species,
		const v3opos_t &center, float radius, std::size_t *region_count);

inline std::size_t fm_mob_count_stored_species(ServerMap &map, const std::string &species)
{
	return fm_mob_count_stored_species(map, species, v3opos_t(), 0.0f, nullptr);
}

inline std::size_t fm_mob_count_stored_species(ServerMap &map, const std::string &species,
		const v3opos_t &center, float radius, std::size_t *region_count)
{
	std::size_t count = 0;
	if (region_count)
		*region_count = 0;
	const float radius_sq = radius * radius;
	const auto lock = map.m_blocks.lock_shared_rec();
	for (const auto &entry : map.m_blocks) {
		const MapBlock *block = entry.second.get();
		if (!block)
			continue;
		for (const StaticObject &object : block->m_static_objects.getAllStored()) {
			if (!fm_mob_static_object_is_species(object, species))
				continue;
			++count;
			if (region_count && radius > 0.0f &&
					(v3opos_t::from(object.pos) - center).getLengthSQ() <= radius_sq)
				++*region_count;
		}
	}
	return count;
}

inline std::size_t fm_mob_count_stored_species_in_block(
		const MapBlock &block, const std::string &species)
{
	std::size_t count = 0;
	for (const StaticObject &object : block.m_static_objects.getAllStored())
		count += fm_mob_static_object_is_species(object, species);
	return count;
}
