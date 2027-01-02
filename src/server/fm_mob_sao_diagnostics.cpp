#include "server/fm_mob_environment.h"
#include "server/fm_mob_sao_common.h"

#include "server.h"
#include "daynightratio.h"
#include "emerge.h"
#include "face_position_cache.h"
#include "mapgen/mg_biome.h"

using namespace fm_mob_sao_detail;

bool FmMobSAO::publishAlarm(const v3opos_t &source_position,
		const v3opos_t &threat_position, const std::string &threat_guid)
{
	if (m_definition->alarm_radius <= 0.0f || m_alarm_cooldown > 0.0f)
		return true;
	m_env->getMobEnvironment().publishMobAlarm(getGUID(), m_init_name, m_faction,
			m_groups, source_position, threat_position, m_definition->alarm_radius * BS,
			m_definition->alarm_strength, 2.5f, false, threat_guid);
	m_alarm_cooldown = m_definition->alarm_interval;
	if (!m_definition->alarm_sound.empty())
		playDefinitionSound(m_definition->alarm_sound, m_definition->alarm_sound_gain,
				m_definition->alarm_sound_distance, source_position);
	if (m_instance_callbacks.has_alarm_callback)
		m_env->getScriptIface()->fm_mob_Alarm(m_id);
	return !isGone() && getBasePosition() == source_position;
}

void FmMobSAO::playDefinitionSound(const std::string &name, float gain, float distance,
		const v3opos_t &position) const
{
	if (name.empty())
		return;
	ServerPlayingSound sound;
	sound.type = SoundLocation::Position;
	sound.gain = gain;
	sound.max_hear_distance = distance * BS;
	sound.pos = oposToV3f(position);
	sound.spec.name = name;
	static_cast<Server *>(m_env->getGameDef())->playSound(sound, true);
}

bool FmMobSAO::matchesHuntPlayerPolicy(const v3opos_t &target_position) const
{
	if (m_definition->hunt_player_rule.enabled)
		return matchesHuntPlayerRule(target_position, true);
	if (m_definition->hunt_player_habitat.empty() ||
			m_definition->hunt_player_habitat == "any")
		return true;
	if (m_definition->hunt_player_habitat == "water") {
		const v3pos_t node_position = oposToPos(target_position, BS);
		const MapNode node = m_env->getMap().getNodeTry(node_position);
		if (node.getContent() == CONTENT_IGNORE)
			return false;
		const ContentFeatures &features = m_env->getGameDef()->ndef()->get(node);
		return !features.walkable && features.liquid_type != LIQUID_NONE &&
			   itemgroup_get(features.groups, "water") > 0;
	}
	if (m_definition->hunt_player_habitat == "lava") {
		const v3pos_t center = oposToPos(target_position, BS);
		const NodeDefManager *ndef = m_env->getGameDef()->ndef();
		Map &map = m_env->getMap();
		const MapNode center_node = map.getNodeTry(center);
		if (center_node.getContent() == CONTENT_IGNORE)
			return false;
		if (itemgroup_get(ndef->get(center_node).groups, "lava") > 0)
			return true;
		const int radius =
				static_cast<int>(std::ceil(m_definition->hunt_player_near_lava_radius));
		for (int distance = 1; distance <= radius; ++distance) {
			for (const v3s16 &offset :
					FacePositionCache::getFacePositions(static_cast<u16>(distance))) {
				const v3pos_t position(
						center.X + offset.X, center.Y + offset.Y, center.Z + offset.Z);
				const MapNode node = map.getNodeTry(position);
				if (node.getContent() != CONTENT_IGNORE &&
						itemgroup_get(ndef->get(node).groups, "lava") > 0)
					return true;
			}
		}
		return false;
	}
	return false;
}

bool FmMobSAO::matchesHuntPlayerRule(const v3opos_t &position, bool is_target) const
{
	const auto &rule = m_definition->hunt_player_rule;
	const v3pos_t node_position = oposToPos(position, BS);
	const v3f position_nodes = oposToV3f(position) / BS;
	const float position_limit = fm_mob_limits::max_position_nodes;
	if (std::abs(position_nodes.X) > position_limit ||
			std::abs(position_nodes.Z) > position_limit ||
			position_nodes.Y - 8.0f < -position_limit ||
			position_nodes.Y + rule.surface_search + 10.0f > position_limit ||
			position_nodes.Y + rule.cover_distance > position_limit)
		return false;
	if (node_position.X < -32768 || node_position.X > 32767 || node_position.Y < -32768 ||
			node_position.Y > 32767 || node_position.Z < -32768 ||
			node_position.Z > 32767)
		return false;
	Map &map = m_env->getMap();
	const NodeDefManager *ndef = m_env->getGameDef()->ndef();
	std::optional<double> surface_y;
	for (double sample_y = node_position.Y - 1.0;
			sample_y <= position_nodes.Y + rule.surface_search + 9.0; sample_y += 1.0) {
		const v3pos_t ground_position =
				doubleToPos(v3d(node_position.X, sample_y, node_position.Z), 1.0);
		const v3pos_t above_position =
				doubleToPos(v3d(node_position.X, sample_y + 1.0, node_position.Z), 1.0);
		const MapNode ground = map.getNodeTry(ground_position);
		const MapNode above = map.getNodeTry(above_position);
		if (ground.getContent() == CONTENT_IGNORE || above.getContent() == CONTENT_IGNORE)
			return false;
		if (ndef->get(ground).walkable && !ndef->get(above).walkable)
			surface_y = sample_y + 1.0;
	}
	if (!surface_y)
		return false;
	const float depth = static_cast<float>(*surface_y - position_nodes.Y);
	if (depth < 0.0f || depth > rule.surface_search || depth < rule.depth_min ||
			depth > rule.depth_max)
		return false;
	if (rule.cover_distance > 0) {
		bool covered = false;
		const pos_t cover_x = static_cast<pos_t>(std::floor(position_nodes.X));
		const pos_t cover_y = static_cast<pos_t>(std::floor(position_nodes.Y));
		const pos_t cover_z = static_cast<pos_t>(std::floor(position_nodes.Z));
		for (pos_t offset = 1; offset <= rule.cover_distance; ++offset) {
			const MapNode roof =
					map.getNodeTry(v3pos_t(cover_x, cover_y + offset, cover_z));
			if (roof.getContent() == CONTENT_IGNORE)
				return false;
			if (ndef->get(roof).walkable) {
				covered = true;
				break;
			}
		}
		if (!covered)
			return false;
	}
	if (rule.max_light >= 0 && (!rule.target_light_only || is_target)) {
		bool light_position_valid = false;
		const MapNode light_node =
				map.getNode(v3s16(node_position.X, node_position.Y, node_position.Z),
						&light_position_valid);
		if (!light_position_valid)
			return false;
		const u32 time_of_day = m_env->getTimeOfDay() % 24000;
		const u32 daynight_ratio = time_to_daynight_ratio(time_of_day, true);
		const u8 light = light_node.getLightBlend(
				daynight_ratio, ndef->getLightingFlags(light_node));
		if (light >= rule.max_light)
			return false;
	}
	if (!rule.biomes.empty()) {
		Server *server = m_env->getServer();
		EmergeManager *emerge = server ? server->getEmergeManager() : nullptr;
		const BiomeGen *biomegen = emerge ? emerge->getBiomeGen() : nullptr;
		const Biome *biome = biomegen ? biomegen->calcBiomeAtPoint(v3s16(node_position.X,
												node_position.Y, node_position.Z))
									  : nullptr;
		if (!biome || biome->name.empty() ||
				std::find(rule.biomes.begin(), rule.biomes.end(), biome->name) ==
						rule.biomes.end())
			return false;
	}
	if (!rule.ground_groups.empty() || !rule.ground_nodes.empty()) {
		const v3pos_t ground_position(
				static_cast<pos_t>(std::floor(position.X / BS + 0.5)),
				static_cast<pos_t>(std::floor(position.Y / BS - 0.1)),
				static_cast<pos_t>(std::floor(position.Z / BS + 0.5)));
		const MapNode ground = map.getNodeTry(ground_position);
		if (ground.getContent() == CONTENT_IGNORE)
			return false;
		const ContentFeatures &features = ndef->get(ground);
		const bool node_match =
				std::find(rule.ground_nodes.begin(), rule.ground_nodes.end(),
						features.name) != rule.ground_nodes.end();
		bool group_match = false;
		for (const std::string &group : rule.ground_groups)
			group_match = group_match || itemgroup_get(features.groups, group) > 0;
		if (!node_match && !group_match)
			return false;
	}
	return true;
}

std::string FmMobSAO::getWorkerOwner() const
{
	const auto separator = m_init_name.find(':');
	return separator == std::string::npos ? m_init_name
										  : m_init_name.substr(0, separator);
}

bool FmMobSAO::isLogSelected(FmMobTraceFamily family) const
{
	if (!m_diag_selected)
		return false;
	if (m_trace_selection.accepts(m_init_name, getGUID(), getBasePosition(), family))
		return true;
	auto &count = m_diag_filtered_logs[fm_mob_trace_family_index(family)];
	if (count < std::numeric_limits<u32>::max())
		++count;
	return false;
}

u32 FmMobSAO::consumeFilteredLogs(FmMobTraceFamily family) const
{
	if (family >= FmMobTraceFamily::Count)
		return 0;
	auto &count = m_diag_filtered_logs[fm_mob_trace_family_index(family)];
	const u32 result = count;
	count = 0;
	return result;
}

void FmMobSAO::tracePendingPathCancellation()
{
	if (m_path_cancellation_reported == m_path_active_request)
		return;
	m_path_cancellation_reported = m_path_active_request;
	tracePathEvent("path_cancel_pending", m_path_future_is_water ? "water" : "ground",
			m_path_active_request, m_path_start, m_path_request_target, "superseded");
}

void FmMobSAO::tracePathEvent(const char *event, const char *mode, u32 request_id,
		const v3pos_t &start, const v3pos_t &target, const char *outcome,
		std::size_t waypoints, std::size_t expansions, double elapsed_ms,
		const std::string &detail) const
{
	if (!isLogSelected(FmMobTraceFamily::Path) || !tracestream)
		return;
	tracestream << "[fm_mob] event=" << event << " reason=" << outcome
				<< " species=" << m_init_name << " guid=" << getGUID() << " id=" << m_id
				<< " request=" << request_id << " seq=" << m_diag_decision_sequence
				<< " mode=" << mode << " start_nodes=" << start.X << "," << start.Y << ","
				<< start.Z << " target_nodes=" << target.X << "," << target.Y << ","
				<< target.Z << " waypoints=" << waypoints << " expansions=" << expansions
				<< " elapsed_ms=" << elapsed_ms;
	if (!detail.empty()) {
		tracestream << " detail=";
		for (std::size_t i = 0; i < detail.size() && i < 160; ++i) {
			const unsigned char c = static_cast<unsigned char>(detail[i]);
			tracestream << ((std::isalnum(c) || c == '_' || c == '-' || c == '.' ||
									c == ':')
									? static_cast<char>(c)
									: '_');
		}
	}
	tracestream << " suppressed_by_filter=" << consumeFilteredLogs(FmMobTraceFamily::Path)
				<< std::endl;
}

void FmMobSAO::tracePathSegmentRejected(const char *mode, u32 request_id,
		const v3pos_t &start, const v3pos_t &target, const char *reason) const
{
	if (!isLogSelected(FmMobTraceFamily::Path) || !tracestream)
		return;
	tracestream << "[fm_mob] event=path_segment_rejected reason=" << reason
				<< " species=" << m_init_name << " guid=" << getGUID() << " id=" << m_id
				<< " request=" << request_id << " seq=" << m_diag_decision_sequence
				<< " mode=" << mode << " from_nodes=" << start.X << "," << start.Y << ","
				<< start.Z << " to_nodes=" << target.X << "," << target.Y << ","
				<< target.Z
				<< " suppressed_by_filter=" << consumeFilteredLogs(FmMobTraceFamily::Path)
				<< std::endl;
}
