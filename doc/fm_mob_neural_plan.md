# Freeminer neural decisions and inherited mob brains

P5 has a small C++ goal scorer, offline model tooling, and opt-in inheritance that copies a parent's model and can apply a bounded mutation. Use this plan for the model contract, evaluation, and remaining acceptance checks. Keep rules, shadow evaluation, active inference, and inheritance independently configurable. Held-out gameplay measurements are still needed before enabling an active model by default. [Native mob implementation plan](fm_mobs_plan.md), [Current brain API](fm_mobs.md#optional-brain-evaluation)

## Where the network fits

Runtime inference, scoring, model loading and inherited-state management belong in C++. Lua supplies model and species configuration under the [general architecture requirement](fm_mobs_plan.md#general-architecture-requirement). Offline training and evaluation tooling may use Python.

P5 schedules `FmMobSAO::updateDecision()` by distance to players. It senses nearby objects, handles threats and assigned tasks, and works through food, hunting, home, herding, and wandering branches. The optional neural selector scores eligible actions, then dispatches the selected leaf through a species or role-specific native tree. Rules remain available as the fallback. [Native decision implementation](../src/server/fm_mob_sao.cpp)

The C++ neural decision path now dispatches a selected wildlife action through
the behavior tree's neural selector. Its action leaves are gated by a freshly
computed eligibility mask on the server thread; failed or unavailable actions
fall through to the existing rules. Shadow mode reports proposals without
executing them. Every native wildlife mob receives a distinct C++ tree profile;
FMB1, FMB2, and FMB3 can select optional leaves through that profile. Villager
activity and job decisions use separate role-specific FVN1 and FVN2 trees,
while leases, inventory transactions, survival interrupts and route
reservations remain authoritative. Urgent decisions remain in the existing
rule path. Neural inference remains opt-in through each definition's
`brain_mode` and a valid loaded model; a tree profile alone does not enable it.

Wildlife model dispatch now resolves explicit native tree definitions for rat,
grazer, bird, predatory bird, aquatic, aquatic predator, amphibious, and generic
wanderer profiles. Amphibious definitions keep a stable profile while their
per-tick eligibility mask follows current land or water movement. Hunters keep
their species' action mask while using predator leaf priorities. Predators,
predatory birds, and aquatic predators now have separate
leaf orderings as well as separate profile identities: birds prioritize
regrouping and shelter, terrestrial predators prioritize forage, and aquatic
predators prioritize forage and regrouping without promoting shelter above
water movement. These orderings apply to neural dispatch and rule fallback.
Wildlife and NPC activity trees now use the same generic C++ ordered-selector
primitive while retaining profile-specific leaves, masks, and ordering. The
trees share a neural
leaf vocabulary but carry different leaf ordering and action masks; only leaves
with an existing native executor can be eligible. This is an incremental tree
runtime: the neural action is checked and ticked through the native tree, and
the final wander/idle fallback now uses an ordered native selector whose leaves
perform the existing movement actions. Wander and shelter are dedicated native
tree leaves; the wander leaf is shared by neural dispatch and rule fallback.
The neural wander leaf retains its eligibility checks, while the fallback leaf
retains waypoint, arrival, and bird-flight handling. Regroup target validation
and movement now run through a native tree leaf. The forage leaf receives the
current validated candidate and owns approach movement; close-range eating,
reservation, protection, and transactional item or node changes remain in the
existing food executor. Bird, rat, and NPC return-home movement and the rat's
day-rest action now use the same native return-home leaf while their caller
priorities remain in the decision path. Mandatory thermal shelter now runs
through a native tree leaf before optional activities. Threat flee routing now
commits water refuge, den, cover, or direct escape through a native tree leaf
after the existing bounded route checks. Injury recovery now runs through a
native leaf that retains cover seeking, retry, and timed healing. Assigned task
movement now ticks through a shared tree leaf for arrival, progress, escape
jumps, blocked states, and continued travel. Lease validation and task creation
remain in their existing authoritative paths. Bird home roost validation,
candidate scoring, retry, and landing now run through a species-specific native
leaf. Aquatic emergency interruption and preferred-depth/water-seeking actions
now run through separate native leaves at their existing priority points. The
ordered species-activity phase (rest, roost, bird return-home, assigned
movement, and injury recovery), food/hunt phase, and late
home/mating/parent-follow/neural/fallback phase now run through the native
wildlife decision tree. Their priority order is unchanged. `updateDecision()`
now checks mob lifetime and dispatches the root tree; the root owns water
emergency, perception, threat response, thermal, hunt-withdraw, water, food,
species-activity, food/hunt, and late fallback phases.

Generic native mobs now resolve a C++ tree profile too, using the bounded
baseline action vocabulary instead of returning an unsupported empty tree.
Ordinary follow and herd steering run through the shared `Regroup` leaf in the
fallback selector after mandatory parent-follow and mating decisions. FMB1 and
FMB2 retain that neural action; active FMB3 separates configured Follow from
herd Regroup. Activity, food/hunt,
late-decision, and root-priority phases now use dedicated tree dispatch. The
broader wildlife output schema also remains open. Keep FMB1, FMB2, and FMB3 as
loadable formats. Any later schema should add species goals only with matching
native action leaves and eligibility checks. Aquatic feeding remains a
candidate. Do not reinterpret existing FMB1, FMB2, or FMB3 output IDs. Select
new formats explicitly from the configured model header and define saved-model
migration and inherited-brain behavior before enabling them for a species. For
NPCs, continue using FVN1 for
resident activities and expand its action vocabulary independently from FMB1;
villager job leases, inventory transactions, survival interrupts and route
reservations remain authoritative server-side executors.
FMB3 updates the C++ model codec, worker result, snapshot mask, native tree
leaf, async result validation, trace goal names, and Python exporter,
evaluator, trace reader, and trainer as one contract. Keep FMB1, FMI1, FMB2,
and FMI2 decoders available for existing assets and saved mobs. Reject a
model whose schema does not match the action tree instead of truncating or
reinterpreting its outputs. Future outputs must represent optional validated
intents. Aquatic feeding must pass species diet, target, and reachability
checks. Permission/protection checks, callbacks, attacks, and transactional
food commits remain mandatory server-thread behavior after asynchronous
inference.
The C++ fixed-point layer now has output-count-generic parameter, output, and
snapshot types plus generic evaluation and selection. FMB2 has a distinct
seven-output codec (`FMB2`, model version 2, goal schema 2) and a separate
cached worker model/job/result API. Native definitions now accept an explicit
`brain_schema = "fmb2"`, load that asset through the FMB2 cache, and keep it in
a separate per-mob model pointer. FMB2 inherited brains use a separate FMI2
format with seven-output founder coefficients and schema-2 deterministic
mutation; FMI1 remains unchanged and readable. The separate `GoalV2` vocabulary preserves
FMB1 IDs 0 through 5 and reserves ID 6 for Hunt. FMB2 dispatches the six
existing optional wildlife actions through the resolved native tree using its
own asynchronous worker future and the same current-state eligibility checks.
Profile settings can select FMB1 or FMB2 explicitly; FMB2 adds Hunt only after
validated-target identity is carried and rechecked across inference. The
offline mob brain tool now encodes, decodes, evaluates, and selects both
schemas, can emit a zero-residual FMB2 asset, extract schema-tagged datasets,
and replay and verify FMB2 runtime traces. The trainer supports FMB1, FMB2,
FMB3, FVN1, and FVN2 with `--schema`; schema-specific FMB2 inherited-model storage now follows
the same deterministic birth and persistence path as FMI1.
FMB2 trace parsing now rejects Hunt-eligible submissions without a validated
target identity and Hunt results without the same ID/GUID fields required by
the verifier.
FMB3 adds a separate eighth `Follow` output while preserving FMB1 and FMB2
IDs and model files. The resolved tree exposes Follow only when a mob has
configured follow selectors. Async inference returns a generic Follow intent;
the native follow leaf selects the target from the bounded perception snapshot.
FMB3 records that target's active-object ID and GUID with the worker request,
discards the result if the selected identity changes, and revalidates again
before moving. FMB3 uses its own model cache and
worker result schema. Native profile settings, the fixed-point exporter, trace
reader, evaluator, and trainer accept FMB3. Inherited FMB3 brains are not
supported, so definition validation rejects `brain_inherit` with `fmb3`. No
trained FMB3 model or live gameplay evaluation is supplied.

The FMB2 `Hunt` output now also enters a profile-specific native tree
selector. Profiles expose it only when native hunting is configured, and the
eligibility mask includes it only while the validated target remains the same
active object. The Hunt leaf hands off to the existing server-thread hunt
lifecycle for final identity, callback, pursuit and attack checks. FMB1 goal
IDs and dispatch remain unchanged.
The fallback selector now traverses each profile's own leaf ordering instead
of a shared two-action order. Rat, grazer, bird, aquatic, humanoid and generic
trees can therefore carry different fallback priorities while retaining
regroup-before-wander behavior where the previous rule path gave social
steering priority.
The neural snapshot now applies the resolved tree's leaf ordering as a small
profile-specific base-score bias after world-state utilities are assembled.
Its full spread is capped at five percent of the fixed-point score range, so
the tree breaks close choices while stronger food, home, hazard, and regroup
signals retain their influence. This changes neither FMB1 dimensions nor goal
IDs, and the same model can therefore be evaluated under distinct mob trees.
Tree dispatch also distinguishes configured predators and home-bound generic
species from ordinary wanderers. Definitions with a home radius can offer the
existing `ReturnHome` neural action in addition to the rat profile; the live
home, radius and distance checks still gate eligibility, and the same native
home leaf executes the action. Generic definitions now receive the baseline
native action mask instead of an empty profile. The six-action FMB1 schema is
unchanged; additional goals such as hunting or NPC job choice still need a
versioned model schema and their own native action leaves.
Hunt-window withdrawal, outside-hunt return, and ambient NPC home return now
share a mandatory native home leaf that owns their trigger checks, goal
diagnostics, and movement dispatch before optional neural selection.
Hunt candidate gathering and final target selection now run in a dedicated
native tree leaf. It retains faction, relationship, ally-defense/alarm and
assist checks plus stable ranking; target safety/permission validation and the
attack lifecycle remain in the authoritative server-thread path.
The current-target switch rule now lives beside that tree helper and compares
the same defense, assist, attacker-severity and relationship priorities before
canceling an existing pursuit.
Candidate validation now returns an explicit native selection result with
prey, distance and callback-abort state. It retains current-target retry,
territory, water, cover, line-of-sight, player/Lua permissions and protection
checks before the existing pursuit and attack lifecycle runs.
The selected-target tree leaf now owns shore-bank navigation and ordinary
pursuit movement, including route retry and rejection. Warning callbacks,
attack damage and strike-withdraw lifecycle remain in the decision executor.
The selected-target lifecycle is now a separate native tree leaf as well. It
owns hunt identity initialization, target memory updates, warning timing,
callback revalidation, bite scheduling, and the handoff to pursuit or prey
memory. Damage and callback execution remain server-thread authoritative; all
wildlife profiles that can hunt share this leaf while keeping their own tree
eligibility and priority rules.

Ambient humanoids registered with `behavior = "npc"` now resolve a separate
native tree and can use an FMB1 model in `rules`, `shadow`, or `active` mode.
Only idle and wander are model-eligible; current flee, home-return, food,
survival, and other rule-owned decisions retain precedence. Freeminer mob
registration applies a tree-profile model setting in C++ when a definition has
no explicit brain configuration. The profile is resolved using the same
behavior, swimming, amphibious, hunting, and home checks as the native tree.
Available opt-in profiles are `rat`, `cow`, `bird`, `wander`, `aquatic`,
`amphibious`, `npc`, `predator`, `homebound`, and `generic`; each defaults to
`rules`. Rat and cave rat retain their separate settings and inheritance rules.
A definition with an
explicit brain mode or model keeps that configuration.
Native mob summary queries also expose the resolved `brain_tree_profile` beside
the mode and model ID, so operators can inspect each mob's selected tree.
Wildlife `brain_submitted` and `brain_result` traces include the resolved tree
profile. NPC activity decisions also emit a filtered `npc_brain_decision` trace
with the villager or Earth-citizen tree, mode, mandatory state, rule choice,
neural proposal, eligibility mask, quantized inputs, and base scores. Enable the
`brain` trace family to compare shared model assets under different trees;
tracing reads the selector snapshot and does not perform additional sensing.
Active wildlife results are discarded if a mob's resolved tree profile changes
while inference is running. Amphibious mobs keep the same tree identity across
land and water transitions; their action eligibility still reflects current
movement mode. The offline trace verifier also checks that submission and
result profile tags match before accepting a replay pair.

The existing wildlife model can now be explicitly configured for `wander`,
`cow`, and `bird` behaviors as well as `rat`. Native action profiles constrain
the available leaves for each behavior, including a separate swimming profile;
current world and movement checks narrow the mask again before execution.
The ordinary food branch offers forage to the neural selector for these
species. Existing species remain in their configured mode, normally `rules`;
brain inheritance remains limited to the rat behavior. Live behavior and
throughput for the newly enabled profiles require separate measurement.

Villager job execution now ticks an ordered native job tree after checking the
lease. Terminal states precede arrival, travel, and failure branches. The
execution book retains deadlines, receipt sequencing, and lease checks; Lua
still carries out job handlers and durable mutations. FVN2 now selects an
eligible job category before native claim ranking. Category preference does
not replace the lease-checked execution tree: it applies only to the validated
candidate set, and the existing role ordering remains the fallback.

After Lua's eligibility callbacks and native route planning, the claim ranker
now applies a role-specific native job-tree order as its final tie-break for
otherwise equal candidates. Farmer, lumberjack, guard, builder, miner, gatherer,
and general residents have separate job-kind orders. Explicit priority,
reachability, route cost, distance, tool time, and matching job role all remain
ahead of this tree preference. This makes role trees affect actual job choice
without allowing a tree to bypass eligibility or claim leases. FVN2 adds
neural job-category selection while retaining that same native safety and
lease boundary.

Earth-mob schedule classification now runs in the native village brain module.
Lua supplies local calendar values, configured weekday and weekend settings,
and the rain-shelter observation; C++ returns the home, day, or weekend state
and its roam radius. Route creation and environment sampling remain in Lua.
Earth-citizen meal-window and early-meal slot selection also runs in C++; Lua
continues to enforce hunger limits, location, stock, receipts, and feeding. An
eligible meal is now an Earth-citizen `Eat` activity leaf: active FVN1 inference
can select it before the journaled transaction, while rules and shadow retain
the existing automatic meal behavior. The selection is held per meal slot so
the activity cadence cannot change it between route updates. Meal opportunities
request a fresh activity decision despite the normal work-check cooldown; an
active rest or sleep hold still wins.

FVN2 is a separate eight-output NPC job model (`FVN2`, feature schema 3, action
schema 3); FVN1 files and activity output IDs remain unchanged. Its leaves are
farm, build, gather, craft, deliver, visit, other, and any. The context loader
detects FVN1 or FVN2 from the bounded model file and keeps FVN1 activity
selection available for existing assets. Without a separate FVN1 activity
model, an FVN2 context uses the rule activity tree for rest/work cadence, then
evaluates its job model before claim ranking.
The claim stage now passes the validated native candidate list to the FVN2
selector, so only currently available job kinds enter the category mask. A
role-specific native job tree supplies small category base scores and dispatches the selected category.
Native candidate checks still decide availability; claim priority and route
reachability remain ahead of the neural category tie-break, and the existing
role ordering remains the fallback when the selected category has no available
candidate. The active category is cached per resident for 30 seconds to avoid
job churn; if it leaves the current eligibility mask, the model reevaluates
immediately. Shadow mode emits the same bounded input, score, mask and proposal
trace without affecting claims. Earth citizens use the same schema for the
optional weekend or market visit branch: `visit` selects the social visit,
`other` selects the scheduled-work branch, and `any` leaves the route's existing
schedule decision in place. A context accepts an optional second model
filename, so one NPC role can run FVN1 activity decisions and FVN2 job-category
decisions together. Set `fm_village_brain_model` (or its role-specific
`fm_village_brain_<role>_model` form) to FVN1 and
`fm_village_brain_job_model` (or `fm_village_brain_<role>_job_model`) to FVN2.
The shared `fm_village_brain_mode` controls the general villager. Each
profession tree also accepts `fm_village_brain_<role>_mode` with `rules`,
`shadow`, or `active`; an empty setting inherits the shared mode. This allows
model collection for one role in shadow mode while other roles keep their
current rules or active mode. The native context factory resolves these
settings, role-specific model filenames, shared fallbacks, and model headers in
C++; Lua only requests the role's native tree context on the built-in path.
Earth citizens use the same factory with their dedicated Earth-citizen settings
and no village-role fallback. The route module reads its effective mode from
the native context, so configured model policy has one C++ source of truth.
Context creation also returns whether an FVN2 job model actually loaded; worker
and route code skip the job-category bridge for FVN1-only or rules contexts.
Villager role contexts are native Lua userdata, so the claim bridge accepts
those contexts directly as well as table-backed test or compatibility contexts.
For Earth citizens, the FVN2 tree also returns its optional social visit
decision directly; Lua applies it to the existing seat and route transaction.
Earth citizens use `fm_earth_citizen_brain_model` and
`fm_earth_citizen_brain_job_model`. The original single-file FVN1 and FVN2
forms remain valid.

`fm_village_brain_tool.py` can create, inspect and select FVN1 and FVN2 models.
The `activity-dataset` command extracts FVN1 activity traces, while `dataset`
extracts FVN2 job traces. Both can filter by tree and model ID so separate NPC
role trees do not get mixed accidentally. The trainer manifest records the
tree and activity/job model IDs present in each split. The default
`--teacher baseline` labels FVN1 activities from the logged deterministic role
tree and FVN2 jobs from the native category tree; `--teacher proposal` and
`--teacher preference` use neural proposals or committed active selections as
pseudo-labels. The FVN2 preference is not a guarantee of the job eventually
claimed. The trainer validates labels against the eligibility mask, requires
one teacher source per dataset and records that source.
NPC model exports can record a role tree with
`fm_village_brain_tool.py export model.json model.fvn --tree farmer`. The
exporter checks JSON `tree` metadata and writes `model.fvn.tree`; the native
context loader checks activity and job model sidecars against the requested
role before decoding. Use `--tree npc` for one model shared by village
profession trees; it is not accepted for the separate Earth-citizen tree.
The trainer's `--tree npc` filter combines the villager, farmer, lumberjack,
guard, builder, miner, and gatherer traces and records `npc` in the exported
JSON metadata. It accepts only FVN1 or FVN2 schemas.
Existing model files without sidecars remain loadable.
`fm_mob_brain_train.py --schema fvn1` trains six-output NPC activity models;
`fm_mob_brain_train.py --schema fvn2` trains the eight-output network from
scenario-split snapshots. The FVN2 model filename uses the same
per-role NPC job-model settings; the loader chooses the schema by file header.
The legacy model setting can still point at an FVN2 job model when no activity
model is configured. No trained FVN2 model is supplied.

An NPC activity schema is defined in `fm_village_brain.h`. Its `FVN1` model
header identifies feature and action schema 2, preventing wildlife `FMB1`
assets from being decoded as NPC models. It describes rest, work, delivery,
eating, sleep, and social activity and provides rule, shadow, and active
selection with mandatory-action precedence and an eligibility mask. Native tree
definitions give the six built-in villager roles (farmer,
lumberjack, guard, builder, miner, and gatherer) distinct activity leaf orders,
with the general villager profile retained as fallback. Earth citizens have a
separate tree as well. These trees share the FVN1 action vocabulary, eligibility
and mandatory-action safety gates. Neural and rule activity choices pass
through a C++ tree leaf dispatcher. Each tree's leaf order adds a small,
bounded activity score bias, so role and citizen profiles express different
preferences when their rule utilities are close; their existing profile scores
remain dominant. The six built-in villager role trees now produce distinct
Work/Rest bias pairs, so their currently eligible leaves remain role-specific
even while delivery, eating, sleep, and social are masked. Compile-time checks
reject duplicate built-in activity policies. Lua selects a resident's native
context by role and supplies
only the active job count and schedule integration state. One optional FVN1
filename setting per built-in role overrides the shared villager model; an
invalid role-specific file falls back to the shared model while retaining that
role's tree. Role-specific mode settings use the shared mode when empty or
invalid. The Lua binding reads
native residents' HP and hunger from their ObjectRef and
builds the health, satiety, job-availability, and queue-pressure inputs; Lua
supplies the current job count and carries out scheduling and action execution.
The same native snapshot records flee state and task blockage from the SAO,
filling the FVN threat and travel-failure features without another Lua state
query. It also derives normalized distance from the native home anchor when
one exists, using home radius, then sensing radius, then a 32-node default as
the normalization range. The existing mandatory-state classification now also
fills Cargo and Transfer features, which were previously always zero. Urgent
threat, transfer, cargo, carried-item, survival and leased-job actions still
take precedence over optional scoring. Mandatory-state traces now retain those
inputs and the mandatory leaf mask; they are diagnostic snapshots only and do
not invoke the optional neural selector.
The currently executable optional activities are work and rest for villagers.
Earth citizens can also select `Eat` when the native meal-window check finds
an available meal; Lua still validates hunger, location, stock, receipts, and
the feeding transaction. They can select `Sleep` when their accumulated
workload reaches the tree's fatigue threshold. Its C++ executor applies the native sleep pose;
the timing book holds that leaf for 60 seconds, drains workload while asleep,
and then makes the next activity decision so the neural model can wake them.
Mandatory night sleep and wake still bypass optional inference. Carried food
and delivery states also enter mandatory leaves; optional delivery selection
remains masked. Earth citizens expose Social only when the existing
schedule has an open market or weekend venue opportunity. Active inference can
accept or decline that visit before venue-seat reservation and route creation;
the daily choice is retained so repeated route steps do not change it. Social
is eligible only while Work is also eligible; the fatigue rest or sleep gate
continues to take precedence. Rules, shadow, or unavailable inference preserve
the scheduled route decision. The
villager and Earth-citizen trees now have separate fatigue thresholds (0.75
and 0.80 normalized accumulated work) that remove work from the optional
eligibility mask and select the tree's bounded rest leaf. Rules and shadow mode
now create a native activity context without requiring a model file, so both
policies use native fatigue recovery; mandatory work and survival actions still
take precedence. Active mode may choose rest before the threshold when its
model proposes that eligible leaf. Earth-citizen active models may also choose
Sleep at the fatigue threshold, with pose application revalidated by the native
object before Lua receives the selected activity; definitions without the
required sleep animations have Sleep removed from their neural mask. The Earth
route controller defers workplace searches for either Rest or Sleep. Each
selected rest holds
for 60 seconds so the accumulated workload falls below the threshold before
work becomes eligible again. The villager Rest leaf now has a native executor:
it cancels stale path work, clears wander state, and stops horizontal movement;
the Work leaf releases that rest state before Lua continues lease-checked job
acquisition.
The selected NPC activity is also applied by `FmMobSAO::applyVillageActivity`:
Earth-citizen sleep-pose validation and villager rest/work movement state are
owned by the native mob core after the activity tree selects a leaf. Both NPC
trees now apply Rest/Work movement state; Earth-citizen Sleep retains its
separate pose validation and falls back to Work if that pose cannot start.
Villager survival now enters its own ordered C++ selector: pending transfers,
interruption locks, threats, immediate hazards, hunger-versus-thermal deadlines,
thermal recovery, meal continuation, and ordinary hunger each have explicit
priority leaves. The existing journaled Lua meal executor remains behind the
selected survival action, so this tree owns policy order without bypassing
exactly-once inventory and mob receipts.
Villager workers can load an explicitly configured
`FVN1` asset from the world's `mob_models` directory and consult it when idle
with queued jobs and no cargo or transfer. An activity decision is requested at most every
30 seconds; survival, recovery, transfers, cargo and leased work run first.
`shadow` records the neural proposal while committing the rule choice; `active`
may choose rest before the fatigue threshold.
The default is `rules`. A missing or invalid model falls back to rules. No
trained model is supplied. To create a zero-residual model, run
`python3 util/fm_village_brain_tool.py zero WORLD/mob_models/villager.fvn` and
set `fm_village_brain_model = villager.fvn`; use `shadow` mode to observe its
proposals. The tool also exports quantized JSON coefficients and inspects FVN1
files. Earth citizens can opt into the same NPC schema separately with
`fm_earth_citizen_brain_mode` and `fm_earth_citizen_brain_model`. Their route
controller consults it only before looking for a new workplace, with a
six-second retry when active mode selects rest; existing routes and urgent meals
are handled by the schedule first. This citizen pilot reports one available
workplace opportunity rather than a village queue length. Richer observations,
other activities, and live validation remain open.

1. **Run required actions first.** A rat that senses a player or another mob still flees immediately. Run urgent hazards, assigned task movement and an eating action already in progress before consulting the network. Keep mandatory checks for protected nodes, valid prey, terrain, reach, reservations and action cooldowns in the normal server executor. Mating and forced home-return actions also retain their rule-owned priority. For ordinary herd species, offer the neural selector the bounded regroup choice before the lower-priority rule steering branch; `rules` and `shadow` continue through their existing rule behavior.
2. **Build a bounded decision snapshot.** Reuse the existing nearby-object query, food candidates and timers. Describe optional actions with an enum, eligibility, base score, and a target handle or position where needed. Collect candidates without taking an item, changing a node, adding a path job, or advancing the simulation RNG. For the first rat, prioritize the choice between continuing to forage, exploring, and pausing when progress stalls.
3. **Adjust eligible scores.** Normalize base utility to `[0, 1]` and add a bounded residual from the model. Start with a maximum contribution of ±0.10 and stable tie-breaking. Limit switching with a minimum dwell time or score margin. Use the original rule path when the model is disabled, when its evaluation fails, or when the decision has no useful optional choice. Reserve costly path requests for the chosen goal.
4. **Commit on the server thread.** The result is a proposed goal. Revalidate the current mob, target, reach and relevant world state before starting the action. If a worker computed the result, also check its activation identity and decision sequence and discard stale results. Follow the same collision, replication and action code used by rule-based mobs.
5. **Roll out by mode.** `rules` uses the current behavior. `shadow` computes and traces an alternate choice while the existing behavior commits the action. `active` allows the network to adjust optional scores. Pick the mode per world and species. Keep weights immutable after adoption so workers can read them concurrently.

## Versioned inputs, outputs and inference

Start with a fixed **12 → 16 → 6** network. Use ReLU in the hidden layer and clamp the output to the residual score range. The network has 310 weights and biases, with 288 multiply-accumulate operations per decision. A single copy of all 310 parameters occupies 620 bytes when stored as signed 16-bit integers. Use fixed-size arrays and no allocation in the inference loop.

| Input slots | Values |
| --- | --- |
| 1–3 | HP fraction, satiety fraction, signed thermal stress. |
| 4–6 | One nearby hazard value, threat-present flag, nearest threat proximity. |
| 7–9 | Edible food-present flag, nearest edible food proximity, home-distance ratio. |
| 10–12 | Recent path failure, elapsed time in the current goal, current goal eligible flag. |

Define each normalization range in the feature schema. Use sight-range or action-range units for proximity. Encode absence explicitly where needed. For home distance, the home goal's eligibility carries the availability check and an absent home has a neutral distance input. Use normalized climate only for species with that sensor enabled. Shape these inputs from the existing observations, with no extra world scans just for inference.

Use stable output IDs in this order: `idle`, `wander`, `forage`, `return_home`, `seek_shelter`, `regroup`. Mask goals that lack a valid action or target. A rat without a saved home cannot select `return_home`; a rat without a shelter action cannot select `seek_shelter`. Use `idle` only where it is an allowed outcome. Flee and externally assigned tasks remain rule-owned interrupts. Add other goals in a later output schema when the pilot has shown a benefit.

Wildlife decision snapshots now fill `threat_present` and `threat_proximity` from the nearest live object in the existing bounded perception snapshot that matches the species' flee, avoidance-flee, or attacker-memory selectors. Proximity is normalized by the largest sensing, flee, avoidance-flee, and attacker-memory radius. Urgent flee still returns before neural evaluation; these inputs describe sensed targets beyond the immediate interrupt range. No additional object query is made for inference. Active worker results are discarded if either quantized threat input changes before commit. Thermal stress is neutral when the current environment sample is unavailable, rather than reusing a stale heat value from an earlier location.
The older rat-only `brain_observation_partial` record has been removed. Dataset capture uses the complete quantized `brain_submitted` snapshot, which includes the schema inputs, eligibility mask, current goal and base scores.

When a rat with a saved home is beyond its configured `home_radius`, the
snapshot also admits `return_home`. Active mode can select it and uses the
ordinary ground route follower toward the saved home; the goal is masked when
the home is absent or the rat is already within range. This extends the rat
pilot's committed actions to idle, wander, forage, and return-home. Regroup now
has an action commit path for species with herd behavior: the
bounded perception snapshot must contain a same-species neighbor, and the
computed herd center must be farther away than the configured spacing. The mob
routes toward that center and uses its ordinary herd steering while regrouping.
`seek_shelter` is available to physical ground mobs only when a path failure or
an avoided current position creates a shelter need and the bounded nearby cover
search finds a candidate. The server searches the candidates already used by
hunt recovery, requiring supported safe terrain, collision clearance, a loaded
walkable roof, and a safe direct approach. The selected candidate is rechecked
when the worker result is consumed, then the mob follows the ordinary ground
route and stops on arrival. It forgets a candidate after invalidation or a
completed path failure so a later decision can search again. Shelter positions
remain transient and are checked by the live path follower; this pilot does not
infer weather protection. The active worker
request records its eligible-goal mask; if food, home, herd, or shelter eligibility
changes before the result is consumed, that result is discarded and rules
resume. A returned goal is also checked against the submitted mask before it is
traced or committed; accepted results must still match the active mob and
decision sequence. The return-home action rechecks the current home and radius.
When the ordinary route follower reports a failed shelter route, active mode
clears the candidate, stops horizontal steering, and suppresses another shelter
search for five seconds. This prevents a repeated decision from selecting the
same locally valid but unreachable cover cell every decision tick. A new search
can then choose another candidate. Live neural shelter movement and route
validation remain open.

Eligibility checks used while polling a worker result are read-only. In
particular, `shadow` mode does not validate or search for shelter candidates;
its snapshot and result tracing do not initiate terrain scans or mutate the
candidate state. Active mode performs bounded shelter discovery when preparing
an actionable snapshot and revalidates the candidate before commit.

For an exact integer reference implementation, use 4096 integer units per real unit. Clip normalized inputs to their documented ranges and quantize once, rounding to nearest with ties away from zero. Store weights and biases as signed 16-bit integers and start with coefficients bounded to ±8192 units. Use signed 64-bit accumulators. Add the stored bias multiplied by 4096 to the sum of input-weight products, then divide by 4096 with the same rounding rule. Clamp the hidden layer to 0–16384 units and each output to ±4096 units. Compare adjusted scores in fixed-point units with stable tie-breaking. Identical quantized snapshots and model bytes should give identical inference output. World simulation replay can still differ if it produces a different snapshot.

Keep the evaluator and format in a Freeminer-owned module such as `src/server/fm_mob_brain.*`. Store a model format version, input and goal schema IDs, exact dimensions, fixed quantization scale, and a model ID or content digest alongside parameters. Use the existing serialization helpers. Validate length, versions and coefficient bounds before installing a model. An unsupported model falls back to rules with a rate-limited diagnostic. Keep the model format bounded and load from configured server assets. The current loader accepts only a filename (no path separators) from the world-local `mob_models/` directory. Missing, invalid, and unsupported assets fall back to rules without logging arbitrary filesystem paths.

## Training and gameplay evaluation

1. **Record fixed scenarios.** Run seeded rat scenarios with reachable food, blocked food, multiple food sources, failed paths, a player or mob passing through, and a route that opens after an edit. Log quantized features, the eligible goal mask, base scores, action taken, and measured outcomes. Use the existing diagnostics filters and bounded capture settings for training data. `fm_mob_brain_trace_limit` caps accepted wildlife and NPC brain snapshots process-wide per server start; each accepted submission may still emit its paired result or discard trace after the cap is reached. NPC activity snapshots are limited to one per resident every 30 seconds so repeated activity ticks do not crowd out job and wildlife profiles.
   To collect shadow traces before a trained model exists, create a zero-residual model with the matching schema and `--tree`, install both the binary and its `.tree` sidecar in `world/mob_models`, and set the profile mode to `shadow` with that filename. For villagers, use an FVN1 activity model and, when collecting job traces, an FVN2 job model with the role's matching sidecar. Keep `fm_mob_brain_enabled=true` and include the `brain` family in `fm_mob_log_events`. These traces provide rule-baseline labels; they do not claim the zero-residual model improves behavior.

   For example, these commands prepare a cow shadow model and both farmer
   models without PyTorch:

   ```sh
   python3 util/fm_mob_brain_tool.py zero world/mob_models/cow-shadow.fmb \
     --schema fmb3 --tree cow
   python3 util/fm_village_brain_tool.py zero world/mob_models/farmer-activity.fvn \
     --schema fvn1 --tree farmer
   python3 util/fm_village_brain_tool.py zero world/mob_models/farmer-jobs.fvn \
     --schema fvn2 --tree farmer
   ```

   Set `fm_mob_cow_brain_mode=shadow`, `fm_mob_cow_brain_schema=fmb3`, and
   `fm_mob_cow_brain_model=cow-shadow.fmb`. Set
   `fm_village_brain_farmer_mode=shadow`,
   `fm_village_brain_farmer_model=farmer-activity.fvn`, and
   `fm_village_brain_farmer_job_model=farmer-jobs.fvn`. With
   `fm_mob_log_events=brain`, the server writes tree-tagged decisions to
   `debug.txt`; the dataset commands below can then extract each tree's
   snapshots for training.

   To prepare all currently named tree profiles in one pass, generate separate
   assets rather than sharing a sidecar-tagged file across roles:

   ```sh
   for tree in rat cow bird predatory_bird predator homebound wander aquatic \
     aquatic_predator amphibious npc generic; do
     python3 util/fm_mob_brain_tool.py zero \
       "world/mob_models/${tree}-shadow.fmb" --schema fmb3 --tree "$tree"
   done
   for tree in villager farmer lumberjack guard builder miner gatherer; do
     python3 util/fm_village_brain_tool.py zero \
       "world/mob_models/${tree}-activity-shadow.fvn" --schema fvn1 --tree "$tree"
     python3 util/fm_village_brain_tool.py zero \
       "world/mob_models/${tree}-jobs-shadow.fvn" --schema fvn2 --tree "$tree"
   done
   python3 util/fm_village_brain_tool.py zero \
     world/mob_models/earth-citizen-activity-shadow.fvn --schema fvn1 \
     --tree earth_citizen
   python3 util/fm_village_brain_tool.py zero \
     world/mob_models/earth-citizen-jobs-shadow.fvn --schema fvn2 \
     --tree earth_citizen
   ```

   Configure the `villager` assets with the shared `fm_village_brain_mode`,
   `fm_village_brain_model`, and `fm_village_brain_job_model` settings. For
   profession-specific assets, set the corresponding
   `fm_village_brain_<role>_mode`, `_model`, and `_job_model` values. Configure
   Earth-citizen assets with `fm_earth_citizen_brain_mode`,
   `fm_earth_citizen_brain_model`, and `fm_earth_citizen_brain_job_model`.
2. **Build a reference policy.** Check that the model can imitate a scripted teacher in scenarios with known good choices. Where a better policy is needed, fork the same starting scenario to compare different eligible goals. Use outcomes such as food reached within a time limit, time spent stuck, survival and goal switching. A logged action's outcome describes only that action. Hold out whole maps and scenario seeds so the evaluation can detect overfitting. Include rare hazards, contested food and interruptions in the fixed evaluation set.
3. **Train offline and export.** The trainer defaults to a deterministic NumPy/Adam implementation and also supports optional PyTorch training with `--backend torch`. Both use the same two-layer residual network, clipping, masks, and hinge objective. Pin the dataset, seed, backend version and exporter, then compare the trained network with its quantized export before deploying it. Save the export alongside reference snapshots and expected integer outputs. PyTorch documents reproducibility limits across releases and platforms, so use the exported integer fixtures to verify server inference. [PyTorch Linear](https://docs.pytorch.org/docs/2.15/generated/torch.nn.Linear.html), [PyTorch reproducibility notes](https://docs.pytorch.org/docs/2.15/notes/randomness.html)
4. **Compare rules, shadow and active on held-out scenarios.** Measure successful feeding, starvation, time stuck, repeat path requests, goal changes, decision and queue latency, and server step p95/p99 at equal populations and distance tiers. Confirm that configured flee behavior and action checks hold in all modes. Agree on a gameplay improvement and step-time budget before enabling the first model by default. Keep a last-known-good export and a per-world switch to rules.

### Current offline tooling

Neural execution and brain inheritance have a world-level kill switch,
`fm_mob_brain_enabled` (default `true`), in addition to the per-species
`rules`/`shadow`/`active` mode. Setting it to `false` forces registered
definitions to rules and clears configured inheritance, and the worker pool
rejects brain jobs before queueing them. The per-species settings remain saved
and take effect again when the switch is re-enabled. This is a startup
configuration, so changing it requires a server restart.

`util/fm_mob_brain_tool.py dataset` converts filtered `brain_submitted` trace
lines into JSONL snapshots labeled with the zero-residual rule selector. It
preserves each resolved wildlife tree profile; older traces without a profile
are labeled `unknown`. Evaluation reports model agreement by tree, and trainer
manifests record per-tree sample counts so a mixed-profile model is visible.
Each persistent mob GUID becomes a stable 96-bit SHA-256 prefix scoped to the
scenario and species, so dataset records can group one agent without exposing
or linking its server identity across scenarios. Give every independent
map seed a scenario ID and every related scenario template a family ID. Keep all
snapshots from a scenario in one split, and keep whole families disjoint between
training and validation so different seeds of one scenario design cannot leak
across the split. The trainer enforces both rules. Combine the JSONL files, then train and export
with `util/fm_mob_brain_train.py`; NumPy is the default backend, while the
optional PyTorch backend requires an explicitly pinned installed version. It
writes the FMB1 model, JSON parameters, a run manifest, and
up to 100 integer validation fixtures. Mixed-profile datasets can be filtered
with `--tree <profile>` so each wildlife or NPC role model is trained and
validated only on its own behavior-tree traces. The JSON model and manifest
record the requested tree filter and the manifest records the matching
tree/model pairs. During binary export, `--tree <profile>` checks the JSON
model metadata against the intended profile and writes a matching `.tree`
sidecar. C++ checks that sidecar against the mob's resolved tree at load time;
legacy binaries without a sidecar still load. Legacy JSON without tree metadata
can still be exported without that check. The runtime binary layout remains
unchanged. For example:

```sh
python3 util/fm_mob_brain_tool.py dataset train.log --scenario rat-seed-10 \
  --scenario-family hungry-rat > train.jsonl
python3 util/fm_mob_brain_tool.py dataset validation.log --scenario rat-seed-11 \
  --scenario-family contested-rat > validation.jsonl
cat train.jsonl validation.jsonl > dataset.jsonl
python3 util/fm_mob_brain_train.py dataset.jsonl models/rat.fmb \
  --train-scenario rat-seed-10 --validation-scenario rat-seed-11 \
  --tree rat \
  --seed 10
python3 util/fm_mob_brain_tool.py export models/rat.fmb.json models/rat.fmb \
  --tree rat
```

For a dataset extracted from FMB2 runtime traces, add `--schema fmb2` to the
trainer command and write the result to a separate `.fmb2` asset. Dataset
records carry `model_schema`; the trainer rejects mixed or mismatched schemas.

Dataset schema 2 records `scenario_family`; trainer schema 5 records the
backend, resolved training and validation families, and the tree sidecar hash in its
manifest. Tree-filtered models install a `.tree` sidecar for native profile
validation. When the family
option is omitted, the exporter uses the scenario ID as its family for command
compatibility. Supply explicit family IDs to prevent related seeds from crossing
the training/validation boundary. Earlier dataset records without a family are
rejected.

This trainer currently imitates the scripted selector and reports agreement
after integer quantization. Trace-derived snapshots do not contain paired
counterfactual outcomes, so this export alone cannot show improved gameplay;
the held-out rules/shadow/active scenario comparison above is still required.
Trainer schema 5 records hashes for the trainer and exporter source, model,
parameters, and fixtures, along with the Python and backend versions, dataset
hash, and quantized validation agreement. The NumPy backend is deterministic;
the PyTorch backend records its explicitly pinned version. Each artifact is written
through a same-directory temporary file and atomically replaced; the manifest
is installed last and serves as a consistency record for the complete set. A
consumer can verify all artifact hashes before using that training run.

`util/fm_mob_scenario_compare.py` summarizes that comparison from JSONL run
records. Each held-out scenario needs one `rules`, one `shadow`, and one
`active` record with the same population, distance tier, and setup SHA-256.
Shadow and active records must name the same model SHA-256 across every held-out
scenario; rules records use a null model digest. This keeps the paired means
about one fixed model instead of averaging different model versions.
Records include feeding successes, starvation deaths, time stuck, repeated
path requests, goal changes, and server-step p95/p99 in microseconds. The tool
reports per-mode means and paired deltas against rules, and rejects incomplete
triples, mismatched setups, duplicate runs, invalid metrics, and scenario IDs
also listed as training data. Run schema 2 records `scenario_family`; pass each
training family to reject held-out seeds from a family used during training.
Legacy schema 1 records use their scenario ID as the family. For example:

```sh
PYTHONPATH=util python3 util/fm_mob_scenario_compare.py heldout-runs.jsonl \
  --training-scenario rat-seed-10 --training-scenario rat-seed-11 \
  --training-family hungry-rat --training-family contested-rat
```

The comparison is descriptive unless an acceptance policy is supplied. The
policy makes the agreed targets explicit instead of embedding guessed game
balance thresholds in the tool. It requires a minimum held-out family count,
a minimum improvement in both the paired and family-macro feeding deltas, and
maximum per-family regressions for starvation, time stuck, repeated path
requests, goal changes, and step p95/p99. Every field is required and bounded;
the report includes the policy SHA-256 and each failed budget. For example,
replace the illustrative values with the targets agreed for the model before
using `--policy` to decide whether it is eligible for rollout:

```json
{
  "schema": 1,
  "minimum_scenario_families": 3,
  "minimum_active_feeding_success_delta": 1.0,
  "max_active_starvation_deaths_family_delta": 0.0,
  "max_active_time_stuck_seconds_family_delta": 0.0,
  "max_active_repeat_path_requests_family_delta": 0.0,
  "max_active_goal_changes_family_delta": 0.0,
  "max_active_step_p95_us_family_delta": 0.0,
  "max_active_step_p99_us_family_delta": 0.0
}
```

Then pass `--policy acceptance.json` with the run file and training exclusions.
When using a policy, the comparator requires at least one explicit
`--training-family` exclusion; without a policy, it can still produce a
descriptive report from scenario-level exclusions alone. Each report records
the SHA-256 hashes of the run input and comparator source for reproducibility.
Without a policy, output explicitly says `not_evaluated`; a descriptive delta
report is not a rollout approval.

Brain submission and result traces include a process-session nonce. The
replay verifier joins by session, species, GUID, and job ID, so concatenated
logs can safely contain repeated IDs from server restarts. Older traces without
a nonce continue to use a shared legacy session and retain their prior
ambiguity across restarts.

The comparator does not collect gameplay telemetry or establish an improvement
by itself. Populate its input from measured, seeded runs using identical maps,
populations, distance tiers, and gameplay configuration; retain the run
summaries with the model and scenario manifests. Its report includes both the
per-seed paired mean and a macro mean that weights each scenario family equally,
with per-family sample counts and deltas. Review both: related seeds within one
family are useful repeats, not independent scenario designs.

A run record has this shape (repeat it once for each brain mode and held-out
scenario):

```json
{"schema":2,"scenario":"rat-seed-12","scenario_family":"blocked-food-rat",
 "mode":"shadow","population":12,
 "distance_tier":"near","setup_sha256":"<64 lowercase hex characters>",
 "model_sha256":"<64 lowercase hex characters>",
 "metrics":{"feeding_successes":18,"starvation_deaths":0,
 "time_stuck_seconds":24.5,"repeat_path_requests":3,"goal_changes":42,
 "step_p95_us":1800,"step_p99_us":3100}}
```

Use ordinary C++ for the server inference and Freeminer's existing RNG for mutation. Benchmark an optional ONNX Runtime backend only if larger graphs or batching become useful. Configure its CPU threading to fit the existing mob worker budget if a future backend uses it. [ONNX Runtime thread management](https://onnxruntime.ai/docs/performance/tune-performance/threading.html)

### Personality, experience and optional goals

Use inherited traits and learned preferences to vary choices among already eligible actions. A cautious animal may favor known shelter and a curious one may choose a safe new destination. Villagers can develop work preferences from successful jobs, familiar partners and reliable routes. Keep learning evidence as bounded, versioned state such as recent outcomes, preference strengths and familiarity. Update confidence only from observed outcomes and decay outdated memories.

Start with bounded rule-based preference adjustments. If a later neural schema uses these inputs, define the features and goals explicitly, train on varied individuals and habitats, and evaluate against rules and shadow mode. Select optional play, social activities, exploration or cooperation only when the relevant action exists and needs permit it. Mandatory survival decisions, species-specific fear, protection, inventory accounting and job dependencies remain authoritative. Existing inherited models continue using their compatible feature schema.

Compare fixed preferences, experience-based adjustments and inherited models in repeated worlds with changing food, weather, social encounters and village work. Measure meaningful activity diversity, survival, goal stability, successful task completion and latency. Inherited brain tests should verify that varied personalities and learned behavior remain reproducible across save and reload. Personal experience begins fresh at birth, while compatible inherited weights and shared community knowledge follow their established persistence rules. [Shared encounter design](fm_mobs_plan.md#emergent-encounters-and-a-changing-world)

## Copy and mutate a brain at birth

Begin with one-parent copying. Use it for an asexual test species or choose one compatible parent's brain in a two-parent birth. Select that donor using the saved birth ID and canonical parent ordering. Both parents can contribute ordinary inherited traits through the existing reproduction design. Whole-brain copying preserves the relationship between the hidden units and output weights. Defer mixing network weights until a test shows that the parents' models can be combined without disrupting behavior. [Reproduction and inherited traits](fm_mobs_plan.md#reproduction-and-inherited-traits)

Represent the individual's inherited model as an immutable parameter block with an originating founder model ID or digest. New wild spawns can share the configured founder model. At birth, derive the child from the donor's actual current weights, carrying forward existing changes. Give the child fresh action state, needs and personal memory. Its model changes only at birth in the first version.

| Starting mutation limit | Proposed value |
| --- | --- |
| Coefficients eligible to change | Begin with allowlisted output-layer weights and biases for optional goals. |
| Coefficients changed per mutation | One selected coefficient. |
| Step magnitude | 8–32 quantization units, about 0.002–0.008 in real units. Choose sign with equal probability for coefficients away from bounds. |
| Lifetime range per coefficient | At most ±256 units from the immutable founder value, also within the global coefficient bound. |
| Whole-model drift | At most 1024 quantization units of total absolute difference from the founder. |
| Mutation enablement | Species opt-in. Start mutated births at one change per eligible birth in controlled tests and expose a configurable probability for gameplay. An exact-copy mode uses probability zero. |

Apply the operation in a pure function that takes the immutable donor, founder reference, settings, and a stable birth identity. Reuse `PcgRandom` with a documented, versioned seed derivation from the world seed, birth ID and donor ID. The current mutation draw uses versioned `FMMOBBR1` domain separation over the birth ID and donor model ID before seeding `PcgRandom`; this prevents accidental overlap with unrelated RNG uses while preserving deterministic replay. Use integer draws and a stable order of eligible indices. Draw the mutation, apply the bounds, and retry a small fixed number of times if the clamp produces no change. It is valid for a child to keep an exact copy when no admissible mutation remains. Check both individual bounds and the aggregate drift budget. A donor coefficient of 1200 can become 1224 after a draw of +24. The other 309 coefficients stay the same. Verify the donor's bytes are unchanged after every copy. [Freeminer RNG](../src/noise.h)

### Persistence and transaction order

1. Reuse the birth system's eligibility, reservation, placement, and population checks. Give every committed birth a stable ID. Prepare the child ID, final model bytes and model digest before trying insertion. Reusing an in-flight birth ID reuses the same model even if definitions or settings have changed.
2. Save a versioned native mob brain field containing the model schema, founder identity and the child's final coefficients. A complete parameter block uses 620 bytes plus metadata, so start with a full saved block for mutated offspring. Shared unmutated models can reference a pinned founder revision. Preserve the full inherited block on reload even if the founder asset is temporarily unavailable. A valid block can still be evaluated, and new mutations that need the founder bounds can wait.
3. Publish the child and apply parent costs through the birth transaction. Make retries idempotent by child and birth ID. Failed placement discards or defers the pending result without charging parents. For independent save records, record the proposed child model and replayable parent costs in the birth intent before publishing them. Apply costs once after insertion and reconcile partial commits after restart.
4. Older saved mobs use the current explicitly configured founder or rule mode when they have no inherited model. Keep future model formats recoverable in stored data and report the fallback. Permit explicit model migration only after checking its feature and goal schemas. A model change at registration leaves a previously inherited compatible model reproducible through its saved coefficients and founder version.

### Compare exact copies and mutated offspring

Run a seeded multi-generation scenario under the same food, threat, reproduction and population rules with exact-copy and mutation-enabled cohorts. Check that copies with the same input produce the same output and that different birth IDs can produce different bounded offspring. Measure survival, foraging, time stuck, births, mutation outcomes, score differences, and whether behavior remains varied as lineages approach their drift limits. Tune magnitude and limits against those measurements before allowing more coefficients to change. Reproduction uses ordinary gameplay eligibility throughout the experiment.

## Diagnostics and acceptance stages

At verbose level, log mode changes, fallback reasons and committed births with founder or parent and child model IDs. At filtered trace level, record quantized inputs, base scores, mask and residuals, proposed versus committed goal, and mutation index and applied delta. Keep entries correlated by decision or birth ID and apply the existing logging filters and rate limits. Store full model bytes in the model artifact or saved state. [Mob logging requirements](fm_mobs_plan.md#logging-decisions-and-events)

Committed birth trace records now include whether a brain mutation was applied
and, when it was, the changed parameter index and signed delta. These fields use
the existing reproduction trace filter and are emitted only after the birth
commits.

The privileged `/mob_info` output reports each nearby mob's configured brain
mode, currently loaded model ID (zero when no model is loaded), and whether its
current model was supplied as inherited state. Inherited offspring models keep
their current and founder coefficients in the inherited model fields introduced in static-data version 10, so
they can still be evaluated and bounded mutations can continue after reload.
This does not establish that the model improves held-out gameplay.

**Current birth path.** A stable birth ID selects a compatible donor and seeds the configured mutation before child insertion. The resulting coefficients are saved with the child. Births use the shared reproduction journal and parent receipts. See the core plan for participant checkpoints, retry behavior, and recovery locks. Live crash/restart injection and multi-generation gameplay measurements remain open. [Birth persistence and replay](fm_mobs_plan.md#reproduction-and-inherited-traits)

No held-out rules/shadow/active gameplay run summaries are currently recorded.
The comparison tool and schema are ready, but do not treat its existence,
teacher imitation agreement, or unit tests as evidence of improved feeding,
survival, time stuck, route stability, or server-step cost. Keep the rat in
rules mode until complete same-setup triples from disjoint scenario families
are checked against the agreed improvement and performance budgets.

`TestFmMobReproduction` also reconstructs a prepared entry after both parent
receipts have already been applied, then runs replay and checks that hunger,
counters stay unchanged, deferred locks are cleared, and the journal is removed.
It also omits a parent from the active set, confirms the intent remains, then
restores that parent and retries successfully. These in-memory cases cover
idempotent post-charge replay and missing-participant retry; they do not replace
process-level crash/restart injection.

The mutation unit test now runs a deterministic lineage for 5,000 birth IDs,
checks that the donor is unchanged and each child changes at most one eligible
coefficient by 8–32 units, validates the founder and total-drift bounds, and
round-trips each generation through inherited-model serialization. This checks
the mutation mechanics, but does not replace crash-recovery or gameplay
measurements.

| Stage | Deliverable | Acceptance |
| --- | --- | --- |
| 1 | Read-only candidate snapshot, stable goal IDs, model codec and C++ evaluator. | Golden integer fixtures match exactly. Bad schema, dimensions, truncation or coefficient bounds fall back cleanly. Rules mode keeps the current rat actions. |
| 2 | Offline export, rat shadow mode and active score adjustment. | Identical snapshots replay across inline and worker modes. Tests cover threat interrupts, blocked goals, lost targets, stale results, and failed food commits. Held-out gameplay and performance meet the chosen targets. |
| 3 | Exact brain copy at birth with persisted identity and model state. | Save and reload reproduce the same bytes and inference. No duplicate offspring or parent cost after handling a retry and replaying an interrupted birth. |
| 4 | Bounded, deterministic mutation on copy. | Mutation bounds hold at every coefficient and after many births. The donor stays unchanged. Identical birth inputs yield identical bytes, and gameplay remains stable across multiple generations. |

Species rest decisions now run through a native behavior-tree leaf. The leaf owns
heat-rest cover validation and shade movement, plus rat den rest, while retaining
their previous priority after food and carried-food checks. This is a shared
C++ action implementation; species definitions and current state determine which
rest branch can run. Other inline priorities in `updateDecision` still need
migration before the wildlife brain is fully tree-driven.

Follow-target selection runs in a native behavior-tree leaf using the existing
bounded perception snapshot. It retains selector matching for native
species/factions/groups, Lua entities/groups, and callback-authorized players;
identity revalidation, target dwell/switch margin, tracing, and movement remain
part of the leaf. FMB1 and FMB2 preserve the shared `Regroup` path. In active
FMB3, `Follow` is a separate tree capability and output; `Regroup` remains
available for compatible herd steering. Shadow mode keeps the shared rule path
while reporting the separate FMB3 proposal.

Herd steering now runs in a native behavior-tree leaf after follow selection.
The leaf retains the bounded compatible-neighbor scan, vertical and horizontal
range checks, spacing correction, and center-seeking movement. Neural selection
still precedes this optional rule leaf; separating herd membership/spacing as a
mandatory branch from center seeking as a selectable action remains future work.

The FMB1 and FMB2 `regroup` output dispatches a coordination leaf that first
tries the species' configured follow selectors and otherwise regroups with a
compatible herd. The selector mask enables it only when follow behavior is
configured or a herd target is currently available. Aquatic and humanoid
profiles can use the leaf when configured. FMB3 separates Follow while
preserving the earlier output IDs and model formats.

Juvenile parent following now runs through a native social tree leaf immediately
after mating and before optional neural choices. It resolves parents only from
the bounded active perception snapshot using persistent parent GUIDs, and moves
toward a living matching parent only when outside the configured distance.

Hunt withdrawal is now a dedicated native tree leaf. It remains mandatory while
its timer is active, after urgent thermal safety and before water navigation;
the neural selector cannot override an active withdrawal.

Dropped-item forage candidate selection now lives in `findBestFoodItem` in the
native food subsystem. It scans the existing bounded perception snapshot and
keeps reservation, failed-location, diet, den-cache exclusion, reachability,
and radius filters together. The decision path passes the chosen object into
neural evaluation; pickup, protection checks, callbacks, paired transfer commit,
and eating remain in the authoritative server-thread executor.

Within one neural decision tick, herd-target availability is now computed once
and reused for the eligibility mask, stale-result validation, and regroup base
score. Rules mode and missing-model fallback skip this extra scan entirely.
The next decision tick rebuilds the value from its fresh perception snapshot.

Neural results and rule fallback now share one wildlife action-leaf executor.
Species-tree eligibility remains the gate, while each leaf implementation is
centralized for idle, wander, forage, return-home, shelter, and coordination.
Fallback-specific idle bookkeeping remains in the same executor and preserves
its prior velocity behavior.

Node-food action selection now has its own native tree leaf after dropped-item
selection. It owns target-state cleanup, movement, and initial reservation setup;
`continueFoodAction` still revalidates protection, reach, node identity and
mutation at commit time. This keeps both food target types on shared native
forage actions without moving the transaction boundary off the server thread.

Hungry rats now route den-cache retrieval through a dedicated native tree leaf
when the den is closer than dropped or node food. It only steers or stops at the
den; actual cache item pickup remains in the existing carried-food transaction
path with its protection and durable transfer checks.

The active/shadow neural snapshot now evaluates current avoidance hazard once
per decision and reuses it for shelter eligibility, shelter base utility, and
the hazard feature. Rules mode and missing-model fallback skip the extra check.
This avoids repeated collision-volume node scans while keeping each new tick
fresh against the live map.

Combat's nearby ally snapshot now runs through `collectHuntAllyCandidates`, a
native tree support node shared by defense and assist selection. It preserves
faction matching, active-target preference, the 64-object scan bound, and the
16-ally result cap. Alarm collection and later exact attacker, retaliation,
territory, protection, and prey identity checks remain in the combat executor.

Hunt target priority switching and candidate revalidation now use native tree
support methods. Shore pursuit and ordinary chase steering run through a native
hunt pursuit leaf. Remembered prey investigation also runs through a native
leaf with the same hunger/retaliation gate, territory and protection checks,
arrival handling, and route failure cleanup. Bite effects, callbacks, and
target damage remain in the authoritative combat executor. These migrations
apply to all species using the shared wildlife decision tree; species still
select different eligible trees and goals.

Threat perception now runs through a shared tree decision node. It owns bounded
candidate classification, nearest-threat selection, audible alarm selection,
attacker memory refresh, and flee-goal diagnostics. The urgent flee action
still commits alarm publication, task interruption, refuge choice, and movement
through the existing executor and native action leaf.

Flee refuge evaluation now runs through a second shared tree node. It checks
aquatic refuge, safe cover paths, and validated den escapes and returns the
ranked route facts to the urgent flee executor, which retains the interruption
and movement commit.

The shared forage and hunt selection branch now ticks through one native tree
node for all mob profiles. It owns food candidate selection and goal reporting,
neural forage dispatch, item and node forage execution, ally defense and assist
target choice, warning callbacks, attack and withdrawal, and remembered-prey
fallback. The node returns whether it consumed the decision so mandatory home,
mating, parent following, and idle fallback keep their existing priority order.

Perception preparation now runs through a tree support node as well. It
computes the per-mob sensing radius, refreshes the bounded object snapshot on
its established cadence, refreshes hazard snapshots at their separate cadence,
and removes stale or out-of-radius objects before downstream decision nodes
read the snapshot.

After mandatory combat and survival handling, wildlife now ticks a native
short-circuiting priority selector for home return, mating, parent following,
neural choice, and the species-profile fallback tree. Higher-priority leaves
stop the selector as soon as they consume the tick.

Earlier optional phases now use the same ordered selector form: thermal safety,
hunt withdrawal, water navigation and ongoing food actions run first; then
species rest, roost, bird home return, assigned task movement, and hunt recovery
run in their existing order. Their condition and timer updates stay adjacent to
the corresponding leaf, making each species decision chain explicit in C++.

Each decision now begins with a shared native preparation node that validates
the retained retaliation target and resets per-tick goal and food-selection
state before perception and species-specific tree evaluation.

When perception selects a threat, a single native threat-response node now
publishes alarms, interrupts mating/task/food actions, sets the flee goal,
evaluates refuge routes, and dispatches flee movement in the same order as the
previous inline branch.

Food need and species activity eligibility now come from native tree support
nodes. Food need is evaluated before carried-food continuation; rat den
collection eligibility and activity-time state are evaluated afterward, at the
same points as before, so activity leaves receive a consistent per-tick state.

`fm_village_brain::ActivityTimingBook` now owns the villager and Earth-citizen
per-resident 30-second evaluation cadence, profile-specific active-rest hold,
and 60-second proposal log cadence. Lua consumes each native result before starting
its existing job or route handler; timing state is bounded to 4096 active
identities per model context with least-recently-used eviction.
It also owns each Earth citizen's committed neural meal and social choices by
GUID and schedule day (meal choices also include the meal slot), so route state
no longer carries those brain decision caches.

`tick_activity_brain` now combines that timing gate, native snapshot creation,
rule/neural choice, profile-specific activity-tree eligibility, and selected
leaf dispatch in the C++ village-brain module. The Lua API bridge now only
collects resident health and satiety and translates the returned activity for
the existing handler. The worker no longer duplicates the nonempty-job check;
the C++ tree handles the empty or invalid job case after Lua's transfer, cargo,
and quarry-return preemptions.

Villager and Earth-citizen activity timing now also retains each resident's
last selected tree leaf. The NPC snapshot feeds the previous activity into
the scorer's current-choice input, reports whether that activity remains
eligible, and normalizes elapsed activity time to the existing 0–1 feature
range over five minutes. This uses the FVN1 schema's existing fields and lets
both NPC trees make neural proposals from activity continuity as well as
health, satiety, and job pressure.
NPC selection also applies a fixed one-thirty-second-scale switching margin,
so an equal or marginally higher score does not churn a resident away from
their current eligible activity every 30-second evaluation.
The two NPC profiles now carry distinct native tree policies. Villager
queue work uses 0.60 versus 0.55 for rest; Earth-citizen workplace search uses
0.65 versus 0.55 because that tree is only consulted during an open work
window. `pilot-snapshot --tree` emits the matching profile scores and fatigue
eligibility mask for offline model inspection. Both profiles hold a selected
rest for 60 seconds so recovery drops accumulated workload back below the
profile threshold before work becomes eligible again.
The NPC timing book also supplies a bounded fatigue feature: it accumulates
work-leaf seconds up to ten minutes and drains by elapsed rest-leaf seconds.
The pilot snapshot tool can set this value, activity elapsed time, and current
activity explicitly for offline scoring comparisons. For Earth-citizen
snapshots, `--eat-available`, `--sleep-available`, and
`--social-available` add the corresponding context-dependent candidates and
their role-tree score biases. Sleep remains masked until the fatigue threshold;
social is offered only while Work is eligible and masks Rest, matching the
native candidate construction. For example, `pilot-snapshot 12
--tree earth_citizen --fatigue-units 3400 --eat-available
--sleep-available --social-available --current work` prints the full candidate
mask and scores for inspection. These flags describe runtime facts supplied by
the caller; they do not infer meal, sleep, or social availability from the
other snapshot inputs.
The villager worker now always queries the native activity tree when its
context exists and passes transfer, carried-item, cargo-delivery, and quarry
return states as typed mandatory interrupts. The C++ tree skips optional timing
gates and inference for those states; the native timing book records mandatory
work and delivery activity without building a neural snapshot.
Lua continues to own the corresponding inventory and transfer handlers. This keeps optional
model choices below the live worker preemption rules while making the mandatory
gate part of the native brain API.
Those interrupt states now dispatch to dedicated mandatory Work or Deliver
leaves through a separate tree mask. They remain unavailable to optional model
selection until native standalone executors and their safety gates exist.
Only the villager job tree exposes mandatory Deliver; carried items dispatch as
Work because they include build materials and tools rather than meals. The
Earth-citizen route tree exposes mandatory Work because it has no
resident-inventory handler. Eat remains masked until a native meal executor
owns food consumption.
Compile-time profile checks now require unique leaf IDs, masks contained by the
declared tree leaves, bounded base scores, and a positive rest hold.
The Lua bridge now maps every FVN1 activity ID, including currently masked
Sleep and Social leaves, so adding a native tree action cannot silently become
a nil Lua result.
An interrupt that replaces a selected Rest leaf clears its hold deadline;
the stale deadline cannot make the actor re-enter Rest after mandatory work.
Rule choices, cached Work/Rest timing gates, and invalid or empty-queue fallback
now all dispatch through the selected NPC tree's leaf mask. No activity result
can bypass that profile's native tree dispatcher.
When a selected rest leaf's profile-specific hold expires, the timing book
records the return to work at the hold boundary. The next evaluation therefore
sees the actual current leaf and elapsed work time instead of stale rest state.
An empty villager job queue now remains an optional `Work` leaf, where Work
means continue the Lua scheduler's existing idle-planning path. The native tree
can therefore select Rest during idle periods as well as between queued jobs;
idle Work decisions defer the next neural evaluation without accumulating fake
workload, while a selected Rest still updates fatigue and honors the rest hold.
The timing book tracks active work explicitly, so a Work activity label left at
the end of a rest interval does not accrue fatigue during idle scheduler time.
If the next scheduler update arrives after the rest deadline, the timing book
drains only the interval spent resting; it does not guess that the later gap was
work before the worker has checked for a job.

Wildlife model action eligibility now comes from a named native tree support
node. It intersects current food, home, shelter and regroup facts with the
resolved species tree's allowed leaves. The same node validates pending worker
results and builds new snapshots, so asynchronous inference cannot be applied
against a different species mask or changed world state.
FMB2 now offers Hunt only after the server's ordinary candidate validation has
produced a live target. Its base utility grows with target proximity, with
additional preference for predator and predatory-bird trees; FMB2 residuals can
still adjust the choice. The pending decision retains the prey ID and GUID and
is discarded if that candidate changes before inference returns. The server
continues the existing warning, pursuit, and attack lifecycle after Hunt wins.
