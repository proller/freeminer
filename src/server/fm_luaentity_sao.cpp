// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "server/luaentity_sao.h"
#include "serverenvironment.h"
#include "inventory.h"
#include "gamedef.h"
#include "scripting_server.h"
#include <algorithm>
#include <utility>

// fm:
const ItemStack *LuaEntitySAO::getFmWieldItemStack() const
{
	return m_fm_wield_item_stack.get();
}

void LuaEntitySAO::notifyObjectPropertiesModified()
{
	UnitSAO::notifyObjectPropertiesModified();
	if (m_init_name != "__builtin:item")
		return;
	if (m_prop.wield_item.empty()) {
		m_fm_wield_item_stack.reset();
		return;
	}
	if (!m_fm_wield_item_stack)
		m_fm_wield_item_stack = std::make_unique<ItemStack>();
	m_fm_wield_item_stack->deSerialize(m_prop.wield_item, m_env->getGameDef()->idef());
}
// ===

// fm:
bool LuaEntitySAO::fmHasAnyEntityGroup(const std::vector<std::string> &groups) const
{
	for (const std::string &group : groups) {
		if (std::binary_search(
					m_fm_entity_groups.begin(), m_fm_entity_groups.end(), group))
			return true;
	}
	return false;
}
// ===

// fm: Hook used by the native mob subclass; ordinary Lua entities retain the
// exact static data behavior they had before this extension.
std::string LuaEntitySAO::getStaticState() const
{
	if (m_registered)
		return m_env->getScriptIface()->luaentity_GetStaticdata(m_id);
	return m_init_state;
}
// ===

// fm:
void LuaEntitySAO::setFmEntityGroups(std::vector<std::string> groups)
{
	m_fm_entity_groups = std::move(groups);
	m_fm_entity_groups_cached = true;
}

bool LuaEntitySAO::hasFmEntityGroups() const
{
	return m_fm_entity_groups_cached;
}

const std::string &LuaEntitySAO::getInitialState() const
{
	return m_init_state;
}
// ===
