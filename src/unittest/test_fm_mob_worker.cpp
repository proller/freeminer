// Freeminer
// SPDX-License-Identifier: GPL-3.0-or-later

#include "test.h"
#include "filesys.h"
#include "server/fm_mob_behavior_tree.h"
#include "server/fm_village_brain.h"
#include "server/fm_mob_worker.h"

#include <fstream>
#include <limits>

class TestFmMobWorker : public TestBase
{
public:
	TestFmMobWorker() { TestManager::registerTestModule(this); }
	const char *getName() override { return "TestFmMobWorker"; }
	void runTests(IGameDef *) override
	{
		TEST(testWorkerEvaluation);
		TEST(testBrainMutation);
		TEST(testVillageBrain);
	}

	void testVillageBrain()
	{
		using namespace fm_village_brain;
		Model model;
		model.network.id = 19;
		const std::size_t bias = fm_mob_brain::INPUTS * fm_mob_brain::HIDDEN +
								 fm_mob_brain::HIDDEN +
								 fm_mob_brain::HIDDEN * fm_mob_brain::OUTPUTS;
		model.network.parameters[bias + static_cast<int>(Activity::Work)] =
				fm_mob_brain::SCALE;
		std::string bytes;
		UASSERT(encode(model, bytes));
		fm_mob_brain::Model wildlife;
		UASSERT(!fm_mob_brain::decode(bytes, wildlife));
		Model loaded;
		UASSERT(decode(bytes, loaded));
		UASSERTEQ(std::uint32_t, loaded.network.id, 19);
		std::string wildlife_bytes;
		UASSERT(fm_mob_brain::encode(model.network, wildlife_bytes));
		UASSERT(!decode(wildlife_bytes, loaded));
		fm_mob_brain::Snapshot snapshot;
		snapshot.eligible = (1u << static_cast<int>(Activity::Rest)) |
							(1u << static_cast<int>(Activity::Work));
		const int rest = static_cast<int>(Activity::Rest);
		const int work = static_cast<int>(Activity::Work);
		auto result =
				decide(Mandatory::None, Mode::Shadow, &loaded, snapshot, -1, rest, 0);
		UASSERT(result.neural_valid && result.proposed == work &&
				result.selected == rest);
		result = decide(Mandatory::None, Mode::Active, &loaded, snapshot, -1, rest, 0);
		UASSERT(result.neural_valid && result.selected == work);
		snapshot.eligible = 1u << rest;
		result = decide(Mandatory::None, Mode::Active, &loaded, snapshot, -1, rest, 0);
		UASSERT(result.neural_valid && result.selected == rest);
		result = decide(
				Mandatory::LeasedJob, Mode::Active, &loaded, snapshot, -1, rest, 0);
		UASSERT(result.mandatory == Mandatory::LeasedJob && result.selected == -1 &&
				!result.neural_valid);
		result = decide(Mandatory::None, Mode::Active, nullptr, snapshot, -1, rest, 0);
		UASSERT(!result.neural_valid && result.selected == rest);
	}

	void testBrainMutation()
	{
		fm_mob_brain::Model founder;
		founder.id = 7;
		founder.parameters[0] = 256;
		founder.founder_id = founder.id;
		founder.founder_parameters = founder.parameters;
		founder.has_founder = true;
		const auto original = founder;

		const auto first = fm_mob_brain::mutate(founder, 12345, 1000);
		const auto repeated = fm_mob_brain::mutate(founder, 12345, 1000);
		UASSERT(first.id != 0);
		UASSERTEQ(std::uint32_t, first.id, repeated.id);
		UASSERT(first.parameters == repeated.parameters);
		UASSERT(first.parameters != founder.parameters);
		UASSERT(founder.parameters == original.parameters);
		UASSERT(fm_mob_brain::validInheritance(first));

		const auto exact_copy = fm_mob_brain::mutate(founder, 12346, 0);
		UASSERT(exact_copy.parameters == founder.parameters);
		UASSERT(exact_copy.founder_parameters == founder.founder_parameters);

		auto descendant = founder;
		for (std::uint64_t birth = 1; birth <= 5000; ++birth) {
			const auto parent = descendant;
			auto child = fm_mob_brain::mutate(descendant, birth, 1000);
			UASSERT(fm_mob_brain::validInheritance(child));
			UASSERT(descendant.parameters == parent.parameters);
			UASSERT(child.founder_parameters == founder.founder_parameters);

			std::size_t changed = 0;
			for (std::size_t i = 0; i < fm_mob_brain::PARAMETERS; ++i) {
				const int delta = int(child.parameters[i]) - parent.parameters[i];
				if (!delta)
					continue;
				++changed;
				UASSERT(std::abs(delta) >= 8 && std::abs(delta) <= 32);
			}
			UASSERT(changed <= 1);

			std::string encoded;
			UASSERT(fm_mob_brain::encodeInheritance(child, encoded));
			fm_mob_brain::Model restored;
			UASSERT(fm_mob_brain::decodeInheritance(encoded, restored));
			UASSERT(restored.parameters == child.parameters);
			UASSERT(restored.founder_parameters == child.founder_parameters);
			descendant = std::move(child);
		}
		UASSERT(founder.parameters == original.parameters);
	}

	void testWorkerEvaluation()
	{
		auto model = std::make_shared<fm_mob_brain::Model>();
		model->id = 42;
		const auto output_bias = fm_mob_brain::INPUTS * fm_mob_brain::HIDDEN +
								 fm_mob_brain::HIDDEN +
								 fm_mob_brain::HIDDEN * fm_mob_brain::OUTPUTS;
		const auto goal = static_cast<std::size_t>(fm_mob_brain::Goal::Wander);
		model->parameters[output_bias + goal] = fm_mob_brain::SCALE;
		std::string encoded;
		UASSERT(fm_mob_brain::encode(*model, encoded));
		UASSERTEQ(size_t, encoded.size(), fm_mob_brain::MODEL_SIZE);

		const auto world_path = getTestTempDirectory();
		const auto asset_dir = world_path + DIR_DELIM + "mob_models";
		UASSERT(fs::CreateDir(asset_dir));
		const std::string filename = "test_model.bin";
		{
			std::ofstream out(asset_dir + DIR_DELIM + filename, std::ios::binary);
			UASSERT(out.is_open());
			out.write(encoded.data(), encoded.size());
			UASSERT(out.good());
		}
		FmMobWorkerPool inline_pool(0, world_path);
		auto loaded = inline_pool.loadModel(filename);
		UASSERT(loaded && loaded->id == 42);
		UASSERT(inline_pool.loadModel(filename) == loaded);
		UASSERT(!inline_pool.loadModel(filename + ".missing"));
		UASSERT(!inline_pool.loadModel("../" + filename));
		UASSERT(!inline_pool.loadModel(asset_dir + DIR_DELIM + filename));

		FmMobBrainJob job;
		job.model = loaded;
		job.snapshot.eligible =
				1u << static_cast<unsigned int>(fm_mob_brain::Goal::Idle) |
				1u << static_cast<unsigned int>(fm_mob_brain::Goal::Wander);
		job.snapshot.base_scores[static_cast<std::size_t>(fm_mob_brain::Goal::Idle)] =
				fm_mob_brain::SCALE / 5;
		job.snapshot.base_scores[goal] = fm_mob_brain::SCALE * 3 / 5;
		job.snapshot.inputs = {};
		job.current_goal = static_cast<int>(fm_mob_brain::Goal::Idle);
		auto expected = inline_pool.evaluate(job).get();
		UASSERT(expected.valid);
		UASSERTEQ(int, expected.selected, 1);
		UASSERTEQ(std::int16_t, expected.residuals[goal], fm_mob_brain::SCALE);
		int executed = -1;
		const auto execute = [&](fm_mob_brain::Goal action) {
			executed = static_cast<int>(action);
			return true;
		};
		UASSERT(fm_mob_behavior_tree::tick_neural_selector(
				expected.selected, job.snapshot.eligible, execute));
		UASSERTEQ(int, executed, expected.selected);
		executed = -1;
		UASSERT(!fm_mob_behavior_tree::tick_neural_selector(expected.selected,
				1u << static_cast<unsigned int>(fm_mob_brain::Goal::Idle), execute));
		UASSERT(!fm_mob_behavior_tree::tick_neural_selector(
				-1, job.snapshot.eligible, execute));
		UASSERTEQ(int, executed, -1);
		UASSERT(!fm_mob_behavior_tree::tick_neural_selector(expected.selected,
				job.snapshot.eligible, [](fm_mob_brain::Goal) { return false; }));
		using fm_mob_behavior_tree::goal_bit;
		using fm_mob_behavior_tree::wildlife_profile;
		using fm_mob_brain::Goal;
		UASSERT(wildlife_profile("rat", false) & goal_bit(Goal::ReturnHome));
		UASSERT(!(wildlife_profile("cow", false) & goal_bit(Goal::ReturnHome)));
		UASSERT(wildlife_profile("cow", false) & goal_bit(Goal::Regroup));
		UASSERT(wildlife_profile("bird", false) & goal_bit(Goal::SeekShelter));
		UASSERT(wildlife_profile("wander", true) & goal_bit(Goal::Regroup));
		UASSERT(wildlife_profile("npc", false) & goal_bit(Goal::Idle));
		UASSERT(wildlife_profile("npc", false) & goal_bit(Goal::Wander));
		UASSERT(!(wildlife_profile("npc", false) & goal_bit(Goal::Forage)));

		{
			FmMobWorkerPool worker_pool(2);
			auto actual = worker_pool.evaluate(job).get();
			UASSERT(actual.valid);
			UASSERTEQ(int, actual.selected, expected.selected);
			for (std::size_t i = 0; i < fm_mob_brain::OUTPUTS; ++i)
				UASSERTEQ(std::int16_t, actual.residuals[i], expected.residuals[i]);
			worker_pool.shutdown();
			UASSERT(worker_pool.evaluate(job).get().valid);
		}

		fm_mob_brain::Inputs invalid_input;
		const auto normalized = std::array<float, fm_mob_brain::INPUTS>{
				std::numeric_limits<float>::quiet_NaN()};
		UASSERT(!fm_mob_brain::quantize(normalized, invalid_input));
		job.model = nullptr;
		UASSERT(!inline_pool.evaluate(job).get().valid);
		job.model = loaded;
		job.snapshot.eligible = 0;
		UASSERT(!inline_pool.evaluate(job).get().valid);
		job.snapshot.eligible = 1u << static_cast<unsigned int>(fm_mob_brain::Goal::Idle);
		job.snapshot.inputs[0] = fm_mob_brain::SCALE + 1;
		UASSERT(!inline_pool.evaluate(job).get().valid);
		FmMobWorkerPool worker_pool(1);
		UASSERT(!worker_pool.evaluate(job).get().valid);
	}
};

static TestFmMobWorker g_test_instance;
