// Freeminer
// SPDX-License-Identifier: GPL-3.0-or-later

#include "test.h"
#include "constants.h"
#include "server/fm_mob_trace.h"

class TestFmMobTrace : public TestBase
{
public:
	TestFmMobTrace() { TestManager::registerTestModule(this); }
	const char *getName() override { return "TestFmMobTrace"; }
	void runTests(IGameDef *gamedef) override
	{
		(void)gamedef;
		TEST(testSelection);
	}

	void testSelection()
	{
		const v3opos_t inside(10 * BS, 22 * BS, -5 * BS);
		const FmMobTraceSelection selected(
				"freeminer:cow", "guid", " 10, 20, -5, 2 ", "path,birth");
		UASSERT(selected.valid());
		UASSERT(selected.accepts(
				"freeminer:cow", "guid", inside, FmMobTraceFamily::Path));
		UASSERT(selected.accepts(
				"freeminer:cow", "guid", inside, FmMobTraceFamily::Reproduction));
		UASSERT(!selected.accepts(
				"freeminer:cow", "guid", inside, FmMobTraceFamily::Food));
		UASSERT(!selected.accepts(
				"freeminer:rat", "guid", inside, FmMobTraceFamily::Path));
		UASSERT(!selected.accepts(
				"freeminer:cow", "other", inside, FmMobTraceFamily::Path));
		UASSERT(selected.accepts("freeminer:cow", "guid",
				v3opos_t(12 * BS, 20 * BS, -5 * BS), FmMobTraceFamily::Path));
		UASSERT(!selected.accepts("freeminer:cow", "guid",
				v3opos_t(13 * BS, 20 * BS, -5 * BS), FmMobTraceFamily::Path));

		const FmMobTraceSelection disabled("", "", "", "off");
		UASSERT(disabled.valid());
		UASSERT(!disabled.accepts("any", "guid", inside, FmMobTraceFamily::Lifecycle));

		const FmMobTraceSelection zero("", "", "0,-2,3,0", "environment");
		UASSERT(zero.valid());
		UASSERT(zero.accepts(
				"", "", v3opos_t(0, -2 * BS, 3 * BS), FmMobTraceFamily::Environment));
		UASSERT(!zero.accepts(
				"", "", v3opos_t(0, -BS, 3 * BS), FmMobTraceFamily::Environment));

		const FmMobTraceSelection aliases("", "", "", "movement,reproduction,queue");
		UASSERT(aliases.accepts(FmMobTraceFamily::Path));
		UASSERT(aliases.accepts(FmMobTraceFamily::Reproduction));
		UASSERT(aliases.accepts(FmMobTraceFamily::Async));
		UASSERTEQ(std::string, fm_mob_trace_family_name(FmMobTraceFamily::Reproduction),
				"birth");

		const FmMobTraceSelection malformed("freeminer:cow", "guid", "bad", "path");
		UASSERT(!malformed.valid());
		UASSERT(malformed.accepts("any", "any", inside, FmMobTraceFamily::Path));
		const FmMobTraceSelection bad_family("", "", "", "path,unknown");
		UASSERT(!bad_family.valid());
		UASSERT(bad_family.accepts(FmMobTraceFamily::Spawn));

		const FmMobTraceSelection defaults;
		UASSERT(defaults.valid());
		UASSERT(defaults.accepts(
				"anything", "anything", inside, FmMobTraceFamily::Other));
		UASSERT(defaults.accepts(
				"anything", "anything", inside, FmMobTraceFamily::Lifecycle));
	}
};
static TestFmMobTrace g_test_instance;
