#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace arnis::fm
{

// Backend-neutral animated geometry emitted by Arnis. A host may interpret it
// as entities, meshes, datapack content, or another runtime representation.
struct RidePose
{
	double x = 0.0, y = 0.0, z = 0.0;
	// Unit quaternion in world axes (x, y, z, w).
	std::array<double, 4> rotation{0.0, 0.0, 0.0, 1.0};
};

struct RideSeat
{
	// Mount and bottom of the click box, in blocks above the model origin.
	double offset = 0.0;
	double width = 0.0;
	double height = 0.0;
};

struct RidePart
{
	std::string model;
	double scale = 1.0;
	// Ticks between poses, also the display interpolation duration.
	std::uint32_t interval = 1;
	std::shared_ptr<const std::vector<RidePose>> poses;
	std::size_t phase = 0;
	std::optional<RideSeat> seat;
};

struct Ride
{
	std::vector<RidePart> parts;
	// Resource-pack files, including their assets/ prefix.
	std::vector<std::pair<std::string, std::vector<std::uint8_t>>> assets;
};

// Shared across generation tiles: the same OSM attraction may be seen by more
// than one tile, but its animation should be registered once with stable order.
class RideMap
{
public:
	struct Finished
	{
		std::vector<Ride> rides;
		std::vector<std::pair<std::string, std::vector<std::uint8_t>>> assets;
	};

	struct Bounds
	{
		int min_x = 0, min_z = 0, max_x = -1, max_z = -1;
		bool contains(int x, int z) const
		{
			return x >= min_x && x <= max_x && z >= min_z && z <= max_z;
		}
	};

	explicit RideMap(Bounds area) : m_area(area) {}

	const Bounds &area() const { return m_area; }
	bool contains(int x, int z) const { return m_area.contains(x, z); }

	bool insert(std::uint8_t kind, std::uint64_t id, Ride ride)
	{
		std::lock_guard<std::mutex> lock(m_mutex);
		return m_entries.emplace(std::pair{kind, id}, std::move(ride)).second;
	}

	std::vector<Ride> snapshot() const
	{
		std::lock_guard<std::mutex> lock(m_mutex);
		std::vector<Ride> out;
		out.reserve(m_entries.size());
		for (const auto &[key, ride] : m_entries) {
			(void)key;
			out.push_back(ride);
		}
		return out;
	}

	// Consume animations and resource-pack assets together, as Rust's
	// RideMap::finish does. The caller must derive runtime functions from rides
	// before the shared registry is discarded.
	Finished finish()
	{
		std::lock_guard<std::mutex> lock(m_mutex);
		std::map<std::string, std::vector<std::uint8_t>> unique;
		Finished out;
		out.rides.reserve(m_entries.size());
		for (auto &[key, ride] : m_entries) {
			(void)key;
			for (auto &[path, bytes] : ride.assets)
				unique.try_emplace(std::move(path), std::move(bytes));
			ride.assets.clear();
			out.rides.push_back(std::move(ride));
		}
		m_entries.clear();

		out.assets.reserve(unique.size());
		for (auto &[path, bytes] : unique)
			out.assets.emplace_back(std::move(path), std::move(bytes));
		return out;
	}

private:
	Bounds m_area;
	mutable std::mutex m_mutex;
	std::map<std::pair<std::uint8_t, std::uint64_t>, Ride> m_entries;
};

} // namespace arnis::fm
