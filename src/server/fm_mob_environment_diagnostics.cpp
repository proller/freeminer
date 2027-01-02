// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "serverenvironment.h"
#include "server/fm_mob_environment.h"
#include "server/fm_mob_sao.h"
#include "mapblock.h"
#include "servermap.h"
#include "gamedef.h"
#include "settings.h"
#include "log.h"
#include "porting.h"
#include "scripting_server.h"
#include "server.h"
#include "remoteplayer.h"
#include "server/player_sao.h"
#include "server/luaentity_sao.h"
#include "nodedef.h"
#include "nodemetadata.h"
#include "util/numeric.h"
#include "profiler.h"
#include "server/fm_mob_birth_journal.h"
#include "server/fm_mob_limits.h"
#include "server/fm_mob_reproduction.h"
#include "server/fm_mob_path.h"
#include "contrib/itemsao.h"

#include <algorithm>
#include <cmath>
#include <exception>
#include <functional>
#include <iterator>

// fm:
void FmMobEnvironment::recordMobSaoStepTiming(std::uint64_t elapsed_us)
{
	++m_mob_sao_step_count;
	m_mob_sao_step_total_us += elapsed_us;
	m_mob_sao_step_max_us = std::max(m_mob_sao_step_max_us, elapsed_us);
	m_mob_sao_step_time_samples[m_mob_sao_step_time_sample_next] = elapsed_us;
	m_mob_sao_step_time_sample_next =
			(m_mob_sao_step_time_sample_next + 1) % m_mob_sao_step_time_samples.size();
	m_mob_sao_step_time_sample_count = std::min(
			m_mob_sao_step_time_sample_count + 1, m_mob_sao_step_time_samples.size());
}

void FmMobEnvironment::recordMobSaoPhaseTiming(
		FmMobTimingPhase phase, std::uint64_t elapsed_us, std::uint64_t serialized_bytes)
{
	const auto index = static_cast<std::size_t>(phase);
	if (index < m_mob_sao_phase_timing.size())
		m_mob_sao_phase_timing[index].add(elapsed_us, serialized_bytes);
}
// ===

void FmMobEnvironment::traceMobQueuePressure(
		float dtime, std::size_t decisions_processed, std::uint64_t step_time_us)
{
	if (!tracestream || !std::isfinite(dtime) || dtime <= 0.0f)
		return;
	m_mob_step_time_samples[m_mob_step_time_sample_next] = step_time_us;
	m_mob_step_time_sample_next =
			(m_mob_step_time_sample_next + 1) % m_mob_step_time_samples.size();
	m_mob_step_time_sample_count =
			std::min(m_mob_step_time_sample_count + 1, m_mob_step_time_samples.size());
	m_mob_queue_trace_timer += std::min(dtime, 1.0f);
	if (m_mob_queue_trace_timer < 10.0f)
		return;
	const float trace_window_seconds = m_mob_queue_trace_timer;
	m_mob_queue_trace_timer = std::fmod(m_mob_queue_trace_timer, 10.0f);
	auto &workers = getMobWorkerPool();
	const auto worker_metrics = workers.getMetricsSnapshot();
	const u32 decision_rejected = m_mob_decision_queue.consumeRejectedAdmissions();
	auto step_samples = m_mob_step_time_samples;
	std::sort(step_samples.begin(), step_samples.begin() + m_mob_step_time_sample_count);
	auto step_percentile = [this, &step_samples](std::size_t percentile) {
		if (m_mob_step_time_sample_count == 0)
			return std::uint64_t{0};
		const std::size_t rank = (percentile * m_mob_step_time_sample_count + 99) / 100;
		return step_samples[std::max<std::size_t>(rank, 1) - 1];
	};
	auto mob_step_samples = m_mob_sao_step_time_samples;
	std::sort(mob_step_samples.begin(),
			mob_step_samples.begin() + m_mob_sao_step_time_sample_count);
	auto mob_step_percentile = [this, &mob_step_samples](std::size_t percentile) {
		if (m_mob_sao_step_time_sample_count == 0)
			return std::uint64_t{0};
		const std::size_t rank =
				(percentile * m_mob_sao_step_time_sample_count + 99) / 100;
		return mob_step_samples[std::max<std::size_t>(rank, 1) - 1];
	};
	const auto pending = m_mob_decision_queue.pendingCounts();
	const auto &worker_jobs = worker_metrics.global;
	const auto &owner_jobs = worker_metrics.owners;
	tracestream
			<< "[fm_mob] event=mob_queue_summary reason=periodic"
			<< " worker_window_seconds="
			<< trace_window_seconds
			// fm: Include exact active-native-mob count in throughput samples.
			<< " native_mobs_active=" << m_mob_population_index.activeCount()
			<< " native_mobs_wild=" << m_mob_population_index.activeWildCount()
			<< " native_mobs_managed=" << m_mob_population_index.activeManagedCount()
			<< " native_mobs_tier_near="
			<< m_mob_population_index.activeDistanceTierCounts()[0]
			<< " native_mobs_tier_mid="
			<< m_mob_population_index.activeDistanceTierCounts()[1]
			<< " native_mobs_tier_far="
			<< m_mob_population_index.activeDistanceTierCounts()[2]
			// ===
			<< " step_timing_samples=" << m_mob_step_time_sample_count
			<< " step_p50_us=" << step_percentile(50)
			<< " step_p95_us=" << step_percentile(95) << " step_p99_us="
			<< step_percentile(99)
			// fm: Report native mob SAO CPU separately from whole-environment time.
			<< " mob_sao_step_count=" << m_mob_sao_step_count
			<< " mob_sao_step_total_us=" << m_mob_sao_step_total_us
			<< " mob_sao_step_max_us=" << m_mob_sao_step_max_us
			<< " mob_sao_step_timing_samples=" << m_mob_sao_step_time_sample_count
			<< " mob_sao_step_p50_us=" << mob_step_percentile(50)
			<< " mob_sao_step_p95_us=" << mob_step_percentile(95)
			<< " mob_sao_step_p99_us="
			<< mob_step_percentile(99)
			// ===
			<< " decision_pending=" << m_mob_decision_queue.size()
			<< " decision_processed=" << decisions_processed
			<< " decision_rejected=" << decision_rejected
			<< " decision_oldest_wait_seconds="
			<< m_mob_decision_queue.oldestWait(m_env.getGameTime()) << " decision_limit="
			<< std::clamp<unsigned int>(
					   g_settings->getU16("fm_mob_decisions_per_step"), 1, 4096)
			<< " decision_near_wild=" << pending[0]
			<< " decision_near_managed=" << pending[1]
			<< " decision_mid_wild=" << pending[2]
			<< " decision_mid_managed=" << pending[3]
			<< " decision_far_wild=" << pending[4] << " decision_far_managed="
			<< pending[5]
			// fm: Report worker path snapshot and active-object index costs separately.
			<< " path_budget_remaining=" << m_mob_path_budget
			<< " path_snapshot_window_count=" << worker_metrics.path_snapshot_window_count
			<< " path_snapshot_window_capture_us_total="
			<< worker_metrics.path_snapshot_window_capture_us_total
			<< " path_snapshot_window_nodes_total="
			<< worker_metrics.path_snapshot_window_nodes_total
			<< " path_snapshot_count=" << worker_metrics.path_snapshot_count
			<< " path_snapshot_capture_us_total="
			<< worker_metrics.path_snapshot_capture_us_total
			<< " path_snapshot_capture_us_max="
			<< worker_metrics.path_snapshot_capture_us_max
			<< " path_snapshot_nodes_total=" << worker_metrics.path_snapshot_nodes_total
			<< " mob_spatial_snapshot_count=" << m_mob_spatial_snapshot_window_count
			<< " mob_spatial_snapshot_us_total=" << m_mob_spatial_snapshot_window_us_total
			<< " mob_spatial_snapshot_us_max=" << m_mob_spatial_snapshot_window_us_max
			<< " mob_spatial_snapshot_objects_total="
			<< m_mob_spatial_snapshot_window_objects_total
			<< " mob_spatial_snapshot_objects_max="
			<< m_mob_spatial_snapshot_window_objects_max
			// ===
			<< " worker_queued=" << workers.getQueuedTaskCount()
			<< " worker_in_flight=" << workers.getInFlightTaskCount()
			<< " worker_brain_queued=" << worker_jobs.queued[0]
			<< " worker_brain_running=" << worker_jobs.in_flight[0]
			<< " worker_brain_rejected=" << worker_jobs.rejected[0]
			<< " worker_brain_completed=" << worker_jobs.completed[0]
			<< " worker_brain_window_rejected=" << worker_jobs.window_rejected[0]
			<< " worker_brain_window_completed=" << worker_jobs.window_completed[0]
			<< " worker_brain_window_queue_wait_us_total="
			<< worker_jobs.window_queue_wait_us_total[0]
			<< " worker_brain_window_run_us_total=" << worker_jobs.window_run_us_total[0]
			<< " worker_brain_window_run_us_max=" << worker_jobs.window_run_us_max[0]
			<< " worker_brain_queue_wait_us_total=" << worker_jobs.queue_wait_us_total[0]
			<< " worker_brain_run_us_total=" << worker_jobs.run_us_total[0]
			<< " worker_brain_run_us_max=" << worker_jobs.run_us_max[0]
			<< " worker_brain_timing_samples=" << worker_jobs.recent_samples[0]
			<< " worker_brain_queue_wait_p95_us=" << worker_jobs.queue_wait_p95_us[0]
			<< " worker_brain_queue_wait_p50_us=" << worker_jobs.queue_wait_p50_us[0]
			<< " worker_brain_queue_wait_p99_us=" << worker_jobs.queue_wait_p99_us[0]
			<< " worker_brain_run_p95_us=" << worker_jobs.run_p95_us[0]
			<< " worker_brain_run_p50_us=" << worker_jobs.run_p50_us[0]
			<< " worker_brain_run_p99_us=" << worker_jobs.run_p99_us[0]
			<< " worker_path_queued=" << worker_jobs.queued[1]
			<< " worker_path_running=" << worker_jobs.in_flight[1]
			<< " worker_path_rejected=" << worker_jobs.rejected[1]
			<< " worker_path_completed=" << worker_jobs.completed[1]
			<< " worker_path_window_rejected=" << worker_jobs.window_rejected[1]
			<< " worker_path_window_completed=" << worker_jobs.window_completed[1]
			<< " worker_path_window_queue_wait_us_total="
			<< worker_jobs.window_queue_wait_us_total[1]
			<< " worker_path_window_run_us_total=" << worker_jobs.window_run_us_total[1]
			<< " worker_path_window_run_us_max=" << worker_jobs.window_run_us_max[1]
			<< " worker_path_queue_wait_us_total=" << worker_jobs.queue_wait_us_total[1]
			<< " worker_path_run_us_total=" << worker_jobs.run_us_total[1]
			<< " worker_path_run_us_max=" << worker_jobs.run_us_max[1]
			<< " worker_path_timing_samples=" << worker_jobs.recent_samples[1]
			<< " worker_path_queue_wait_p95_us=" << worker_jobs.queue_wait_p95_us[1]
			<< " worker_path_queue_wait_p50_us=" << worker_jobs.queue_wait_p50_us[1]
			<< " worker_path_queue_wait_p99_us=" << worker_jobs.queue_wait_p99_us[1]
			<< " worker_path_run_p95_us=" << worker_jobs.run_p95_us[1]
			<< " worker_path_run_p50_us=" << worker_jobs.run_p50_us[1]
			<< " worker_path_run_p99_us=" << worker_jobs.run_p99_us[1]
			<< " worker_route_costs_queued=" << worker_jobs.queued[2]
			<< " worker_route_costs_running=" << worker_jobs.in_flight[2]
			<< " worker_route_costs_rejected=" << worker_jobs.rejected[2]
			<< " worker_route_costs_completed=" << worker_jobs.completed[2]
			<< " worker_route_costs_window_rejected=" << worker_jobs.window_rejected[2]
			<< " worker_route_costs_window_completed=" << worker_jobs.window_completed[2]
			<< " worker_route_costs_window_queue_wait_us_total="
			<< worker_jobs.window_queue_wait_us_total[2]
			<< " worker_route_costs_window_run_us_total="
			<< worker_jobs.window_run_us_total[2]
			<< " worker_route_costs_window_run_us_max="
			<< worker_jobs.window_run_us_max[2]
			<< " worker_route_costs_queue_wait_us_total="
			<< worker_jobs.queue_wait_us_total[2]
			<< " worker_route_costs_run_us_total=" << worker_jobs.run_us_total[2]
			<< " worker_route_costs_run_us_max=" << worker_jobs.run_us_max[2]
			<< " worker_route_costs_timing_samples=" << worker_jobs.recent_samples[2]
			<< " worker_route_costs_queue_wait_p95_us="
			<< worker_jobs.queue_wait_p95_us[2]
			<< " worker_route_costs_queue_wait_p50_us="
			<< worker_jobs.queue_wait_p50_us[2]
			<< " worker_route_costs_queue_wait_p99_us="
			<< worker_jobs.queue_wait_p99_us[2]
			<< " worker_route_costs_run_p95_us=" << worker_jobs.run_p95_us[2]
			<< " worker_route_costs_run_p50_us=" << worker_jobs.run_p50_us[2]
			<< " worker_route_costs_run_p99_us=" << worker_jobs.run_p99_us[2]
			<< " worker_count=" << workers.getWorkerCount() << std::endl;
	// fm: Report per-mob subsystem timing windows to identify hot paths.
	static constexpr std::array<const char *,
			static_cast<std::size_t>(FmMobTimingPhase::Count)>
			phase_names = {"decision", "movement_control", "physics", "stats", "weather",
					"breathing", "static_sync", "mapblock_save"};
	for (std::size_t i = 0; i < m_mob_sao_phase_timing.size(); ++i) {
		const auto &phase = m_mob_sao_phase_timing[i];
		tracestream << "[fm_mob] event=mob_phase_summary reason=periodic"
					<< " phase=" << phase_names[i] << " count=" << phase.count
					<< " total_us=" << phase.total_us << " max_us=" << phase.max_us
					<< " serialized_bytes_total=" << phase.bytes_total
					<< " samples=" << phase.sample_count
					<< " p50_us=" << phase.percentile(50)
					<< " p95_us=" << phase.percentile(95)
					<< " p99_us=" << phase.percentile(99) << std::endl;
	}
	// ===
	m_mob_sao_step_time_sample_count = 0;
	m_mob_sao_step_time_sample_next = 0;
	m_mob_sao_step_count = 0;
	m_mob_sao_step_total_us = 0;
	m_mob_sao_step_max_us = 0;
	// fm: Reset the native mob phase timing window after each summary.
	for (auto &phase : m_mob_sao_phase_timing)
		phase.clear();
	// ===
	for (const auto &owner : owner_jobs) {
		tracestream
				<< "[fm_mob] event=mob_worker_owner_summary reason=periodic"
				<< " owner=" << owner.owner << " brain_queued=" << owner.jobs.queued[0]
				<< " brain_running=" << owner.jobs.in_flight[0]
				<< " brain_rejected=" << owner.jobs.rejected[0]
				<< " brain_completed=" << owner.jobs.completed[0]
				<< " brain_window_rejected=" << owner.jobs.window_rejected[0]
				<< " brain_window_completed=" << owner.jobs.window_completed[0]
				<< " brain_window_queue_wait_us_total="
				<< owner.jobs.window_queue_wait_us_total[0]
				<< " brain_window_run_us_total=" << owner.jobs.window_run_us_total[0]
				<< " brain_window_run_us_max=" << owner.jobs.window_run_us_max[0]
				<< " brain_queue_wait_us_total=" << owner.jobs.queue_wait_us_total[0]
				<< " brain_run_us_total=" << owner.jobs.run_us_total[0]
				<< " brain_run_us_max=" << owner.jobs.run_us_max[0]
				<< " brain_timing_samples=" << owner.jobs.recent_samples[0]
				<< " brain_queue_wait_p95_us=" << owner.jobs.queue_wait_p95_us[0]
				<< " brain_queue_wait_p50_us=" << owner.jobs.queue_wait_p50_us[0]
				<< " brain_queue_wait_p99_us=" << owner.jobs.queue_wait_p99_us[0]
				<< " brain_run_p95_us=" << owner.jobs.run_p95_us[0]
				<< " brain_run_p50_us=" << owner.jobs.run_p50_us[0]
				<< " brain_run_p99_us=" << owner.jobs.run_p99_us[0]
				<< " path_queued=" << owner.jobs.queued[1]
				<< " path_running=" << owner.jobs.in_flight[1]
				<< " path_rejected=" << owner.jobs.rejected[1]
				<< " path_completed=" << owner.jobs.completed[1]
				<< " path_window_rejected=" << owner.jobs.window_rejected[1]
				<< " path_window_completed=" << owner.jobs.window_completed[1]
				<< " path_window_queue_wait_us_total="
				<< owner.jobs.window_queue_wait_us_total[1]
				<< " path_window_run_us_total=" << owner.jobs.window_run_us_total[1]
				<< " path_window_run_us_max=" << owner.jobs.window_run_us_max[1]
				<< " path_queue_wait_us_total=" << owner.jobs.queue_wait_us_total[1]
				<< " path_run_us_total=" << owner.jobs.run_us_total[1]
				<< " path_run_us_max=" << owner.jobs.run_us_max[1]
				<< " path_timing_samples=" << owner.jobs.recent_samples[1]
				<< " path_queue_wait_p95_us=" << owner.jobs.queue_wait_p95_us[1]
				<< " path_queue_wait_p50_us=" << owner.jobs.queue_wait_p50_us[1]
				<< " path_queue_wait_p99_us=" << owner.jobs.queue_wait_p99_us[1]
				<< " path_run_p95_us=" << owner.jobs.run_p95_us[1]
				<< " path_run_p50_us=" << owner.jobs.run_p50_us[1]
				<< " path_run_p99_us=" << owner.jobs.run_p99_us[1]
				<< " route_costs_queued=" << owner.jobs.queued[2]
				<< " route_costs_running=" << owner.jobs.in_flight[2]
				<< " route_costs_rejected=" << owner.jobs.rejected[2]
				<< " route_costs_completed=" << owner.jobs.completed[2]
				<< " route_costs_window_rejected=" << owner.jobs.window_rejected[2]
				<< " route_costs_window_completed=" << owner.jobs.window_completed[2]
				<< " route_costs_window_queue_wait_us_total="
				<< owner.jobs.window_queue_wait_us_total[2]
				<< " route_costs_window_run_us_total="
				<< owner.jobs.window_run_us_total[2]
				<< " route_costs_window_run_us_max=" << owner.jobs.window_run_us_max[2]
				<< " route_costs_queue_wait_us_total="
				<< owner.jobs.queue_wait_us_total[2]
				<< " route_costs_run_us_total=" << owner.jobs.run_us_total[2]
				<< " route_costs_run_us_max=" << owner.jobs.run_us_max[2]
				<< " route_costs_timing_samples=" << owner.jobs.recent_samples[2]
				<< " route_costs_queue_wait_p95_us=" << owner.jobs.queue_wait_p95_us[2]
				<< " route_costs_queue_wait_p50_us=" << owner.jobs.queue_wait_p50_us[2]
				<< " route_costs_queue_wait_p99_us=" << owner.jobs.queue_wait_p99_us[2]
				<< " route_costs_run_p95_us=" << owner.jobs.run_p95_us[2]
				<< " route_costs_run_p50_us=" << owner.jobs.run_p50_us[2]
				<< " route_costs_run_p99_us=" << owner.jobs.run_p99_us[2] << std::endl;
	}
	m_mob_spatial_snapshot_window_count = 0;
	m_mob_spatial_snapshot_window_us_total = 0;
	m_mob_spatial_snapshot_window_us_max = 0;
	m_mob_spatial_snapshot_window_objects_total = 0;
	m_mob_spatial_snapshot_window_objects_max = 0;
}
// ===
