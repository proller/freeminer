// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "server/fm_mob_worker.h"

#include "filesys.h"
#include "log.h"
#include "settings.h"

#include <algorithm>
#include <chrono>
#include <exception>
#include <filesystem>
#include <fstream>

namespace
{
bool model_tree_matches(const std::string &directory, const std::string &path,
		std::string_view expected_tree)
{
	if (expected_tree.empty())
		return true;
	const auto sidecar = directory + DIR_DELIM + path + ".tree";
	std::error_code error;
	if (!std::filesystem::exists(sidecar, error))
		return !error;
	std::ifstream input(sidecar, std::ios::binary);
	std::string recorded_tree;
	if (!input || !std::getline(input, recorded_tree) || recorded_tree.size() > 64 ||
			recorded_tree != expected_tree)
		return false;
	char extra;
	return !input.get(extra);
}
} // namespace

FmMobWorkerPool::FmMobWorkerPool(unsigned int workers, std::string world_path) :
		m_model_asset_directory(std::move(world_path))
{
	if (g_settings)
		g_settings->getBoolNoEx("fm_mob_brain_enabled", m_brain_enabled);
	if (!m_model_asset_directory.empty()) {
		if (m_model_asset_directory.back() != DIR_DELIM[0])
			m_model_asset_directory += DIR_DELIM;
		m_model_asset_directory += "mob_models";
	}
	if (workers != 0) {
		m_pool = std::make_unique<progschj::ThreadPool>(workers);
		m_pool->set_queue_size_limit(std::max<std::size_t>(16, workers * 16));
	}
}

FmMobWorkerPool::~FmMobWorkerPool()
{
	shutdown();
}

void FmMobWorkerPool::shutdown()
{
	m_pool.reset();
}

FmMobWorkerMetricsSnapshot FmMobWorkerPool::getMetricsSnapshot()
{
	std::lock_guard<std::mutex> lock(m_job_metrics_mutex);
	FmMobWorkerMetricsSnapshot snapshot;
	auto &metrics = snapshot.global;
	for (std::size_t i = 0; i < metrics.queued.size(); ++i) {
		metrics.queued[i] = m_job_queued[i].load(std::memory_order_relaxed);
		metrics.in_flight[i] = m_job_in_flight[i].load(std::memory_order_relaxed);
		metrics.rejected[i] = m_job_rejected[i].load(std::memory_order_relaxed);
		metrics.completed[i] = m_job_completed[i].load(std::memory_order_relaxed);
		metrics.queue_wait_us_total[i] =
				m_job_queue_wait_us_total[i].load(std::memory_order_relaxed);
		metrics.run_us_total[i] = m_job_run_us_total[i].load(std::memory_order_relaxed);
		metrics.run_us_max[i] = m_job_run_us_max[i].load(std::memory_order_relaxed);
		metrics.window_rejected[i] = m_job_window_rejected[i];
		metrics.window_completed[i] = m_job_window_completed[i];
		metrics.window_queue_wait_us_total[i] = m_job_window_queue_wait_us_total[i];
		metrics.window_run_us_total[i] = m_job_window_run_us_total[i];
		metrics.window_run_us_max[i] = m_job_window_run_us_max[i];
		m_job_window_rejected[i] = 0;
		m_job_window_completed[i] = 0;
		m_job_window_queue_wait_us_total[i] = 0;
		m_job_window_run_us_total[i] = 0;
		m_job_window_run_us_max[i] = 0;
		fillTimingMetrics(m_job_timing_samples[i], i, &metrics);
	}
	snapshot.owners.reserve(m_owner_job_metrics.size());
	for (auto &[owner, jobs] : m_owner_job_metrics) {
		auto metrics = jobs;
		for (std::size_t i = 0; i < metrics.window_completed.size(); ++i) {
			jobs.window_rejected[i] = 0;
			jobs.window_completed[i] = 0;
			jobs.window_queue_wait_us_total[i] = 0;
			jobs.window_run_us_total[i] = 0;
			jobs.window_run_us_max[i] = 0;
		}
		const auto samples = m_owner_timing_samples.find(owner);
		if (samples != m_owner_timing_samples.end())
			for (std::size_t i = 0; i < samples->second.size(); ++i)
				fillTimingMetrics(samples->second[i], i, &metrics);
		snapshot.owners.push_back({owner, std::move(metrics)});
	}
	snapshot.path_snapshot_count = m_path_snapshot_count.load(std::memory_order_relaxed);
	snapshot.path_snapshot_capture_us_total =
			m_path_snapshot_capture_us_total.load(std::memory_order_relaxed);
	snapshot.path_snapshot_capture_us_max =
			m_path_snapshot_capture_us_max.load(std::memory_order_relaxed);
	snapshot.path_snapshot_nodes_total =
			m_path_snapshot_nodes_total.load(std::memory_order_relaxed);
	snapshot.path_snapshot_window_count =
			m_path_snapshot_window_count.exchange(0, std::memory_order_relaxed);
	snapshot.path_snapshot_window_capture_us_total =
			m_path_snapshot_window_capture_us_total.exchange(
					0, std::memory_order_relaxed);
	snapshot.path_snapshot_window_nodes_total =
			m_path_snapshot_window_nodes_total.exchange(0, std::memory_order_relaxed);
	return snapshot;
}

void FmMobWorkerPool::recordPathSnapshot(const FmMobPathSnapshot &snapshot)
{
	const auto capture_us = snapshot.capture_time_us;
	const auto node_count = static_cast<std::uint64_t>(snapshot.nodes.size());
	m_path_snapshot_count.fetch_add(1, std::memory_order_relaxed);
	m_path_snapshot_capture_us_total.fetch_add(capture_us, std::memory_order_relaxed);
	m_path_snapshot_nodes_total.fetch_add(node_count, std::memory_order_relaxed);
	m_path_snapshot_window_count.fetch_add(1, std::memory_order_relaxed);
	m_path_snapshot_window_capture_us_total.fetch_add(
			capture_us, std::memory_order_relaxed);
	m_path_snapshot_window_nodes_total.fetch_add(node_count, std::memory_order_relaxed);
	auto maximum = m_path_snapshot_capture_us_max.load(std::memory_order_relaxed);
	while (maximum < capture_us &&
			!m_path_snapshot_capture_us_max.compare_exchange_weak(
					maximum, capture_us, std::memory_order_relaxed)) {
	}
}

void FmMobWorkerPool::addTimingSample(
		TimingSamples &samples, std::uint64_t queue_wait_us, std::uint64_t run_us)
{
	samples.queue_wait_us[samples.next] = queue_wait_us;
	samples.run_us[samples.next] = run_us;
	samples.next = (samples.next + 1) % TIMING_SAMPLE_CAPACITY;
	samples.count = std::min(samples.count + 1, TIMING_SAMPLE_CAPACITY);
}

std::uint64_t FmMobWorkerPool::percentile(
		const std::array<std::uint64_t, TIMING_SAMPLE_CAPACITY> &samples,
		std::size_t count, unsigned int percentile)
{
	if (count == 0)
		return 0;
	auto sorted = samples;
	std::sort(sorted.begin(), sorted.begin() + count);
	const std::size_t rank = (percentile * count + 99) / 100;
	return sorted[std::max<std::size_t>(1, rank) - 1];
}

void FmMobWorkerPool::fillTimingMetrics(
		const TimingSamples &samples, std::size_t index, FmMobWorkerJobMetrics *metrics)
{
	if (!metrics || index >= metrics->recent_samples.size())
		return;
	metrics->recent_samples[index] = samples.count;
	metrics->queue_wait_p50_us[index] =
			percentile(samples.queue_wait_us, samples.count, 50);
	metrics->queue_wait_p95_us[index] =
			percentile(samples.queue_wait_us, samples.count, 95);
	metrics->queue_wait_p99_us[index] =
			percentile(samples.queue_wait_us, samples.count, 99);
	metrics->run_p50_us[index] = percentile(samples.run_us, samples.count, 50);
	metrics->run_p95_us[index] = percentile(samples.run_us, samples.count, 95);
	metrics->run_p99_us[index] = percentile(samples.run_us, samples.count, 99);
}

std::string FmMobWorkerPool::normalizeOwner(const std::string &owner) const
{
	if (owner.empty() || owner.size() > 64)
		return "other";
	return owner;
}

std::string FmMobWorkerPool::queueOwnerJob(JobKind kind, const std::string &owner)
{
	const auto index = static_cast<std::size_t>(kind);
	m_job_queued[index].fetch_add(1, std::memory_order_relaxed);
	std::lock_guard<std::mutex> lock(m_job_metrics_mutex);
	auto key = normalizeOwner(owner);
	if (!m_owner_job_metrics.count(key) && m_owner_job_metrics.size() >= 63)
		key = "other";
	++m_owner_job_metrics[key].queued[index];
	return key;
}

void FmMobWorkerPool::startOwnerJob(JobKind kind, const std::string &owner)
{
	const auto index = static_cast<std::size_t>(kind);
	std::lock_guard<std::mutex> lock(m_job_metrics_mutex);
	auto found = m_owner_job_metrics.find(owner);
	if (found == m_owner_job_metrics.end())
		return;
	if (found->second.queued[index] > 0)
		--found->second.queued[index];
	++found->second.in_flight[index];
}

void FmMobWorkerPool::finishOwnerJob(JobKind kind, const std::string &owner,
		std::uint64_t queue_wait_us, std::uint64_t run_us)
{
	const auto index = static_cast<std::size_t>(kind);
	m_job_completed[index].fetch_add(1, std::memory_order_relaxed);
	m_job_queue_wait_us_total[index].fetch_add(queue_wait_us, std::memory_order_relaxed);
	m_job_run_us_total[index].fetch_add(run_us, std::memory_order_relaxed);
	auto maximum = m_job_run_us_max[index].load(std::memory_order_relaxed);
	while (maximum < run_us && !m_job_run_us_max[index].compare_exchange_weak(
									   maximum, run_us, std::memory_order_relaxed)) {
	}
	std::lock_guard<std::mutex> lock(m_job_metrics_mutex);
	addTimingSample(m_job_timing_samples[index], queue_wait_us, run_us);
	auto found = m_owner_job_metrics.find(owner);
	if (found == m_owner_job_metrics.end())
		return;
	if (found->second.in_flight[index] > 0)
		--found->second.in_flight[index];
	++found->second.completed[index];
	found->second.queue_wait_us_total[index] += queue_wait_us;
	found->second.run_us_total[index] += run_us;
	found->second.run_us_max[index] = std::max(found->second.run_us_max[index], run_us);
	++m_job_window_completed[index];
	m_job_window_queue_wait_us_total[index] += queue_wait_us;
	m_job_window_run_us_total[index] += run_us;
	m_job_window_run_us_max[index] = std::max(m_job_window_run_us_max[index], run_us);
	++found->second.window_completed[index];
	found->second.window_queue_wait_us_total[index] += queue_wait_us;
	found->second.window_run_us_total[index] += run_us;
	found->second.window_run_us_max[index] =
			std::max(found->second.window_run_us_max[index], run_us);
	addTimingSample(m_owner_timing_samples[owner][index], queue_wait_us, run_us);
}

void FmMobWorkerPool::rejectJob(JobKind kind, const std::string &owner)
{
	const auto index = static_cast<std::size_t>(kind);
	m_job_queued[index].fetch_sub(1, std::memory_order_relaxed);
	m_job_rejected[index].fetch_add(1, std::memory_order_relaxed);
	std::lock_guard<std::mutex> lock(m_job_metrics_mutex);
	auto found = m_owner_job_metrics.find(owner);
	if (found == m_owner_job_metrics.end())
		return;
	if (found->second.queued[index] > 0)
		--found->second.queued[index];
	++found->second.rejected[index];
	++m_job_window_rejected[index];
	++found->second.window_rejected[index];
}

std::shared_ptr<const fm_mob_brain::Model> FmMobWorkerPool::loadModel(
		const std::string &path, std::string_view expected_tree)
{
	if (path.empty())
		return {};
	const bool safe_name = path.find('/') == std::string::npos &&
						   path.find('\\') == std::string::npos && path != "." &&
						   path != "..";
	if (!safe_name || m_model_asset_directory.empty()) {
		warningstream << "[fm_mob] event=model_rejected reason=invalid_asset_name"
					  << std::endl;
		return {};
	}
	if (!model_tree_matches(m_model_asset_directory, path, expected_tree)) {
		warningstream << "[fm_mob] event=model_rejected reason=tree_mismatch"
					  << " schema=fmb1" << std::endl;
		return {};
	}
	std::lock_guard<std::mutex> lock(m_model_mutex);
	const auto found = m_models.find(path);
	if (found != m_models.end())
		return found->second;

	std::ifstream stream(m_model_asset_directory + DIR_DELIM + path, std::ios::binary);
	auto model = std::make_shared<fm_mob_brain::Model>();
	if (!stream.is_open() || !fm_mob_brain::load(stream, *model)) {
		warningstream << "[fm_mob] event=model_rejected reason=invalid_or_missing_asset"
					  << std::endl;
		model.reset();
	} else {
		verbosestream << "[fm_mob] event=model_loaded asset=" << path
					  << " model_id=" << model->id << std::endl;
	}
	m_models.emplace(path, model);
	return model;
}

std::shared_ptr<const fm_mob_brain::ModelV2> FmMobWorkerPool::loadModelV2(
		const std::string &path, std::string_view expected_tree)
{
	if (path.empty())
		return {};
	const bool safe_name = path.find('/') == std::string::npos &&
						   path.find('\\') == std::string::npos && path != "." &&
						   path != "..";
	if (!safe_name || m_model_asset_directory.empty()) {
		warningstream << "[fm_mob] event=model_rejected reason=invalid_asset_name"
					  << std::endl;
		return {};
	}
	if (!model_tree_matches(m_model_asset_directory, path, expected_tree)) {
		warningstream << "[fm_mob] event=model_rejected reason=tree_mismatch"
					  << " schema=fmb2" << std::endl;
		return {};
	}
	std::lock_guard<std::mutex> lock(m_model_mutex);
	const auto found = m_models_v2.find(path);
	if (found != m_models_v2.end())
		return found->second;
	std::ifstream stream(m_model_asset_directory + DIR_DELIM + path, std::ios::binary);
	auto model = std::make_shared<fm_mob_brain::ModelV2>();
	if (!stream.is_open() || !fm_mob_brain::loadV2(stream, *model)) {
		warningstream << "[fm_mob] event=model_rejected reason=invalid_or_missing_asset"
					  << std::endl;
		model.reset();
	} else {
		verbosestream << "[fm_mob] event=model_loaded asset=" << path
					  << " schema=2 model_id=" << model->id << std::endl;
	}
	m_models_v2.emplace(path, model);
	return model;
}

std::shared_ptr<const fm_mob_brain::ModelV3> FmMobWorkerPool::loadModelV3(
		const std::string &path, std::string_view expected_tree)
{
	if (path.empty())
		return {};
	const bool safe_name = path.find('/') == std::string::npos &&
						   path.find('\\') == std::string::npos && path != "." &&
						   path != "..";
	if (!safe_name || m_model_asset_directory.empty()) {
		warningstream << "[fm_mob] event=model_rejected reason=invalid_asset_name"
					  << std::endl;
		return {};
	}
	if (!model_tree_matches(m_model_asset_directory, path, expected_tree)) {
		warningstream << "[fm_mob] event=model_rejected reason=tree_mismatch"
					  << " schema=fmb3" << std::endl;
		return {};
	}
	std::lock_guard<std::mutex> lock(m_model_mutex);
	const auto found = m_models_v3.find(path);
	if (found != m_models_v3.end())
		return found->second;
	std::ifstream stream(m_model_asset_directory + DIR_DELIM + path, std::ios::binary);
	auto model = std::make_shared<fm_mob_brain::ModelV3>();
	if (!stream.is_open() || !fm_mob_brain::loadV3(stream, *model)) {
		warningstream << "[fm_mob] event=model_rejected reason=invalid_or_missing_asset"
					  << " schema=fmb3" << std::endl;
		model.reset();
	} else {
		verbosestream << "[fm_mob] event=model_loaded asset=" << path
					  << " schema=3 model_id=" << model->id << std::endl;
	}
	m_models_v3.emplace(path, model);
	return model;
}

FmMobBrainResult FmMobWorkerPool::run(const FmMobBrainJob &job)
{
	FmMobBrainResult result;
	if (job.cancel && job.cancel->load(std::memory_order_relaxed))
		return result;
	if (!job.model || !fm_mob_brain::evaluate(job.model->parameters, job.snapshot.inputs,
							  result.residuals))
		return result;
	if (job.cancel && job.cancel->load(std::memory_order_relaxed))
		return FmMobBrainResult{};
	result.valid = fm_mob_brain::select(job.model->parameters, job.snapshot,
			job.current_goal, job.switch_margin, result.selected, &result.residuals);
	if (job.cancel && job.cancel->load(std::memory_order_relaxed))
		return FmMobBrainResult{};
	return result;
}

FmMobBrainV2Result FmMobWorkerPool::runV2(const FmMobBrainV2Job &job)
{
	FmMobBrainV2Result result;
	if (job.cancel && job.cancel->load(std::memory_order_relaxed))
		return result;
	if (!job.model ||
			!fm_mob_brain::evaluateNetwork<fm_mob_brain::FMB2_OUTPUTS>(
					job.model->parameters, job.snapshot.inputs, result.residuals))
		return result;
	if (job.cancel && job.cancel->load(std::memory_order_relaxed))
		return FmMobBrainV2Result{};
	result.valid = fm_mob_brain::selectNetwork<fm_mob_brain::FMB2_OUTPUTS>(
			job.model->parameters, job.snapshot, job.current_goal, job.switch_margin,
			result.selected, &result.residuals);
	if (job.cancel && job.cancel->load(std::memory_order_relaxed))
		return FmMobBrainV2Result{};
	return result;
}

FmMobBrainV3Result FmMobWorkerPool::runV3(const FmMobBrainV3Job &job)
{
	FmMobBrainV3Result result;
	if (job.cancel && job.cancel->load(std::memory_order_relaxed))
		return result;
	if (!job.model ||
			!fm_mob_brain::evaluateNetwork<fm_mob_brain::FMB3_OUTPUTS>(
					job.model->parameters, job.snapshot.inputs, result.residuals))
		return result;
	if (job.cancel && job.cancel->load(std::memory_order_relaxed))
		return FmMobBrainV3Result{};
	result.valid = fm_mob_brain::selectNetwork<fm_mob_brain::FMB3_OUTPUTS>(
			job.model->parameters, job.snapshot, job.current_goal, job.switch_margin,
			result.selected, &result.residuals);
	if (job.cancel && job.cancel->load(std::memory_order_relaxed))
		return FmMobBrainV3Result{};
	return result;
}

std::future<FmMobBrainResult> FmMobWorkerPool::evaluate(
		const FmMobBrainJob &job, const std::string &owner)
{
	constexpr auto kind = JobKind::Brain;
	if (!m_brain_enabled) {
		std::promise<FmMobBrainResult> promise;
		promise.set_value(FmMobBrainResult{});
		return promise.get_future();
	}
	if (!m_pool) {
		std::promise<FmMobBrainResult> promise;
		promise.set_value(
				runInline(kind, owner, [job]() -> FmMobBrainResult { return run(job); }));
		return promise.get_future();
	}
	const auto owner_key = queueOwnerJob(kind, owner);
	try {
		auto future = m_pool->enqueue<>(trackJob(
				kind, owner_key, [job]() -> FmMobBrainResult { return run(job); }));
		return observeAdmission(std::move(future), kind, owner_key);
	} catch (const std::runtime_error &) {
		rejectJob(kind, owner_key);
		std::promise<FmMobBrainResult> promise;
		promise.set_value(FmMobBrainResult{});
		return promise.get_future();
	}
}

std::future<FmMobBrainV2Result> FmMobWorkerPool::evaluateV2(
		const FmMobBrainV2Job &job, const std::string &owner)
{
	constexpr auto kind = JobKind::Brain;
	if (!m_brain_enabled) {
		std::promise<FmMobBrainV2Result> promise;
		promise.set_value(FmMobBrainV2Result{});
		return promise.get_future();
	}
	if (!m_pool) {
		std::promise<FmMobBrainV2Result> promise;
		promise.set_value(runInline(
				kind, owner, [job]() -> FmMobBrainV2Result { return runV2(job); }));
		return promise.get_future();
	}
	const auto owner_key = queueOwnerJob(kind, owner);
	try {
		auto future = m_pool->enqueue<>(trackJob(
				kind, owner_key, [job]() -> FmMobBrainV2Result { return runV2(job); }));
		return observeAdmission(std::move(future), kind, owner_key);
	} catch (const std::runtime_error &) {
		rejectJob(kind, owner_key);
		std::promise<FmMobBrainV2Result> promise;
		promise.set_value(FmMobBrainV2Result{});
		return promise.get_future();
	}
}

std::future<FmMobBrainV3Result> FmMobWorkerPool::evaluateV3(
		const FmMobBrainV3Job &job, const std::string &owner)
{
	constexpr auto kind = JobKind::Brain;
	if (!m_brain_enabled) {
		std::promise<FmMobBrainV3Result> promise;
		promise.set_value(FmMobBrainV3Result{});
		return promise.get_future();
	}
	if (!m_pool) {
		std::promise<FmMobBrainV3Result> promise;
		promise.set_value(runInline(
				kind, owner, [job]() -> FmMobBrainV3Result { return runV3(job); }));
		return promise.get_future();
	}
	const auto owner_key = queueOwnerJob(kind, owner);
	try {
		auto future = m_pool->enqueue<>(trackJob(
				kind, owner_key, [job]() -> FmMobBrainV3Result { return runV3(job); }));
		return observeAdmission(std::move(future), kind, owner_key);
	} catch (const std::runtime_error &) {
		rejectJob(kind, owner_key);
		std::promise<FmMobBrainV3Result> promise;
		promise.set_value(FmMobBrainV3Result{});
		return promise.get_future();
	}
}

std::future<std::vector<v3pos_t>> FmMobWorkerPool::findPath(FmMobPathSnapshot snapshot,
		std::shared_ptr<std::atomic_bool> cancel, const std::string &owner)
{
	if (tracestream)
		recordPathSnapshot(snapshot);
	constexpr auto kind = JobKind::Path;
	if (!m_pool) {
		std::promise<std::vector<v3pos_t>> promise;
		try {
			promise.set_value(runInline(kind, owner,
					[snapshot = std::move(snapshot), cancel = std::move(cancel)] {
						return fm_mob_find_ground_path(snapshot, cancel.get());
					}));
		} catch (...) {
			promise.set_exception(std::current_exception());
		}
		return promise.get_future();
	}
	const auto owner_key = queueOwnerJob(kind, owner);
	try {
		auto future = m_pool->enqueue<>(trackJob(kind, owner_key,
				[snapshot = std::move(snapshot), cancel = std::move(cancel)] {
					return fm_mob_find_ground_path(snapshot, cancel.get());
				}));
		return observeAdmission(std::move(future), kind, owner_key);
	} catch (const std::runtime_error &) {
		rejectJob(kind, owner_key);
		std::promise<std::vector<v3pos_t>> promise;
		promise.set_exception(std::current_exception());
		return promise.get_future();
	}
}

FmMobPathResult FmMobWorkerPool::runPath(
		FmMobPathSnapshot snapshot, std::shared_ptr<std::atomic_bool> cancel)
{
	const auto started = std::chrono::steady_clock::now();
	FmMobPathResult result;
	try {
		result.path =
				fm_mob_find_ground_path(snapshot, cancel.get(), 4096, &result.expansions);
	} catch (const FmMobPathBudgetExceeded &error) {
		result.expansions = error.getExpansions();
		result.budget_exceeded = true;
	}
	result.elapsed_ms = std::chrono::duration<double, std::milli>(
			std::chrono::steady_clock::now() - started)
								.count();
	return result;
}

std::future<FmMobPathResult> FmMobWorkerPool::findPathWithMetrics(
		FmMobPathSnapshot snapshot, std::shared_ptr<std::atomic_bool> cancel,
		const std::string &owner)
{
	if (tracestream)
		recordPathSnapshot(snapshot);
	constexpr auto kind = JobKind::Path;
	if (!m_pool) {
		std::promise<FmMobPathResult> promise;
		try {
			promise.set_value(runInline(kind, owner,
					[snapshot = std::move(snapshot),
							cancel = std::move(cancel)]() mutable {
						return runPath(std::move(snapshot), std::move(cancel));
					}));
		} catch (...) {
			promise.set_exception(std::current_exception());
		}
		return promise.get_future();
	}
	const auto owner_key = queueOwnerJob(kind, owner);
	try {
		auto future = m_pool->enqueue<>(trackJob(kind, owner_key,
				[snapshot = std::move(snapshot), cancel = std::move(cancel)] {
					return runPath(std::move(snapshot), std::move(cancel));
				}));
		return observeAdmission(std::move(future), kind, owner_key);
	} catch (...) {
		rejectJob(kind, owner_key);
		std::promise<FmMobPathResult> promise;
		promise.set_exception(std::current_exception());
		return promise.get_future();
	}
}

std::future<FmMobPathCostResult> FmMobWorkerPool::findPathCosts(
		FmMobPathSnapshot snapshot, std::vector<v3pos_t> targets,
		std::shared_ptr<std::atomic_bool> cancel, const std::string &owner)
{
	if (tracestream)
		recordPathSnapshot(snapshot);
	constexpr auto kind = JobKind::RouteCosts;
	if (!m_pool) {
		std::promise<FmMobPathCostResult> promise;
		promise.set_value(runInline(kind, owner,
				[snapshot = std::move(snapshot), targets = std::move(targets),
						cancel = std::move(cancel)] {
					return snapshot.profile == FmMobPathSnapshot::Profile::Water
								   ? fm_mob_find_water_path_costs(
											 snapshot, targets, cancel.get())
								   : fm_mob_find_ground_path_costs(
											 snapshot, targets, cancel.get());
				}));
		return promise.get_future();
	}
	const auto owner_key = queueOwnerJob(kind, owner);
	try {
		auto future = m_pool->enqueue<>(trackJob(kind, owner_key,
				[snapshot = std::move(snapshot), targets = std::move(targets),
						cancel = std::move(cancel)] {
					return snapshot.profile == FmMobPathSnapshot::Profile::Water
								   ? fm_mob_find_water_path_costs(
											 snapshot, targets, cancel.get())
								   : fm_mob_find_ground_path_costs(
											 snapshot, targets, cancel.get());
				}));
		return observeAdmission(std::move(future), kind, owner_key);
	} catch (const std::runtime_error &) {
		rejectJob(kind, owner_key);
		std::promise<FmMobPathCostResult> promise;
		promise.set_exception(std::current_exception());
		return promise.get_future();
	}
}
