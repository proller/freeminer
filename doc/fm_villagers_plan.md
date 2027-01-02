# Freeminer villager and village development plan

Villagers try to survive using the same game rules and resources as players. A settlement is one way to make survival more reliable. Residents share food and material reserves, maintain shelters and safe routes, and help each other during shortages or attacks. A lone founder should be able to start this process. A settlement grows when it can reliably support more residents.

Use the [villager mod README](../mods/freeminer/freeminer_villagers/README.md) for setup, commands and configuration. This plan groups current behavior and remaining work by feature. Start with [Survival and founding](#survival-founding-and-population-growth), [Village jobs](#choosing-jobs-from-village-needs), [Food production](#food-production), [Houses and roads](#houses-and-village-expansion), or [Acceptance](#implementation-stages-and-acceptance).

## Survival, founding, and population growth

This section defines the intended behavior. The current stockpile bootstrap, scheduled jobs and scripted arrivals provide starting points for implementation.

### Player-equivalent actions

Give each villager a persistent inventory with normal item stacks, equipment slots, stack limits, tool wear, and the same available items and recipes as a player in that game. The worker must acquire ingredients, fuel, and access to any required station before crafting or cooking. It eats actual edible items with their normal effects, carries leftovers or replacement containers, and respects inventory capacity when collecting drops or taking supplies from shared storage.

Use the ordinary gameplay operations for walking, digging, placing, using tools, crafting, eating, opening doors, and transferring items. If an operation depends on a player-only callback, let a game adapter expose equivalent NPC behavior with the same permissions, reach, timing, item costs, conditions, and byproducts. If the operation is unsupported, the planner can try another authorized tool, recipe, route, or food source. Keep a single path for inventory accounting so a retry cannot give the worker a free item or charge twice. [Gathering and storage](#gathering-and-storage), [Queue and project recovery](#queue-and-project-recovery)

### Survival drives the job queue

Each resident monitors hunger, health, temperature and exposure, immediate threats, and reachable shelter. Flee a nearby attacker or dangerous environment, then use already carried food or seek a reachable meal or shelter according to which need will become critical first. Suspend the current lease at a safe interruption point and preserve any carried items or prepared transaction. Keep survival decisions available when no ordinary village job is ready. A resident can forage, make a fire where supported, seek cover, or relocate while the planner catches up.

Once immediate needs are met, spend time on reserves that lower future risk. Budget edible meals by resident and expected time to replenish them, seeds separately from food, and materials for tools, fuel, lighting, roofs, and urgent repairs. Increase reserves ahead of bad weather or a seasonal food shortage. Defer expansion while food, safe beds, or reserve materials fall below their targets. Extra residents make survival easier when they can cover more work in parallel, such as gathering food while someone maintains shelter, but each resident also consumes supplies. Measure actual surplus before adding another household. [Job tree interface](#job-tree-interface-for-large-projects)

The current native survival arbiter reads each active resident's actual HP,
hunger, hunger drain, diet, heat and current contact-damage rate. It compares estimated
hunger and thermal critical times after immediate threat, transfer, alarm and
interruption gates. Hunger below the native food-seek threshold prefers an
unowned carried or ordinary inventory meal, then the existing journaled
stockpile meal, then bounded native foraging. A separate exact-stack resident
journal plus native one-shot food receipt recovers carried meals without a
second consumption; job-owned carried items remain excluded. Meal actions hold
until 80 percent hunger to prevent repeated interruption. Restocked meals take
priority over foraging, and ten seconds without hunger progression returns the
resident to ordinary food jobs with a 60-second forage cooldown. Alarms, pending
transfers, pauses and gallery retreats keep their existing controllers. These
decisions still use the ordinary lease-release, movement and meal adapters; C++
does not consume items or change durable records.

Villagers now have 0.05 HP/second air-temperature damage below -20 or above 55
degrees while retaining disabled starvation damage and disabled autonomous
native temperature movement. The village arbiter instead releases the ordinary
lease and selects a reachable bed whose sampled destination temperature is
inside a safe margin, with bounded nearby relocation when no suitable bed is
reachable. It returns to work only after exposure and thermal risk clear. Older engines without the binding retain the former worker behavior.
General site abandonment, weather-season forecasting, full carried-resource
equivalence and the multi-biome connected-client founding scenarios remain open.

### One villager can found a settlement

1. **Find a viable foothold.** Survey a small loaded area for immediate shelter, edible food, walkable routes, and basic tool and building inputs. A safe overhang, cave mouth, or improvised shelter can serve until a house is useful. If the arrival point has no feasible path to food or shelter, travel to a better site when possible. Treat viability across varied terrain and weather as the goal, including the ability to abandon a losing site.
2. **Bootstrap with real actions.** Eat or gather what is reachable first, make basic tools from available inputs or use explicitly configured starter gear, and prepare one safe shelter with storage and a usable resting place. Use hand-breakable materials or an alternate recipe where supported to avoid a loop such as needing an axe to obtain the first axe's wood. No step may require a second worker to take a lease or hold a resource while the founder waits.
3. **Establish renewable food and a reserve.** Use locally suitable crops, foraging, or another supported food source. Store surplus, retain planting stock, and add cooking, lighting, or weather protection as needed. Plan one modest phase at a time so the founder can stop to eat, shelter, or repair. A settled founder can then prepare another bed and the food and materials needed by an arriving resident.

Exercise founding in snow, rain, heat, dry terrain, steep land, and hazard-heavy regions. Use locally valid food and shelter choices. A snowbound founder may forage and store fuel before planting, while a flood-prone founder moves uphill or builds on verified raised support. If the game offers neither an obtainable survival resource nor a reachable safe area, the resident can retreat or fail under the ordinary survival rules.

### Adapt the plan to the site and materials

Describe buildings by required functions such as a dry refuge, supported floor, usable entrance, roof, bed and storage. Compile a concrete layout and bill from a bounded set of candidates. Try rotating, shifting, mirroring where supported, or shrinking a layout, then try a different foundation or several small structures connected by an accessible path. Check fit and access before committing to cuts and fills. Preserve required dimensions and clearance for doors, beds, and passage.

Let game adapters offer suitable alternatives for each part based on actual stock and reachable sources. A stone foundation, timber frame, or packed-earth wall must meet its part's support, exposure, and hazard requirements. Use actual node definitions and game mechanics where available. Pin the selected materials and layout for the current phase, including their orientations and support dependencies. If supply or terrain changes, replan unfinished compatible parts and release obsolete reservations. Carry completed work forward when it still meets the new plan. [Grading building plots](#grading-building-plots), [Construction and repair](#construction-and-repair-in-a-changing-world)

### Recruit first, then support households

- **A lone founder can recruit.** Use the existing arrival mechanism as the first growth path. Invite a migrant once a safe route, spare usable bed, food reserve, and population slot are available. The migrant arrives with the game's configured starting inventory and can take any eligible work. Choose an initial preference from the settlement's current needs.
- **Households can raise new villagers.** As an optional later feature, use the native two-parent birth system with village checks for food, shelter, caregiver availability, and population capacity. Reserve a place and ongoing food for the dependent, and count the child and any pending arrival against capacity. Children spend time growing and learning before taking adult work. Persist parent or household IDs, the birth ID, and the child's identity before publishing the birth. Restart must resume the same resident and apply costs once. [Native reproduction](fm_mobs_plan.md#reproduction-and-inherited-traits)
- **Brain inheritance can vary preferences.** Start offspring with the standard survival policy and fresh memory. In an opt-in trial, inherit one compatible parent's brain with exact copying first and small bounded mutations later. Use inherited traits for tendencies such as preferred jobs or exploration, while hunger, permissions, hazards, and commitment rules stay authoritative. Give migrants a founder model. Pass on useful knowledge such as safe roads through the village's shared records and teach children useful work through supervised routines. [Inherited mob brains](fm_mob_neural_plan.md#copy-and-mutate-a-brain-at-birth)

#### Founding and growth acceptance

- Start with one villager and a documented starting kit. In ordinary worker travel, have the founder obtain food, prepare shelter, build a reserve, and recruit a second resident. Repeat on several terrain and weather profiles. Require real inventory and material consumption. Include a site where relocating is necessary.
- Remove the preferred timber supply and obstruct the expected house plot. Verify that the founder selects a viable smaller or alternate-material plan, preserves paid-for work, and continues to eat and shelter while building.
- Simulate a food shortage and confirm that recruitment pauses, reserve jobs take priority, and growth resumes after recovery. Restart during first arrival or birth and verify the same resident and bed assignment. Compare exact-copy and mutated offspring for survival and valid actions when inherited brains are enabled.

## Village state and villager jobs

A village record owns a stable ID, a meeting point, a land boundary, approved resource areas, residents, beds, fields, storage, and building projects. Each resident has a stable ID, home bed, preferred role, small carried inventory, and at most one current job. Workers can take jobs outside their usual role when priorities change. A village of three residents can operate without one dedicated person for every role.

| Role | Routine work | When priorities change |
| --- | --- | --- |
| Gatherer | Collect seeds, wild food, and useful loose materials. Deliver them to storage. | Switch targets according to stock deficits. Bring back a partial load if a route closes or an alert sounds. |
| Miner | Quarry building stone and mine approved ore from designated workings. | Prioritize materials needed by current projects. Return when inventory is full or the work face becomes unsafe. |
| Lumberjack | Harvest mature trees in a managed woodlot, bring back logs, and replant saplings. | Prioritize the wood types in demand and let the woodlot recover when mature trees run low. |
| Farmer | Prepare soil, plant, harvest, replant, and store food. | Reserve seed and feed the settlement before expanding fields. |
| Builder | Carry materials to assigned projects, build houses, connect paths, and repair damaged village structures. | Pause when a project lacks supplies, a player changes the site, or danger closes the route. |
| Guard | Patrol near fields and entrances and respond to threats. | Intercept aggressive mobs near villagers, then return to the village when the threat ends. |

The village planner creates jobs from shortages, building plans, and nearby threats. Rank immediate defense and evacuation first, then food, repairs that restore access or shelter, housing, and other expansion. Let idle villagers help with an eligible job they can reach. If no job is eligible, keep the villager stationary until the next decision instead of roaming without a task. Reserve a target or work cell and the necessary inventory before starting, release reservations when a job expires, and retry failed work after a delay. An unreachable tree should send the lumberjack to a different tree while other work continues.

When a worker-bound job has no live lease, its former worker has no carried
items or transfer to reconcile, and the task is still before its first
side-effect, the queue releases that assignment so another resident can take
over. Build, processing, cooking, cleanup, and seed jobs keep their owner once
they hold cargo or have a saved work phase. This lets interrupted, untouched
work survive an unavailable worker without stealing an in-flight transaction.

### Choosing jobs from village needs

#### Current scheduling

P5 already creates work from some current needs, such as a timber or stone shortage. An idle villager claims the highest-priority eligible job. For a worker starting travel, at most four nearby candidates are checked in one batched native ground-path request, which returns reachability and path-node counts for each target; a reachable candidate beats unknown or unreachable work even when it has lower urgency, preventing a failed route from freezing the village. Otherwise, shorter route length, straight-line distance, preferred role, and job ID decide. Pending batches are polled on later claim passes, and request keys include the ordered target positions and worker origin. Direct queue claims without a worker position retain role and job-order tie breaking. A farmer can therefore take urgent non-farming work, and two villagers cannot claim the same work cell.

#### Native worker execution planning

`fm_village_execution` owns a small main-thread execution session for each live
`(village ID, resident ID, job ID, lease token)`. The session advances through
travel, handler polling, completion, or release. It issues a fresh process-local
receipt for each admitted handler poll and accepts only that handler's current
receipt. Releasing or retargeting the job changes the session's behavior before
another handler can run; a stale receipt cannot complete a later task.

Travel and work retain the existing 60-second budgets. Arrival starts a separate
work budget, a committed `retarget_work` starts another travel budget, and a
handler result of `wait` polls again without extending the deadline. Timeouts,
lost leases, failed handlers, and failed movement select release rather than
another action. Worker stopwatch fields remain compatibility mirrors while the
native bindings are available; fixture and older-engine paths keep their Lua
fallback. Session storage is bounded by the live lease registry, not the number
of jobs ever completed. Lease synchronization and successful retirement prune
sessions, so reloading the Lua module does not revive a stale poll.

The receipt is an **execution receipt**, not a durable goal receipt or proof that
stock, node, or phase changes saved. Lua still chooses and invokes the registered
job handler and supplies ordinary movement and adapter operations. The handler
keeps all protection, exact-node, tools, inventory, tool-wear, cargo and saved
intent checks. Completion still goes through `end_travel` and `api.complete`. If completion
rejects a no-longer-arrived worker, the same exact object registration and lease
must be released and its ordinary postponed-failure path recorded instead of
recreating a self-renewing orphan that permanently rejects the next job with
`object already assigned`. `record_result` in the goal interface still requires
verified, saved `receipt`
data. Prepared planting and harvest intents, production and item-transfer
journals, and ownership recovery remain Lua-owned. No C++ session writes terrain,
takes inventory, or interprets a callback as durable completion.

Focused checks cover arrival and timeout boundaries, retargeting, independent
workers, retry/wait aggregation, stale and duplicate execution receipts, and
memory bounds. Connected-client acceptance must still test task pickup through
actual work, blocked routes, forests with production chains, abrupt map
edits, two villagers advancing different jobs, reload during work, and
save failure before native session retirement. Moving this orchestration into
C++ is not a claim that the gameplay callbacks or their live recovery are native.

Prerequisite jobs form a durable directed acyclic graph. A job can serve several consumers, and nested prerequisites inherit urgency from the work they unblock. The queue checks new links for cycles. A prerequisite that exhausts ordinary retries stays linked and receives a delayed retry. Before claiming work, the queue repairs deleted, malformed, duplicate, self-referential, and cyclic links. Consumers remain queued and their handlers still check materials and site conditions. [Dynamic job prerequisites](../mods/freeminer/freeminer_villagers/fm_job_dependencies.lua)

When a blocked route crosses an active project footprint, path repair can search
a bounded side corridor up to four nodes from the direct route. It may clear a
reachable natural obstruction only when the cut remains inside village or
route bounds and outside protected cells, reserved work areas, and project
footprints. The queued cut records that it is a detour so execution-time safety
checks apply the same corridor rule. A blocked clearance may create another
linked cut, up to four levels deep, so the route can advance through several
reachable obstructions without leaving a dependent job runnable too early. If
no such safe cut exists, the worker backs off and another worker or a later
world change can retry; recovery must not damage the project to make the route
pass.

Each job admits at most 16 prerequisite edges. Goal plans can contain up to 256
steps, but each step has at most 16 step dependencies. If queued prerequisite
jobs plus explicit job dependencies exceed the edge limit, the consumer stays
planned with an actionable blocker until prerequisite work completes; use
intermediate goal steps to group larger fan-ins. Planner-declared blockers are
preserved and prevent job admission until reconciliation clears them.

A route-clearance cut discovered while recovering a blocked or trapped worker
is linked as a prerequisite of that worker's interrupted job. Other residents
can execute the safe cut, while the parent remains queued and cannot send a
worker back through the same obstruction until clearance completes.


Stockpile-start villages receive a wooden axe so their first lumber harvest does
not depend on logs that can only be cut with that same axe. Existing stockpile-
start villages receive the missing starter axe once; after that, ordinary stock
targets, crafting, pickup, and harvest prerequisites maintain the chain.

Flood cleanup now links existing or newly queued tool processing, sponge
cooking, and carried-tool delivery jobs to the blocked build or planting job
that needs the cleared worksite. The parent waits for the dry sponge or bucket
to reach storage before resuming; repeated planner passes reuse that same
production and delivery work instead of retrying the blocked parent or
manufacturing duplicate tools.

A failed route or invalid approach now delays only that resident's next attempt, allowing another qualified worker to claim the job; handler/resource failures retain a job-wide retry delay. Claim-candidate eligibility must consult that native retry context explicitly. The validated native structural snapshot carries dependencies and cargo but not retry deadlines, so marking eligibility as already retry-checked bypassed every delay and let temporary protection retire work after three immediate attempts. Eligibility now obtains the real retry state, so protected or temporarily blocked jobs remain queued until their deadline instead of exhausting the route-failure budget.

During travel, an empty-handed worker can release an ordinary job when a reachable, unclaimed job is at least 20 priority points more urgent; the search checks at most four candidates within 32 nodes every two seconds. Claiming and travel preemption share the same cargo requirements for gathering, building, replanting, and planting, so a higher-priority job cannot interrupt a trip when its required item is unavailable. Carried items, pending transfers, and prepared planting or harvest intents prevent interruption.

Once carrying an item, a resident can claim its matching gather, build, cook, processing, replant, water-cleaning, or planting continuation, or its own delivery job. An unassigned build step may accept a carried block that exactly matches its material; a build already bound to another resident remains unavailable. When idle with cargo and no pending transfer, the worker scheduler creates a delivery job if no eligible matching continuation exists, so interrupted or stale work cannot strand cargo. Build and replant jobs bind to the resident before recording stockpile pickup so reload can recover the same reservation. An unplanted replant seed can be returned to stock after a failed route or work attempt only when the field still matches its recorded state; the replant job is released after the deposit is recorded.

Explicit resident assignments and task requirements still apply. The guard patrol and shopkeeper service use their configured roles. [Job selection](../mods/freeminer/freeminer_villagers/init.lua), [Stock shortage planner](../mods/freeminer/freeminer_villagers/fm_default_gather.lua)

When a gather route is blocked, the worker retries other reachable positions
around the same work node. Woodcutting approaches may sit beside the one-node
tree record, as allowed by the resource-site validator, while the trunk itself
must remain inside the approved woodlot.

Harvested-drop approach recovery uses the native minimum reach of 0.25 nodes
when committing a retarget. The older 0.1 request was rejected below the native
movement minimum, falsely reporting every viable pickup as unreachable. Exact
GUID/source matching, candidate route checks, visibility, and missing-source
reconciliation are unchanged. Missing or unreachable real drops still wait or
finish through the ordinary recovery outcome; they are not redug.

Raised clearance admission and execution share the same stance geometry. A cut
must be horizontally adjacent to its standing cell and no more than one node
above or below it; when standing one node above, the work node needs a stable
foundation and two air nodes above it. Those checks now run during initial
candidate selection and on every retarget, so unsupported or nonadjacent
stances are skipped before a queued target can be saved. This is invariant
validation, not permission to expand cut depth or remove protected nodes.

When a resident is trapped or repeatedly fails an active native movement,
recovery records recent landing positions and avoids cycling through the same
nearby destinations. A stale native failure from an earlier task cannot trigger
teleporting while the resident is idle. Recovery clears its short destination
history after the resident escapes the area and logs each relocation with its
origin, destination, native failure, and task status. If an actual body collision
with a grown node leaves no ordinary landing, recovery also checks the burial
column and supported ledges three or four nodes above its feet, never skipping
the vertical escape available directly above an enclosure. This extension is
not used for safe-floor pit recovery, so it cannot report a no-op relocation.
Every elevated landing still needs collision clearance, full-top support,
nonhazardous nodes, village and public permission, no recent-target conflict,
no other-object overlap and a bounded route check. Four additional elevated
path probes are allowed after the ordinary search fails.

An ownerless harvested loose-drop pickup needs an empty carried slot and no
pending transfer, not free personal inventory capacity. The adapted dropped-item
journal collects its exact GUID/item into `resident.carried`, then uses normal
stowing or a carried-item delivery if the resident's inventory is full. Raw
inventory-array length, including empty-string entries and tools, does not gate
that admission. Other residents' carried items and transfer ownership remain
binding, and the absence of the exact drop invokes the ordinary missing-source
outcome rather than another dig.

Harvest stowing commits the copied inventory, empty carried slot, quarry cargo
marker and `cargo_collected` flag only after one successful village save. A
failed save restores all four values, so the exact dropped item remains carried
and claimable rather than disappearing with a false acknowledgement. Quarry
cargo set and clear transitions use the same previous-value rollback; an
unpersisted marker never becomes planner truth. An invalid saved descent is
also retained while any active worker remains physically inside its quarry
area, even when no cut lease is currently active. The planner therefore does
not erase the only exit route beneath a resident; work pauses while the
resident's ordinary jobs or recovery bring it back to the surface.

Gather eligibility measures the game's registered dig time for the held tool,
tools in the resident's eight-slot inventory, and the registered hand. The
fastest usable option wins, so a pickaxe or axe accelerates matching work while
hand-breakable nodes remain available when no suitable tool exists. Ordinary
and managed harvests share this selector and invoke the game's normal node-dig
path, including its tool wear and node callbacks. Selecting an inventory tool
swaps it durably with the held item before digging; farming soil preparation
uses the same swap for a hoe already carried by its worker. Before collecting a
stockpiled tool, a worker can durably stow its currently held tool in an empty
resident inventory slot. A gather can claim work supported by a better unlocked
stockpile tool even when the worker cannot perform it by hand; fetching that
tool becomes a saved prerequisite assigned to the same worker.
Eligible gather jobs still use measured dig time before preferred role and
stable job-ID tie breaks.

When an approved field has no usable Farming hoe in unlocked stock or resident
inventory, material planning adds the next registered wooden, stone, or steel
hoe recipe to the dependency chain. Its recipe inputs, including sticks, stone,
and smelted steel, use the same gathering and processing targets as other
tools. Farmers use a hoe already held or carried, and fetch the highest
available tier from stock before preparing soil. Other registered hoes are
recognized for use and suppress a redundant starter hoe target.

Pickaxe, axe, and shovel upgrades are planned the same way: the village
compares registered tool recipes with its best owned tool and expands the
selected recipe into ingredient targets. Bronze ingots are crafted from copper
and tin ingots; those ores, their smelting fuel, and the bronze tool are all
connected in the same dependency chain. Mese and diamond tool upgrades are
eligible when their ore drops are supported by the gallery miner. The upgrade
tool itself is also a stock target, so once its ingredients arrive the
processing planner sees the missing output and crafts it. Smelted tool
ingredients add accepted wood fuel to the same target graph, and furnace metal
tiers require a configured furnace. Miners and lumber workers fetch a better
available tool before matching work; shovels are fetched for ground
preparation and clearing. Hand-diggable resources remain workable without an
upgrade. Live world verification of the full gather, craft, fetch, and upgrade
cycle remains open.

Guard swords also follow registered tool recipes, advancing one weapon tier at
a time and scaling the target count to the guard population. Guards fetch the
best available weapon into their wield slot; during defense, the punch uses the
weapon's registered damage and full-punch interval instead of an empty
zero-strength interval. Unarmed guards retain the configured fallback punch.

Recipe expansion subtracts unlocked stock as it descends the dependency graph,
so stored intermediate products satisfy their own inputs before new gathering
is requested. Locked stock remains unavailable to those dependencies.

The travel preemption margin is configurable with
`fm_village_job_preempt_priority_delta` (default 20, range 1–100). This lets a
world tune how quickly workers react to changing shortages while retaining a
positive hysteresis threshold that prevents equal-priority jobs from making
workers switch back and forth.

The Default Game gather adapter now refreshes queued gather priorities from the
current unmet stock fraction each planning pass. Fully satisfied resources
fall to priority 15; growing shortages rise from 30 toward 100. A harvested
load stays at priority 100 so it is returned before the worker takes new work.
The update is persisted as one village record, and planning stops if that save
fails. Travel preemption therefore sees current persisted gather urgency.
The shared need refresh also recalculates unleased cooking jobs from the
reliable meal reserve and processing jobs from their output's unmet stock
target. It counts carried and reserved stock through the stockpile API, leaves
resident-assigned jobs and active leases alone, and saves priority changes
together. This keeps a worker on its current safe task while the next claim
reflects the latest food reserve and queued material needs.
The planner gives active villages three of every four ten-second passes. When
available, the remaining pass services a loaded saved village with no active
resident; if there is none, it advances the active round-robin. It checks at
most 64 saved village IDs on that background pass and does not emerge terrain,
so offline settlements still refresh queued needs and projects without halving
planning frequency for workers currently in the world.
When a housed village is two resident slots from its limit and has no vacant
usable bed, sector planning raises stock targets for another house and its seed
reserve. Once a safe neighboring sector and road link are surveyed, it raises
the target for the exact road material and length. The first sectors start
beside the settlement, and later sectors continue from existing road ends in
bounded segments; a candidate sector itself authorizes its surveyed footprint
so the village can grow beyond its original radius. Ordinary gathering and
processing then supply the road; gravel can be harvested from stable exposed
faces inside an approved stone area. A gravel shortage now starts the bounded
quarry survey when the village has no stone work area, so road-material demand
can create the resource site needed to satisfy itself. Sector admission and
house construction still use the normal safety and material checks. Each sector
now provides four
prioritized, non-overlapping house plots to match the four added resident slots;
the housing planner uses the sector plots before older central fallback plots.
The first house in a sector waits for a durable road-link build, and the sector
records that committed road so the next outward link can start from it.
The active-resident scan ignores malformed worker records, and its
round-robin cursor remains a string even when no village is available. A
later resident activation therefore resumes planning without comparing an ID
against `nil`.
Stock reports now keep `shortage` for the amount missing from unlocked stock
and expose `unmet` as the reserve deficit after counting all stockpile stacks
and resident cargo. Lumber and material-processing planners use `unmet` and
wait while any resident transfer is unresolved, preventing duplicate work for
items already carried or locked in stock.
The shared stockpile API exposes `unmet_stock_count` for older or partial game
adapters that omit `unmet`. It derives the remaining deficit from unlocked
shortage minus locked stock and carried items, using reservation counts only
when a legacy adapter does not report locked stock. Need refresh, gathering,
farming, processing, and gallery mining use the same calculation, preventing
locked materials from being counted as both missing and available. Invalid
shortage summaries stop that planning pass with an error, while malformed
individual rows are skipped; unreliable or incomplete meal reserve data does
not replace the last valid cooking urgency.

Travel preemption now compares against the leased job's current queue record. If
the planner removes the job or changes its target or work cell while the worker
is travelling, the worker releases the stale lease and immediately claims again
so it can follow the updated route. Priority changes are reflected in the next
urgency comparison; an urgent-job preemption retains its retry delay.

Travel preemption first ranks nearby eligible jobs by inherited effective
priority, direct distance, preferred role, and stable job ID, then spends its
four-path batch on the top candidates. A long queue can no longer hide urgent
reachable work behind the first four entries. The batch still confirms the
route before interrupting the current trip. Existing lease targets and work
cells are indexed once per check, so checking job conflicts no longer scans
every lease for every queued job.

#### Remaining acceptance

Most jobs can already go to any eligible resident. Keep role as a preference
and retain explicit role gates for services such as guard patrols and
shopkeeping. In the live acceptance scenario, a builder should help harvest
or deliver food when reserves fall, then return to construction after the
shortage clears. Check that the planner shifts priority again when shelter
needs repair or a road needs clearing. Verify that tools, in-flight supplies,
and existing reservations constrain assignments and that repeated shortage
updates do not create duplicate jobs or cause workers to change course
continually.

Native worker execution now uses a process-local leasebook and execution
planner. Stable village, resident, job and token identities are checked before
movement decisions and every handler receipt; a stale or expired lease cannot
start a new world-changing callback. Ordinary travel has a 60-second budget,
and a target change starts a new budget. Waiting preserves its current ticket,
while a target change still allows the already running handler's `wait` result
but converts its next poll back to travel. Completed or abandoned receipts and
released/expired leases are forgotten and pruned, respectively. The execution
registry is owned by the Lua state, not a separate durable save.

The durable queue, prepared intents, stock reservations, item transfers and
ordinary node callbacks remain authoritative in Lua. Legacy fixtures without the native bindings retain the former local lease and
60-second travel timeout; a live native failure instead releases the worker
safely. C++ tests cover conflict, expiry, retarget, receipt reuse and
capacity limits. An engine probe verifies the real bindings; full ordinary-
worker progression and unload/reload validation remain open.
See [Native worker execution](fm_mob_refactor_plan.md#current-costs-and-limits),
[execution planner](../src/server/fm_village_execution.h) and
[worker integration](../mods/freeminer/freeminer_villagers/fm_worker_step.lua).

### Job tree interface for large projects

Keep the job tree as a view of one goal and the work it requires. Use a dependency graph underneath so two branches can share a road, a drained site, or a supply order. The current queue holds at most 512 jobs per village. The generic goal API allows 512 goals per village and at most 256 steps per reconciled plan. Split larger projects into bounded phases or child goals with verified output receipts. The current generic step links are scoped to one goal. Cross-goal dependencies require a planner to verify the shared result. Claiming repairs dependency links, computes inherited urgency, and scans queued work. Completion removes the job and resolves its references in the village save. Construction templates already keep a durable `next_step` cursor and generally emit one placement job at a time per project. Build on that pattern for hundreds of actions across several projects. [Queue and leases](../mods/freeminer/freeminer_villagers/init.lua), [Build project cursor](../mods/freeminer/freeminer_villagers/fm_build.lua)

#### Goal planner interface

| Operation | Contract |
| --- | --- |
| `upsert_goal(village, key, spec)` | Create or reconcile a goal by stable key. The spec identifies the authorized sector or work area, owner, desired result, template version, priority, and survey revision. Repeating the same request reuses the same goal. |
| `reconcile_goal(village, key, budget)` | Run the registered planner for the goal type. It describes stable steps, required results and quantities, plus a bounded cursor for repeated actions. The server validates links, bounds and revisions, then saves changes. Planners can propose work without changing terrain, taking items, or assigning a resident. |
| `admit_goal_jobs(village, key, budget)` | Publish a bounded set of jobs for that goal, at most 32 per call. Dependencies may already have queued jobs, in which case the consumer carries their job IDs and waits until they resolve. Each job refers to the goal and step revisions. Its existing handler checks live conditions, eligibility, route, stock and reservations, then uses the existing claim, execution and transfer APIs. |
| `record_goal_result(village, key, step_key, revision, receipt)` | Record an already committed result. The binding requires matching goal and step revisions, completed prerequisites, a serializable receipt, and no remaining queued job for the step. The caller must verify the world result. Build completion has its own same-save queue handoff. Preserve receipt identity and reconcile external map or inventory state through the existing journals. |
| `explain_goal(village, key)` | Return goal phase, revision and blocker, plus sorted step states, job IDs, prerequisite keys and receipts. Extend inspection with live lease information, unmet material quantities and actionable blocker details as needed. |

`fm_goal_tree.lua` provides these Lua operations, plus registered goal planners, admission handlers and `reconcile_goals(village, budget)` for the periodic planner. Same-revision desired-state changes are rejected, and a revision change waits for previously queued work to be reconciled. Reconciliation also refuses to drop a still-queued step, preserving its job link until completion or explicit retirement. Goal plans and step actions are plain saved data, keyed stably and reconciled by registered planner type. The bounded named-step graph validation now runs in the native village core, rejecting duplicate or malformed keys, missing/self/duplicate prerequisites, oversized fan-in and cycles before Lua persists the plan. Lua continues to own durable records, planner callbacks and job admission. Construction projects create a durable step chain from their templates and record each placed node as a verified receipt in the same village save that retires its build job. Existing project cursors and handlers still execute placements. Sector goals now use this interface to coordinate each sector's road, four house slots, and share of the village population target; separate sector goals reconcile against the same resident and bed records.

Sector-wide goals now connect one shared road receipt, four house-slot results,
and the sector's population target through registered `sector` planners and
admission handlers. Stable sector and slot tags are saved atomically with a new
construction project. Real route, surface, protection and usable-bed checks run
during reconciliation. A changed road invalidates dependent results rather than
creating duplicate projects or arrivals. Admission still uses the ordinary
journaled plot, road, material and resident APIs; no worker action is performed
inside goal reconciliation. `/village_goal <village> [sector-id] [page]` provides
bounded inspection. The focused fixture verifies four plotted homes, four
arrivals, mixed road receipts and damaged-road invalidation. Multi-sector live
execution, cancellation with shared producers, large-plan measurements and the
full perimeter workflow remain open.

#### Dependencies, materials, and readiness

- **Require a result.** A step can depend on a verified route, stable pad, delivered stock, or finished structure. Require all listed results. Let the planner choose between alternatives such as clearing a route and building a detour, or between valid recipes. Distinguish a missing or canceled producer from a completed one. Retain the output receipt or reverify the result before advancing. An invalid older link can be repaired, while its required result stays blocked until a producer or a live check supplies it.
- **Account for shared work.** Deduplicate by the result's scope and identity. Two houses can share one verified road, but their material quantities add together. Track unmet demand against usable unlocked stock and already committed deliveries. A dig, craft or smelt produces stock for dependents only when the item is delivered and available at the agreed destination. Reserve exact inputs near execution and release unused reservations on cancellation after reconciling cargo and prepared edits. Avoid holding resources needed by a producer while waiting for its output.
- **Keep the ready queue small.** Save phase dependencies and cursors for repeated work, such as a fence run or wall row, and admit only the next few useful actions with independent work cells. Leave queue capacity for alarms, evacuation, hauling, food and repairs. Carry dependency urgency into admitted jobs with explicit priority bands so a long chain does not outrank emergency work. Use ready-step and reverse dependency indexes rebuilt from saved state and updated on change if measurement shows that repeated scans dominate.
- **Replan locally.** On a changed claim, flood or damaged support, invalidate the affected survey and future actions that depend on it. Recheck that revision, the work cell and its safety conditions at execution. Keep verified finished work and recover or return the worker's cargo. Record a blocker with a reason and retry condition. Reject a cycle when adding links, including recipes that require their own missing tool. Report the missing input so a planner can pick another recipe or ask for supplies.

For example, opening a new sector can require both a verified road and a stable house pad. A washed-out approach adds clearance and drainage before road grading. While that work proceeds, another worker can deliver house materials and a third can prepare the plot if it has independent access. After both the road and pad pass, the house cursor emits foundation, frame, roof, door, and bed jobs as their supports become ready. A perimeter extension can proceed in parallel where access permits. The intended sector workflow admits occupancy after its required road, habitable house, and perimeter are verified. The current sector goal verifies the road, house slots and population target. Perimeter integration remains a planned extension. Each phase can expand to dozens of actions while the queue exposes only the work someone can do next.

Start with one sector that combines existing road, grading, house, delivery and lighting handlers. Keep the current job API and load older village records with optional goal data. Once that path works, reuse the interface for repairs and perimeter moves. Compare queue size, claim time and save cost as plan size grows. Use the existing village status command for summaries and add a paged goal view that can answer questions such as why the house has stopped and which delivery, blocked approach, or failed check is holding it up.

For acceptance, plan a sector with hundreds of small actions and confirm that the ready queue remains within its budget. Test two houses sharing a road and competing for one stack, a flood invalidating only the affected branch, a canceled goal with a shared producer still needed elsewhere, and an urgent shelter repair preempting expansion. Reload during item delivery and after placement but before acknowledgement. Verify that work resumes without a duplicate edit, a missing reservation, or a downstream job running on a lost prerequisite. [Queue and project recovery](#queue-and-project-recovery)

## Gathering and storage

Keep a real village inventory in a stockpile or chest. Give the planner target quantities based on current population and queued projects. For example, it keeps seeds and a food reserve on hand and requests wood and stone for the next planned house. Track the difference between items in storage, items earmarked for jobs, and items carried by a villager. A builder spends only the materials needed for the current placement step.

Start with a designated woodlot, a small stone quarry, and configured dropped items. Game adapters identify harvestable nodes, usable tools, and allowed replacements. Job eligibility checks the worker's current dig capabilities for managed harvests and mapped wood, stone, ore, and wild-food nodes before claiming or preempting toward that harvest. Workers walk to safe positions, perform the ordinary harvest action, and physically deliver the resulting stacks. Respect the game's protection checks under a village actor policy. Keep work within village-managed or explicitly authorized resource areas. Keep per-job and per-village search limits.

Use the normal item and node interactions where their actor and callback semantics fit. An adapter can wrap the relevant action for a non-player NPC when a game callback requires a player. Preserve the exact item and metadata on carry, deposit, and pickup. Apply both configured-actor and public protection checks when claiming a site and immediately before changing terrain. The shared resource-site validator now checks the work, standing, and support cells under both policies; managed harvests therefore reject public-protected sites before saving a prepared dig intent. The standard node APIs document the available digging, placement, and protection hooks. [Freeminer Lua API](lua_api.md)

### Miner

Start at an open quarry with a defined footprint, maximum depth, and reachable work faces. Assign the miner a pick and a specific face to work. Dig approved stone and visible ores, collect the normal drops, and return them to the stockpile in small loads. Stone supplies builders. Ore goes to a processing job or storage according to the game's recipes.

When a construction step needs cobble, its build job now depends on an
authorized stone gather. That gather waits for a resident's pick-fetch task,
which waits for pick processing when the pick must be crafted. Mining supply
planning compares unlocked stock tools with the registered stone dig time and
fetches the fastest usable option; it raises wooden-pick recipe inputs only
when storage has no tool faster than the registered hand. This keeps workers
from repeatedly attempting a dig without the tool and carries construction
priority down the material chain.

Overburden work is admitted from a live resident's current position whenever a
resident is active, then assigned to the resident whose route was checked. The
village meeting point is only a fallback when no live resident can provide a
route origin; a cap reachable from the meeting but isolated from the workers
must not create a repeating travel failure.

Keep a walkable route out throughout the job. Before each dig, check the target node, protection, tool condition, room for drops, and a safe standing position. Close a face when it reaches its boundary, an unstable drop, water or lava, or a protected cell. Continue at another approved face if available. Use approved galleries with marked entrances and safe routes. Broader underground exploration and live tunnel safety remain acceptance work.

#### Current quarry and gallery pilot

The Default Game gather adapter now includes coal, iron, copper, tin, gold,
mese, and diamond ore when their normal drop is short in village storage. It
queues ore faces exposed to air inside an approved `stone` resource area,
including tunnel faces reachable from a safe adjacent standing cell. The face
cell, ore node, and worksite must all remain inside the same approved stone
area during survey, ranked-site commit, and final dig validation. Ordinary
stone excavation can use a top face or an already exposed horizontal face in a
cave or quarry wall. Side-face work requires the standing cell, headroom, stable
floor, and work and standing cells to remain inside the approved area at survey
and dig time; this does not excavate a new gallery. Before queueing and again
before digging, the work node must have a loaded, walkable support node without
damage or liquid hazards beneath it; falling-node, water, and lava supports are
rejected even if their node definition is walkable. The worker's separate
standing cell also needs clearance and safe footing. Workers use their actual dig capabilities,
and the registered node dig callback applies the game's normal drop rules. When an
automatic village has a stock shortage for steel, copper, tin, or gold ingots,
the material planner can send one registered Default Game lump and suitable
fuel through the configured furnace's journaled cooking job. It preserves the
existing exact inventory-state checks and returns residual fuel to storage.
The gather adapter also admits a stable `default:stone` or mapped-ore ceiling
cut directly above a clear standing cell, but only inside the approved area and
with stable footing and a loaded, safe roof. It repeats these checks at ranking
commit and immediately before the normal dig callback. Administrators can now
survey and start a straight two-node-high gallery with
`/village_gallery_mine <village> <stone_area> <floor_x> <floor_y> <floor_z>
<direction> <length> [stair_project]`, bounded to 64 columns. Supplying a
completed stair project ties the gallery entrance to that project's exact
lower landing and requires the entire stair run to remain walkable both ways.
The route survey checks at most
259 loaded node positions and examines at most 64 active workers, with no more
than 16 native path queries, before saving. Before saving the plan, the server
checks the complete loaded route: every planned face must be Default Game
stone or a mapped ore, every floor and roof cell must be stable, and the clear
entrance must be reachable by an active miner with a suitable pick. Admission
uses at most 16 worker path queries, or 18 when it also verifies a stair
project. During work it uses at most 52 path queries per planning pass and six
per gather commit to check the worker, face, entrance, and linked stair route.
The planner
then queues one lower or upper face at a time through the ordinary gather
reservation, native path, tool, protection, normal drop, and delivery flow. It
persists the current column and phase, and advances only after the tagged gather
job is gone and the target cell is observed empty. It pauses when material is
not needed or the live worksite is unsafe; inspect it with
`/village_gallery_mine_status <village>` and cancel an idle plan with
`/village_gallery_mine_cancel <village>`. Cancellation commits job removal before
stock and native lease release, uses the ordinary release API, and leaves both
the queued job and lease untouched if that save fails. A cancelled or blocked
gallery remains inside the explicitly approved quarry area and any delivered
stone stays in village stock.
Administrators can also
queue a line of up to eight timber roof braces with
`/village_gallery_support <village> <stone_area> <brace_x> <brace_y> <brace_z>
<anchor_direction> <path_direction> <count>`. Braces are spaced two nodes
apart along one of the four horizontal gallery directions and anchored to a
perpendicular wall. Each target must be air below a stable roof, with a stone
side anchor and a clear, supported walking lane beside the brace;
the brace, passage and supports must all remain inside the approved stone area
and village and pass both actor and public protection checks. The worker uses
the normal durable construction project and stock reservation path. The whole
line is one resumable project, and each placement rechecks its approved area
and live supports. When a stone area has an unmet cobble target but no suitable
surface gather site, the bounded automatic gallery pilot checks up to eight
surveyed stone faces, four stable directions, and a configured route length
(default eight columns, maximum 16, with shorter routes tried when needed). It starts only
when a loaded miner with a suitable pick has a native path to the entrance and
the entire route is loaded, supported, inside the approved area, and clear of
both actor and public protection. The plan is journaled with its start time;
automatic starts are separated by a per-village game-time cooldown (default six
hours). Disable this behavior with `fm_village_auto_galleries`; tune the
cooldown and maximum length with `fm_village_auto_gallery_cooldown` and
`fm_village_auto_gallery_length`. Automatic admission examines at most 64
active workers and performs at most 16 native path queries. The mining itself uses the same ordinary
gather reservations and rechecks as an administrator-started gallery. Before
queueing a dig and again at the gather commit, the worker and current face must
both retain paths in both directions to the gallery entrance; a linked stair
project must also retain its two-way surface route. If the route is lost, an
unprepared dig is removed and the plan pauses, while a prepared harvest stays
in the existing reconciliation journal. Automatic
exploration beyond a straight, fully surveyed route and live tunnel safety
validation remain open.

Gallery jobs require at least `fm_village_miner_min_light` (default 8, clamped
to 0–14) at both the exposed face and the miner's head position when the
planner admits a dig and again immediately before the normal dig callback.
Admission also checks body-height spawn samples and head-space light in each
already-open column back to the entrance and every landing on a linked
stairway. The body-height threshold is raised above the highest light value
accepted by any currently enabled native spawn rule requiring darkness or
having `max_light` below 8; `requires_dark` uses its effective maximum of 7.
This uses the actual spawn-rule light gate and sample position. Missing light
data fails closed. An unprepared queued dig is
cancelled if its work area becomes dark; a prepared harvest stays in the
existing reconciliation flow while relighting can proceed as a separate build
project. For a dark, supported gallery or stair cell,
the planner can queue a ceiling- or floor-mounted torch through a journaled
build project using village stock; the target, support, foundation, protection,
and stone-area checks run before admission and again during construction. It
queues one light at a time and resumes mining only after a fresh light check.
When a gallery needs a torch, it raises the village torch stock target to at
least one; the normal material planner can then make torches from coal and
sticks using registered recipes.
When the cancelled job has an active worker and
its current two-way path to the entrance still passes the gallery route
checks, the worker returns to the gallery entrance or the linked stairway's
upper landing before taking another job. A failed return remains idle and
retries the checked route every five seconds. Retreat state stores the
destination and validated route snapshot in the resident record, resumes after
activation, and clears only after the resident is actually near its destination
and arrival is saved. Invalid restored records are retained for repair instead
of dismissed. Restart and unload recovery
still need live validation. Prepared-harvest relighting and spawn-position
lighting suppression remain open pending live validation, including natural
spawn attempts in connected caves outside the sampled gallery and stair cells.

Administrators can queue a straight cobble stairway pilot with
`/village_gallery_stairs <village> <stone_area> <floor_x> <floor_y> <floor_z>
<direction> <steps>`, limited to eight steps. The survey requires loaded,
stable supports, two clear headroom nodes, an approved stone area, unlocked
stair stock, and a native path in both directions before construction. Each
stair is a journaled build step; the adapter rechecks the route, support,
clearance, protection, and return path before advancing. If a placement breaks
the return path, it commits that stair, closes the project, and queues no more
steps. The durable build repair pass also scans completed stairways and can
replace a missing step from the intact prefix while a two-way path to the
repair position remains. It keeps the route closed when support, clearance,
protection, or path checks fail. The command returns a project ID; pass it as
the optional final argument to `/village_gallery_mine` to bind the lower
gallery to this stairway. Mining then checks that both the current face and
worker still connect to the entrance and that the linked stairway remains open
in both directions before each dig. Check progress with
`/village_gallery_stairs_status <village>`. Turning landings, excavation of
the stair shaft, lighting, obstruction repair, and loaded-worker walk-back
acceptance remain open.

#### Planned underground work cycle

Take work from the village's stone and ore shortages. At the entrance, equip the miner with a suitable pick, lights, and stocked stair, support, or sealing material as required for the shift. Reserve enough light and material to finish the current section and get back. Work from the last verified landing, then return with the normal drops when the load is full, supplies run low, or the route is compromised. Keep rock excavation, stair placement, lighting, and repairs in the existing gather and build queues so another eligible worker can take over without losing the mine's progress or supplies. [Gallery excavation](../mods/freeminer/freeminer_villagers/fm_gallery_mining.lua), [Gallery supports](../mods/freeminer/freeminer_villagers/fm_gallery_support.lua)

The first native provisioning step of that cycle is now connected to straight
gallery admission. `native_village_plan_mine_shift` previews at most eight
loaded cuts with mapped stone or ore drops. It uses the actual wielded tool, personal item stacks,
unlocked entrance stock, registered dig parameters and wear, metadata-compatible
partial stacks, and real stack limits. At most eight tool sources and sixteen
explicit provision rows are considered. The next cut must be affordable; a
partial preview may stop at tool wear or cargo capacity without requiring an
entire multi-cut stock reservation. These are advisory budgets, not exclusive
reservations: ordinary fetch, delivery, placement and dig callbacks still own
costs and revalidate every step. The current already-lit gallery has no generic
future torch, stair, support or fuel bill to manufacture. Optional per-item
provision inputs support budgets without double-counting repeated ownership;
wiring a separate, authorized support/fuel bill through real production graphs
remains open. [Native shift budget](../src/server/fm_village_mining.h)

A native-approved dig is saved with `job.resident` set to the evaluated worker,
not a second unrecoverable ownership field. Existing release, missing-drop and
unavailable-worker recovery can therefore return untouched work to any eligible
miner; committed cargo and prepared harvests retain their ordinary ownership.
Busy, prepared, carrying or retreating residents are excluded before the bounded
route sample, so a capable miner outside the first sixteen busy workers is not
hidden. A supply-return or evacuation is honored independently of another
resident's successful work admission and is saved before the worker enters
retreat. Entry-side durability deficits use the ordinary mining-supply planner;
cargo deficits queue full personal-inventory delivery. Saved retreat state must
match before restoration and an actual approach to its destination is required
before acknowledging completion. A malformed record now holds the resident for
repair rather than being discarded. Mining shafts, fluid/collapse repair,
fully provisioned long shifts, specialized bill production, and connected-client
walk-back acceptance remain open.

#### Dig a way down that miners can walk back up

1. **Lay out the main route from the surface.** Use a marked entrance linked to a village path. Start with a straight stair run and short level landings, turning on a landing when terrain changes or the authorized area ends. Keep the route within surveyed bounds and choose the rise, width, overhead clearance, and turning space for the actual miner collision box and movement capabilities. Pilot a one-node rise per column on suitable terrain and require the native pathfinder to demonstrate the climb.
2. **Advance one supported section at a time.** Work from the lit, intact side. Check the prospective roof, walls, step support, and adjacent flow risk. Install any needed lining or bracing from stable ground before removing dependent material. Open the required headroom and the next step from a safe stance. Retain the old foothold until the next floor is sound. Seat and orient stair nodes on verified support, keep the old landing open, and light the new section from the safe side before using it as a work position.
3. **Prove the return path.** Before moving the work position down, check clearance and walkability in both directions between the new section and the previous landing, with a continuous route back to the entrance. Verify that a miner can carry a load upstairs under normal movement, including through turns, and can pass or wait at a landing when needed. A one-way drop or a route that depends on a jump the miner cannot reproduce closes the affected section. Keep the main stairs clear of stored goods, supports in the walking lane, unguarded openings, and prospecting rubble.

#### Make short prospecting holes and branches

- Start from a lit landing or approved gallery wall and choose a shallow horizontal or near-horizontal direction inside the authorized volume. Limit the number of probes per shift, their length and spacing, and their overlap with stairs, nearby branches, houses, or other mines. Leave solid ribs between probes. A probe that can be inspected from the gallery can be small. A branch a miner will enter needs full clearance, floor support, light, and a verified return route.
- Open one visible face at a time. Light the newly exposed face from the safe side and inspect it within normal sensing range and line of sight. If the light reaches ore that the village needs, follow exposed nodes within the branch's excavation budget. Count delivered ore when choosing where to prospect next. Use depth and previous finds as hints. The miner learns ore positions only from illuminated, exposed faces, as a player would. Permission, support, and fluid checks may inspect neighboring nodes for work safety without revealing ore locations to the decision logic.
- Finish when the budget is spent, the deposit ends, or the next face exposes a void, loose material, flow, protection, or unknown terrain. Save the last verified face and observed findings. Backfill or cap used-up holes that could admit liquid, create a fall, or leave a connected dark pocket. Keep promising branches marked at their junction, with safe approaches. Branches into natural caves require a separate survey from a lit, stable position.

#### Work lighting and shadow mobs

Ordinary miners have **no night vision**. Without adequate actual light, they can recognize that the current work area is dark and retreat along the last verified safe route. They cannot select an unseen ore face or do routine mining in darkness. Use the same placed torches or lamps available to players. A handheld light counts only if the game actually implements it for NPCs and exposes its light to the relevant checks. Reserve fixed lights for stairs, junctions, work faces, and the route home so they stay lit after a worker leaves.

Use the village lighting planner's world light measurements as a starting point. Check the work face for visibility and sample the walkable route and possible spawn positions separately, including floor cells at junctions, behind braces, beneath low ceilings, and in alcoves. Use nighttime or equivalent interior checks where daylight alters the reading. Decide lamp positions from measured coverage after lighting updates, since turns and wall geometry can block light. Use each enabled shadow or underground species' actual spawn rule and light sampling positions when verifying the mine. Keep those cells above the species' maximum accepted light where darkness is a spawn requirement. For species that can spawn in lit areas, use the normal closure, barrier, and defense policy. Lighting also leaves existing mobs free to approach from connected dark caves, so seal or gate unworked passages where authorized and clear active threats before reopening. [Village lighting implementation](../mods/freeminer/freeminer_villagers/fm_lighting.lua), [Underground mob habitats](fm_mob_species.md)

If a torch is lost to flooding, collapse, or a player edit, suspend mining beyond that point and queue relighting from the nearest safe position. Recheck the new light after placement, including the return route. If lights are unavailable, send the miner to resupply or take another job.

#### Recover from collapses, flooding, and blocked routes

Close the affected mine section immediately, suspend dependent digging and hauling, and move workers toward a verified exit or safe landing. If the main route is cut, workers should wait at a safe reachable position and report where they are. Repair from the known safe side, starting with the escape route. Save the closure and affected supports, lights and accesses so a restart or different miner cannot reopen it by accident. Use the existing village repair and protection rules for every edit. [Construction and repair in a changing world](#construction-and-repair-in-a-changing-world)

| Hazard | Mine repair response |
| --- | --- |
| Falling sand, loose gravel, collapsing dirt, or flowing soil | Stop digging and retreat immediately from unstable material. Close the section, survey the cavity and the source of movement, and work from solid ground. Stabilize the roof and sidewalls with approved lining or game-supported braces before clearing debris in small sections. If the game models support, verify its actual effect. For flowing soil, seal or reroute around the source before rebuilding the floor. Wait for falling and flow updates to settle before admitting miners. |
| Water seepage or a flooded passage | Retreat to dry higher ground. Isolate the inflow from the dry side with approved watertight material if the game supports that placement. Let the isolated area drain into an approved safe outlet or use a game-supported drainage job. Preserve nearby streams and protect lower workings from a diversion. If the source, outlet, or access is uncertain, close the branch and choose another route. |
| Lava, newly exposed hot cavity, or scalding flow | Retreat to the last safe landing and close the branch. A separate repair job may seal a dry, reachable opening with approved heat-resistant material when it can be placed from stable ground with a clear escape. Avoid directing water onto lava as a routine repair. Bypass or abandon the branch if containment, temperature safety, or footing cannot be verified. |
| Broken stairs, missing lamps, or blast damage | Inspect adjacent roof, floor supports, and fluid paths. Repair the underlying structure, then replace stairs, barriers, and lamps in order from the intact route. Preserve player modifications and pause repairs at protection conflicts. Check the complete exit route and spawn conditions before mining resumes. |

Use bounded loaded-node scans and the existing job reservations. Recheck support, flow, clearance, light, and connected escape paths after map changes and before any edit. Resume after a quiet interval and a fresh survey. Keep a section closed when an unresolved hazard would consume supplies through repeated repairs.

#### Underground acceptance scenarios

- With normal worker travel, cut and light a descending passage with a landing and a turn. A loaded miner walks back to the stockpile, and a second miner can resume after unloading or restarting. Remove a step during work and verify that the face closes until the exit is repaired.
- Place ore behind a wall and in an exposed dark pocket. Miners only select the exposed ore after lighting the face. Break a torch at a junction and verify retreat, relighting, and a fresh check for shadow-mob spawn eligibility. Verify that mobs already present still trigger the village defense response.
- Run separate falling-sand, flowing-dirt, water, and lava incidents. Verify evacuation, persistent closure, and safe repair or abandonment. Restart during stair or support repair and check that each material is charged once, protected cells remain intact, and no new shift starts before the route passes inspection.

### Lumberjack

Manage tree plots by trunk base or a tree ID assigned when the village plants the sapling. Reserve the whole tree so two workers cannot harvest it simultaneously. Start with small trees the worker can harvest from reachable positions. Use the game adapter to identify their logs and normal drops. Check all intended cuts for protection and keep harvesting inside the assigned plot to avoid taking wood from adjacent trees or structures.

Reserve a matching sapling from stock before starting. After each successful tree harvest, the lumberjack plants one sapling at the original trunk base or at a nearby approved spot if the original spot has become unsuitable. Use the game's normal sapling placement and growth rules so the tree grows over time. If the lumberjack is interrupted or placement fails, save the replanting task and retry it before cutting another tree in that plot. Rotate plots and pause new cuts when the wood reserve is full or only juvenile trees remain. Finish pending replanting even when the stockpile is full.

The Default Game adapter reserves one matching sapling per tree before the
first cut, journals each node's normal drops, and stores the reservation with
the next cut or replant successor. Reserved stockpile slots reject player
takes and remain locked after a mod reload; multiple trees can reserve distinct
saplings from one stack. A bounded work test blocks the trunk after the resident
picks up its sapling, reloads the mod from serialized village storage, then
removes the block and verifies the resident replants and clears the saved job.
Natural sapling growth still needs engine-level validation.

Field adapters may queue a mature plant registered through Farming's
`register_plant` API with `queue_registered_crop_harvest(village_id, area_id,
soil_pos, mature_node_name, planned)`. The adapter must reserve that plant's
seed in the area's stockpile. It validates the exact mature plant, positive
`soil` group, field boundary, and safe approach before consulting the stockpile.
The managed harvest journals the normal node
drops and queues a replant using Farming's seed-placement callback, so other
mods can supply their own crop definitions without changes to Default Game.
Field scans use the bounded `group:soil` selector, so eligible mature crops on
other mods' soil nodes are considered too.
Each queued wheat or registered-crop harvest keeps a persistent reservation for
one seed stack slot, passes that reservation to its replant successor, and
validates it again before harvesting. This permits bounded parallel harvests
without allowing two crops to depend on the same seed. The field scheduler caps
queued managed harvests at four and at the village resident count; planting,
seed-fetch, soil-preparation, and pending-replant jobs still pause new harvest
admission.
The field survey counts growing stages, planted seeds, and matching pending
crop seed-fetch jobs for every valid
`farming.registered_plants` entry, while only admitting mature crops selected
by current harvest demand. The village crop report therefore includes
in-progress modded Farming crops without queuing an unneeded harvest.
The field harvest planner also discovers registered mature crops whose harvest
item has an outstanding village stock target and whose seed is available. It
orders candidates by unmet share of the target, with item name as a stable
tie-breaker, and still checks the exact crop node before queuing work. Automatic
planting now uses the same shortage ordering, fetches one matching seed from the
stockpile, and commits planting through Farming's registered callback with a
saved intent. It requires a loaded field soil with group value at least three,
clear protected access, and suitable registered light and climate. The seed
callback accepts registered seed items, including modded Farming crops.
The planting planner can keep up to four crop planting or seed-fetch jobs queued
per village, capped by resident count. Each resident receives at most one such
job, seed fetches reserve stock through the normal leased inventory flow, and
the planner reloads village state before each insertion. It continues to pause
while wheat work, harvest, replant, or soil-preparation jobs are pending.
Interrupted prepared or committed jobs can be inspected and reconciled with
`/village_crop_plant <village> <job_id> <status|retry|accept|ack>`.
The field planner can prepare matching unworked soil through Farming's hoe
callback when its soil definition supplies dry/wet nodes, water is nearby, and
the crop's registered climate and light requirements are met. It waits for the
normal Farming soil transition before planting. Other games can register a
bounded crop-soil adapter with explicit base/dry/wet nodes, optional irrigation
validation, and a hoe callback. The selected adapter ID and expected soil
transition are saved in the prepared job; reload rejects an unavailable or
changed adapter and uses the existing journal reconciliation path. The adapter
callback receives the equipped hoe, worker, pointed node, and village actor; it
must apply the soil change and return the resulting tool stack. Registered
Farming crops and their fertility and climate checks still govern planting.
Register it with:

```lua
freeminer_villagers.register_crop_soil_adapter("mod:soil", {
	soils = {
		["mod:soil"] = {
			base = "mod:soil",
			dry = "mod:soil_dry",
			wet = "mod:soil_wet",
		},
	},
	prepare = function(hoe, worker, pointed, actor)
		-- Apply the soil transition and return the resulting hoe stack.
	end,
	-- Optional; otherwise nearby water is required.
	is_irrigated = function(pos, soil_name) return true end,
})
```
Multi-cycle engine validation and live field behavior remain open. Soil preparation, crop
planting, and managed replanting check both
the area's configured protection actor and public protection on the soil and
crop cells at admission and again immediately before invoking Farming's
mutation callback. Soil preparation journals the starting hoe stack before the
callback, saves the callback's returned stack in the prepared record, then
updates the resident and commits the job. A retry after the terrain changed
reconciles the saved result without tilling the same cell twice.

If travel or work fails before a planting job reaches its durable prepared
phase, its worker may return the exact one-unit seed to the stockpile. Return
requires the saved soil state to match and the crop cell to remain air. The
resident-bound return intent and delivery target are saved before deposit;
the return intent is bound to a delivery job using the same protection actor,
and job claiming honors that binding. After a verified deposit, the abandoned
planting job is removed so the field planner can survey and queue it again.
Saved return intents from before delivery-link fields were added are migrated
to the matching actor's delivery job before a lease is granted; transfer replay
also repairs the link using the transfer's delivery job ID.
Prepared or committed planting remains out of ordinary cargo and delivery work.
When a lease expires after its seed disappears, recovery checks the crop cell:
an exact planted crop is committed, while an unchanged planting cell releases
the stale assignment and returns the job to its seed-fetch path. Changed or
ambiguous field state remains on the explicit reconciliation path.

## Food production

Start with a small irrigated wheat field for Default Game and a food adapter for harvesting, replanting, processing, and restocking. Use the existing farming mod for growth and let the farmer maintain the field by tending mature crops and replacing missing plants. Wheat becomes flour and then bread through the game's recipes. Reserve seed before taking any harvest for food. Give households a daily food budget and count available meals in the village inventory, so the settlement can measure whether finished fields support more residents. [Default Game farming definitions](../games/default/mods/farming/init.lua)

The current automatic Default Game field reserves a bounded strip beside its
water source. When the wet starter soil is no longer plantable, a farmer with a
stocked Farming hoe prepares eligible natural soil through the normal Farming
hoe callback. Only loaded, unprotected soil with clear crop space and water
within three nodes is eligible. Farming's own soil ABM supplies moisture and
growth; the village planner plants only after it observes wet soil. With
weather enabled, wheat planting and soil preparation also respect the registered
crop's heat, humidity, and light limits. The planner watches the existing
minute-by-minute food reserve separately from the healthy-housing checks.
Stockpile-start villages now recheck registered field soil for nearby water;
when an existing field has no irrigated soil, the bootstrap planner can build a
cistern beside that field instead of treating the field record as proof that
food production is viable.
Three consecutive reliable checks below one day of meals can authorize one
additional irrigated field, with a 1800-game-second cooldown and at most two
additional fields per stockpile-start village. A failed survey advances a
saved cursor through up to 448 neighboring candidates: four directions, 16
distances and seven elevations from three nodes below to three above the
source field. Each reserve check examines at most 16 candidates, so an
unsuitable near site does not cause the same patches to be surveyed forever.
New patches are at most 2 by 2 so a nearby water source can irrigate the entire
patch. It avoids all registered resource areas and building footprints, and
checks every cell for approved natural soil, water within the Default Game
range, registered crop suitability, public and configured protection, a safe
standing position and a native path from the source field. Clearable natural
grass and flowers over suitable soil are admitted; a bounded planner queues a
protected, game-callback harvest before planting can use those cells. The new
field reservation, stable expansion ID and parent, search cursor, and shortage
cooldown now save in one village record; failed reserve writes do not authorize
a second field. Registered soil variants with a positive `soil` group
remain eligible for the normal Farming hoe or direct wet-soil planting adapters.
Stable field IDs persist in the resource and expansion records. A policy fixture checks healthy
food and pending-transfer rejection, bounds, protection, water and route gates;
a worker fixture admits a wet extension and plants it through actual seed
pickup and the ordinary Farming callback. Registered Farming crops beyond
wheat enter the planner when their harvest item is below its stock target. It
orders crop choices by unmet stock fraction and adjusts that order using crop
counts accumulated over a complete bounded field survey, so planting choices
respond to the field's current mix rather than restarting with the same crop
for each survey slice. It checks registered heat, humidity and light limits,
Farming fertility groups, field soil and protection, then reserves a seed and
queues planting or soil preparation.
Fertility is checked again before tilling, matching Farming's own sprout gate
so seeds are not planted into wet but incompatible soil. Mature registered
crops are harvested through their normal Farming callbacks when their harvest
item is needed. Larger farm networks, balance over multiple crop growth cycles,
and live engine validation remain open. The Default Game gather adapter accepts
explicitly approved `wild_food` areas and harvests apples, ripe blueberry
bushes, brown mushrooms, and opted-in edible nodes when food is short. Forage
keeps stock targets just above the current residents plus one recruit threshold,
matching the growth planner's strict healthy-reserve check. Its persistent
16-tile scan covers the bounded village footprint and advances every 15 seconds,
so food outside the immediate meeting area can enter the supply chain after a
restart as well.
It uses each node's registered dig callback, keeps the normal dropped item and
harvest journal, and leaves apple marks, blueberry bush regrowth, and mushroom
spread to the game. It does not cut surrounding trees, unripe bushes, or the
inedible red mushroom. Other mods can opt a node into the same bounded adapter
with the `fm_villager_wild_food` node group when its normal dig callback yields
one registered item in the villager food groups. Automatic site discovery uses
the same bounded opt-in list. The node must also be inside
an explicitly approved `wild_food` resource area; arbitrary vegetation is not
harvested. Multi-item and random-drop nodes require an explicit adapter and are
not inferred from a possible drop list. Live engine validation remains open.

Size fields from food consumption, stored supplies, and observed crop growth. Pick suitable crops from the game adapter using biome, elevation, current temperature and humidity, local light, and water availability. Use weather to guide crop choice and work schedules while the farming mod controls actual growth. Expand or irrigate when the food reserve repeatedly runs low. If the village lacks viable farmland, use approved gathered food or accept player supplies and pause recruitment. Require consecutive healthy food checks before opening more house plots.

Managed residents have native hunger enabled with starvation damage disabled. While a
resident is active, the household meal routine checks hunger and consumes one
unlocked stockpile item accepted by the villager's native diet when hunger reaches
70 or lower; a successful meal adds the species-defined food hunger amount
(currently 25) and is counted in the village's
consumed-meal total. The native villager diet explicitly accepts bread, apples,
berries, mushrooms, cooked meat, ambient meals, and items using the generic
food group. Bread remains the measured production target, while the reserve
counts registered items carrying the diet's prepared-food groups, including
the Freeminer ambient meal group, as one meal per item. Raw wheat and flour are
not counted. Reserve checks exclude
resident transfers, processing inputs and
outputs, and other pending stockpile job locks so committed items cannot also
justify recruitment or expansion. Inactive residents pause consumption until
they are active again.
Starvation damage remains disabled.

Household meals use the resident transfer journal. The prepared intent records
the stockpile slot before and after, resident GUID, hunger before and expected
after, and meal time before either stock or hunger changes. Recovery finalizes
when both the exact stockpile result and the same resident's hunger match, even
if the persisted phase still says `prepared`. If exactly the recorded stock
deduction is present while the same resident still has the recorded old hunger,
recovery rechecks the item and diet, then completes the feed once. It aborts
when neither side changed. Other mixed or unavailable state stays journaled
and its stock slot remains locked for operator reconciliation, so the system
does not guess across independent map and village-storage saves.
The daily meal count is itself journaled before acknowledging the transfer to
avoid incrementing it twice after a restart. Crash injection and live reload
validation across mapblock and mod-storage persistence remain open.

The wheat-harvest adapter now rejects a soil coordinate that is unsafe or outside
its named field before checking seed reserves or allocating a job. This preserves
bounded resource ownership even for direct mod-API calls. It does not change
crop maturity, wet-soil requirements, ordinary Farming drops, protection,
standing access, drop recovery, or the existing delivery and food-processing
pipeline. A focused test covers nil, out-of-range and out-of-field coordinates
without allocating work, then admits a valid mature crop through the ordinary
gather/managed-wheat record.

## Houses and village expansion

Use small, versioned house and extension templates with a material list, required clearance, bed and door positions, build order, and sockets for additional rooms or paths. Freeminer's schematic format can supply the building design. Turn each admitted design into explicit worker tasks so villagers use stored materials and construction appears in the world as they work. [Freeminer schematic API](lua_api.md)

1. Survey a few loaded plots next to an existing path. Check slope, flood exposure, foundation support, approach routes, and the full footprint against claims, existing buildings, and important farmland. Choose a plot the village can service.
2. Reserve the plot, access route, and materials for the first phase. Grade the site and connect it to the road network before building the foundation, walls, roof, doors, and beds. At each step, verify the expected node, protection, access and stock before editing the world. Deduct placed materials after success and record that step as complete. Flag conflicts for the planner to revisit.
3. Expand an existing house when an extension socket has enough room. Use separate phases for an occupied house so the entrance and beds stay usable. Mark new beds available after checking that the shelter is complete and reachable. Prefer repairs over adding beds when existing homes become unusable.
4. Extend the settlement along its paths from existing plots. Leave space for fields, woodlots and watch posts. Authorize a new sector only when the village has food and seed reserves, available workers, materials, and safe terrain. When the current population reaches its cap or has one resident slot left, a successful sector admission grows saved capacity to account for four base residents plus four per admitted sector, up to 31 sectors (128 residents). After surveying the original neighboring plots, bounded candidate rings continue outward to 246 nodes from the meeting point while keeping each new sector within road-link reach of an existing road. Existing sectors count toward the capacity when an older village next expands. Limit active construction projects to keep workers focused.
5. Recruit a new resident when a usable bed and food reserve remain available for a configured period. Count unloaded residents against beds and food capacity. Follow the [recruitment and household growth plan](#recruit-first-then-support-households).

**Current recruitment behavior:** the planner records one healthy food check per minute and requires three consecutive checks with a reliable unlocked reserve of registered prepared foods greater than three meals per resident plus one recruit. At recruitment time it rechecks for at least that reserve, a usable vacant bed, and room under the saved population cap. At most one recruitment can occur per ten minutes. Automatic villages save the public end of their starter road as the arrival entrance; the new resident spawns at a safe standing point beside it. Resident records count toward food and population limits while unloaded. If the engine explicitly rejects insertion, the resident remains registered and one pending spawn is retried per planner pass, without assigning another bed or resident ID. Multi-village contention and interrupted persistent writes still need validation.

New residents fill role shortages as the settlement grows: at least one farmer,
lumberjack, and guard are retained, with farmer staffing scaling at one per six
residents and lumberjack and guard staffing at one per eight. Remaining hires
become gatherers, while ordinary job eligibility still lets any qualified
resident help with urgent work. The native role selector now ranks current
queued role demand before those quotas, including active guard demand and a
food-shortage farmer request. Demand and staffing deficit rank first; ties
favor the role with fewer queued jobs, then fewer current workers and stable
input order. Once no demand or quota
remains, the preference is gatherer. Older engines retain the former quota-only
fallback; recruitment, bed and cooldown commits remain Lua-owned.

Recruitment now writes the resident record, bed assignment, resident sequence,
and cooldown in one village-record save, then reads the record back and checks
the exact assignment before attempting the spawn. A failed or unverified write
does not spawn an uncommitted resident or reserve a bed in a separate write.
When multiple beds are vacant, recruitment checks their IDs in sorted order so
the same saved village state selects the same bed.

Older valid village records without saved food tracking remain readable; their
healthy food-check count starts at zero, so they must collect three fresh reserve
observations before recruitment.

A village can begin with a meeting point, two homes, a field, and a stockpile. Its first expansion should be one extra room or a small house. That demonstrates the full loop from resource shortage through construction to a new resident.

Automatic villages now place only a stockpile and begin with residents without beds.
The housing planner surveys starter-house plots for those residents without the
food-surplus and population-cap gates used for expansion, and assigns completed
usable beds to existing homeless residents before recruiting newcomers. The
planner admits this starter shelter before bootstrap paths and can run it beside
one utility project, so a furnace or cistern cannot indefinitely hold homeless
residents without consuming every construction slot. It avoids queuing another
starter house while one is already active. Survey and construction can still
wait for clear, protected-safe terrain and available materials. Startup supplies
materials for three houses and food, and can adopt
nearby wood and stone areas. Workers can build a stocked furnace and the
planner can designate a field on natural soil near water. A cistern template
uses a water-source item from the initial stock when no field has been found.
When a surveyed irrigated soil cell has only a safe, replaceable plant above
it, field planning records that exact cell and queues a protected clearance
job before registering the field. The plan survives reloads and retries if
the worker or save is interrupted; trees, blocks, and protected cover are not
removed as field preparation.
Starter-plot clearance now resumes if storage loses the clearance record after
its temporary resource area is removed. It finds or creates the exact starter
project before clearing the plan, and retries cleanup if that final save fails,
so interrupted recovery cannot silently abandon the first house or duplicate
its project. Automatic site intents are verified in mod storage before terrain
changes, and completion markers are verified before resident spawning proceeds;
failed bed assignments and starter material-choice saves stop setup for retry.
Residents can clear replaceable flora from a surveyed house footprint and
build a short gravel approach and two lights. Site search accepts any loaded,
solid, non-hazardous floor instead of requiring a grass node, while retaining
the footprint, protection, occupancy and spacing checks. Forced placement now
probes from five nodes outward and samples each ring at no more than six-node
spacing through the 44-node limit, checking nearby clear sites before distant
ones. It also checks lower loaded floors at the same x/z when a higher ledge
or canopy fails the full footprint check. A local engine fixture
with normal worker walking completed the furnace, cistern, path and lights,
cleared the planned flora, and began a house. An accelerated fixture completed
the wheat-to-bread cycle without orphaned harvest drops. A separate accelerated-
travel fixture built all three starter houses and assigned a bed to each
homeless resident. A restart fixture now saves a journaled cook job with flour
and fuel in the furnace, resumes the same world, and completes both the saved
loaf and the following wheat-to-bread cycle with matching fuel accounting. The
fixture uses accelerated worker travel; it does not validate varied natural
terrain, unaccelerated food-cycle timing, or full housing construction with
natural worker travel.

### House templates and attached rooms

The bounded expansion pass now has a roofed 4x4 one-bed house template with a
two-node doorway and a placeable wooden door when Default Game's doors mod is
available. Door placement uses the registered door item callback with the
village protection identity and a deterministic orientation. Construction and
repair verify both the lower door node and upper hidden node; an interrupted
one-half placement is cleared and retried only when both cells remain loaded,
inside the village, and unprotected. The door is included in the reserved
material bill and can be crafted from six registered planks. The house places a
deterministic bed orientation into the inner 2x2 floor and verifies the complete
bed pair before making the bed available. Quarter-turn house placements now
rotate horizontal facedir nodes along with their cells, and template inspection
and repair checks use the rotated direction. When `stairs:stair_cobble` is
registered, newly planned houses select a separate `_stairs` template with one
oriented entrance stair beyond the door; the original template IDs and step
sequences remain available so saved projects can resume. The stock target
requests one stair and the production planner can craft it from six cobble.
Worlds without that stair keep the level entrance. The planner waits for
food/population authorization and the full material bill before reserving a
site. Pending road-ready house plots survive a failed project start, and stale
plot reservations and survey-cursor advances roll back when their village-record
save fails. Bounded shallow grading and road-link stairs are partially
implemented. Longer or graded house approaches, richer interiors, and
live-world construction validation remain open.

`native_village_compile_layout` now performs bounded advisory geometry for
registered houses: each origin keeps its surveyed shift while the same local
steps, floor and outside entrance rotate through the zero, quarter, half and
three-quarter turns. At most 64 local steps, 24 shifted origins and four unique
turns are accepted; floor offsets are deduplicated after rotation. No steps are
mirrored, removed or reordered. Starter and expansion surveys compare each
turn's real bounds against village and resource-area limits, then use the
rotated floor for native or legacy grading. Candidates retain all alternatives
ordered by edit count, grade displacement and stable rotation order, so a failed
real site or route check can try another turn at the same origin before moving
to the next offset. The worst case remains the bounded 24-origin/four-turn
survey; old engines retain rotation zero only.

Grading plans, road reservations and final house projects pin the chosen house
rotation. Existing build transforms still handle node orientation, support and
work positions. Road planning uses the rotated house entrance while retaining
an independent road-project rotation, so a zero-degree road cannot overwrite a
pending 90-degree house. Ordinary and clearance-to-road handoffs preserve that
distinction. Clearance itself remains the existing rotation-zero pilot;
mirroring, shrink-to-fit templates, multi-structure decomposition, active-plan
layout/material redesign and a live rotated-house worker run remain open.
[Native layout compiler](../src/server/fm_village_layout.h)

`native_village_compile_layout_variants` extends that geometry to at most two
registered variants, preserving origin, variant and supplied-turn order and a
shared 96-candidate ceiling. The current house family pairs the normal stair
house with its existing, unsuffixed level template: a smaller functional
footprint without deleting or mirroring cells in a committed project. Both
legacy IDs and material policies remain registered. Starter and expansion
surveys deduplicate the functional level-first choices; each alternative is
resolved and graded independently against the same stock snapshot. Site checks,
support-dependent stair failure, or an irrelevant stair bill can therefore
select the compact alternative instead of blocking all housing.

The chosen variant's resolved bill, not the requested stair bill, budgets fill
material. Exact template, rotation and palette identifiers persist through
grading, road links, reservations and frozen projects; sector targets accept
only the bounded registered family. Starter admission recognizes long names
through the bounded concrete prefix, while saved `base_template` drives
material and room-extension recovery instead of numeric SHA suffix matching.
Family members share the documented entrance function and functional bed/door;
arbitrary cells, reflection, generic shrink-to-fit, active-project redesign and
other entrances require separate metadata and remain open.

The house's plank material now follows the registered woodlot tree species.
The material planner crafts the matching planks from gathered logs while the
stock target is short, before a construction project exists; that avoids a
whole-template reservation deadlock. Automatic expansion admits a matching
woodlot only when a safe stockpile approach has a bounded native ground path to
a safe tree-cutting position; it checks at most 16 candidate routes. If no
reachable matching woodlot is found at setup, or every approved woodlot has
completed an empty scan while timber is short, the lumber planner retries a
bounded matching-tree survey. Each newly admitted plot receives a unique ID,
stays inside the village, and has a safe reachable cutting position. With an unreserved matching sapling, harvests
use the managed replant cycle. Without one, a top-down ordinary gather can
salvage required logs from the approved wood area; normal node drops and
delivery still apply. Until a candidate is admitted, the starter wood fallback
remains in use.
Candidates rejected by the tree-clearance checks never reach the native path
API: their missing standing position remains `nil` rather than becoming Lua's
boolean `false` through a short-circuit expression.

Occupied starter houses at all four quarter-turn rotations can now extend
through their local east-wall socket into an attached roofed 4x4 one-bed room
using the house's matching planks. The extension, doorway cuts, source-bed
lookup, and construction project share the house rotation.
The planner first validates the entire extension site and material bill. It
then saves the extension intent and doorway area together. Each gather job
stores its extension ID in the same write as its queue record, and doorway
progress advances only after its save succeeds. Completion records the opening,
clears the intent, and releases the area in one village write. It harvests the
cells through ordinary journaled jobs, waits for their exact drops to be delivered, and starts the
16-plank, 36-cobble, one-bed construction project. The source house records
those cells as approved openings so subsequent repair passes do not rebuild
the doorway. Its west entrance and occupied bed remain untouched. House and
room repairs retain urgent shelter priority. The in-memory worker fixture
checks preflight and commit-time protection, a reload after the first doorway
harvest, exact material accounting, both usable beds, and preservation of the
doorway during repair planning. It also checks the doorway socket and extension
floor, wall, and roof alignment for all four quarter-turns. Graded attached
extensions, other sockets, a full rotated-house worker run, and ordinary-client
construction validation remain open.

### Neighboring sectors

[Village sector authorization](../mods/freeminer/freeminer_villagers/fm_sectors.lua)
permits a trusted controller to admit up to 31 17-by-17 growth sectors.
`authorize_sector(village_id, sector_id, anchor, actor)` requires the stored setup
actor, an anchor within 256 nodes of the meeting point, an available worker,
population capacity, a recent healthy food reserve above three meals for each
resident after expansion, unlocked seeds, the entire next house bill, and the
surveyed road approach's material. The durable sector record contains its stable
ID, anchor, bounds, source road, and initial corridor. These optional fields are
additive to the existing village record, so older records remain valid.

Admission checks the default or explicit starter land, current projects,
resources and sectors, then at most 16 other village records. Another village's
configured boundary is authoritative. Nine small vertical terrain probes must
find loaded, non-liquid supports with air above, owner and public protection
clearance, and the shared drainage inspection. A public entrance or reachable
stockpile must have a ground route to a safe entrance candidate, and the normal
road-link survey must validate a corridor under the proposed sector's bounds.
This is a bounded feasibility check, not a claim that every node is already a
certified house plot. The ordinary plot, construction, inventory, protection,
and delivery checks still govern every subsequent world operation.
The configured starter boundary remains authorized, while each admitted sector
and explicitly registered resource area extends the village's usable footprint
for those checks. Sector admission temporarily checks a bounded approach
neighborhood, then records only the surveyed road cells as durable corridor
permission. A second village's configured boundary remains a blocker.

Sector anchors are stable extra house offsets in the existing two-candidate
plot survey; starters remain first. Road construction uses the existing
journaled house-link pipeline, now with an optional sector ID that verifies the
exact intended origin. After the ordinary road and native-route verification,
only the saved house at that origin is admitted or recovered, bounded by the
usual project and resource-area capacity. An already connected plot can use the
ordinary path check instead of building an unnecessary road link. A focused
policy suite covers actor, food, seed, material-lock, population, worker,
loaded/protected terrain, path, sector-limit, and neighbor-boundary rejections.
A worker fixture constructs the sector road and complete house, checks its bed
after reload, and proves that a second village's boundary blocks a different
candidate.

Automatic neighboring-sector search now checks up to four deterministic loaded
candidates per village-planner pass when `fm_village_auto_sectors` is enabled
(default true), after the household, worker, food, seed, and next-house
prerequisites are ready. This replaces a one-plot pass that could take several
minutes to reach a suitable sector. Its scan cursor persists, and every
candidate still passes the same admission checks for reserve, stock, protection,
terrain, route, sector limit, and neighboring villages. If a safe candidate
only lacks road supplies, its cursor stays on that route while the exact road
material target is gathered; farther, more expensive routes cannot inflate the
request. Once residents are
housed and the population is one slot from its cap, supply targets for the next
house can start while food reserves recover; sector admission and recruitment
still require the healthy reserve. Sector admission pauses while a house plot
or construction project is active and while a usable vacant bed can already
house a resident under the current population cap. When the village is
at capacity, an unused bed cannot block the next sector. Once a sector is
admitted, housing surveys and starts its reserved house plots before attaching
another room to the central house; after one bounded pass over those plots, the
existing central room and plot options remain fallbacks. The new capacity is
serviced by the normal bounded road and house planners. Saved
capacity grows by four residents per admitted sector, up to 128 residents.
Automatic expansion surveys deterministic candidate rings within 246 nodes of
the meeting point; arbitrary road networks and live multi-village behavior
still need validation.

### Flexible building materials and terrain fallback

[Flexible construction](fm_village_building.md) lets a registered building
policy replace ordinary cube materials by exact item or positive item group.
The default starter houses and attached rooms accept masonry and wood-group
alternatives. The allocator prefers one material per role but can mix available
materials when stock is fragmented. Only safe placeable regular cubes are
discovered; doors, beds, torches and other functional steps remain exact.
Project admission freezes and saves every selected item and expected node, so
reservations, repairs and reloads never substitute a different block later.
Concrete definitions have restart-stable content-based identities. See [material policy and template identity](fm_village_building.md#stable-concrete-identities) for the hash format, compatibility and frozen-layout contract. General active-project substitution and layout changes remain future work.

The native bounded pad planner evaluates loaded natural terrain for alternate
origins and foundation levels. Current village surveys allow one cut per
column, fills up to three nodes, at most 16 edits, a four-node grade shift, and
up to 24 deterministic local origins. This is not unlimited earthworks: bare
unknown or liquid-adjacent cells stop a proposal, and Lua rechecks village and
public protection, actual nodes, support and worker approaches. Successful
proposals retain the normal cut, gather, delivery, fill and build journals.

House road links can also resolve regular-cube stone/gravel alternatives when
normal gravel or oriented stair stock is insufficient. The saved pending house
record contains the expected node and param2 of every road cell, including
mixed surfaces, and checks them before admitting the house and registering road
maintenance. Existing supplied gravel and oriented stairs keep their original
priority and saved-project layouts.

### Grading building plots

Extend the existing plot survey and staged building jobs with a cut-and-fill plan. Sample a few loaded sites near existing roads and compare candidate foundation heights against the terrain, the door height, and the approach route. Prefer a mostly level site with few edits. On a hillside, use small terraces or separate pads joined by stairs so each house gets a level foundation without leveling the whole hill. [Village plot survey](../mods/freeminer/freeminer_villagers/fm_plots.lua), [Building jobs](../mods/freeminer/freeminer_villagers/fm_build.lua)

The current planner checks the house floor footprint and can journal at most eight terrain edits. It cuts at most one node per floor cell and fills holes up to two nodes deep; every fill cell is a separate stock-backed build job. House plots with clearable obstructions are routed through resumable clearance, then return to the exact reserved plot for grading, route, policy, and construction checks. Cuts are limited to selected natural dirt, stone, sand, and gravel nodes and use the normal harvest/drop delivery path. Each saved grade plan chooses one stocked, safe fill material (dirt, stone, or cobble) before grading starts and keeps that template across reloads; candidate selection counts expected cut drops that will be delivered to stock, while the ordinary build reservation still accounts for the exact item before filling. A grade plan must save before its reservation or any work starts; resumed plans restore and verify the exact bounded resource area before queueing another cut or fill. The plan retains its area until cut drops are delivered. It rejects protected, unloaded, occupied, unsupported, or out-of-village sites. The first expansion offset places the west-facing house entrance directly beside the east end of the automatic village's starter road. Before starting construction, the planner checks a bounded sample of safe standing positions in registered village road areas for a ground path to the house entrance. If a graded site has no safe route, the planner releases its grading reservation and can survey another plot on a later pass. For an ungraded unreachable candidate, it can start a bounded road link over existing natural support, rising or dropping at most one node per cell and eight nodes overall. It uses oriented cobble stairs on eligible straight slopes when those are registered and stocked; otherwise it builds gravel. The saved house plot resumes only after workers finish the link and the server confirms the placed nodes and ground path. These links survey at most 128 registered road cells, examine at most 32 alignments, and are limited to 16 nodes. The same survey serves fields and quarries, and supports three-turn switchbacks. It does not cross water. A server operator can explicitly register up to 256 individual road surfaces with their expected node and orientation. The planner scans 16 declarations per village pass and can queue one stockpile-backed repair project for a missing or buildable-to cell, while protected, obstructed, or solid replacement nodes are left unchanged. A declaration and its road-area bounds cannot change while its repair project is active. The surface verifier also checks at most four completed journaled projects per village planner cycle, rotating through them so older project roads are eventually covered.
Grading-cut metadata is now written atomically with its gather job, and cut,
fill, and phase progress advances only after their journal update saves.
The grading reservation remains active until the successor house project or
road continuation is durably admitted. If clearing the completed grade plan
fails after admission, the committed successor remains resumable and the live
record does not restore a stale grade plan. The grading area is released only
after the plan clear saves; a failed area release is retried separately.

Starting a road link now saves its build project and the exact pending house continuation in one village-record write. If the builder job cannot be queued at that moment, the next plot-planning pass retries the saved project instead of leaving an unresumable road or losing the house reservation.
After completion, the planner verifies the saved project identity before marking
the road ready, then requires a successful village save and reload confirmation
of that same readiness marker before starting the house.
The plot inspector now also considers the intended doorway grade, so an
intermediate level requiring both a cut and a fill can be selected when it
uses fewer edits. Floor cells are sorted by coordinates and equal-cost grade
candidates prefer the doorway level, then the lower stable grade. Each `keep`, `cut` and `fill` check validates its relevant
loaded, unprotected, non-falling support and all eight horizontal neighbors
for water or lava. Those checks run during candidate inspection, before phase admission,
and again before a managed cut or fill placement. A bounded worker fixture
completes the raised cut, physical drop delivery, reload, lowered fill and
final floor, while newly introduced liquid blocks both a queued cut and a
queued fill until it is removed. Broader terrain selection, watershed-scale
drainage analysis, bypassing stockpile for cut-to-fill transfers, and ordinary-client interruption
validation remain open.

- Cut approved dirt, stone, and other natural nodes above the planned grade using the worker's ordinary harvesting path. Carry usable drops to nearby fill jobs or the village stockpile. Fill shallow depressions from stable support upward with real dirt, stone, or other suitable stock. Use materials the game recognizes as safe for foundations and paths.
- Bound the size of each project, the cut and fill depth, and the edits per worker visit. Survey the whole footprint for protection, player builds, crops, utilities, and natural drainage. If a plot needs a deep cut, crosses a stream, or puts a neighboring building at risk, choose a different site or require a separate approved project.
- Work in small sections so the builder keeps a usable route in and out. Record expected nodes and completed edits so an interrupted job can resume. Recheck protection, access, and support before each edit. Verify the finished pad and doorway before starting construction.

### Construction and repair in a changing world

The current pilots grade shallow plots and repair template parts, approved road surfaces, and lighting. Extend those jobs with a shared workflow for unstable ground, weather, and damage. For new works and repairs, survey first, then prepare and verify the ground before building. Verify the finished work before reopening it and schedule maintenance afterward. A sound foundation can pass preparation by inspection alone. A foundation that changes during work sends the project back to survey. [Current grading checks](../mods/freeminer/freeminer_villagers/fm_grade_safety.lua), [Current build and repair jobs](../mods/freeminer/freeminer_villagers/fm_build.lua)

#### Survey and prepare the ground

1. **Survey the work area and its surroundings.** Record the footprint or road corridor, foundation supports, roof clearance, door landings, worker access and escape routes, uphill inflows, and a downhill drainage outlet. Check a bounded apron outside the footprint for voids, loose slopes, falling nodes, and flowing material. Read loaded nodes and use the game's node definitions and terrain rules. Dirt that can flow or change into a flowing state is unsuitable as load-bearing fill. Apply the same rule to sand, gravel, or snow where the game configuration makes them unstable. Treat unloaded cells as unknown and defer work that depends on them.
2. **Choose the smallest safe change.** Prefer a naturally stable pad beside an existing road. Set house floor and threshold heights above nearby low spots, align the landing with the road, and choose a shallow terrace where needed. For roads, choose a walkable grade, supported stairs, or a switchback. Draw runoff away from thresholds, retaining walls, roads and neighboring plots toward an approved outlet. Choose a different site if a safe design would require deep cuts, stream diversions, or work outside village authority.
3. **Reserve a buildable section.** Store the site design, expected terrain and dependencies, authorized work cells, and material estimate. Reserve the next phase's materials and coordinate access with neighboring projects. Keep stockpile and shelter routes open by working on one section at a time or agreeing a safe detour before closing a road. Put stock and staging areas on stable ground away from runoff and the work face.
4. **Stabilize first, then grade.** Where needed, install approved uphill drainage and edge support before opening cuts. Remove approved loose material in small sections without undercutting a slope or occupied building. Recover usable drops through normal worker deliveries. Fill from verified support upward with stocked, game-approved stable material. Plan retaining edges and drainage as explicit build steps for larger terraces. Leave flowing sediments and standing water to settle, or correct their source through an authorized job before continuing. Require a settled site and continuous support under each fill.
5. **Verify the prepared surface.** Recheck the foundation and apron after normal liquid, falling-node, and weather updates have had time to run. Require a configurable quiet interval for terrain-sensitive sites and a fresh matching survey immediately before construction. Confirm clearance, footing, a reachable worker position, an exit, and drainage. Persist the verified phase before admitting the structural job. A change to a critical support, outlet, access route or claim invalidates that phase and blocks dependent placements.

#### Build, verify, and hand over

- **Houses and extensions.** Place foundation and floor supports first, then load-bearing parts, walls, roof, stairs and door assemblies. Finish lighting and beds once the enclosure and access are safe. Keep a safe entrance and usable rooms available while extending an occupied home. If work requires closing the only exit or removing support, relocate residents to a verified shelter before opening that section. Release a new or repaired bed only after the shelter, door, and path pass their final checks.
- **Roads and public areas.** Build from an open connected segment onto approved support. Finish the base and drainage before the surface, then add oriented stairs, landings, and lights. Reopen each segment after checking loaded footing, clearance, and the native ground route from both ends. Keep the detour until the replacement is usable. Check routes to the stockpile, shelters, and meeting point before inviting residents back.
- **Worker commits.** Recheck the exact target, supporting nodes, protection, occupants, worker stance and available material at each action. Journal expected map and inventory states using the existing project and transfer records. Use normal node callbacks and item accounting. On interruption, release the worker lease, preserve committed work and recover or return unused supplies. Reload reconciles unfinished intents before work resumes. If the terrain or an inventory slot matches neither recorded state, defer and report the conflict. [Queue and project recovery](#queue-and-project-recovery)

#### Detect damage, make safe, and repair

Keep a sparse maintenance record for each managed asset. It should include the template revision, approved alterations, expected structural nodes and orientations, support and drainage dependencies, critical entrances, and the services it provides. Queue dirty sections from available dig, place, weather, or explosion notifications. Use a rotating scan of loaded sections to catch flows, collapse, melts, and edits without notifications. A notification schedules inspection. Current nodes, ownership and protection determine the response. Coalesce overlapping reports and keep one active repair plan per damaged section.

On inspection, classify the section as usable, degraded, closed, or waiting for access or authorization. Close unsafe paths and beds immediately and reroute villagers to reachable alternatives. Withdraw workers during an active alarm or unsafe flow. Prioritize retreat and evacuation first, then protect occupied shelters and the stockpile, restore critical roads and entrances, and finish with essential utilities and ordinary repairs. Gate cosmetic work and expansion on stable access and adequate reserves. Keep a configurable repair stock of stable fill, structural blocks, road surfaces and lights.

| Observed change | Villager response |
| --- | --- |
| Flowing dirt, falling sand, a washout, or a slope collapse | Close the affected pad or road and check nearby foundations. Survey the upstream source and downhill outlet. Restore authorized drainage and support from stable ground, then refill the damaged base. Wait for movement to settle and verify the surface before replacing pavement, walls, or other finishes. Reroute or relocate if the same site keeps failing. |
| Rain, pooled water, or snowmelt | Use local weather information to prioritize exposed areas, and use actual water, footing and hazard checks to decide when to close work. Inspect downhill outlets, steps, and entrances after the storm. Clear approved obstructions and restore washed-out drainage before rebuilding. Without a weather API, periodic inspection still catches persistent map changes. |
| Snowfall and ice | Clear recognized fresh accumulation on essential routes, stairs and door landings first. Retain permanent snow, ice, and registered snowblock road support. Place removed snow or its drops where they will leave routes and drains clear. Reopen after checking footing and clearance. Reschedule clearing when the next accumulation makes it necessary. [Snow clearing](#clearing-snow-from-roads) |
| Missing village nodes or blocked access after player edits | Restore missing village-owned or explicitly opted-in parts when the site permits it. Preserve authorized remodeling, player replacements, metadata-bearing nodes, and protected cells. Use a detour or ask the owner or operator to resolve the conflict. Repeated damage pauses automatic repair of that section after a configurable retry budget, with a record of the affected asset and observed changes. Routine mob defense continues under its existing target policy. |
| Crater or structural breach after an exploding mob | Evacuate nearby workers and residents and close the routes through the damage. After the immediate danger clears, survey the crater rim, adjacent supports, buried entrances, and any newly exposed flow. Rebuild drainage and foundations first, then walls, roof, doors, stairs, and lights. Reopen each independently verified part as it becomes usable. |

Use the existing planner to offer these jobs to reachable villagers with the right material and tools. Add phase and damage-state logging to verbose mode, with per-cell rejections and journal reconciliation in trace mode. Bound event collection, scan work, retries and edits per village. Prioritize checks near occupied assets and use existing distance tiers. If repairs stay blocked, record the reason, keep the closure or detour in effect, and resume after a relevant change or operator approval. [Mob logging plan](fm_mobs_plan.md#logging-decisions-and-events)

#### Acceptance in a live world

- Build a house and road on a slope with both a cut and a fill. Verify that drainage, supports and a walkable approach pass before structural work begins. Introduce flowing dirt under a queued fill, then under a completed stair. In both cases the affected work must close or pause before anyone builds on the damaged surface.
- During rain and snowmelt, obstruct an outlet and breach a low approach. Villagers must restore drainage and support before replacing the road. After two snowfalls, verify that both clearing passes preserve stairs and permanent snowblock support.
- Remove a village wall and block a nearby road with a player replacement. Verify that the missing wall is repaired from stock, the replacement and its metadata survive, and affected villagers use a detour. Repeat damage and confirm bounded retries and a visible blocked state.
- Use an exploding mob to damage a doorway, the road, and foundation supports. Verify evacuation and closure during the danger, support-first repair afterward, and reopening only when the door, shelter and route are usable. Save and restart during ground preparation and again during structural repair. Verify phase recovery, correct stock counts, and that two workers cannot complete the same operation.

### Roads and stairs

Plan each new segment between existing village roads and destinations such as doors, fields, the stockpile, and the village entrance. Choose an alignment that follows contours where practical and avoids expensive earthworks. Keep enough width and headroom for the residents expected to use it. Plan a level section where a house entrance or junction meets the road.

Cut bumps and fill low spots within the approved corridor. Use short stairs or a switchback when a direct path would be too steep. Put stairs on stable support and face them along the slope. Guide the design with the movement limits of the villagers using the road. Where a route serves livestock or carts, prefer a wider, gentler approach. Keep watercourses open and route around obstacles unless a separate crossing is approved. Build outward from a usable road, keep an alternate path open during repairs, and mark the segment available after checking that residents can walk it.

**Current road-link pilot:** house expansion can reserve a straight segment,
a single orthogonal bend, or a bounded two-turn bypass to an existing
registered road across supported terrain, with no more than a one-node rise or
drop per cell and a total height change of at most eight nodes. Both single-bend
orders are surveyed first. If they fail, deterministic searches check at most
64 two-turn layouts and then 32 switchback layouts, over routes no longer than
16 cells. Raw composition enumeration is also capped for each search. Every selected cell
passes the same loaded-terrain, support, headroom, protection,
village-boundary, and object checks as a straight link. Occupied route cells
are rejected during survey and checked again before each placement, excluding
only the builder performing that step. Bends use gravel; straight graded links
can use oriented stairs when available. Generated
two-turn and switchback build templates are validated by the normal template
registry and saved in the project record, allowing interrupted roads to resume
after reload. Switchbacks use three bends and distribute the rise across the
route so each step changes height by at most one node.
The same destination survey also supports public field approaches. Automatic
villages can reserve up to two field links over their lifetime, surveying at
most two unconnected fields per planner pass. Their durable records include
the field and project IDs, source road, endpoint, cells, expected surface and
future maintenance area. Admission uses real gravel or oriented stair stock
and the original bounded corridor, support, headroom, protection and object
checks. Completion verifies every placed node, the protected surface and the
native ground route before registering the field path as an ordinary road
area for repair, snow clearing and lighting. A bounded worker fixture builds
a seven-cell gravel approach to wheat without modifying the field or crop and
rejects a duplicate reservation. The same saved link workflow can connect one
administrator-approved square area to the current road network, and public
directions can target up to two such squares. Three-or-more-turn obstacle
bypasses, non-field service destinations beyond quarries and squares, broad
networks and live-world pathfinding validation remain open. A completed link
that changes, becomes protected, loses its rim access, or becomes unreachable
is saved as blocked so it cannot stall other service links; later planner
passes revalidate it and restore it automatically if the route is repaired.

When `stairs:stair_cobble` is available and the stockpile has enough, graded
links use stairs oriented along the slope; otherwise they use gravel. It checks
support, headroom, protection, village bounds, and required materials before
making a normal journaled build project. Only listed natural ground nodes may
remain inside the vertical space beneath a raised section. The pending house origin,
route cells, and source road are saved with the village record. Later planner
passes wait for construction, verify every placed road node and its orientation,
recheck native ground reachability, register the completed cells as a road
maintenance area, and then resume that exact house plot. Routes requiring four or more turns, alternate surfaces, and live restart
or obstruction validation remain open. The separate declared-surface repair
path handles approved road cells. [Road repair implementation](../mods/freeminer/freeminer_villagers/fm_road_repair.lua)

### Quarry service entrances

[Service paths](../mods/freeminer/freeminer_villagers/fm_service_paths.lua)
now support a quarry destination in addition to the existing two field paths.
A registered `stone` resource area can request one connection through
`start_quarry_road_link(village_id, quarry_id)`. The same ordinary planner pass
alternates field and quarry candidates, capped at two attempted candidates per
pass, so an unapproachable field cannot indefinitely block a viable quarry.

Quarry admission considers four side-midpoint approaches, ranked by distance to
the stockpile with deterministic side order. It examines the prospective road
cell and its nearby supported standing position, instead of requiring the
already standing cell above the future road. The chosen endpoint is checked for
protection, village membership, and clear headroom, then tries the established
road-link survey. It uses the same 16-cell, eight-node-rise, bounded
source-road and alignment limits and the same gravel/oriented-stair templates.
A free safe approach is selected rather than cutting a channel through a quarry.
There are two allowed field paths, one allowed quarry path, and at most four
service-path records in total. Existing eight-resource-area and simultaneous
construction-project limits remain authoritative.

The durable path record stores `kind="stone"`, the quarry and resource IDs,
project/template identity, actual source and corridor cells, and the selected
approach floor. Older saved paths without a kind remain fields. Completion uses
the common surface and protection verifier, validates the selected endpoint's
actual material and param2, and requires a native route before setting `ready`.
After verification succeeds, register `quarry_road_<project>` for ordinary road
maintenance.
A project admitted without an immediately available first job keeps its pending
path; failures before project admission place no terrain. Other saved fields keep
their keys, route semantics, material accounting and maintenance registration behavior.

Focused tests cover nearest and alternate rim admission, missing support,
protection, unavailable routes and inventory, deferred first-job persistence,
legacy field records, limits, and native-route failure. A worker fixture builds
a ten-cell supported quarry approach, consumes exactly its gravel, verifies its
road area, and confirms that all 100 quarry-volume stone nodes remain untouched.
Waterfalls, quarry channel excavation, arbitrary bends, and ordinary-client
movement and long-running mining-route validation remain open.

### Clearing snow from roads

After snowfall, queue clearing jobs for village roads, stairs, and door approaches. Start with the main routes between homes, the stockpile, and the village entrance. Workers clear one reachable section at a time. Use the game's snow definitions to identify fresh accumulation above the road surface and preserve the road, stairs, and permanent snow or ice beneath them.

Inspect loaded road sections after a storm or on a bounded maintenance interval. Keep one clearing job per section and recheck the snow and protection before digging. If snow melts or the road changes before work begins, cancel or resurvey the job. Verify that another snowfall can trigger a new pass after the first one finishes.

The snow planner restores village IDs from durable village records and also
registers newly created villages. Every 30 seconds it checks at most eight
villages near connected players, rotating through the known IDs, with one
shared budget of 128 road cells per maintenance pass divided across those
visits. This bounds total terrain probes independently of the number of road
areas in each village. It surveys the `road` resource areas and queues one
journaled job for `default:snow` or
`default:snowblock`, or an explicitly grouped `fm_snow_fresh` / `snow_layer`
node, directly above a safe, registered solid road surface. Any
non-damaging, non-liquid walkable node can serve within the explicitly approved
road area, including game-specific paving and stairs. The support node is
revalidated immediately before digging and is preserved. The normal pickup
flow delivers the snow drop; no timber or replanting successor is created.
Standing cells reject liquid and damage hazards, and both the snow and road
support are checked under the configured and public protection policies.

A `default:snowblock` found directly beneath fresh snow is durably registered
as a permanent road support and skipped by later surveys. Up to 256 such
supports are saved per village. At the limit the village conservatively stops
removing snowblocks instead of risking those roads. Later snowfall above the
same support can still queue a new harvest after the previous delivery and
transfer acknowledgement finish. A bounded worker fixture completes two such
cycles, verifies exact stored drops and the unchanged snowblock support, and
checks that protection prevents the second dig. The permanent-support marker must
save before the survey can queue work, and snow job metadata is now committed in
the same village write as the job itself. Live-world timing, protection provider
integration and safe maintenance at large village counts remain open.

### Lighting roads and inhabited areas

Give builders a lighting phase for new streets, junctions, stairs, entrances, squares, and indoor areas people use. Sample light at walking height and in accessible rooms at night. Choose wall or post positions that light the darkest gaps while keeping the path clear. Use torches early and let richer villages use lamps where the game provides them. Each fixture spends real stock and needs an approved, supported placement. [Freeminer light API](lua_api.md), [Default Game torches](../games/default/mods/default/torch.lua)

Use a configurable nighttime light target. Check it after placement and after significant terrain or building changes. Queue replacements for broken lights and add fixtures where new walls create dark spots. Lighting can affect hostile spawns where the game's spawn rules use light.

Lighting maintenance samples a rotating, bounded set of approved road and
square cells and occupied bed areas using the API's explicit nighttime light
value (`timeofday = 0`). Any safe solid surface in an approved road or square
area can support the maintenance check. If light falls below the configurable
`fm_village_night_light_target` (default 8), it tries to queue one roadside
torch placement from stockpile supplies. Occupied bed areas use a nearby floor
position for the torch. Broken registered fixtures resume through the ordinary
journaled repair pipeline and retain the `lighting` work classification while
pending, preventing duplicate maintenance placements. New lighting projects
persist their adapter on the project before queueing, and the first queued job
stores that adapter with the job itself; recovery can therefore reconstruct
the managed classification without a follow-up save. A bounded Lua fixture
checks exact nighttime samples, survey budgets, rotate/reset behavior,
protection and occupied indoor sites; the worker fixture also checks that a
broken lamp becomes one managed repair rather than another placement.
Automatic villages now maintain stock targets for torches and sticks. The
material planner crafts sticks from available wood and torches from coal plus
sticks using registered normal crafting recipes; group ingredients are matched
against the concrete stock item. Processing journals all consumed slots and the
output before changing inventory, then sends the finished stack through the
regular delivery job. Administrators can add a bounded civic square with
`/village_area <village> <id> square <x1> <y1> <z1> <x2> <y2> <z2>`; the
planner applies the same light threshold, safe-surface, protection, and stock
checks used for roads. Lighting outside approved roads, squares, and occupied
beds, stair-lighting gameplay validation, and richer fixtures remain open.

## Defense against aggressive mobs

Give each village a local alarm state. A sentry or a villager under attack can report a nearby hostile mob. The game supplies the hostility rules so villagers can distinguish aggressive mobs from livestock, friendly or tamed creatures, and neutral wildlife. Reuse native hunting and damage hooks for the guard's attack checks, including target identity, reach, line of sight, cooldowns and damage handling. Native mobs and configured Lua enemies can use the same defense path. [Freeminer native mob API](fm_mobs.md)

Civilians stop work, release or retain job reservations according to the alert duration, and walk to the nearest reachable shelter. Guards intercept near doors, fields and access paths, with a leash around the village. A badly hurt guard retreats to a reachable shelter. If a threat has fled or become unreachable, guards return to their posts and clear the alarm after a quiet period. The planner resumes work and raises urgent repair jobs for entrances or damaged shelter.

Start with defense against an explicitly spawned aggressive mob. Exercise the same response for a natural encounter once spawn balance is established. The target policy for routine village defense is limited to aggressive mobs.

**Current defense pilot:** configured native species and Lua hostility groups
are checked against the live object before an alarm can be raised; players,
villagers, owned mobs, and tamed or friendly Lua entities are excluded. Alarm
sources must remain within 64 nodes of the meeting point. Workers rescan at
most once per second within 24 nodes and line of sight, and an alarm clears
after ten quiet seconds. Civilians route to their usable bed or the meeting
point. During an alarm, civilians now choose the nearest usable registered bed
that has a current ground path, recheck the bed and path once per second while
sheltering, and choose a different shelter if either becomes unusable. They
fall back to their own usable bed and then the meeting point when no registered
shelter is reachable. When the alarm clears, defense state resets so a later
alarm interrupts work and selects shelter again. Guards select a safe
reachable standing position within three nodes of an eligible target and
inside 24 nodes of the meeting point. If no such position is reachable, they
hold at the meeting point. They examine the eight nearest eligible threats in
distance/GUID order, skipping unreachable targets, and cache the selected
intercept for 0.75 seconds to avoid repeating route searches every frame.
Guards below 30% HP retreat to the nearest
reachable shelter, with the meeting point as fallback. They punch only in
reach, with line of sight, protection checks, and a 1.25-second cooldown. A
bounded Lua fixture checks nearest-reachable selection and
re-selection on a later alarm;
complete house and room repairs are deferred during an active alarm and receive
priority 95 after it clears, ahead of ordinary construction and food processing.
A bounded fixture verifies that a damaged shelter queues this repair only once
the alarm ends, ahead of normal building and food-processing jobs, then
executes the resident build job and confirms the missing wall is restored. Live
native and Lua combat, retreat, and job-resumption behavior remain unverified.

Each one-second defense scan now keeps a bounded shortlist of the 64 nearest
eligible threats, ordered by squared distance and stable GUID tie-break, before
checking line of sight and reporting them. A crowded radius no longer disables
the whole scan when it contains more than 64 total objects.

Outside alarms and queued village work, guards now rotate between at most six
meeting, entrance or field-side patrol points. Candidates and their actual
standing cells must be loaded, protected-safe and within a 32-node meeting-point
leash, with a native ground path from the guard. A guard keeps one short native
movement leg at a time, pauses for 12 seconds after arrival, and releases
blocked or 90-second-stale routes. A queued job immediately cancels the patrol
so normal task leasing takes ownership; alarms continue to use the existing
defense interruption. Patrol cursors are process-local and are rebuilt after
reload. A bounded fixture checks entrance and field rotation, safe fallback,
pause, timeout and alarm/job handoff without editing the world. Live route
movement and long-running guard behavior remain engine-validation work.

### Lit village perimeter

Build a continuous fence with lit gates around the occupied village. Enclose homes, the stockpile, and nearby fields and pens that the village can maintain. Start with a compact loop and follow stable terrain. Keep paths to outlying quarries and woodlots usable through gates. The fence blocks ground animals through its actual collision shape. Choose height and gap limits for the animals common in the area, including their ability to jump from adjacent banks or pass beneath a segment. Use covered pens where birds or climbing animals can bypass the fence.

**Current implementation:** an administrator can register a `perimeter`
resource area and queue straight segments of one to 16 Default Game wooden
fence nodes, or a flat rectangular loop with sides from three to 32 nodes. A
loop contains at most 128 cells and may place one optional gate. Each side is
split into saved runs of at most 16 cells; detours split the route into
additional straight runs. This permits an outline around one 17-by-17 sector.
It advances one durable build project at a time; its
saved child-project link and segment index recover progress after
reload. `/village_fence_loop_status` reports progress and inspects saved fence
cells and supports. Both segment and loop projects use the normal durable build
project and stockpile flow. Admission and
every build step recheck that the area still exists, belongs
to the same administrator, contains both the fence and its support cells, and
remains loaded and unprotected for that actor and the public. The segment
can replace one selected fence node with a closed Default Game wooden gate;
players open and close it with the ordinary right-click action. After the loop
is complete, residents with active jobs open a registered gate when their route
crosses it and close it after all nearby objects clear. The controller checks
the perimeter owner's protection access before opening and persists its
auto-open marker for recovery after reload. The shared rotating repair pass
checks up to four completed template projects per village planner call. Missing
fence, gate, or torch nodes queue regular stockpile-funded repairs, with the
perimeter area authorization checked again at admission and execution. Open and
closed reciprocal gate nodes count as the same installed gate, so ordinary
gate use does not schedule replacement. A validated saved index bounds gate
controller work to 64 loops per village; the command refuses additional gate
loops. Migration of an older save indexes already-open gates first, then the
oldest gate loops, and logs when additional loops are outside automatic control.
The existing bounded lighting planner
also samples registered
fence nodes in perimeter areas and queues torch projects where the measured
light above a fence is below the configured target; each torch project retains
and rechecks the perimeter area authorization. Areas need to include desired
torch positions and mounting cells. The loop can optionally survey stable
supports within a bounded 0–4 node band around the supplied ground Y. Adjacent
cells may change by only one node, and the final cell must meet the first
within one node. The exact height profile is saved with each project and
restored when work resumes. `/village_fence_loop` accepts an optional
`detour=0..4` argument. For a positive radius it uses A* searches capped at
4,096 expanded states per side to route around blocked fence cells, staying within the
approved perimeter area and village, using loaded air cells with stable
supports, and preserving the 128-cell loop limit. The resulting straight runs
and height profiles are saved as normal build projects. Radius zero remains the
rectangular route. This first detour pass cannot route around blocked corners
or leave the approved area; general perimeter planning remains open.
`/village_fence_loop_status` inspects saved fence cells and supports, reporting
unloaded cells, missing or changed fence nodes, unsafe supports and new
protection. It also flags open gates without an automatic marker and tracked
gates that appear stuck open after the passage clears. It reports up to five
findings per call. It also compares each fence cell's collision height with
stable ground immediately across the fence and registered non-flying native
mobs' configured jump heights, reporting a *possible* jump bypass where the
simple height comparison permits one. This is a bounded warning, not a movement
simulation: it does not account for each mob's full collision shape, dynamic
terrain, arbitrary washouts, Lua mobs, or the actual result of a jump. When
night lighting is enabled, it samples light one node above each fence at
nighttime and reports values below `fm_village_night_light_target`. This checks
the sampled cells only; unloaded or unavailable samples are reported as
unverified. Live gate, lighting, repair and animal-blocking behavior remain
unverified.

A completed loop remains registered and operable while a second loop is built.
Since a 17-by-17 sector outline fits the 128-cell cap, an administrator can
approve the sector and perimeter area, build and inspect the new outer loop,
then keep the former loop as an internal divider. The command
`/village_fence_loop_retire <village> <old_loop_id> <replacement_loop_id>`
begins a saved, resumable handoff only after both loops are complete, intact,
closed, and owned by the issuing
administrator. Whole old segments that overlap the replacement or contain a
gate remain as dividers; only wholly redundant fence segments without gates are
dismantled. Each node is revalidated against the replacement loop and area
protections immediately before removal. Residents use the ordinary gather, item pickup, and stockpile
delivery paths, and the next fence is not removed until the prior drop has a
saved stockpile delivery receipt. If nighttime lighting is enabled, start the
handoff at night so the command can verify light levels; it also checks each
replacement gate has a reciprocal open/closed node pair. Repair is suspended
for retired segments, and `/village_fence_loop_status` reports retirement
progress. Changed or unloaded cells pause for administrator review. This first
handoff leaves nonoverlapping gate segments in place as internal dividers. If a
replacement or old fence authorization fails after removal has begun, the saved
handoff switches back to the old loop, resumes repairs for its removed
segments, and blocks further sector admission, housing expansion and
recruitment until the old boundary is restored. An ambiguous prepared harvest
still requires the existing administrator harvest-journal recovery command.
Exact matching wooden-fence cells already on the planned boundary are now
reused. The saved loop rechecks those runs before advancing and splits a
damaged reused run so only missing cells need construction; occupied mismatched
cells and an occupied requested gate location pause admission for operator
review.

1. **Survey and prepare the route.** Lay out a closed boundary along authorized land around the active plots, with gates at existing roads. Check slopes, ditches, low gaps, loose ground and possible routes around each join. Use stepped sections with supported posts where the ground changes height. Keep drainage open and route around watercourses or neighboring claims. A cliff or wall can form part of the boundary only if movement checks show it is impassable to the target animals.
2. **Build from stock and check access.** Build in connected sections using the village's ordinary gather, grading, and construction jobs. Install gates and fence runs with safe working positions. Residents with a leased job open a registered gate when their direct route crosses it, and hold it open while that resident or another nearby object remains in the passage. Use the game's normal gate and access rules. Test that closed gates stop animals and that residents and authorized players can still use the road.
3. **Light the approaches and the inside edge.** Place torches or lamps on supported posts near gates, bends, paths and dark pockets. Use measured nighttime light after placement to decide where another lamp is needed. The fence blocks ordinary wildlife, while lights make crossings visible and reduce spawning for species whose spawn rules require darkness. Check those rules at actual spawn positions inside the perimeter. Inspect newly enclosed land for animals already present before moving livestock or residents into it. [Village lighting](#lighting-roads-and-inhabited-areas)

#### Move the fence as the village grows

When a neighboring sector is approved, plan only the changed portion of the boundary and reuse the existing fence where it still fits. Connect the new outer run to two verified points on the old loop. **Keep the old fence and gate working while the new section is built.** Workers can enter the new area from the existing gate or an approved temporary work access. Reserve the complete new run's material bill without counting any drops from the old fence.

Before switching, walk the inside access route and check the new loop for gaps, unstable supports, nighttime coverage, operable gates and animals inside. Save the verified boundary as active before queuing removal. Open the old internal crossing in a controlled way, then dismantle only the now-redundant village-owned sections and return their drops to stock. Retain useful pieces as livestock pens or dividers. If supplies run out, a claim changes, or the new run fails inspection, keep the old loop active and hold occupancy of the extension. Resume from the saved project phase after reload. [Neighboring sectors](#neighboring-sectors)

#### Maintain the boundary

Register each gate, light, and fence section for bounded inspection. Check after damage and periodically for broken rails or lamps, gates stuck open, washed-out supports, and snow or debris that creates a jump point. Prioritize a breach over cosmetic work. Move vulnerable animals to secure pens and route residents through another gate if the crossing is unsafe. Stabilize the ground, restore the barrier, then replace lights and verify the loop. Consolidate repair jobs and preserve protected or player-owned changes. [Construction and repair in a changing world](#construction-and-repair-in-a-changing-world)

Test a sloped perimeter against local ground wildlife, then remove a fence node and a lamp and verify repair and nighttime coverage. Expand across an existing road, interrupt work and restart before the switch, and verify that the old loop still protects the village. After the switch, verify that the road stays usable, the outer loop is closed and lit, and salvaged materials are credited once.

## Player interactions

Right-click a nearby villager to open a short, role-specific conversation. Freeminer's sample NPC already greets players by name and remembers a bounded list of familiar players. Extend that hook with a menu that shows the NPC's name, role, and available actions. A farmer in the field can mention the next harvest, a builder can say what a house still needs, and a guard can warn that a road is unsafe. [Native mob API](fm_mobs.md)

| Interaction | What the player can do |
| --- | --- |
| Talk | Ask about the NPC, its current work, village needs, or recent events. Use short authored dialogue and let persistent NPCs remember visits or favors. |
| Ask for directions | Ask for a public destination such as the stockpile, market, inn, farm stand, or safe exit. Show the destination and a nearby waypoint where the route is known. |
| Trade | Buy, sell, or barter with a shopkeeper or other configured role. Use the NPC's actual inventory or the village stockpile, and change offers as goods sell out or are produced. |
| Help the village | Deliver requested seeds, food, or building materials. Show what is still needed and credit accepted items to the real project or reserve. Offer optional rewards for completed requests. |
| Ask for help | Report a nearby hostile mob to a guard, ask how to reach shelter, or request a short escort from a suitable NPC. Keep escorts to approved destinations with a limited range. |
| Request local services | Ask an innkeeper for a bed, a caretaker to show the way, or a farm worker where to buy food. Offer services only when the site, supplies, and NPC schedule support them. |

Use the existing `on_rightclick` hook and a server-side formspec for the first version. Opening it can make the NPC face the player and pause briefly if safe. Show unavailable actions with a short reason when useful, such as a closed shop or depleted stock. Danger can interrupt a conversation, and a villager should resume its job once the interaction ends. Use the existing native task movement interface for a short escort. [Freeminer Lua UI API](lua_api.md), [Native task movement](fm_mobs.md)

Revalidate the player, NPC identity, distance, schedule, and offer before completing a transaction. Use a short-lived session per player and reject stale requests after the NPC moves away, unloads, or the offer changes. Check both inventories before committing a trade, delivery, or reward. Use a request ID so two players cannot buy the last item or claim a reward twice. Keep temporary conversation sessions separate from saved familiarity, accepted work, and completed requests.

Start with greeting, directions, and one material delivery or trade. Test an unfamiliar player and a returning player, a depleted offer, two players competing for the last item, walking away mid-conversation, and a hostile mob interrupting a dialogue. Expand escorts and add services once these interactions work.

The current interaction pass adds role-aware work answers and bounded return-visitor greetings. Each resident retains the most recent eight player names and a per-player familiarity score from one to five; successive visits increase the score and change the greeting, while older records without a score start at one. Residents also have a stable saved display name shown above the NPC and in its conversation; activation assigns names to legacy resident records and persists the migration. A builder's answer reports the deduplicated materials required by the next step of active construction projects. A guard checks up to 256 administrator-registered road surfaces when asked what is needed and reports changed paving, withdrawn authorization, unavailable cells, or unsafe footing and headroom; it does not claim that unchecked or unregistered routes are safe. If a configured hostile seen when a guard conversation opens is still nearby when the visitor asks for help, the guard warns them to keep clear; it revalidates the hostile's GUID and village threat policy before speaking. A villager rejects conversation with a player still present in its native mob's attacker memory, and an open form closes before it can commit a delivery, escort, purchase or sale if that memory is present.

Server administrators can inspect request progress with
`/village_request <village> status`, publish or replace the active player
delivery request with
`/village_request <village> <item> <quantity> [reward_item [reward_count]]`,
or withdraw it with `/village_request <village> remove`. These commands use the
persisted request API and exact-inventory delivery journal already used by the
conversation form; an optional reward is paid from unlocked village stock only
on final contribution. A prepared delivery blocks request replacement or
withdrawal until its inventory changes are reconciled.

An `innkeeper` can book a currently vacant bed for five minutes of in-game
time. The service rechecks the saved assignment, complete bed shelter, and
actor and public protection before exposing its location, then provides a
temporary waypoint. The booking is persisted and prevents resident bed
assignment, recruitment, and expansion from claiming the bed until it expires.
Each player can hold one booking per village, and reopening the conversation
returns the existing booking without extending its expiry. Explicit renewal
restores up to five minutes from the renewal time and stops fifteen minutes
after the original booking. A saved resident service schedule gates inn hours through the same
weekly and daily rules as shopkeeping; the schedule version is rechecked when a
visitor books or renews. Sleeping uses the Default Game bed interaction. Its
callback resolves a position index back to the saved village booking before
allowing sleep, so another player cannot occupy a currently booked bed. The
booking owner uses the ordinary nighttime bed interaction. If the bed node,
facedir, booking index, village record, or in-game clock cannot be verified,
the callback refuses sleep until the lookup can be completed; this prevents
an unavailable reservation lookup from bypassing an active booking.

Directions and guard escorts use live public waypoints for the stockpile, entrance and up to two approved fields. Destination buttons contain only server-recognized IDs; an unknown or stale ID does not silently become a stockpile request. Escorts use the existing identity, proximity, line-of-sight, protection, native-path and 32-node limits while the guard is restricted to the guard role and one player at a time.

When a configured hostile is within 16 nodes of a guard's visitor, the form offers a report action. Submission re-finds that exact active-object GUID within 24 nodes, rechecks the village hostility policy and 64-node village boundary, and persists the normal village alarm before the guard responds. The scan examines at most 64 objects, and stale or changed threats are rejected. Arrival revalidates the original waypoint and requires the guard within three nodes and the player within six; it then clears native task ownership so ordinary work or patrol can resume. Legacy stockpile submissions remain compatible.

A configured `shopkeeper` can sell up to eight ordered exact-stack offers from unlocked stockpile contents for exact payment stacks. An offer may also opt into buying an exact configured stack from a player for a payment stack. Sales verify the player's full goods quantity, available stockpile payment, unlocked destination capacity and player inventory room, then journal both inventories before mutation; prepared sale slots are locked for recovery. Offers may be always open or use saved weekly days and a daily in-game time interval, including overnight hours. Weekday numbers 1–7 start at Monday on world day zero; an overnight interval is assigned to the weekday on which it starts.

A saved resident-level shopkeeper shift now independently gates the whole service, and an offer is available only when both shift and offer schedule are open. Changing the shift invalidates existing purchase and sale forms through the saved offer version. Conversation IDs are per-player, so another visitor opening a conversation does not invalidate the first visitor's offer; stock, goods, payment and capacity are rechecked on each commit. Competing visitor sales, restart recovery, and live-player validation remain open; seasonal schedules, arbitrary service timetables and catalogs beyond eight offers also remain open.

Shift and offer schedules now evaluate from one sampled world-day and time-of-day value per check, preventing a clock boundary between separate reads from mixing the two decisions.

## Community life, trade and settlement history

Healthy villages should develop individual and community routines around the existing survival and job system. Residents with satisfied needs can spend time resting, visiting neighbors, talking, sharing meals, or exploring familiar public areas. Keep personal friendships, household associations, preferred activities and small skill records. Experience from completed work can improve job preference and efficiency within game-configured bounds. Children can observe or accompany adults before learning safe work when old enough. Preserve ordinary tool, material and time costs.

### Community gatherings

Give the village a configurable calendar for weekly markets, shared meals and modest celebrations, such as a new home opening or completing a harvest. Use existing meeting places, roads, venue capacity, food reserves and resident availability. Workers can stagger arrival, leave to deal with urgent jobs, or postpone a gathering when shelter or reserves are threatened. A resident may choose a quieter activity according to their personality.

### Inter-village trade and travelers

Generate trade requests from sustained shortages and available surplus in each settlement. Protect food, seed, tool and repair reserves before offering goods. Prefer a reachable settlement that can supply the needed item and accept the offered payment. A merchant or courier obtains the actual cargo from storage, travels along a verified route, exchanges it through the ordinary inventory transaction, and brings any return goods home. Allow travelers to rest at authorized inns or shelters where supported.

Store trip identity, participants, origin, destination, agreed quantities, cargo ownership and current progress. Reserve goods against conflicting orders. Reroute, return undelivered goods, or wait at a safe location when travel is blocked. Prevent duplicate cargo or payment on restart. A merchant's role can become ordinary village work when no viable trade is available. Remote settlements can advertise needs at a reduced update rate, while actual goods remain accounted for.

### Reputation and meaningful player assistance

Extend familiarity and attacker memory with bounded settlement-wide observations of useful contributions and harmful actions. Residents can ask for food during a shortage, materials for a repair, or help restoring a reachable road. Give reputation or a configured reward when a verified contribution has been committed. Use stable contribution IDs to prevent repeated rewards for the same delivery. Allow trust to improve or decay based on subsequent interactions. A friendly settlement may offer better trade terms or useful directions where configured. Keep protection and existing defense policies authoritative.

Record a bounded history of major events such as a successful harvest, damaging flood, completed house, new arrival, lost resident or interrupted trade route. Let dialogue refer to relevant recorded events and current needs. Residents should adapt to actual changes, such as opening a replacement quarry, relocating storage, seeking trade or moving to a more viable site. Seasonal preparations can increase food and fuel reserves where the game supports a seasonal calendar.

### Community and economy acceptance

- Observe leisure, family and community activity across several game days. Interrupt a gathering with a food shortage and confirm that residents resume useful work.
- Run two villages with complementary resources. Verify real trade, cargo conservation, a blocked route, and restart during delivery.
- Help a struggling village recover from a damaged road or food shortage. Verify its stored history, appropriate dialogue and reputation change, and subsequent growth when reserves and shelter permit.
- Compare settlements with different available resources, weather and residents. Confirm that plans and activities vary with their circumstances while the shared survival rules remain consistent.

Shared runtime behavior and bounded optional decisions follow the [emergent encounter design](fm_mobs_plan.md#emergent-encounters-and-a-changing-world).

## Freeminer integration and persistence

The end-state village core implements goal reconciliation, job generation and execution, survival, inventory, construction and persistence in C++. Lua supplies declarative NPC and game content definitions. Existing Lua planners and handlers are migration checkpoints under the [general architecture requirement](fm_mobs_plan.md#general-architecture-requirement).

The current `freeminer_villagers` mod integrates the planner, stockpile, recipes, plot rules and templates. Villagers use the native mob task interface for movement, completion and interruption. The current NPC supplies reusable movement, static state and right-click hooks. Repixture also offers local examples of role schedules, bed and worksite claims, and asynchronous path requests. [Freeminer native mob API](fm_mobs.md), [Repixture villager implementation](../games/Repixture/mods/rp_mobs_mobs/mobs/villager.lua)

Persist a versioned village record with structural state and active projects, plus each resident's ID, home, role, and carried items. Restore task ownership by stable IDs. Rebuild paths and short-lived leases when blocks reactivate. Run decisions and world-changing jobs in loaded active blocks and bound search, path and edit work per server step. Pause village work while the relevant site is unloaded and resume from the saved stage. Use the existing distance tiers for individual decisions and prioritize nearby threats and interactions. [Native mob scheduling plan](fm_mobs_plan.md#update-rates-by-player-distance)

Use a single server-thread commit for each placement, harvest, and inventory transfer. For independently persisted records, give unfinished operations stable IDs and record the intended change, its expected old value, and any affected items before applying it. Reconcile the record when loading and preserve player edits on conflicts. Verify save behavior before claiming a material transfer or placement is crash-safe across mapblocks or storage backends.

Transaction entry points now require a successful village-storage write before planting, harvest preparation, stockpile pickup or deposit, dropped-item pickup, tool transfer, shop purchase, player delivery, building placement, managed replanting, soil preparation, processing, and furnace inventory changes mutate external state. If preparation cannot be saved, the in-memory intent is cleared only after reloading proves that the exact operation is absent; an exact persisted intent proceeds, while an unreadable or conflicting result fails closed. If a post-mutation save fails, the operation reports the partial state for reconciliation and retains the in-memory journal; independently persisted map, entity, inventory and mod-storage records are still not crash-atomic.

Prepared shop purchases retain exact before/after stack strings for every touched player and stockpile slot. On shop interaction or a retry, recovery proceeds only if the stockpile is loaded at its saved position with the expected village identity and each touched slot matches one of the recorded states; it then idempotently applies the recorded after state and saves the committed receipt. A conflicting or malformed intent stops further purchases by that player and is reported for operator review. Prepared sale slots are locked from player and worker inventory changes until reconciliation. The village retains the latest 128 committed shop receipts and never prunes prepared intents. This protects retries across ordinary save boundaries; atomic durability across player inventory, map metadata and mod storage still depends on the engine's persistence behavior.

Prepared player deliveries now retain exact before/after stacks for every touched player and stockpile slot, plus the request version and contribution count. On the next interaction or retry, recovery requires the same player, request version, village stockpile identity, and matching before/after slots; it then applies any unfinished slot changes and advances the contribution once. Prepared stockpile slots stay locked from player and worker changes, and only one delivery may await recovery at a time. The latest 128 committed delivery receipts are retained; prepared receipts are never pruned. A pending delivery prevents replacing the request, and legacy intents without complete slot snapshots stop for operator review. A conflict is never overwritten automatically. Player inventory, stockpile metadata, and village mod storage still persist independently, so this is replay protection rather than a cross-record atomic commit.
Transfer reconciliation and explicit planting or harvest recovery now report
success only after their journal update saves, so a failed acknowledgement stays
available for retry instead of being presented as completed.

Managed replanting also recovers the boundary where the stockpile-to-resident seed transfer was committed but its planting marker could not be saved: it accepts only one carried item matching the queued sapling, writes the marker, and retargets the worker before planting.

### Queue and project recovery

When a stockpile job needs a walkable standing target, the queue update must
save successfully before its lease and movement target change. Failed village
storage writes are reported, restore the previous queued target fields, and
release the lease instead of sending the worker toward an uncommitted target.

Job completion now removes the queue record only after its save succeeds. On a
failed write it restores the job and retains the lease and reservations. The
cooking completion handoff records its source job ID on the return-fuel job, so
a retry after the successor was durably created can finish the original job
instead of enqueueing duplicates or waiting forever.

After three failed attempts, a planned gather, planting, or soil-preparation
job is removed only if that queue update saves. If storage rejects the removal,
the job is restored and the failure count is retained for retry.

Direct queue insertion, including resource-specific gather jobs, now returns a
job ID only after the updated village record saves. If the save fails, it
removes the appended job and restores the next-job counter, allowing the
planner to retry without a phantom assignment. Delivery, tool pickup, wheat
seed pickup, and wheat planting use the same rollback-aware insertion path.
Managed lumber, wheat, and registered-crop adapters include their role and work metadata in that
same gather-job write, so tree reservations, sapling records, and crop identity
cannot be left behind as a generic resource job by a second-save failure.
Managed harvest completion also rolls its in-memory queue, job counter, and
plan cut markers back when the atomic harvest commit cannot be saved. The
durable prepared harvest intent remains available for recovery instead of
being replaced by transient pickup or successor jobs.

Village creation, resident registration, stock targets, and approved resource
areas also report storage failures instead of claiming the change succeeded.
Resident insertion rolls back its record on a failed save, and village-created
callbacks run only after the initial record is durable.
Resident spawning now requires the durable spawned marker before mob insertion;
if that write fails no mob is added. A rejected insertion clears the marker only
after the clear is saved, and reports an uncertain state if that cleanup fails.

Build project creation now rolls back its project ID and record if the initial
save fails. Build placement and crop planting keep their queue lease and
restore the in-memory carried item state when the commit save fails, so a
retry can reconcile the already changed world cell. Build-step advancement
also restores the prior project and job record on save failure; it cannot
silently advance or remove work that was not durably recorded. Bed registration
and activation also roll back their in-memory bed records when storage rejects
the update. Build-step handoffs remove the previous repair job in the same
durable update that records the next scan, then release its stockpile-slot
reservation after the save succeeds.

Cooking recovery now retains its prepared or committed journal when a state
transition cannot be saved. If the output transfer commit fails, it restores
the stockpile slot to the exact post-input state expected by the prepared
journal, allowing a retry to finish without consuming ingredients twice or
losing the output.

Automatic village setup now records its site before changing nodes and resumes
when a player returns nearby. Recovery accepts only the planned node or the
original air/grass at each placement, preserves matching inventories, and
reconciles resident and bed records. Conflicts stop the setup and log the
position for inspection. This makes setup resumable but does not make mapblock,
object, inventory, and mod-storage writes crash-atomic.

## Implementation stages and acceptance

These stages describe the gameplay to verify. Existing fixtures exercise parts
of each stage. The live checks still need the relevant conditions, such as
ordinary worker travel, multiple villages or a restart during work.

| Stage | Deliverable | Acceptance |
| --- | --- | --- |
| 1 | Script-spawned village, residents, beds, stockpile, job queue, and movement to a worksite. | Three villagers claim distinct work, switch to eligible jobs as priorities change, carry supplies, release a blocked reservation, return orphaned cargo, and resume a carried processing output that unlocks a dependent build after save and reload. |
| 2 | Miner, lumberjack, irrigated wheat, replanting and food processing. | A miner returns stone and stops at the quarry boundary. Exercise the [underground acceptance scenarios](#underground-acceptance-scenarios) as gallery work expands. Each harvested tree gets a replacement sapling that grows through the normal game cycle. A blocked replanting task survives reload, and two workers cannot claim the same tree. Villagers feed themselves over several growth cycles. Protected resources stay untouched and a full stockpile preserves carried deliveries. |
| 3 | Plot grading, connected roads and stairs, snow clearing, lighting, one house template, one room extension, and support-first maintenance. | Villagers level a sloped plot using a cut and a fill, connect it with a walkable road and stairs, clear fresh snow without damaging them, and meet the nighttime light target. Verify a usable new room and the [live construction and repair scenarios](#acceptance-in-a-live-world). |
| 4 | Alarm, civilian shelter, guard patrol, mob defense and a lit village perimeter. | A hostile mob interrupts work, guards defend within the village leash, civilians reach shelter, and normal jobs resume. Exercise native and configured Lua threats. Verify that the [lit perimeter](#lit-village-perimeter) stops local ground wildlife and stays closed during expansion. |
| 5 | Recruitment, bounded neighboring sectors, and goal-based job planning. | Healthy reserves and vacant beds admit one resident. Scarcity, protection, or missing sector materials block further growth. A village near its cap can admit a sector, gain four resident slots, and then build the next home. Exercise two nearby villages, interrupted saves, and the [large project job interface](#job-tree-interface-for-large-projects). |

### Native probe coverage

`run_growth.sh` and `run_cooking.sh` also accept `FM_ENGINE_BIN` while preserving
the previous engine path as the default. This supports the available native
binary without changing other build layouts. The connected-client growth probe
waits for an ordinary observer before activating the fixture; a disconnected
headless run was observed to deactivate workers, so it is not a substitute for
the client run. All food, seed and fuel assertions still apply. These probes
accelerate bounded crop timers but retain native farming callbacks, drops,
workers and inventory mutations. Any successful result is therefore evidence
of native callback behavior, not a claim that untested real-time crop growth,
weather scheduling, or long-running multiplayer agriculture is complete.

For repeatable failure diagnosis, `run_growth.sh replay` accepts
`FM_VILLAGE_FIXTURE=/path/to/saved-world` and copies that world rather than
modifying it. It uses the rebuilt native engine and an ordinary connected client,
logs task failures and the selected villager's native path trace, and permits
`FM_PROBE_TIMEOUT` to bound the attempt. A replay may begin from a saved pending
state even if the first-cycle checkpoint was not reached; it still has to satisfy
the same eight wheat harvests, native growth transitions, food, seed, fuel and
sapling conditions to pass. Ordinary `restart` and `client` modes retain the
first-cycle checkpoint requirement and the normal default timeout.
