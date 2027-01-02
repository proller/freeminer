// Freeminer
// SPDX-License-Identifier: LGPL-2.1-or-later

#include "lua_api/fm_l_mob.h"
#include "lua_api/fm_l_mob_spawn_select.h"
#include "lua_api/fm_mob_spawn_scheduler_context.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <map>
#include <new>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "log.h"
#include "porting.h"

namespace
{
void recordSpawnRejection(FmMobSpawnSchedulerContext &scheduler, std::string_view reason,
		std::string_view message)
{
	if (reason.empty() || message.empty())
		return;
	std::uint64_t &count = scheduler.rejections[std::string(reason)];
	if (count < static_cast<std::uint64_t>(std::numeric_limits<lua_Integer>::max()))
		++count;
	constexpr std::size_t max_recent = 12;
	if (scheduler.recent_rejections.size() == max_recent)
		scheduler.recent_rejections.pop_front();
	scheduler.recent_rejections.emplace_back(message);
}
} // namespace

int ModApiFmMob::l_native_mob_schedule_workers(lua_State *L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	lua_Integer cursor = luaL_checkinteger(L, 2);
	luaL_checktype(L, 3, LUA_TFUNCTION);
	const std::size_t count = lua_objlen(L, 1);
	if (count == 0) {
		lua_pushinteger(L, 0);
		return 1;
	}
	cursor %= static_cast<lua_Integer>(count);
	if (cursor < 0)
		cursor += count;
	const double now = static_cast<double>(porting::getTimeUs()) / 1000000.0;
	std::size_t inspected = 0;
	std::size_t serviced = 0;
	while (inspected < count && serviced < 8) {
		cursor = cursor % static_cast<lua_Integer>(count) + 1;
		++inspected;
		lua_rawgeti(L, 1, static_cast<int>(cursor));
		if (lua_istable(L, -1)) {
			const int worker = lua_gettop(L);
			lua_getfield(L, worker, "next_step_at");
			double next_step_at = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0;
			lua_pop(L, 1);
			lua_getfield(L, worker, "step_retry_at");
			double retry_at = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : 0;
			lua_pop(L, 1);
			if (!std::isfinite(next_step_at))
				next_step_at = 0;
			if (!std::isfinite(retry_at))
				retry_at = 0;
			if (retry_at <= now && next_step_at <= now) {
				lua_pushvalue(L, 3);
				lua_pushvalue(L, worker);
				if (lua_pcall(L, 1, 0, 0) != 0)
					lua_pop(L, 1);
				++serviced;
			}
		}
		lua_pop(L, 1);
	}
	lua_pushinteger(L, cursor);
	return 1;
}

namespace
{
constexpr const char *FM_MOB_WORKER_SCHEDULER_METATABLE =
		"freeminer.native_mob_worker_scheduler";

struct FmMobWorkerScheduleEntry
{
	int worker_ref = LUA_NOREF;
	std::uint64_t token = 0;
	const void *identity = nullptr;
	double error_log_deadline = 0.0;
};

struct FmMobWorkerScheduler
{
	using Deadline = std::pair<double, std::uint64_t>;
	using ReadyEntries = std::map<Deadline, std::uint64_t>;
	using ReadyIterator = ReadyEntries::iterator;

	explicit FmMobWorkerScheduler(lua_State *state) : L(state) {}
	~FmMobWorkerScheduler()
	{
		for (const auto &entry : workers_by_token)
			luaL_unref(L, LUA_REGISTRYINDEX, entry.second.worker_ref);
	}

	lua_State *L;
	std::uint64_t next_token = 1;
	std::uint64_t next_order = 1;
	double dispatch_elapsed = 0.0;
	std::unordered_map<std::uint64_t, FmMobWorkerScheduleEntry> workers_by_token;
	std::unordered_map<const void *, std::uint64_t> tokens_by_identity;
	ReadyEntries ready;
	std::unordered_map<std::uint64_t, ReadyIterator> ready_by_token;

	void schedule(std::uint64_t token, double deadline)
	{
		const auto inserted =
				ready.emplace(Deadline{deadline, next_order++}, token).first;
		ready_by_token[token] = inserted;
	}

	void unschedule(std::uint64_t token)
	{
		const auto found = ready_by_token.find(token);
		if (found == ready_by_token.end())
			return;
		ready.erase(found->second);
		ready_by_token.erase(found);
	}
};

FmMobWorkerScheduler *testWorkerScheduler(lua_State *L, int index)
{
	return static_cast<FmMobWorkerScheduler *>(
			luaL_testudata(L, index, FM_MOB_WORKER_SCHEDULER_METATABLE));
}

int gcWorkerScheduler(lua_State *L)
{
	auto *scheduler = testWorkerScheduler(L, 1);
	if (scheduler)
		scheduler->~FmMobWorkerScheduler();
	return 0;
}
} // namespace

int ModApiFmMob::l_native_mob_worker_scheduler_context(lua_State *L)
{
	void *storage = lua_newuserdata(L, sizeof(FmMobWorkerScheduler));
	new (storage) FmMobWorkerScheduler(L);
	if (luaL_newmetatable(L, FM_MOB_WORKER_SCHEDULER_METATABLE)) {
		lua_pushcfunction(L, gcWorkerScheduler);
		lua_setfield(L, -2, "__gc");
	}
	lua_setmetatable(L, -2);
	return 1;
}

int ModApiFmMob::l_native_mob_worker_scheduler_add(lua_State *L)
{
	auto *scheduler = testWorkerScheduler(L, 1);
	if (!scheduler || !lua_istable(L, 2)) {
		lua_pushboolean(L, false);
		return 1;
	}
	const void *identity = lua_topointer(L, 2);
	if (scheduler->tokens_by_identity.count(identity)) {
		lua_pushboolean(L, true);
		return 1;
	}
	lua_pushvalue(L, 2);
	const int worker_ref = luaL_ref(L, LUA_REGISTRYINDEX);
	const std::uint64_t token = scheduler->next_token++;
	scheduler->workers_by_token.emplace(
			token, FmMobWorkerScheduleEntry{worker_ref, token, identity});
	scheduler->tokens_by_identity.emplace(identity, token);
	scheduler->schedule(token, 0.0);
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmMob::l_native_mob_worker_scheduler_remove(lua_State *L)
{
	auto *scheduler = testWorkerScheduler(L, 1);
	if (!scheduler || !lua_istable(L, 2)) {
		lua_pushboolean(L, false);
		return 1;
	}
	const auto identity = scheduler->tokens_by_identity.find(lua_topointer(L, 2));
	if (identity == scheduler->tokens_by_identity.end()) {
		lua_pushboolean(L, false);
		return 1;
	}
	const std::uint64_t token = identity->second;
	const auto worker = scheduler->workers_by_token.find(token);
	if (worker == scheduler->workers_by_token.end()) {
		scheduler->tokens_by_identity.erase(identity);
		lua_pushboolean(L, false);
		return 1;
	}
	scheduler->unschedule(token);
	luaL_unref(L, LUA_REGISTRYINDEX, worker->second.worker_ref);
	scheduler->workers_by_token.erase(worker);
	scheduler->tokens_by_identity.erase(identity);
	lua_pushboolean(L, true);
	return 1;
}

static int stepWorkerScheduler(lua_State *L)
{
	auto *scheduler = testWorkerScheduler(L, 1);
	if (!scheduler || !lua_isfunction(L, 2) || scheduler->ready.empty()) {
		lua_pushinteger(L, 0);
		return 1;
	}
	double now = static_cast<double>(porting::getTimeUs()) / 1000000.0;
	std::size_t serviced = 0;
	const int base = lua_gettop(L);
	while (serviced < 8 && !scheduler->ready.empty()) {
		auto ready = scheduler->ready.begin();
		if (ready->first.first > now)
			break;
		const std::uint64_t token = ready->second;
		scheduler->ready_by_token.erase(token);
		scheduler->ready.erase(ready);
		const auto registered = scheduler->workers_by_token.find(token);
		if (registered == scheduler->workers_by_token.end())
			continue;
		const int worker_ref = registered->second.worker_ref;
		lua_rawgeti(L, LUA_REGISTRYINDEX, worker_ref);
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			scheduler->tokens_by_identity.erase(registered->second.identity);
			luaL_unref(L, LUA_REGISTRYINDEX, worker_ref);
			scheduler->workers_by_token.erase(registered);
			continue;
		}
		const int worker_index = lua_gettop(L);
		now = static_cast<double>(porting::getTimeUs()) / 1000000.0;
		lua_pushvalue(L, 2);
		lua_pushvalue(L, -2);
		lua_pushnumber(L, now);
		const int call_status = lua_pcall(L, 2, 0, 0);
		double next_deadline = now + 1.0;
		double retry_deadline = now + 1.0;
		if (call_status != 0) {
			const int error_index = lua_gettop(L);
			lua_getglobal(L, "debug");
			if (lua_istable(L, -1)) {
				lua_getfield(L, -1, "traceback");
				if (lua_isfunction(L, -1)) {
					lua_pushvalue(L, error_index);
					lua_pushinteger(L, 2);
					if (lua_pcall(L, 2, 1, 0) == 0)
						lua_replace(L, error_index);
					else
						lua_pop(L, 1);
				} else {
					lua_pop(L, 1);
				}
			}
			lua_pop(L, 1);
			auto current = scheduler->workers_by_token.find(token);
			if (current != scheduler->workers_by_token.end() &&
					now >= current->second.error_log_deadline) {
				current->second.error_log_deadline = now + 10.0;
				const char *village = "?";
				const char *resident = "?";
				lua_getfield(L, worker_index, "village");
				if (lua_type(L, -1) == LUA_TSTRING)
					village = lua_tostring(L, -1);
				lua_getfield(L, worker_index, "resident");
				if (lua_type(L, -1) == LUA_TSTRING)
					resident = lua_tostring(L, -1);
				const char *error = lua_tostring(L, error_index);
				errorstream << "[freeminer_villagers] resident step failed village="
							<< village << " resident=" << resident << ": "
							<< (error ? error : "unknown Lua error") << std::endl;
				lua_pop(L, 2);
			}
			lua_pop(L, 1);
		} else {
			lua_getfield(L, worker_index, "travel");
			const bool travelling = lua_toboolean(L, -1);
			lua_pop(L, 1);
			next_deadline = now + (travelling ? 0.5 : 0.25);
			retry_deadline = 0.0;
		}
		lua_settop(L, base);
		if (scheduler->workers_by_token.count(token))
			scheduler->schedule(token, std::max(next_deadline, retry_deadline));
		++serviced;
	}
	lua_pushinteger(L, static_cast<lua_Integer>(serviced));
	return 1;
}

int ModApiFmMob::l_native_mob_worker_scheduler_step(lua_State *L)
{
	return stepWorkerScheduler(L);
}

namespace
{
int dispatchWorkerScheduler(lua_State *L)
{
	auto *scheduler = testWorkerScheduler(L, lua_upvalueindex(1));
	if (!scheduler)
		return 0;
	const double dtime = luaL_checknumber(L, 1);
	if (!std::isfinite(dtime) || dtime < 0.0)
		return 0;
	scheduler->dispatch_elapsed += dtime;
	if (!std::isfinite(scheduler->dispatch_elapsed))
		scheduler->dispatch_elapsed = 0.0;
	const bool due = scheduler->dispatch_elapsed >= 0.25;
	if (due)
		scheduler->dispatch_elapsed = 0.0;
	if (!due)
		return 0;
	lua_settop(L, 0);
	lua_pushvalue(L, lua_upvalueindex(1));
	lua_pushvalue(L, lua_upvalueindex(2));
	stepWorkerScheduler(L);
	return 0;
}
} // namespace

int ModApiFmMob::l_register_native_mob_worker_scheduler(lua_State *L)
{
	if (!testWorkerScheduler(L, 1))
		return luaL_argerror(L, 1, "worker scheduler expected");
	luaL_checktype(L, 2, LUA_TFUNCTION);
	lua_getglobal(L, "core");
	lua_getfield(L, -1, "register_globalstep");
	lua_remove(L, -2);
	lua_pushvalue(L, 1);
	lua_pushvalue(L, 2);
	lua_pushcclosure(L, dispatchWorkerScheduler, 2);
	lua_call(L, 1, 0);
	lua_pushboolean(L, true);
	return 1;
}

namespace
{
int gcSpawnScheduler(lua_State *L)
{
	auto *scheduler = testFmMobSpawnSchedulerContext(L, 1);
	if (scheduler) {
		for (const auto &entry : scheduler->spawn_context_refs)
			luaL_unref(L, LUA_REGISTRYINDEX, entry.second);
		scheduler->~FmMobSpawnSchedulerContext();
	}
	return 0;
}

constexpr const char *FM_PERIODIC_STEP_METATABLE = "freeminer.native_periodic_step";

struct FmNativePeriodicStep
{
	explicit FmNativePeriodicStep(lua_State *state) : L(state) {}
	~FmNativePeriodicStep()
	{
		if (callback_ref != LUA_NOREF)
			luaL_unref(L, LUA_REGISTRYINDEX, callback_ref);
	}

	lua_State *L;
	int callback_ref = LUA_NOREF;
	double interval = 0.0;
	double max_dtime = 0.0;
	double elapsed = 0.0;
};

FmNativePeriodicStep *testPeriodicStep(lua_State *L, int index)
{
	return static_cast<FmNativePeriodicStep *>(
			luaL_testudata(L, index, FM_PERIODIC_STEP_METATABLE));
}

int gcPeriodicStep(lua_State *L)
{
	auto *step = testPeriodicStep(L, 1);
	if (step)
		step->~FmNativePeriodicStep();
	return 0;
}

int dispatchPeriodicStep(lua_State *L)
{
	auto *step = testPeriodicStep(L, lua_upvalueindex(1));
	if (!step)
		return 0;
	const double dtime = luaL_checknumber(L, 1);
	if (!std::isfinite(dtime) || dtime < 0.0)
		return 0;
	step->elapsed += step->max_dtime > 0.0 ? std::min(dtime, step->max_dtime) : dtime;
	if (!std::isfinite(step->elapsed)) {
		step->elapsed = 0.0;
		return 0;
	}
	if (step->elapsed < step->interval)
		return 0;
	const double elapsed = step->elapsed;
	step->elapsed = 0.0;
	lua_rawgeti(L, LUA_REGISTRYINDEX, step->callback_ref);
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return 0;
	}
	lua_pushnumber(L, elapsed);
	if (lua_pcall(L, 1, 0, 0) != 0)
		return lua_error(L);
	return 0;
}
} // namespace

int ModApiFmMob::l_native_mob_spawn_scheduler_context(lua_State *L)
{
	void *storage = lua_newuserdata(L, sizeof(FmMobSpawnSchedulerContext));
	new (storage) FmMobSpawnSchedulerContext();
	if (luaL_newmetatable(L, FM_MOB_SPAWN_SCHEDULER_METATABLE)) {
		lua_pushcfunction(L, gcSpawnScheduler);
		lua_setfield(L, -2, "__gc");
	}
	lua_setmetatable(L, -2);
	return 1;
}

int ModApiFmMob::l_native_mob_spawn_scheduler_due(lua_State *L)
{
	auto *scheduler = testFmMobSpawnSchedulerContext(L, 1);
	const double dtime = luaL_checknumber(L, 2);
	const bool native_periodic = lua_toboolean(L, 3);
	if (!scheduler || !std::isfinite(dtime) || dtime < 0.0) {
		lua_pushboolean(L, false);
		lua_pushnumber(L, 0.0);
		return 2;
	}
	if (native_periodic) {
		scheduler->elapsed = 0.0;
		lua_pushboolean(L, true);
		lua_pushnumber(L, scheduler->elapsed);
		return 2;
	}
	scheduler->elapsed += std::min(dtime, 1.0);
	if (!std::isfinite(scheduler->elapsed)) {
		scheduler->elapsed = 0.0;
		lua_pushboolean(L, false);
		lua_pushnumber(L, scheduler->elapsed);
		return 2;
	}
	if (scheduler->elapsed < 10.0) {
		lua_pushboolean(L, false);
		lua_pushnumber(L, scheduler->elapsed);
		return 2;
	}
	scheduler->elapsed = std::fmod(scheduler->elapsed, 10.0);
	lua_pushboolean(L, true);
	lua_pushnumber(L, scheduler->elapsed);
	return 2;
}

int ModApiFmMob::l_native_mob_spawn_scheduler_cycle(lua_State *L)
{
	auto *scheduler = testFmMobSpawnSchedulerContext(L, 1);
	if (!scheduler) {
		lua_pushinteger(L, 0);
		return 1;
	}
	if (scheduler->cycle <
			static_cast<std::uint64_t>(std::numeric_limits<lua_Integer>::max()))
		++scheduler->cycle;
	lua_pushinteger(L, static_cast<lua_Integer>(scheduler->cycle));
	return 1;
}

int ModApiFmMob::l_native_mob_spawn_scheduler_run_attempts(lua_State *L)
{
	auto *scheduler = testFmMobSpawnSchedulerContext(L, 1);
	const lua_Integer attempts = luaL_checkinteger(L, 2);
	const lua_Integer probes = luaL_checkinteger(L, 3);
	const lua_Integer blocks = luaL_checkinteger(L, 4);
	const lua_Integer player_count = luaL_checkinteger(L, 5);
	luaL_checktype(L, 6, LUA_TTABLE);
	if (!lua_isnil(L, 8))
		luaL_checktype(L, 8, LUA_TTABLE);
	luaL_checktype(L, 9, LUA_TFUNCTION);
	if (!scheduler || attempts < 1 || attempts > 16 || probes < 8 || probes > 512 ||
			blocks < 1 || blocks > 1024 || player_count <= 0) {
		lua_pushinteger(L, 0);
		return 1;
	}
	if (!fmMobSpawnRuleContextHasRules(L, 7)) {
		lua_pushinteger(L, 0);
		return 1;
	}
	scheduler->attempt_limit = attempts;
	scheduler->probe_limit = probes;
	scheduler->block_limit = blocks;
	scheduler->probes_used = 0;
	scheduler->block_checks = 0;
	scheduler->probe_exhausted = false;
	scheduler->block_budget_exhausted = false;
	scheduler->native_unavailable = false;
	lua_Integer executed = 0;
	while (executed < scheduler->attempt_limit) {
		scheduler->player_cursor =
				scheduler->player_cursor % static_cast<std::size_t>(player_count) + 1;
		if (scheduler->attempts <
				static_cast<std::uint64_t>(std::numeric_limits<lua_Integer>::max()))
			++scheduler->attempts;
		lua_pushvalue(L, 9);
		lua_pushinteger(L, static_cast<lua_Integer>(scheduler->player_cursor));
		lua_rawgeti(L, 6, static_cast<int>(scheduler->player_cursor));
		const int selected_rule_count = fmMobChooseSpawnRule(L, 7, 8);
		const int callback_index = lua_gettop(L) - selected_rule_count - 2;
		if (lua_isnil(L, callback_index + 3)) {
			lua_settop(L, callback_index - 1);
			++executed;
			continue;
		}
		if (lua_pcall(L, 2 + selected_rule_count, 4, 0) != 0)
			return lua_error(L);
		++executed;
		const int callback_result = lua_gettop(L) - 3;
		const bool stop = lua_toboolean(L, callback_result);
		if (lua_type(L, callback_result + 1) == LUA_TSTRING &&
				lua_type(L, callback_result + 2) == LUA_TSTRING) {
			size_t reason_length = 0, message_length = 0;
			const char *reason = lua_tolstring(L, callback_result + 1, &reason_length);
			const char *message = lua_tolstring(L, callback_result + 2, &message_length);
			if (reason && message)
				recordSpawnRejection(*scheduler, std::string_view(reason, reason_length),
						std::string_view(message, message_length));
		}
		if (lua_isnumber(L, callback_result + 3)) {
			const lua_Number mob_count = lua_tonumber(L, callback_result + 3);
			if (std::isfinite(mob_count) && mob_count >= 1 && mob_count <= 16 &&
					std::floor(mob_count) == mob_count) {
				const lua_Integer mobs = static_cast<lua_Integer>(mob_count);
				const auto maximum = static_cast<std::uint64_t>(
						std::numeric_limits<lua_Integer>::max());
				if (scheduler->successes < maximum)
					++scheduler->successes;
				const auto count = static_cast<std::uint64_t>(mobs);
				scheduler->mob_count = count > maximum - scheduler->mob_count
											   ? maximum
											   : scheduler->mob_count + count;
			}
		}
		lua_pop(L, 4);
		if (stop || scheduler->probe_exhausted || scheduler->block_budget_exhausted ||
				scheduler->native_unavailable)
			break;
	}
	lua_pushinteger(L, executed);
	return 1;
}

int ModApiFmMob::l_native_mob_spawn_scheduler_finish_cycle(lua_State *L)
{
	auto *scheduler = testFmMobSpawnSchedulerContext(L, 1);
	if (!scheduler) {
		for (int i = 0; i < 9; ++i)
			lua_pushinteger(L, 0);
		return 9;
	}
	const auto maximum =
			static_cast<std::uint64_t>(std::numeric_limits<lua_Integer>::max());
	if (scheduler->probe_exhausted && scheduler->probe_budget_exhaustions < maximum)
		++scheduler->probe_budget_exhaustions;
	if (scheduler->block_budget_exhausted &&
			scheduler->block_budget_exhaustions < maximum)
		++scheduler->block_budget_exhaustions;
	lua_pushinteger(L, static_cast<lua_Integer>(scheduler->attempts));
	lua_pushinteger(L, static_cast<lua_Integer>(scheduler->successes));
	lua_pushinteger(L, static_cast<lua_Integer>(scheduler->mob_count));
	lua_pushinteger(L, scheduler->probes_used);
	lua_pushinteger(L, scheduler->probe_limit);
	lua_pushinteger(L, scheduler->block_checks);
	lua_pushinteger(L, scheduler->block_limit);
	lua_pushinteger(L, static_cast<lua_Integer>(scheduler->probe_budget_exhaustions));
	lua_pushinteger(L, static_cast<lua_Integer>(scheduler->block_budget_exhaustions));
	return 9;
}

int ModApiFmMob::l_native_mob_spawn_scheduler_take_probe(lua_State *L)
{
	auto *scheduler = testFmMobSpawnSchedulerContext(L, 1);
	if (!scheduler || scheduler->probe_limit <= 0 ||
			scheduler->probes_used >= scheduler->probe_limit) {
		if (scheduler)
			scheduler->probe_exhausted = true;
		lua_pushboolean(L, false);
		return 1;
	}
	++scheduler->probes_used;
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmMob::l_native_mob_spawn_scheduler_status(lua_State *L)
{
	auto *scheduler = testFmMobSpawnSchedulerContext(L, 1);
	if (!scheduler) {
		lua_pushinteger(L, 0);
		lua_pushinteger(L, 0);
		lua_pushinteger(L, 0);
		lua_pushinteger(L, 0);
		lua_pushboolean(L, false);
		lua_pushboolean(L, false);
		lua_pushboolean(L, true);
		return 7;
	}
	lua_pushinteger(L, scheduler->probes_used);
	lua_pushinteger(L, scheduler->probe_limit);
	lua_pushinteger(L, scheduler->block_checks);
	lua_pushinteger(L, scheduler->block_limit);
	lua_pushboolean(L, scheduler->probe_exhausted);
	lua_pushboolean(L, scheduler->block_budget_exhausted);
	lua_pushboolean(L, scheduler->native_unavailable);
	return 7;
}

int ModApiFmMob::l_native_mob_spawn_scheduler_mark_unavailable(lua_State *L)
{
	auto *scheduler = testFmMobSpawnSchedulerContext(L, 1);
	if (scheduler)
		scheduler->native_unavailable = true;
	lua_pushboolean(L, scheduler != nullptr);
	return 1;
}

int ModApiFmMob::l_native_mob_spawn_scheduler_record_rejection(lua_State *L)
{
	auto *scheduler = testFmMobSpawnSchedulerContext(L, 1);
	const char *reason = luaL_checkstring(L, 2);
	const char *message = luaL_checkstring(L, 3);
	if (!scheduler || !*reason || !*message) {
		lua_pushboolean(L, false);
		return 1;
	}
	recordSpawnRejection(*scheduler, reason, message);
	lua_pushboolean(L, true);
	return 1;
}

int ModApiFmMob::l_native_mob_spawn_scheduler_rejection_snapshot(lua_State *L)
{
	auto *scheduler = testFmMobSpawnSchedulerContext(L, 1);
	if (!scheduler) {
		lua_pushliteral(L, "none");
		lua_newtable(L);
		return 2;
	}
	std::string summary;
	for (const auto &entry : scheduler->rejections) {
		if (!summary.empty())
			summary.push_back(' ');
		summary += entry.first + "=" + std::to_string(entry.second);
	}
	lua_pushlstring(L, summary.empty() ? "none" : summary.data(),
			summary.empty() ? 4 : summary.size());
	lua_createtable(L, static_cast<int>(scheduler->recent_rejections.size()), 0);
	int index = 1;
	for (const auto &message : scheduler->recent_rejections) {
		lua_pushlstring(L, message.data(), message.size());
		lua_rawseti(L, -2, index++);
	}
	return 2;
}

int ModApiFmMob::l_register_native_periodic_step(lua_State *L)
{
	const double interval = luaL_checknumber(L, 1);
	luaL_checktype(L, 2, LUA_TFUNCTION);
	if (!std::isfinite(interval) || interval < 0.01 || interval > 3600.0) {
		lua_pushboolean(L, false);
		return 1;
	}
	double max_dtime = 0.0;
	if (!lua_isnoneornil(L, 3)) {
		max_dtime = luaL_checknumber(L, 3);
		if (!std::isfinite(max_dtime) || max_dtime <= 0.0 || max_dtime > 60.0) {
			lua_pushboolean(L, false);
			return 1;
		}
	}
	void *storage = lua_newuserdata(L, sizeof(FmNativePeriodicStep));
	auto *step = new (storage) FmNativePeriodicStep(L);
	step->interval = interval;
	step->max_dtime = max_dtime;
	lua_pushvalue(L, 2);
	step->callback_ref = luaL_ref(L, LUA_REGISTRYINDEX);
	if (luaL_newmetatable(L, FM_PERIODIC_STEP_METATABLE)) {
		lua_pushcfunction(L, gcPeriodicStep);
		lua_setfield(L, -2, "__gc");
	}
	lua_setmetatable(L, -2);
	lua_pushvalue(L, -1);
	lua_pushcclosure(L, dispatchPeriodicStep, 1);
	lua_getglobal(L, "core");
	if (!lua_istable(L, -1)) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_getfield(L, -1, "register_globalstep");
	lua_remove(L, -2);
	if (!lua_isfunction(L, -1)) {
		lua_pushboolean(L, false);
		return 1;
	}
	lua_insert(L, -2);
	if (lua_pcall(L, 1, 0, 0) != 0)
		return lua_error(L);
	lua_pushboolean(L, true);
	return 1;
}
