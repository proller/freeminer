// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later
#include "server/activeobjectmgr.h"
#include "server/serveractiveobject.h"

namespace server
{
void ActiveObjectMgr::deferDelete(const ServerActiveObjectPtr &obj)
{
	obj->markForRemoval();
	m_objects_to_delete.emplace_back(obj);
}

void ActiveObjectMgr::getAllObjects(std::vector<ServerActiveObjectPtr> &result)
{
	for (const auto &entry : m_active_objects.iter()) {
		if (entry.second)
			result.push_back(entry.second);
	}
}
// ===

}
