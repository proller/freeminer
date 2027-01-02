// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "log_types.h"
#include "fm_mapblock_serialization.h"
#include "fm_mapblock_storage.h"
#include "log.h"
#include "util/serialize.h"
#include "util/msgpack_serialize.h"

// fm:

constexpr auto MAPBLOCK_DATA{0};
enum
{
	MAPBLOCK_LIGHT_POINTS
};
// ===

// fm:
std::string MapBlock::getStoredStaticData() const
{
	const auto lock = lock_shared_rec();
	return m_stored_static_data;
}

bool MapBlock::setStoredStaticData(const std::string &value)
{
	if (value.size() > fm_mapblock_storage::MAX_STATIC_DATA_SIZE) {
		warningstream << "MapBlock: rejecting oversized native static data: "
					  << value.size() << std::endl;
		return false;
	}
	const auto lock = lock_unique_rec();
	if (m_stored_static_data == value)
		return true;
	m_stored_static_data = value;
	raiseModified(MOD_STATE_WRITE_NEEDED, MOD_REASON_STATIC_DATA_CHANGED, true);
	return true;
}
// ===

MapBlock::FmSerializationData MapBlock::captureFmSerializationData(
		u8 &flags, u8 version, bool disk) const
{
	FmSerializationData data{m_light_points, m_stored_static_data};
	if (data.light_points && !data.light_points->empty())
		flags |= (1 << 7);
	if (disk && version >= 29 && !data.stored_static_data.empty())
		flags |= (1 << 6);
	return data;
}

void MapBlock::writeFmSerializationData(
		std::ostream &raw, std::ostream &out, u8 flags, const FmSerializationData &data)
{
	if (flags & (1 << 7)) {
		MSGPACK_PACKET_INIT((int)MAPBLOCK_DATA, 1);
		PACK(MAPBLOCK_LIGHT_POINTS, *data.light_points);
		raw << serializeString32(std::string_view{buffer.data(), buffer.size()});
	}
	if (flags & (1 << 6))
		out << serializeString32(data.stored_static_data);
}

void MapBlock::readFmSerializationData(std::istream &is, u8 flags, u8 version, bool disk)
{
	if (flags & (1 << 7)) {
		// size_t size = 0;
		std::string data = deSerializeString32(is);
		// size = data.size();
		if (!data.empty()) {
			msgpack::unpacked msg;
			msgpack::unpack(msg, data.data(), data.size());
			auto packet = msg.get().as<MsgpackPacket>();
			const auto it = packet.find(MAPBLOCK_LIGHT_POINTS);
			if (it != packet.end()) {
				try {
					// Publish complete light data at once, preserving active readers.
					auto light_points = std::make_shared<light_points_t>();
					it->second.convert(*light_points);
					m_light_points = std::move(light_points);
				} catch (const std::exception &ex) {
					verbosestream << "MapBlock::deSerialize freeminer: pos=" << getPos()
								  << " size=" << data.size()
								  << " packet=" << packet.size() << " ex=" << ex.what()
								  << std::endl;
				}
			}
		}
	}
	if (disk && version >= 29) {
		m_stored_static_data.clear();
		if (flags & (1 << 6)) {
			try {
				const std::string value = deSerializeString32(is);
				if (value.size() <= fm_mapblock_storage::MAX_STATIC_DATA_SIZE)
					m_stored_static_data = value;
				else
					warningstream << "MapBlock: rejecting oversized native static data: "
								  << value.size() << std::endl;
			} catch (const std::exception &error) {
				warningstream << "MapBlock: invalid native static data at " << getPos()
							  << ": " << error.what() << std::endl;
			}
		}
	} else if (disk) {
		m_stored_static_data.clear();
	}
}

void MapBlock::serializeNetworkSpecific(std::ostream &os)
{
	int version = 3;
	writeU8(os, version);
	writeF1000(os, heat + heat_add);		 // deprecated heat
	writeF1000(os, humidity + humidity_add); // deprecated humidity
	writeV3F32(os, wind);
}

void MapBlock::deSerializeNetworkSpecific(std::istream &is)
{
	try {
		int version = readU8(is);
		//const u8 version = readU8(is);
		//if (version != 1)
		//throw SerializationError("unsupported MapBlock version");
		if (version >= 1) {
			heat = readF1000(is);	  // deprecated heat
			humidity = readF1000(is); // deprecated humidity
		}
		if (version >= 3) {
			wind = readV3F32(is);
		}
	} catch (SerializationError &e) {
		warningstream << "MapBlock::deSerializeNetworkSpecific(): Ignoring an error"
					  << ": " << e.what() << std::endl;
	}
}
