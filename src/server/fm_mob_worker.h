// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include "server/fm_mob_brain.h"
#include "server/fm_mob_path.h"
#include "threading/ThreadPool.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <exception>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

struct FmMobBrainJob
{
	std::shared_ptr<const fm_mob_brain::Model> model;
	std::shared_ptr<std::atomic_bool> cancel;
	fm_mob_brain::Snapshot snapshot;
	int current_goal = -1;
	std::int16_t switch_margin = 0;
};

struct FmMobBrainResult
{
	bool valid = false;
	int selected = -1;
	fm_mob_brain::Outputs residuals{};
};

struct FmMobBrainV2Job
{
	std::shared_ptr<const fm_mob_brain::ModelV2> model;
	std::shared_ptr<std::atomic_bool> cancel;
	fm_mob_brain::SnapshotFor<fm_mob_brain::FMB2_OUTPUTS> snapshot;
	int current_goal = -1;
	std::int16_t switch_margin = 0;
};

struct FmMobBrainV2Result
{
	bool valid = false;
	int selected = -1;
	fm_mob_brain::OutputsFor<fm_mob_brain::FMB2_OUTPUTS> residuals{};
};

struct FmMobBrainV3Job
{
	std::shared_ptr<const fm_mob_brain::ModelV3> model;
	std::shared_ptr<std::atomic_bool> cancel;
	fm_mob_brain::SnapshotFor<fm_mob_brain::FMB3_OUTPUTS> snapshot;
	int current_goal = -1;
	std::int16_t switch_margin = 0;
};

struct FmMobBrainV3Result
{
	bool valid = false;
	int selected = -1;
	fm_mob_brain::OutputsFor<fm_mob_brain::FMB3_OUTPUTS> residuals{};
};

struct FmMobPathResult
{
	std::vector<v3pos_t> path;
	size_t expansions = 0;
	double elapsed_ms = 0.0;
	bool budget_exceeded = false;
};

struct FmMobWorkerJobMetrics
{
	std::array<std::size_t, 3> queued{};
	std::array<std::size_t, 3> in_flight{};
	std::array<std::size_t, 3> rejected{};
	std::array<std::uint64_t, 3> completed{};
	std::array<std::uint64_t, 3> queue_wait_us_total{};
	std::array<std::uint64_t, 3> run_us_total{};
	std::array<std::uint64_t, 3> run_us_max{};
	std::array<std::uint64_t, 3> window_rejected{};
	std::array<std::uint64_t, 3> window_completed{};
	std::array<std::uint64_t, 3> window_queue_wait_us_total{};
	std::array<std::uint64_t, 3> window_run_us_total{};
	std::array<std::uint64_t, 3> window_run_us_max{};
	std::array<std::size_t, 3> recent_samples{};
	std::array<std::uint64_t, 3> queue_wait_p50_us{};
	std::array<std::uint64_t, 3> queue_wait_p95_us{};
	std::array<std::uint64_t, 3> queue_wait_p99_us{};
	std::array<std::uint64_t, 3> run_p50_us{};
	std::array<std::uint64_t, 3> run_p95_us{};
	std::array<std::uint64_t, 3> run_p99_us{};
};

struct FmMobWorkerOwnerMetrics
{
	std::string owner;
	FmMobWorkerJobMetrics jobs;
};

struct FmMobWorkerMetricsSnapshot
{
	FmMobWorkerJobMetrics global;
	std::vector<FmMobWorkerOwnerMetrics> owners;
	std::uint64_t path_snapshot_count = 0;
	std::uint64_t path_snapshot_capture_us_total = 0;
	std::uint64_t path_snapshot_capture_us_max = 0;
	std::uint64_t path_snapshot_nodes_total = 0;
	std::uint64_t path_snapshot_window_count = 0;
	std::uint64_t path_snapshot_window_capture_us_total = 0;
	std::uint64_t path_snapshot_window_nodes_total = 0;
};

class FmMobWorkerPool
{
public:
	explicit FmMobWorkerPool(unsigned int workers, std::string world_path = {});
	~FmMobWorkerPool();
	FmMobWorkerPool(const FmMobWorkerPool &) = delete;
	FmMobWorkerPool &operator=(const FmMobWorkerPool &) = delete;

	std::shared_ptr<const fm_mob_brain::Model> loadModel(
			const std::string &path, std::string_view expected_tree = {});
	std::shared_ptr<const fm_mob_brain::ModelV2> loadModelV2(
			const std::string &path, std::string_view expected_tree = {});
	std::shared_ptr<const fm_mob_brain::ModelV3> loadModelV3(
			const std::string &path, std::string_view expected_tree = {});
	std::future<FmMobBrainResult> evaluate(
			const FmMobBrainJob &job, const std::string &owner = "unknown");
	std::future<FmMobBrainV2Result> evaluateV2(
			const FmMobBrainV2Job &job, const std::string &owner = "unknown");
	std::future<FmMobBrainV3Result> evaluateV3(
			const FmMobBrainV3Job &job, const std::string &owner = "unknown");
	std::future<std::vector<v3pos_t>> findPath(FmMobPathSnapshot snapshot,
			std::shared_ptr<std::atomic_bool> cancel = {},
			const std::string &owner = "unknown");
	std::future<FmMobPathResult> findPathWithMetrics(FmMobPathSnapshot snapshot,
			std::shared_ptr<std::atomic_bool> cancel = {},
			const std::string &owner = "unknown");
	std::future<FmMobPathCostResult> findPathCosts(FmMobPathSnapshot snapshot,
			std::vector<v3pos_t> targets, std::shared_ptr<std::atomic_bool> cancel = {},
			const std::string &owner = "unknown");
	bool hasWorkers() const { return static_cast<bool>(m_pool); }
	bool brainsEnabled() const { return m_brain_enabled; }
	std::size_t getQueuedTaskCount() const
	{
		return m_pool ? m_pool->fm_get_queued_task_count() : 0;
	}
	std::size_t getInFlightTaskCount() const
	{
		return m_pool ? m_pool->fm_get_in_flight_task_count() : 0;
	}
	std::size_t getWorkerCount() const
	{
		return m_pool ? m_pool->fm_get_worker_count() : 0;
	}
	// Returns cumulative totals and consumes the interval counters atomically.
	FmMobWorkerMetricsSnapshot getMetricsSnapshot();
	void shutdown();

private:
	void recordPathSnapshot(const FmMobPathSnapshot &snapshot);
	std::atomic<std::uint64_t> m_path_snapshot_count{0};
	std::atomic<std::uint64_t> m_path_snapshot_capture_us_total{0};
	std::atomic<std::uint64_t> m_path_snapshot_capture_us_max{0};
	std::atomic<std::uint64_t> m_path_snapshot_nodes_total{0};
	std::atomic<std::uint64_t> m_path_snapshot_window_count{0};
	std::atomic<std::uint64_t> m_path_snapshot_window_capture_us_total{0};
	std::atomic<std::uint64_t> m_path_snapshot_window_nodes_total{0};
	static constexpr std::size_t TIMING_SAMPLE_CAPACITY = 128;
	struct TimingSamples
	{
		std::array<std::uint64_t, TIMING_SAMPLE_CAPACITY> queue_wait_us{};
		std::array<std::uint64_t, TIMING_SAMPLE_CAPACITY> run_us{};
		std::size_t count = 0;
		std::size_t next = 0;
	};
	static void addTimingSample(
			TimingSamples &samples, std::uint64_t queue_wait_us, std::uint64_t run_us);
	static std::uint64_t percentile(
			const std::array<std::uint64_t, TIMING_SAMPLE_CAPACITY> &samples,
			std::size_t count, unsigned int percentile);
	static void fillTimingMetrics(const TimingSamples &samples, std::size_t index,
			FmMobWorkerJobMetrics *metrics);
	enum class JobKind : std::size_t
	{
		Brain,
		Path,
		RouteCosts,
		Count
	};
	template <typename Function>
	auto trackJob(JobKind kind, std::string owner, Function function)
	{
		const auto index = static_cast<std::size_t>(kind);
		return [this, kind, index, owner = std::move(owner),
					   queued_at = std::chrono::steady_clock::now(),
					   function = std::move(function)]() mutable {
			const auto started_at = std::chrono::steady_clock::now();
			m_job_queued[index].fetch_sub(1, std::memory_order_relaxed);
			m_job_in_flight[index].fetch_add(1, std::memory_order_relaxed);
			startOwnerJob(kind, owner);
			struct Completion
			{
				FmMobWorkerPool &pool;
				JobKind kind;
				const std::string &owner;
				std::atomic<std::size_t> &in_flight;
				std::chrono::steady_clock::time_point queued_at;
				std::chrono::steady_clock::time_point started_at;
				~Completion()
				{
					const auto finished_at = std::chrono::steady_clock::now();
					const auto queue_wait =
							std::chrono::duration_cast<std::chrono::microseconds>(
									started_at - queued_at)
									.count();
					const auto run_time =
							std::chrono::duration_cast<std::chrono::microseconds>(
									finished_at - started_at)
									.count();
					in_flight.fetch_sub(1, std::memory_order_relaxed);
					pool.finishOwnerJob(kind, owner,
							static_cast<std::uint64_t>(
									std::max<std::int64_t>(0, queue_wait)),
							static_cast<std::uint64_t>(
									std::max<std::int64_t>(0, run_time)));
				}
			} completion{
					*this, kind, owner, m_job_in_flight[index], queued_at, started_at};
			return function();
		};
	}
	template <typename Function>
	auto runInline(JobKind kind, const std::string &owner, Function function)
	{
		const auto owner_key = queueOwnerJob(kind, owner);
		auto task = trackJob(kind, owner_key, std::move(function));
		return task();
	}
	std::string queueOwnerJob(JobKind kind, const std::string &owner);
	void startOwnerJob(JobKind kind, const std::string &owner);
	void finishOwnerJob(JobKind kind, const std::string &owner,
			std::uint64_t queue_wait_us, std::uint64_t run_us);
	void rejectJob(JobKind kind, const std::string &owner);
	template <typename Result>
	std::future<Result> observeAdmission(
			std::future<Result> future, JobKind kind, const std::string &owner)
	{
		if (future.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
			return future;
		std::promise<Result> promise;
		try {
			promise.set_value(future.get());
		} catch (const progschj::would_block &) {
			rejectJob(kind, owner);
			promise.set_exception(std::current_exception());
		} catch (...) {
			promise.set_exception(std::current_exception());
		}
		return promise.get_future();
	}
	std::string normalizeOwner(const std::string &owner) const;
	std::array<std::atomic<std::size_t>, static_cast<std::size_t>(JobKind::Count)>
			m_job_queued{};
	std::array<std::atomic<std::size_t>, static_cast<std::size_t>(JobKind::Count)>
			m_job_in_flight{};
	std::array<std::atomic<std::size_t>, static_cast<std::size_t>(JobKind::Count)>
			m_job_rejected{};
	std::array<std::atomic<std::uint64_t>, static_cast<std::size_t>(JobKind::Count)>
			m_job_completed{};
	std::array<std::atomic<std::uint64_t>, static_cast<std::size_t>(JobKind::Count)>
			m_job_queue_wait_us_total{};
	std::array<std::atomic<std::uint64_t>, static_cast<std::size_t>(JobKind::Count)>
			m_job_run_us_total{};
	std::array<std::atomic<std::uint64_t>, static_cast<std::size_t>(JobKind::Count)>
			m_job_run_us_max{};
	mutable std::mutex m_job_metrics_mutex;
	std::map<std::string, FmMobWorkerJobMetrics> m_owner_job_metrics;
	std::array<TimingSamples, static_cast<std::size_t>(JobKind::Count)>
			m_job_timing_samples{};
	std::array<std::uint64_t, static_cast<std::size_t>(JobKind::Count)>
			m_job_window_rejected{};
	std::array<std::uint64_t, static_cast<std::size_t>(JobKind::Count)>
			m_job_window_completed{};
	std::array<std::uint64_t, static_cast<std::size_t>(JobKind::Count)>
			m_job_window_queue_wait_us_total{};
	std::array<std::uint64_t, static_cast<std::size_t>(JobKind::Count)>
			m_job_window_run_us_total{};
	std::array<std::uint64_t, static_cast<std::size_t>(JobKind::Count)>
			m_job_window_run_us_max{};
	std::map<std::string,
			std::array<TimingSamples, static_cast<std::size_t>(JobKind::Count)>>
			m_owner_timing_samples;
	static FmMobBrainResult run(const FmMobBrainJob &job);
	static FmMobBrainV2Result runV2(const FmMobBrainV2Job &job);
	static FmMobBrainV3Result runV3(const FmMobBrainV3Job &job);
	static FmMobPathResult runPath(
			FmMobPathSnapshot snapshot, std::shared_ptr<std::atomic_bool> cancel);

	std::unique_ptr<progschj::ThreadPool> m_pool;
	std::mutex m_model_mutex;
	std::map<std::string, std::shared_ptr<const fm_mob_brain::Model>> m_models;
	std::map<std::string, std::shared_ptr<const fm_mob_brain::ModelV2>> m_models_v2;
	std::map<std::string, std::shared_ptr<const fm_mob_brain::ModelV3>> m_models_v3;
	std::string m_model_asset_directory;
	bool m_brain_enabled = true;
};
