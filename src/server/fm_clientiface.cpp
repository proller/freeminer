// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "server/clientiface.h"
#include "network/networkpacket.h"
#include "network/connection.h"
#include "log.h"

void RemoteClient::SentBlock(v3bpos_t p, double time)
{
	m_blocks_sent.insert_or_assign(p, time);
}

void RemoteClient::SetBlockDeleted(const v3bpos_t &p)
{
	m_blocks_sent.erase(p);
}

RemoteClientPtr ClientInterface::getClient(session_t peer_id, ClientState state_min)
{
	auto clientslock = m_clients.lock_unique_rec();
	const auto n = m_clients.find(peer_id);
	// The client may not exist; clients are immediately removed if their
	// access is denied, and this event occurs later then.
	if (n == m_clients.end())
		return nullptr;

	if (n->second->getState() >= state_min)
		return n->second;

	return nullptr;
}

RemoteClient *ClientInterface::lockedGetClientNoEx(
		session_t peer_id, ClientState state_min)
{
	return getClient(peer_id, state_min).get();
}
