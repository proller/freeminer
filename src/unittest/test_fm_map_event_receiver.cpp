// Freeminer
// SPDX-License-Identifier: GPL-3.0-or-later

#include "test.h"
#include "serverenvironment.h"

#include <atomic>
#include <thread>

class TestFmMapEventReceiver : public TestBase
{
public:
	TestFmMapEventReceiver() { TestManager::registerTestModule(this); }
	const char *getName() override { return "TestFmMapEventReceiver"; }
	void runTests(IGameDef *) override { TEST(testConcurrentEvents); }

	void testConcurrentEvents()
	{
		OnMapblocksChangedReceiver receiver;
		receiver.receiving = true;
		constexpr int workers = 4;
		constexpr int per_worker = 2000;
		std::atomic<int> finished{0};
		std::vector<std::thread> threads;
		for (int worker = 0; worker < workers; ++worker) {
			threads.emplace_back([&, worker]() {
				for (int i = 0; i < per_worker; ++i) {
					MapEditEvent event;
					const v3bpos_t pos(worker, i, 0);
					event.modified_blocks.emplace_back(pos.X, pos.Y, pos.Z);
					receiver.onMapEditEvent(event);
				}
				++finished;
			});
		}
		decltype(receiver.modified_blocks) collected;
		while (finished.load() != workers) {
			auto batch = receiver.takeModifiedBlocks();
			collected.insert(batch.begin(), batch.end());
			std::this_thread::yield();
		}
		for (auto &thread : threads)
			thread.join();
		auto batch = receiver.takeModifiedBlocks();
		collected.insert(batch.begin(), batch.end());
		UASSERTEQ(size_t, collected.size(), workers * per_worker);
		UASSERT(receiver.takeModifiedBlocks().empty());
	}
};

static TestFmMapEventReceiver g_test_instance;
