// Freeminer
// SPDX-License-Identifier: GPL-3.0-or-later

#include "test.h"
#include "server/fm_mob_birth_journal.h"
#include "util/serialize.h"
#include <sstream>

class TestFmMobBirthJournal : public TestBase
{
public:
	TestFmMobBirthJournal() { TestManager::registerTestModule(this); }
	const char *getName() override { return "TestFmMobBirthJournal"; }
	void runTests(IGameDef *) override { TEST(testRoundTripAndBounds); }

	void testRoundTripAndBounds()
	{
		FmMobBirthJournalEntry entry;
		entry.birth_id = 0xfedcba9876543210ULL;
		entry.remaining_attempts = 31;
		entry.species = "test:breeder";
		entry.parent_guids = {{"parent-a", "parent-b"}};
		entry.parent_blocks = {{v3bpos_t(-1, 2, 3), v3bpos_t(4, 5, 6)}};
		entry.parent_birth_counts = {{7, 11}};
		entry.definition_hash = 0x123456789abcdefULL;
		entry.child_block = v3bpos_t(1, 0, -1);
		entry.child_position = v3opos_t(160.0, 0.0, -160.0);
		entry.child_guid = "exact-captured-child";
		entry.child_static_data.assign(1024, '\xa5');
		entry.child_static_data[5] = '\0';
		UASSERT(fm_mob_birth_journal::valid(entry));

		FmMobBirthJournal original;
		original.prefix = std::string("other block data\0preserved", 26);
		original.entries.push_back(entry);
		std::string encoded;
		UASSERT(fm_mob_birth_journal::encode(original, &encoded) ==
				FmMobBirthJournalResult::Ok);
		FmMobBirthJournal decoded;
		UASSERT(fm_mob_birth_journal::decode(encoded, &decoded));
		UASSERT(decoded.recognized);
		UASSERTEQ(std::string, decoded.prefix, original.prefix);
		UASSERTEQ(std::size_t, decoded.entries.size(), 1);
		const auto &restored = decoded.entries[0];
		UASSERTEQ(std::uint64_t, restored.birth_id, entry.birth_id);
		UASSERT(restored.phase == FmMobBirthJournalEntry::Phase::Waiting);
		UASSERTEQ(int, restored.remaining_attempts, 31);
		UASSERTEQ(std::string, restored.parent_guids[0], "parent-a");
		UASSERT(restored.parent_blocks == entry.parent_blocks);
		UASSERTEQ(std::uint32_t, restored.parent_birth_counts[1], 11);
		UASSERT(restored.child_position == entry.child_position);
		UASSERTEQ(std::string, restored.child_static_data, entry.child_static_data);

		auto corrupt = encoded;
		corrupt.back() ^= 1;
		FmMobBirthJournal rejected;
		UASSERT(!fm_mob_birth_journal::decode(corrupt, &rejected));
		UASSERT(!rejected.recognized);
		UASSERTEQ(std::string, rejected.prefix, corrupt);
		corrupt = encoded;
		corrupt[corrupt.size() / 2] ^= 0x40;
		UASSERT(!fm_mob_birth_journal::decode(corrupt, &rejected));

		FmMobBirthJournal unrelated;
		UASSERT(fm_mob_birth_journal::decode("other data", &unrelated));
		UASSERT(!unrelated.recognized);
		UASSERTEQ(std::string, unrelated.prefix, "other data");
		FmMobBirthJournal excessive;
		excessive.entries.resize(fm_mob_birth_journal::MAX_ENTRIES_PER_BLOCK + 1);
		UASSERT(fm_mob_birth_journal::encode(excessive, &encoded) ==
				FmMobBirthJournalResult::TooLarge);
		entry.child_static_data.resize(fm_mob_birth_journal::MAX_CHILD_DATA + 1);
		original.entries[0] = entry;
		UASSERT(fm_mob_birth_journal::encode(original, &encoded) ==
				FmMobBirthJournalResult::TooLarge);
	}
};

static TestFmMobBirthJournal g_test_instance;
