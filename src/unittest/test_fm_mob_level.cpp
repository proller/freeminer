// Freeminer
// SPDX-License-Identifier: GPL-3.0-or-later

#include "test.h"
#include "server/fm_mob_level.h"

#include <cmath>
#include <limits>

class TestFmMobLevel : public TestBase
{
public:
	TestFmMobLevel() { TestManager::registerTestModule(this); }
	const char *getName() override { return "TestFmMobLevel"; }
	void runTests(IGameDef *) override
	{
		TEST(testDeterminismAndRange);
		TEST(testFieldInputs);
	}

	void testDeterminismAndRange()
	{
		FmMobDefinition def;
		def.spawn_min_level = 3;
		def.spawn_max_level = 17;
		def.spawn_level_spread = 512;
		def.spawn_level_octaves = 4;
		def.spawn_level_persistence = 0.5f;
		const pos_t limit = std::numeric_limits<pos_t>::max();
		const pos_t minimum = std::numeric_limits<pos_t>::min();
		for (const v3pos_t pos : {v3pos_t(0, 0, 0), v3pos_t(-1, 10, -513),
					 v3pos_t(512, -3, 511), v3pos_t(limit, 0, minimum)}) {
			const float field = fm_mob_sample_level_field(123, "test:rat", def, pos);
			UASSERT(std::isfinite(field) && field >= 0.0f && field <= 1.0f);
			UASSERTEQ(float, fm_mob_sample_level_field(123, "test:rat", def, pos), field);
			const u16 level = fm_mob_sample_level(123, "test:rat", def, pos);
			UASSERT(level >= 3 && level <= 17);
			UASSERTEQ(u16, fm_mob_sample_level(123, "test:rat", def, pos), level);
			v3pos_t other_height = pos;
			other_height.Y = 42;
			UASSERTEQ(float,
					fm_mob_sample_level_field(123, "test:rat", def, other_height), field);
		}
	}

	void testFieldInputs()
	{
		FmMobDefinition def;
		def.spawn_level_spread = 512;
		const v3pos_t pos(-513, 0, 47);
		const float field = fm_mob_sample_level_field(123, "test:rat", def, pos);
		UASSERT(field != fm_mob_sample_level_field(124, "test:rat", def, pos));
		UASSERT(field != fm_mob_sample_level_field(123, "test:cow", def, pos));
		def.spawn_level_salt = 1;
		UASSERT(field != fm_mob_sample_level_field(123, "test:rat", def, pos));
		def.spawn_min_level = def.spawn_max_level = 9;
		UASSERTEQ(u16, fm_mob_sample_level(123, "test:rat", def, pos), 9);
	}
};

static TestFmMobLevel g_test_instance;
