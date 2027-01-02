// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "nodedef.h"
#if CHECK_CLIENT_BUILD()
#include "client/node_visuals.h"
#endif
#include "log.h"
#include "serialization.h"
#include "util/msgpack_serialize.h"
#include "util/string.h"
#include "exceptions.h"
#include "log.h"
#include "util/string.h"

bool NodeDefManager::fm_add_flower_group(content_t id)
{
	if (id >= m_content_features.size() || m_content_features[id].name.empty())
		return false;

	ContentFeatures &features = m_content_features[id];
	if (itemgroup_get(features.groups, "flower") > 0)
		return true;

	eraseIdFromGroups(id);
	features.groups["flower"] = 1;
	for (const auto &group : features.groups)
		m_group_to_items[group.first].push_back(id);
	return true;
}

// fm:
void NodeBox::msgpack_pack(msgpack::packer<msgpack::sbuffer> &pk) const
{
	int map_size = 1;
	if (type == NODEBOX_FIXED || type == NODEBOX_LEVELED)
		map_size += 1;
	else if (type == NODEBOX_WALLMOUNTED)
		map_size += 3;
	else if (type == NODEBOX_CONNECTED)
		map_size += 7;

	pk.pack_map(map_size);
	PACK(NODEBOX_S_TYPE, (int)type);

	if (type == NODEBOX_FIXED || type == NODEBOX_LEVELED || type == NODEBOX_CONNECTED)
		PACK(NODEBOX_S_FIXED, fixed);

	if (type == NODEBOX_WALLMOUNTED) {
		PACK(NODEBOX_S_WALL_TOP, wall_top);
		PACK(NODEBOX_S_WALL_BOTTOM, wall_bottom);
		PACK(NODEBOX_S_WALL_SIDE, wall_side);
	} else if (type == NODEBOX_CONNECTED) {
		const auto &c = getConnected();

		PACK(NODEBOX_S_CONNECTED_TOP, c.connect_top);		// 2
		PACK(NODEBOX_S_CONNECTED_BOTTOM, c.connect_bottom); // 3
		PACK(NODEBOX_S_CONNECTED_FRONT, c.connect_front);	// 4
		PACK(NODEBOX_S_CONNECTED_LEFT, c.connect_left);		// 5
		PACK(NODEBOX_S_CONNECTED_BACK, c.connect_back);		// 6
		PACK(NODEBOX_S_CONNECTED_RIGHT, c.connect_right);	// 7
	} else if (type != NODEBOX_REGULAR && type != NODEBOX_FIXED &&
			   type != NODEBOX_LEVELED) {
		warningstream << "Unknown nodebox type = " << (int)type << std::endl;
	}
}

void NodeBox::msgpack_unpack(msgpack::object o)
{
	reset();

	MsgpackPacket packet = o.as<MsgpackPacket>();

	int type_tmp = packet[NODEBOX_S_TYPE].as<int>();
	type = (NodeBoxType)type_tmp;

	//if(type == NODEBOX_FIXED || type == NODEBOX_LEVELED)
	if (packet.contains(NODEBOX_S_FIXED))
		packet[NODEBOX_S_FIXED].convert(fixed);

	if (type == NODEBOX_WALLMOUNTED) {
		packet[NODEBOX_S_WALL_TOP].convert(wall_top);
		packet[NODEBOX_S_WALL_BOTTOM].convert(wall_bottom);
		packet[NODEBOX_S_WALL_SIDE].convert(wall_side);
	} else if (type == NODEBOX_CONNECTED) {
		if (packet.count(NODEBOX_S_CONNECTED_TOP) &&
				packet.count(NODEBOX_S_CONNECTED_RIGHT)) { //lite check
			auto &c = getConnected();

			packet[NODEBOX_S_CONNECTED_TOP].convert(c.connect_top);		  // 2
			packet[NODEBOX_S_CONNECTED_BOTTOM].convert(c.connect_bottom); // 3
			packet[NODEBOX_S_CONNECTED_FRONT].convert(c.connect_front);	  // 4
			packet[NODEBOX_S_CONNECTED_LEFT].convert(c.connect_left);	  // 5
			packet[NODEBOX_S_CONNECTED_BACK].convert(c.connect_back);	  // 6
			packet[NODEBOX_S_CONNECTED_RIGHT].convert(c.connect_right);	  // 7
		}
	}
}

void TileDef::msgpack_pack(msgpack::packer<msgpack::sbuffer> &pk) const
{
	pk.pack_map(8);
	PACK(TILEDEF_NAME, name);
	PACK(TILEDEF_ANIMATION_TYPE, (int)animation.type);
	// TODO: pack-unpack animation object
	//PACK(TILEDEF_ANIMATION_ASPECT_W, animation.aspect_w);
	//PACK(TILEDEF_ANIMATION_ASPECT_H, animation.aspect_h);
	//PACK(TILEDEF_ANIMATION_LENGTH, animation.length);
	PACK(TILEDEF_BACKFACE_CULLING, backface_culling);
	PACK(TILEDEF_TILEABLE_VERTICAL, tileable_vertical);
	PACK(TILEDEF_TILEABLE_HORIZONTAL, tileable_horizontal);
}

void TileDef::msgpack_unpack(msgpack::object o)
{
	MsgpackPacket packet = o.as<MsgpackPacket>();
	packet[TILEDEF_NAME].convert(name);

	int type_tmp;
	packet[TILEDEF_ANIMATION_TYPE].convert(type_tmp);
	animation.type = (TileAnimationType)type_tmp;

	//packet[TILEDEF_ANIMATION_ASPECT_W].convert(animation.aspect_w);
	//packet[TILEDEF_ANIMATION_ASPECT_H].convert(animation.aspect_h);
	//packet[TILEDEF_ANIMATION_LENGTH].convert(animation.length);
	packet[TILEDEF_BACKFACE_CULLING].convert(backface_culling);
	packet_convert_safe(packet, TILEDEF_TILEABLE_VERTICAL, tileable_vertical);
	packet_convert_safe(packet, TILEDEF_TILEABLE_HORIZONTAL, tileable_horizontal);
}

void ContentFeatures::msgpack_pack(msgpack::packer<msgpack::sbuffer> &pk) const
{
	pk.pack_map(40);
	PACK(CONTENTFEATURES_NAME, name);
	PACK(CONTENTFEATURES_GROUPS, groups);
	PACK(CONTENTFEATURES_DRAWTYPE, (int)drawtype);
	PACK(CONTENTFEATURES_VISUAL_SCALE, visual_scale);

	pk.pack((int)CONTENTFEATURES_TILEDEF);
	pk.pack_array(6);
	for (size_t i = 0; i < 6; ++i)
		pk.pack(tiledef[i]);

	pk.pack((int)CONTENTFEATURES_TILEDEF_SPECIAL);
	pk.pack_array(CF_SPECIAL_COUNT);
	for (size_t i = 0; i < CF_SPECIAL_COUNT; ++i)
		pk.pack(tiledef_special[i]);

	//FMTODO:
	//PACK(CONTENTFEATURES_ALPHA, alpha);
	PACK(CONTENTFEATURES_POST_EFFECT_COLOR, post_effect_color);
	PACK(CONTENTFEATURES_PARAM_TYPE, (int)param_type);
	PACK(CONTENTFEATURES_PARAM_TYPE_2, (int)param_type_2);
	PACK(CONTENTFEATURES_IS_GROUND_CONTENT, is_ground_content);
	PACK(CONTENTFEATURES_LIGHT_PROPAGATES, light_propagates);
	PACK(CONTENTFEATURES_SUNLIGHT_PROPAGATES, sunlight_propagates);
	PACK(CONTENTFEATURES_WALKABLE, walkable);
	//FMTODO:
	//PACK(CONTENTFEATURES_POINTABLE, pointable);
	PACK(CONTENTFEATURES_DIGGABLE, diggable);
	PACK(CONTENTFEATURES_CLIMBABLE, climbable);
	PACK(CONTENTFEATURES_BUILDABLE_TO, buildable_to);
	PACK(CONTENTFEATURES_LIQUID_TYPE, (int)liquid_type);
	PACK(CONTENTFEATURES_LIQUID_ALTERNATIVE_FLOWING, liquid_alternative_flowing);
	PACK(CONTENTFEATURES_LIQUID_ALTERNATIVE_SOURCE, liquid_alternative_source);
	PACK(CONTENTFEATURES_LIQUID_VISCOSITY, liquid_viscosity);
	PACK(CONTENTFEATURES_LIQUID_RENEWABLE, liquid_renewable);
	PACK(CONTENTFEATURES_LIGHT_SOURCE, light_source);
	PACK(CONTENTFEATURES_DAMAGE_PER_SECOND, damage_per_second);
	PACK(CONTENTFEATURES_NODE_BOX, node_box);
	PACK(CONTENTFEATURES_SELECTION_BOX, selection_box);
	PACK(CONTENTFEATURES_LEGACY_FACEDIR_SIMPLE, legacy_facedir_simple);
	PACK(CONTENTFEATURES_LEGACY_WALLMOUNTED, legacy_wallmounted);
	PACK(CONTENTFEATURES_SOUND_FOOTSTEP, sound_footstep);
	PACK(CONTENTFEATURES_SOUND_DIG, sound_dig);
	PACK(CONTENTFEATURES_SOUND_DUG, sound_dug);
	PACK(CONTENTFEATURES_RIGHTCLICKABLE, rightclickable);
	PACK(CONTENTFEATURES_DROWNING, drowning);
	PACK(CONTENTFEATURES_LEVELED, leveled);
	PACK(CONTENTFEATURES_WAVING, waving);
	PACK(CONTENTFEATURES_MESH, mesh);
	PACK(CONTENTFEATURES_COLLISION_BOX, collision_box);

	// PACK(CONTENTFEATURES_FLOODABLE, floodable); //not used on client

	PACK(CONTENTFEATURES_CONNECT_TO_IDS, connects_to_ids);
	PACK(CONTENTFEATURES_CONNECT_SIDES, connect_sides);
}

void ContentFeatures::msgpack_unpack(msgpack::object o)
{
	MsgpackPacket packet = o.as<MsgpackPacket>();
	packet[CONTENTFEATURES_NAME].convert(name);
	groups.clear();
	packet[CONTENTFEATURES_GROUPS].convert(groups);

	int drawtype_tmp;
	packet[CONTENTFEATURES_DRAWTYPE].convert(drawtype_tmp);
	drawtype = (NodeDrawType)drawtype_tmp;

	packet[CONTENTFEATURES_VISUAL_SCALE].convert(visual_scale);

	std::vector<TileDef> tiledef_received;
	packet[CONTENTFEATURES_TILEDEF].convert(tiledef_received);
	if (tiledef_received.size() != 6)
		throw SerializationError("unsupported tile count");
	for (size_t i = 0; i < 6; ++i)
		tiledef[i] = tiledef_received[i];

	std::vector<TileDef> tiledef_special_received;
	packet[CONTENTFEATURES_TILEDEF_SPECIAL].convert(tiledef_special_received);
	if (tiledef_special_received.size() != CF_SPECIAL_COUNT)
		throw SerializationError("unsupported CF_SPECIAL_COUNT");
	for (size_t i = 0; i < CF_SPECIAL_COUNT; ++i)
		tiledef_special[i] = tiledef_special_received[i];

	//TODO packet[CONTENTFEATURES_ALPHA].convert(alpha);
	packet[CONTENTFEATURES_POST_EFFECT_COLOR].convert(post_effect_color);

	int param_type_tmp;
	packet[CONTENTFEATURES_PARAM_TYPE].convert(param_type_tmp);
	param_type = (ContentParamType)param_type_tmp;
	packet[CONTENTFEATURES_PARAM_TYPE_2].convert(param_type_tmp);
	param_type_2 = (ContentParamType2)param_type_tmp;

	packet[CONTENTFEATURES_IS_GROUND_CONTENT].convert(is_ground_content);
	packet[CONTENTFEATURES_LIGHT_PROPAGATES].convert(light_propagates);
	packet[CONTENTFEATURES_SUNLIGHT_PROPAGATES].convert(sunlight_propagates);
	packet[CONTENTFEATURES_WALKABLE].convert(walkable);
	//TODO packet[CONTENTFEATURES_POINTABLE].convert(pointable);
	packet[CONTENTFEATURES_DIGGABLE].convert(diggable);
	packet[CONTENTFEATURES_CLIMBABLE].convert(climbable);
	packet[CONTENTFEATURES_BUILDABLE_TO].convert(buildable_to);

	int liquid_type_tmp;
	packet[CONTENTFEATURES_LIQUID_TYPE].convert(liquid_type_tmp);
	liquid_type = (LiquidType)liquid_type_tmp;

	packet[CONTENTFEATURES_LIQUID_ALTERNATIVE_FLOWING].convert(
			liquid_alternative_flowing);
	packet[CONTENTFEATURES_LIQUID_ALTERNATIVE_SOURCE].convert(liquid_alternative_source);
	packet[CONTENTFEATURES_LIQUID_VISCOSITY].convert(liquid_viscosity);
	packet[CONTENTFEATURES_LIGHT_SOURCE].convert(light_source);
	packet[CONTENTFEATURES_DAMAGE_PER_SECOND].convert(damage_per_second);
	packet[CONTENTFEATURES_NODE_BOX].convert(node_box);
	packet[CONTENTFEATURES_SELECTION_BOX].convert(selection_box);
	packet[CONTENTFEATURES_LEGACY_FACEDIR_SIMPLE].convert(legacy_facedir_simple);
	packet[CONTENTFEATURES_LEGACY_WALLMOUNTED].convert(legacy_wallmounted);
	packet[CONTENTFEATURES_SOUND_FOOTSTEP].convert(sound_footstep);
	packet[CONTENTFEATURES_SOUND_DIG].convert(sound_dig);
	packet[CONTENTFEATURES_SOUND_DUG].convert(sound_dug);
	packet[CONTENTFEATURES_RIGHTCLICKABLE].convert(rightclickable);
	packet[CONTENTFEATURES_DROWNING].convert(drowning);
	packet[CONTENTFEATURES_LEVELED].convert(leveled);
	packet[CONTENTFEATURES_WAVING].convert(waving);
	packet[CONTENTFEATURES_MESH].convert(mesh);
	packet[CONTENTFEATURES_COLLISION_BOX].convert(collision_box);

	if (packet.count(CONTENTFEATURES_CONNECT_TO_IDS))
		packet[CONTENTFEATURES_CONNECT_TO_IDS].convert(connects_to_ids);
	if (packet.count(CONTENTFEATURES_CONNECT_SIDES))
		packet[CONTENTFEATURES_CONNECT_SIDES].convert(connect_sides);
}

bool NodeDefManager::getIds(const std::string &name, FMBitset &result) const
{
	if (name.substr(0, 6) != "group:") {
		content_t id = CONTENT_IGNORE;
		bool exists = getId(name, id);
		if (exists)
			result.set(id, true);
		return exists;
	}
	std::string group = name.substr(6);

	auto i = m_group_to_items.find(group);
	if (i == m_group_to_items.end())
		return true;

	const auto &items = i->second;
	for (const auto &j : items) {
		if (j)
			result.set(j, true);
	}
	return true;
}

void NodeDefManager::msgpack_pack(msgpack::packer<msgpack::sbuffer> &pk) const
{
	std::vector<std::pair<int, const ContentFeatures *>> features_to_pack;
	for (size_t i = 0; i < m_content_features.size(); ++i) {
		if (i == CONTENT_IGNORE || i == CONTENT_AIR || i == CONTENT_UNKNOWN ||
				m_content_features[i].name == "")
			continue;
		features_to_pack.emplace_back(i, &m_content_features[i]);
	}
	pk.pack_map(features_to_pack.size());
	for (size_t i = 0; i < features_to_pack.size(); ++i)
		PACK(features_to_pack[i].first, *features_to_pack[i].second);
}

void NodeDefManager::msgpack_unpack(msgpack::object o)
{
	clear();

	std::map<int, ContentFeatures> unpacked_features;
	o.convert(unpacked_features);

	ContentFeatures new_f;
	for (auto it = unpacked_features.begin(); it != unpacked_features.end(); ++it) {
		unsigned int i = it->first;
		auto *f = &new_f;

		if (i == CONTENT_IGNORE || i == CONTENT_AIR || i == CONTENT_UNKNOWN) {
			infostream << "NodeDefManager::deSerialize(): WARNING: "
					   << "not changing builtin node " << i << std::endl;
			continue;
		}
		if (f->name == "") {
			infostream << "NodeDefManager::deSerialize(): WARNING: "
					   << "received empty name" << std::endl;
			continue;
		}
		u16 existing_id;
		bool found = m_name_id_mapping.getId(f->name, existing_id); // ignore aliases
		if (found && i != existing_id) {
			infostream << "NodeDefManager::deSerialize(): WARNING: "
					   << "already defined with different ID: " << f->name << std::endl;
			continue;
		}

		// All is ok, add node definition with the requested ID
		if (i >= m_content_features.size())
			m_content_features.resize((u32)(i) + 1);
		addNameIdMapping(i, f->name);
		verbosestream << "deserialized " << f->name << std::endl;
		m_content_features[i] = std::move(*f);
	}
}

bool NodeResolver::getIdsFromNrBacklog(
		std::vector<content_t> *result_out, bool all_required, content_t c_fallback)
{
	bool success = true;

	if (m_nnlistsizes_idx == m_nnlistsizes.size()) {
		infostream << "NodeResolver: no more node lists" << std::endl;
		return false;
	}

	size_t length = m_nnlistsizes[m_nnlistsizes_idx++];

	while (length--) {
		if (m_nodenames_idx == m_nodenames.size()) {
			infostream << "NodeResolver: no more nodes in list" << std::endl;
			return false;
		}

		content_t c;
		std::string &name = m_nodenames[m_nodenames_idx++];

		if (!str_starts_with(name, "group:")) {
			if (m_ndef->getId(name, c)) {
				result_out->push_back(c);
			} else if (all_required) {
				infostream << "NodeResolver: failed to resolve node name '" << name
						   << "'." << std::endl;
				result_out->push_back(c_fallback);
				success = false;
			}
		} else {
			m_ndef->getIds(name, *result_out);
		}
	}

	return success;
}

// ===
