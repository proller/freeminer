#include "test.h"

#include "mapgen/earth/arnis_ground.h"
#include "mapgen/earth/arnis-cpp/src/world_utils.h"

#include <array>
#include <algorithm>
#include <bit>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <vector>
#include <zlib.h>

namespace
{
void append_u16(std::vector<std::uint8_t> &out, std::uint16_t value)
{
	out.push_back(static_cast<std::uint8_t>(value >> 8));
	out.push_back(static_cast<std::uint8_t>(value));
}

void append_u64(std::vector<std::uint8_t> &out, std::uint64_t value)
{
	for (int shift = 56; shift >= 0; shift -= 8)
		out.push_back(static_cast<std::uint8_t>(value >> shift));
}

void append_u32(std::vector<std::uint8_t> &out, std::uint32_t value)
{
	for (int shift = 24; shift >= 0; shift -= 8)
		out.push_back(static_cast<std::uint8_t>(value >> shift));
}

void append_name(
		std::vector<std::uint8_t> &out, std::uint8_t type, const std::string &name)
{
	out.push_back(type);
	append_u16(out, static_cast<std::uint16_t>(name.size()));
	out.insert(out.end(), name.begin(), name.end());
}

bool write_gzip(const std::filesystem::path &path, const std::vector<std::uint8_t> &bytes)
{
	auto *file = gzopen(path.string().c_str(), "wb9");
	if (!file)
		return false;
	const auto written = gzwrite(file, bytes.data(), static_cast<unsigned>(bytes.size()));
	const auto closed = gzclose(file);
	return written == static_cast<int>(bytes.size()) && closed == Z_OK;
}

std::vector<std::uint8_t> read_gzip(const std::filesystem::path &path)
{
	std::vector<std::uint8_t> bytes;
	auto *file = gzopen(path.string().c_str(), "rb");
	if (!file)
		return bytes;
	std::array<std::uint8_t, 4096> chunk{};
	for (;;) {
		const int count = gzread(file, chunk.data(), static_cast<unsigned>(chunk.size()));
		if (count <= 0)
			break;
		bytes.insert(bytes.end(), chunk.begin(), chunk.begin() + count);
	}
	gzclose(file);
	return bytes;
}

std::optional<std::size_t> named_tag_payload(const std::vector<std::uint8_t> &bytes,
		std::uint8_t type, const std::string &name)
{
	for (std::size_t i = 0; i + 3 + name.size() <= bytes.size(); ++i) {
		if (bytes[i] != type || bytes[i + 1] != 0 || bytes[i + 2] != name.size() ||
				!std::equal(name.begin(), name.end(), bytes.begin() + i + 3))
			continue;
		return i + 3 + name.size();
	}
	return std::nullopt;
}

std::optional<double> named_double(
		const std::vector<std::uint8_t> &bytes, const std::string &name)
{
	const auto offset = named_tag_payload(bytes, 6, name);
	if (!offset || *offset + 8 > bytes.size())
		return std::nullopt;
	std::uint64_t bits = 0;
	for (std::size_t i = 0; i < 8; ++i)
		bits = (bits << 8) | bytes[*offset + i];
	double value = 0;
	std::memcpy(&value, &bits, sizeof(value));
	return value;
}

std::vector<std::uint8_t> dimension_border_with_damage()
{
	std::vector<std::uint8_t> out{10, 0, 0}; // Empty-named root compound.
	append_name(out, 10, "data");
	append_name(out, 6, "damage_per_block");
	append_u64(out, std::bit_cast<std::uint64_t>(0.2));
	out.push_back(0); // data end.
	out.push_back(0); // root end.
	return out;
}

std::vector<std::uint8_t> level_with_data_version(std::uint32_t version)
{
	std::vector<std::uint8_t> out{10, 0, 0}; // Empty-named root compound.
	append_name(out, 10, "Data");
	append_name(out, 3, "DataVersion");
	append_u32(out, version);
	out.push_back(0); // Data end.
	out.push_back(0); // Root end.
	return out;
}
} // namespace

class TestFmArnisWorldUtils : public TestBase
{
public:
	TestFmArnisWorldUtils() { TestManager::registerTestModule(this); }
	const char *getName() override { return "TestFmArnisWorldUtils"; }
	void runTests(IGameDef *) override
	{
		TEST(testCustomWorldNameUnicodeSanitization);
		TEST(testCustomWorldNameCharacterLimit);
		TEST(testAreaFilenameUnicodeSanitization);
		TEST(testAreaFilenameByteLimit);
		TEST(testWorldTopUsesSelectedTallRange);
		TEST(testWorldBorderUsesTheLayoutSpecificNbt);
	}

	void testCustomWorldNameUnicodeSanitization()
	{
		using arnis::world_utils::world_folder_name;
		UASSERT(world_folder_name("\xc2\xa0Park\xe3\x80\x80") == "Park");
		UASSERT(world_folder_name("North\xc2\x85Shore") == "North_Shore");
		UASSERT(world_folder_name("\xe2\x80\x83Park.\xc2\xa0") == "Park");
	}

	void testCustomWorldNameCharacterLimit()
	{
		using arnis::world_utils::world_folder_name;
		std::string input;
		for (int i = 0; i < 49; ++i)
			input += "\xe3\x81\x82"; // U+3042, three UTF-8 bytes per character.
		const auto output = world_folder_name(input);
		UASSERT(output.size() == 48 * 3);
		UASSERT(output == input.substr(0, 48 * 3));
	}

	void testAreaFilenameUnicodeSanitization()
	{
		using arnis::world_utils::sanitize_for_filename;
		UASSERT(sanitize_for_filename("\xc2\xa0"
									  "Central Park\xe2\x80\x83") == "Central Park");
		UASSERT(sanitize_for_filename("North\xc2\x85Shore") == "North_Shore");
		UASSERT(sanitize_for_filename("My World... ") == "My World");
	}

	void testAreaFilenameByteLimit()
	{
		using arnis::world_utils::sanitize_for_filename;
		std::string input;
		for (int i = 0; i < 48; ++i)
			input += "\xe3\x81\x82";
		const auto output = sanitize_for_filename(input);
		UASSERT(output.size() == 22 * 3);
		UASSERT(output == input.substr(0, 22 * 3));
	}

	void testWorldTopUsesSelectedTallRange()
	{
		arnis::Args args;
		args.disable_height_limit = true;
		args.tall_range = std::pair<std::int32_t, std::int32_t>{-512, 399};
		UASSERT(arnis::world_top_y_for(args) == 399);
	}

	void testWorldBorderUsesTheLayoutSpecificNbt()
	{
		const auto world = std::filesystem::path(getTestTempFile());
		std::filesystem::remove_all(world);
		std::filesystem::create_directories(world);
		const auto cleanup = [&] { std::filesystem::remove_all(world); };
		UASSERT(write_gzip(world / "level.dat", level_with_data_version(3000)));
		const auto set = arnis::world_utils::set_world_border(world, -50, 10, 49, 49);
		if (!set) {
			cleanup();
			UASSERT(set);
			return;
		}
		auto level = read_gzip(world / "level.dat");
		UASSERT(named_double(level, "BorderCenterX") == 0.0);
		UASSERT(named_double(level, "BorderCenterZ") == 30.0);
		UASSERT(named_double(level, "BorderSize") == 100.0);

		constexpr std::uint32_t dimensions_version =
				arnis::world_utils::DIMENSION_FOLDERS_DATA_VERSION;
		level = level_with_data_version(dimensions_version);
		UASSERT(write_gzip(world / "level.dat", level));

		const auto border_path =
				world / "dimensions/minecraft/overworld/data/minecraft/world_border.dat";
		std::filesystem::create_directories(border_path.parent_path());
		UASSERT(write_gzip(border_path, dimension_border_with_damage()));
		UASSERT(arnis::world_utils::set_world_border(world, -50, 10, 49, 49));
		auto border = read_gzip(border_path);
		UASSERT(named_double(border, "center_x") == 0.0);
		UASSERT(named_double(border, "center_z") == 30.0);
		UASSERT(named_double(border, "size") == 100.0);
		UASSERT(named_double(border, "damage_per_block") == 0.2);

		std::filesystem::remove(border_path);
		UASSERT(arnis::world_utils::set_world_border(world, -50, 10, 49, 49));
		border = read_gzip(border_path);
		UASSERT(named_double(border, "center_x") == 0.0);
		UASSERT(named_tag_payload(border, 4, "lerp_time").has_value());
		UASSERT(named_tag_payload(border, 3, "DataVersion").has_value());
		cleanup();
	}
};

static TestFmArnisWorldUtils g_test_fm_arnis_world_utils;
