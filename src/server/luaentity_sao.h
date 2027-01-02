// Luanti
// SPDX-License-Identifier: LGPL-2.1-or-later
// Copyright (C) 2010-2013 celeron55, Perttu Ahola <celeron55@gmail.com>
// Copyright (C) 2013-2020 Minetest core developers & community

#pragma once

#include "unit_sao.h"
#include "util/guid.h"
// fm:
#include <memory>
#include <string>
#include <utility>
#include <vector>
// ===

class FallingSAO;
// fm: Let native entities inspect the result of their movement.
struct CollisionMoveResult;
// ===

class LuaEntitySAO : public UnitSAO
{

	// fm:
public:
	// Group labels are read lazily after Lua activation and cached for native
	// mob perception. Entity group metadata is expected to remain static.
	void setFmEntityGroups(std::vector<std::string> groups);
	bool hasFmEntityGroups() const;
	bool fmHasAnyEntityGroup(const std::vector<std::string> &groups) const;
	const ItemStack *getFmWieldItemStack() const;
	void notifyObjectPropertiesModified() override;
protected:
	// Let C++-owned subclasses provide their static payload without changing
	// the Lua entity codec or Lua entity registration lifecycle.
	virtual std::string getStaticState() const;
	const std::string &getInitialState() const;
private:
	std::vector<std::string> m_fm_entity_groups;
	bool m_fm_entity_groups_cached = false;
	std::unique_ptr<ItemStack> m_fm_wield_item_stack;
	// ===

public:

	LuaEntitySAO() = delete;
	// Used by the environment to load SAO
	LuaEntitySAO(ServerEnvironment *env, v3f pos, const std::string &data);
	// Used by the Lua API
	LuaEntitySAO(ServerEnvironment *env, v3f pos, const std::string &name,
			const std::string &state);
	~LuaEntitySAO();

	ActiveObjectType getType() const { return ACTIVEOBJECT_TYPE_LUAENTITY; }
	ActiveObjectType getSendType() const { return ACTIVEOBJECT_TYPE_GENERIC; }
	virtual void addedToEnvironment(u32 dtime_s);
	virtual void step(float dtime, bool send_recommended);
	// fm: Optional collision result for native entities.
	void stepWithCollision(float dtime, bool send_recommended, CollisionMoveResult *result);
	// ===
	std::string getClientInitializationData(u16 protocol_version);

	bool isStaticAllowed() const { return m_prop.static_save; }
	bool shouldUnload() const { return true; }
	void getStaticData(std::string *result) const;

	u32 punch(v3f dir, const ToolCapabilities &toolcap,
			ServerActiveObject *puncher = nullptr,
			float time_from_last_punch = 1000000.0f,
			u16 initial_wear = 0);

	void rightClick(ServerActiveObject *clicker);

	void setPos(const v3f &pos);
	void moveTo(v3f pos, bool continuous);
	float getMinimumSavedMovement();

	std::string getDescription();

	void setHP(s32 hp, const PlayerHPChangeReason &reason);
	u16 getHP() const;
	std::string getGUID() const;

	/* LuaEntitySAO-specific */
	void setVelocity(v3f velocity);
	void addVelocity(v3f velocity) { m_velocity += velocity; }
	v3f getVelocity();
	void setAcceleration(v3f acceleration);
	v3f getAcceleration();

	void setTextureMod(const std::string &mod);
	std::string getTextureMod() const;
	void setSprite(v2s16 p, int num_frames, float framelength,
			bool select_horiz_by_yawpitch);
	std::string getName();
	bool getCollisionBox(aabb3f *toset) const;
	bool getSelectionBox(aabb3f *toset) const;
	bool collideWithObjects() const;

protected:
	void dispatchScriptDeactivate(bool removal);
	virtual void onMarkedForDeactivation() {
		UnitSAO::onMarkedForDeactivation();
		dispatchScriptDeactivate(false);
	}
	virtual void onMarkedForRemoval() {
		UnitSAO::onMarkedForRemoval();
		dispatchScriptDeactivate(true);
	}

private:
	std::string getPropertyPacket();
	void sendPosition(bool do_interpolate, bool is_movement_end);
	std::string generateSetTextureModCommand() const;
	static std::string generateSetSpriteCommand(v2s16 p, u16 num_frames,
			f32 framelength, bool select_horiz_by_yawpitch);

public:
	std::string m_init_name;
private:
	std::string m_init_state;
public:
	bool m_registered = false;
private:

	MyGUID m_guid;

	v3f m_velocity;
	v3f m_acceleration;

	v3f m_last_sent_position;
	v3f m_last_sent_velocity;
	v3f m_last_sent_rotation;
	float m_last_sent_position_timer = 0.0f;
	float m_last_sent_move_precision = 0.0f;

	std::string m_texture_modifier;
	bool m_texture_modifier_sent = false;
};
