# Native mobs in Freeminer

Freeminer's native mob runtime uses a server `LuaEntitySAO` subclass and the
normal generic active-object packets. Species definitions stay in Lua; movement,
health, decisions, food consumption, level sampling, and static state are owned
by the server. Native mobs coexist with Lua entities and are not registered with
Mobs Redo.

## Sample species and commands

The separate `freeminer_mobs` game mod registers `freeminer:rat`, `freeminer:cow`,
`freeminer:bird`, `freeminer:reed_bird`, `freeminer:cave_bat`, `freeminer:gull`, `freeminer:rabbit`,
`freeminer:snow_hare`, `freeminer:dune_hare`, `freeminer:sheep`,
`freeminer:highland_sheep`, `freeminer:cliff_goat`, `freeminer:fish`,
`freeminer:clownfish`, `freeminer:shark`, `freeminer:deep_water_shark`, `freeminer:wolf`,
`freeminer:snow_wolf`, `freeminer:rock_hyrax`, and `freeminer:npc`.
Highland sheep reuse
sheep behavior and assets, and naturally spawn only in the Default Game
`tundra_highland` biome at y=47 or above in a colder temperature range. They
seek heat 0–14 while remaining within their home radius. Reed birds reuse the
bird model and flight behavior, eat dropped seeds and flowers,
browse reachable flower nodes, and spawn sparingly beside water in humid Default
Game shore biomes. Both wolf variants scavenge items in the `food_meat_raw` and `food_meat` groups
and can hunt
native cows, sheep, cliff goats, rabbits, snow hares, dune hares, and
registered Mobs Redo sheep that are neither owned nor tamed.
Their natural spawn rules are nighttime-only. Player hunting is off by default; set
`fm_wolf_hunt_players = true` and enable global `enable_pvp` to allow it. The
species callback, target visibility, and protection checks still gate pursuit
and every bite.
Native cows drop `freeminer_mobs:raw_beef` through their death callback; it is
an ordinary item stack that can be collected or scavenged.
Sheep and fish similarly drop raw mutton and raw fish. Sharks can hunt the two
native fish species; they do not attack players. Fish and sharks steer locally
in open water and use a bounded asynchronous 3D route through loaded water when
an obstruction blocks their next move.
Rats, cave rats, cave bats, rock hyraxes, cows, birds, rabbits, snow hares,
dune hares, sheep, cliff goats, both wolf variants, fish, and the deep-water
shark have bundled natural-spawn
rules. Dune hares
spawn on sand in hot, dry Default Game desert biomes and both wolf variants hunt
them. Cliff goats spawn on highland stone from y=47 and use shorter drops than
sheep. Rock hyraxes spawn sparsely on stone in three Default Game surface
biomes, forage leaves and flowers, search a 16-node radius for a stone den, and
flee configured predators. Fish and clownfish spawn only in loaded safe-water
columns 1–8 nodes deep; clownfish are restricted to warm `rainforest_ocean`.
Ordinary sharks spawn sparsely in `rainforest_ocean` and `savanna_ocean`, in
loaded columns 8–24 nodes deep. Gulls and NPCs are explicit-spawn species.
Ordinary sharks return toward their configured 8–24-node
water-depth band after leaving it; the deep-water shark seeks 24–48 nodes and
spawns sparsely in cold-ocean biomes with a minimum 24-node water column.
`/mob_spawn [species] [count]` creates mobs near the administrator if locations
have support and clearance. Count defaults to one and is limited to 100 per
command; `/mob_spawn 5` spawns rats, and `/mob_spawn wolf 5` requests five wolves.
Short names resolve to the `freeminer:` species; a fully qualified name can
select a species from another mod. Population limits can reduce the number spawned.
When a clear candidate is rejected by `core.add_native_mob`, the command now
reports the specific population bucket and current/maximum count (world, wild or
managed category, species, region, or mapblock), when that was the rejection.
Other insertion failures include a reason code; obstruction-only failures remain
reported as unavailable placement.
`/mob_info [species] [radius]` reports up to eight nearby matching mobs' GUID
within a radius of 1–128 nodes (default 64); either argument can be omitted,
then HP, hunger, level, growth
scale, growth age and duration, maturity status, distance tier, current goal
and target, decision failure, heat, exposure, legacy goal hints, birth identity and
parent GUIDs, swimming immersion sample and water rescue state, and recent
spawn rejection counts. For each failed natural-spawn attempt, the reported
reason prefers a more specific rejection over empty ground probes.
`/mob_level [species]` samples the
deterministic level field at the administrator's position.

`/mob_birth_journal <node_x> <node_y> <node_z>` inspects pending birth intents
in the loaded mapblock containing those node coordinates. It reports birth IDs,
species, phase, and parent count; unreadable journals are reported as preserved
data. `/mob_birth_replay <node_x> <node_y> <node_z>` queues replay only when that
mapblock is active and contains a valid recognized birth journal. It does not
edit or quarantine journal data.

Natural spawning is enabled by default. Set `fm_mob_natural_spawning = false`
in `freeminer.conf` to disable it by default. The setting is read when a world
has no per-world override; `/mob_natural_spawning enable` or `disable` stores a
persistent override for that world. Use `/mob_natural_spawning default` to
clear that override and follow the setting again, or `/mob_natural_spawning
status` to inspect the effective state.

An owning game mod can disable one registered generic natural-spawn rule with
`core.set_native_mob_spawn_rule_enabled(species, false)`. It returns `true` on
success or `false, reason` if the species has no registered rule. This is for
handing a species to a specialized population scheduler; it does not change the
global natural-spawning setting or existing mobs. Earth disables the generic
rabbit rule and uses its mapped meadow and grassland anchors as the single
rabbit scheduler.

The global `fm_mob_max_active` setting caps new native mobs (default `400`).
`fm_mob_spawn_attempts_per_cycle` selects up to this many species and nearby
player combinations per cycle (default `3`, clamped to `1..16`). Each selection
advances a deterministic three-dimensional mapblock grid around the selected
player, deduplicating blocks visited in the same cycle, then samples up to three
columns near that block's center. Cells that cannot intersect the largest spawn
distance are skipped. The cursor revisits the remaining grid fairly across
cycles. Up to 4096 active candidate mapblocks discovered in player regions are
also retained in a rotating in-memory union across spawn cycles; up to eight
cached blocks are considered per attempt before scanning new offsets. Blocks
are discarded when they become inactive or move outside every player's maximum
spawn radius. `/mob_info` reports its current occupancy and 4096-block cap.
This cache is rebuilt after restart. A species/mapblock pair
attempted in one pass is skipped for the next pass. Only positions within the
rule's distance band of the nearest connected
player are eligible. The scheduler runs every ten seconds, rotates between connected
players, and never loads terrain for a candidate. Before spawning a
ground mob, the scheduler rejects liquid or damaging nodes across its adult
collision volume, checks support at the adult footprint's corners, and checks
protection at the supports and throughout that volume. These checks do
not guarantee that later movement stays out of protected
areas. Population, category, species, and per-block limits are checked again
by the C++ spawn API. A spawn rule can give a natural species a category and
shared category cap; every rule using that category must use the same cap. The
shared cap counts active wild mobs and saved wild mobs in mapblocks currently
held in the map cache. Managed non-wild residents do not use this wild quota;
they still count toward the existing world and species limits. A definition can
also assign `managed_category` and `managed_max_category_population`; that cap
counts active and saved non-wild mobs across the same map cache. Every
definition in a managed category must use the same limit. Species caps count
active mobs and stored native-mob records across mapblocks currently held
in the map cache; stored mobs in the candidate
block also count toward its per-block cap before activation. Mapblocks not
currently held in the cache are not scanned for the world-wide count. Restored
persistent mobs are retained
even if their existing population is above a newly lowered cap; the cap
prevents additional spawns.
Spawn rules may request groups of 1–16. Members are attempted near the same
candidate block, and the group stops when a member cannot find a valid site or
a C++ world, category, species, mapblock, or region cap rejects it. Each member
passes the ordinary placement checks; the default group size is one.

Native mob AI and stat update tiers use the nearest connected player's 3D
distance. Defaults are 32 and 64 nodes for the near and middle boundaries,
with 0.25/1/4 second decision intervals, 0.5/2/8 second perception intervals,
and 1/2/4 second stat and weather intervals.
Configure `fm_mob_near_distance`, `fm_mob_mid_distance`,
`fm_mob_tier_hysteresis`, `fm_mob_tier_update_interval`, the three
`fm_mob_*_decision_interval` settings, the three
`fm_mob_*_perception_interval` settings, and the three
`fm_mob_*_stats_interval` and `fm_mob_*_weather_interval` settings in
`freeminer.conf`. Stats and weather intervals are bounded to four seconds.
`fm_mob_decisions_per_step` sets the world-wide decision quota per server
step; it defaults to 128. Queued decisions are served in a rotating
near/mid/far and wild/managed pattern with FIFO ordering within each class, so
an overloaded area or population cannot permanently starve distant mobs or
managed residents. The quota can delay decisions when the world has more due
mobs than the configured budget.
Moving assigned tasks and active engagements stay in the near tier. Settings
are sampled once when the first native mob updates, so apply changes before
starting the server. Nearby-object snapshots use their own interval and retain
at most the 128 nearest objects. Each decision prunes removed and out-of-range
objects from the cached snapshot; actions still revalidate target identity and
world state. Hits, interactions, task starts, and tier promotion request a
fresh snapshot. This bounds how soon new arrivals can be sensed to the
configured interval. Weather sampling and thermal updates also use their own
timer. The environment captures connected player positions once before active
objects step and builds a balanced 3D k-d tree. Each mob queries the tree for
its nearest player when its tier refreshes, avoiding a full player-list scan
per mob.

Wild mobs age only while active. After 30 active minutes, a wild mob starts a
two-minute despawn grace after remaining more than 96 nodes from all players.
The timer pauses between 88 and 96 nodes and resets only within 88 nodes, which
adds an eight-node return hysteresis. The age and despawn grace are persisted;
unload time does not advance either value. Explicit
spawns use the resident lifecycle rather than the wild despawn timer; use
`initial_properties.static_save = true` for persistence across unload or restart.
An active static native mob refreshes its block record every 30 active seconds
when its payload or saved position changes, and marks the affected block for
writing. Crossing mapblocks moves that active record to the current block.
Orderly deactivation writes the latest payload through the normal lifecycle;
an abrupt server stop can still lose changes since the last checkpoint.

For swimmers, `out_of_water_grace` sets how many active seconds they may spend
outside safe water before `out_of_water_damage` applies hit points per second.
Safe water must cover the full collision box. Both values default to zero, so
stranding damage is disabled unless configured. Returning to safe water resets
the exposure timer and fractional damage; both values persist with the mob.
`water_depth_seek_min` and `water_depth_seek_max` optionally define an inclusive
depth band, in nodes below the local water surface. Configure both fields for a
bounded band; they are limited to 0–48 nodes and apply only to swimmers. Outside
the band, this goal takes priority over normal food and hunting behavior after
threat and urgent temperature handling. It searches at most 48 nearby candidate
positions for loaded full-body water inside the band and follows the normal
water route. The selected target is rechecked against the live water column;
failed routes trigger a new search. If no endpoint is available, the mob waits
briefly before retrying. Coastal sharks use 8–24 nodes; deep-water sharks use
24–48 nodes.

Breathing is independent of swimming. The runtime samples the loaded node at
the top of the collision box, drains `breath_max` by `breath_drain` when that
node's `drowning` value is positive, and restores breath at `breath_recovery`
when the node is breathable. `breathes_in_water` treats water-group liquids as
breathable. Once breath is empty, `drowning_damage` applies HP per second; zero
uses half the head node's `drowning` value per second. A missing head-node
sample does not drain or restore breath. The breath reserve and fractional
drowning damage persist across unload and restart.
When an air-breathing mob's reserve falls to its emergency threshold, it
interrupts work and searches for reachable breathable space. Swimmers use the
bounded water-surface search and a bank/approach search. A chosen shore approach
must contain safe full-body water, be within stepping distance of supported,
unprotected ground, and lead to a collision-free bank whose head node is
breathable. After reaching the water approach, the mob follows the normal ground
path to the bank, revalidating movement and live nodes. Bank positions use actual
collision-floor heights and body/support protection checks. A ground entry can
originate in safe full-body water; this source exception does not relax the
ordinary destination or subsequent waypoint checks. In air it stops and
remains in emergency recovery until its reserve rises above 80%; then it resumes
ordinary behavior. If no surface or shore destination is available, a swimmer
still pushes upward as a local fallback. These goals are transient rather than
persistent waypoints. The native lifecycle test uses registered liquid nodes,
a player observer, and an explicitly forceloaded fixture block. It drives the
swimmer through real native movement and verifies breath recovery, while a
separate protected-bank case checks that the bank is not entered.

Physical mobs also take the highest `damage_per_second` value among loaded
nodes overlapped by their collision box. This contact damage integrates over
active time and updates at least once per second regardless of distance tier.
`contact_damage_immune` opts a species out of node contact damage.

Water thermal fields use the Freeminer block-heat scale; they are not Celsius
unless a game adapter has calibrated that conversion. `water_heat_offset`
adjusts the existing loaded-block heat proxy. The runtime estimates immersion
from the fraction of loaded collision-box nodes that are water-group liquids,
then blends land and water damage rates by that fraction so the shared heat
sample is counted once. Missing terrain suppresses the water-specific portion.
`water_depth_heat_per_node` optionally adjusts water heat by a signed amount per
node below the local water surface. The surface uses the registered liquid
level, and the sample starts at the mob's collision-box center. Depth searches
at most 32 loaded nodes; if the column becomes unknown before reaching the
surface, no depth adjustment is applied. A zero value preserves the
block-heat-only behavior. Liquid node definitions can also set the signed
`fm_mob_liquid_heat` group (clamped to -1000..1000) as a liquid-specific
adjustment to the block-heat proxy. The runtime averages it across water nodes
under the collision box and includes candidate-liquid values in swimmer comfort
routes. An unset group contributes zero. Immersion remains node-granular and
does not model partial flowing-liquid surfaces or derive temperature from fluid
simulation.
The `lava_heat_floor` species field (default 1000 on this heat scale) replaces
lower ambient heat while the collision box touches a node in group `lava`.
Configured `hot_damage_rate` then applies above `hot_above` with the normal
thermal tolerance. Lava nodes continue to apply their own contact damage unless
the species opts out of all node contact damage.
`lava_contact_grace` (0–60 seconds, default 0) delays both lava-node contact
damage and configured hot-temperature damage while continuously touching lava.
Leaving lava resets the timer. The elapsed contact time is persisted for native
mobs and reported by `/mob_info`; this contact grace does not change ordinary
hot or cold tolerance away from lava.
Ground species can set `lava_habitat_radius` (0–8 nodes, default 0) to leave a
lava-edge habitat when a complete loaded sphere around them contains no lava.
The check runs every five seconds and defers if any sampled node is unloaded.
The mob seeks a supported, clear, non-hazardous ground position at least two
nodes outside the configured radius, and stays in that exit state until lava
returns nearby. This option requires `temperature_seek = true` and is not
available to swimmers or amphibious species. Environment trace logging records
habitat loss/restoration and exit targets, retries, and completion.

## Lua species API

```lua
core.register_native_mob("example:grazer", {
    initial_properties = {
        hp_max = 12,
        physical = true,
        collisionbox = {-0.3, -0.7, -0.3, 0.3, 0.7, 0.3},
        selectionbox = {-0.35, -0.8, -0.35, 0.35, 0.8, 0.35},
        visual = "sprite",
        textures = {"example_grazer.png"},
        static_save = true,
    },
    behavior = "cow", -- rat, cow, bird, npc, or wander
    faction = "pasture",
    groups = {"herd", "livestock"},
    walk_speed = 0.8, -- nodes per second
    jump_height = 1.25, -- maximum jump apex above takeoff, in nodes; 0 disables
    drop_height = 1, -- downward cap in nodes; 0 disables, -1 removes the species cap (local routes remain bounded to 24 nodes)
    flight_distance = 10, -- bird only; maximum direct flight distance in nodes
    flight_duration = 4.5, -- bird only; powered flight seconds
    flight_cooldown = 8, -- minimum seconds between powered flights
    activity_time_enabled = false, -- optional daily activity window
    activity_time_start = 18000, -- inclusive world time, 0..23999
    activity_time_end = 6000, -- exclusive; may wrap midnight
    activity_time_variation = 0, -- stable per-mob +/- shift, 0..3000
    home_rest_hot_above = 0, -- optionally rest at a validated den above this heat; 0 disables
    roost_at_home = false, -- bird only; use a safe perch near its saved home at night
    roost_time_start = 18000, -- time-of-day range start, inclusive
    roost_time_end = 6000, -- time-of-day range end, exclusive; may wrap midnight
    roost_time_variation = 0, -- stable per-mob +/- shift applied to both bounds, 0..3000
    roost_animation_start = 0, -- optional animation range used only while settled at a roost
    roost_animation_end = 0,
    roost_animation_fps = 0, -- 0 disables the separate roost animation
    roost_nodes = {"mymod:bird_perch"}, -- bird only; preferred support nodes (max 16)
    decision_interval = 0.25,
    sensing_radius = 8,
    avoid_nodes = {"group:mob_hazard"}, -- hard exclusion for local movement and ground routes
    avoid_soft_nodes = {"group:mob_slow"}, -- prefer less costly local and ground routes
    avoid_soft_cost = 1, -- bounded steering/path preference weight, from 0 to 8
    avoid_species = {"freeminer:wolf"}, -- native species selectors
    hazard_avoid_radius = 4, -- soft danger sensing radius in nodes; 0 disables
    hazard_avoid_cost = 2, -- additional preference away from loaded hazards, 0 to 8
    avoid_factions = {"hostile"},
    avoid_groups = {"predator"},
    avoid_lua_entities = {"mobs_monster:dungeon_master"},
    avoid_lua_groups = {"monster"},
    avoid_players = false,
    avoid_radius = 6, -- object avoidance distance in nodes; 0 disables
    avoid_cost = 1, -- soft object avoidance weight, from 0 to 8
    avoid_hard = false, -- reject local steps within avoid_radius
    avoid_flee_radius = 0, -- urgently flee selected objects within this range
    home_radius = 0, -- return toward saved home beyond this range; 0 disables
    den_search_radius = 0, -- rat: probe for a validated den; 0 disables
    den_search_interval = 15,
    den_roof_distance = 4,
    den_required_group = "stone", -- optional rat den floor, roof, and wall group
    den_cache_radius = 3, -- rat: drop carried food this close to the den
    den_collect_fraction = 0.95, -- collect only when comfortably fed
    den_cache_capacity = 8, -- nearby eligible food units; 0 disables caching
    wander = true,
    food_items = {"example:hay", "group:food"},
    food_nodes = {"example:grass", "example:cactus", "group:mob_cactus"},
    avoid_nodes = {"group:mob_hazard"}, -- hard exclusion for body and support
    food_nodes_top_only = {"example:cactus", "group:mob_cactus"},
        -- include each forage in food_nodes too; use a group for stacked variants
    food_node_regrowth = { ["example:tall_grass"] = "example:short_grass" },
    food_radius = 4,
    food_hunger = 20,
    food_interval = 8, -- active seconds between automatic meals
    food_handle_seconds = 0, -- optional reservation/handling time; 0 is immediate
    food_seek_fraction = 1, -- seek food while hunger is below this fraction
    food_hp = 1,
    hunger_max = 100,
    hunger_initial = 80,
    stats = {energy = {min = 0, max = 100, initial = 40,
        rate = -0.5, seek_food = true}},
    food_stats = {energy = 15},
    hunger_drain = 0.05,
    starvation_damage = 0.1,
    water_max = 100, -- 0 disables water need
    water_initial = 0,
    water_drain = 0.1, -- water need added per active second
    water_drink_amount = 35,
    water_seek_fraction = 0.4,
    water_seek_radius = 12,
    water_damage = 0.05, -- optional damage per active second
    water_damage_start_fraction = 0.9,
    cold_below = -10, -- optional active-time environmental damage
    cold_damage_rate = 0,
    hot_above = 50,
    hot_damage_rate = 0,
    lava_heat_floor = 1000, -- minimum exposure heat while touching group lava
    lava_contact_grace = 0, -- seconds of consecutive lava contact before damage
    lava_habitat_radius = 0, -- ground species: leave when no loaded lava is within this radius
    water_cold_below = -1000, -- same heat scale; water damage is off by default
    water_cold_damage_rate = 0,
    water_hot_above = 1000,
    water_hot_damage_rate = 0,
    water_heat_offset = 0, -- game-calibrated adjustment to the block-heat proxy
    water_depth_heat_per_node = 0, -- signed heat adjustment per node below water surface
    water_depth_seek_min = 0, -- optional minimum water depth; set with max
    water_depth_seek_max = 0, -- optional maximum water depth; swimmers only
    out_of_water_grace = 0, -- swimmers: exposure time before damage, seconds
    out_of_water_damage = 0, -- swimmers: hit points per exposed second
    breath_max = 15, -- breath reserve in seconds; 0 disables breathing simulation
    breath_drain = 1, -- reserve lost per second while the head is submerged
    breath_recovery = 2, -- reserve restored per second in a breathable medium
    drowning_damage = 0, -- HP per second after breath runs out; 0 uses node data
    breathes_in_water = false, -- water-group nodes are breathable when true
    contact_damage_immune = false, -- ignore node damage_per_second in the body
    temperature_seek = false,
    comfort_min_temperature = -10,
    comfort_max_temperature = 40,
    comfort_seek_delay = 5,
    comfort_dwell_seconds = 10,
    comfort_return_margin = 1,
    growth_seconds = 1200, -- active simulation seconds to adult size
    growth_initial_scale = 0.5,
    animation_idle_start = 0,
    animation_idle_end = 0,
    animation_idle_fps = 0,
    animation_walk_start = 0,
    animation_walk_end = 0,
    animation_walk_fps = 0,
    animation_attack_start = 0, -- optional one-shot range played after a successful bite
    animation_attack_end = 0,
    animation_attack_fps = 0, -- 0 disables attack animation
    animation_attack_duration = 0, -- active-time duration before gait animation resumes
    animation_sleep_start = 0, -- optional one-shot resting/lie-down range
    animation_sleep_end = 0,
    animation_sleep_fps = 0, -- requires valid idle and walk animations
    swims = false, -- true requires the whole body to stay in its configured liquid
    amphibious = false, -- ground locomotion on land; water locomotion in safe water
    swims_in_lava = false, -- swimmers only; also requires contact_damage_immune
    flee_players = true,
    flee_radius = 5,
    flee_exit_radius = 7, -- keep fleeing until threats leave this radius
    flee_to_cover = false, -- prefer a safe covered escape direction while fleeing
    flee_to_den = false, -- prefer the validated saved den when it is safer
    weight = 2,
    fall_damage_speed = 10, -- safe landing speed in nodes per second
    fall_damage_per_speed = 0.5, -- HP per node per second above the safe speed
    fall_damage_enabled = true, -- defaults off for swimmers; may be enabled for solid-ground falls
    fall_damage_weight_scaling = true, -- multiply by sqrt(weight), clamped to 0.5–2
    fall_damage_shallow_water_factor = 0.5, -- damage multiplier in shallow water
    fall_damage_deep_water_factor = 0, -- damage multiplier in deep water
    fall_damage_deep_water_depth = 2, -- water depth in nodes that counts as deep
    fall_damage_immune = false, -- behavior = "bird" is always immune
    knockback_enabled = true,
    knockback_scale = 1,
    spawn_min_level = 1,
    spawn_max_level = 5,
    spawn_min_temperature = 5,
    spawn_max_temperature = 45,
    spawn_min_humidity = 20,
    spawn_max_humidity = 85,
    spawn_level_spread = 512,
    spawn_level_octaves = 3,
    spawn_level_persistence = 0.5,
    spawn_level_salt = 7,
    managed_category = "village_resident", -- optional quota for non-wild instances
    managed_max_category_population = 128,
    spawn_requires_dark = false,
    spawn_weight = 0, -- set from the species' spawn-rule weight
    level_hp_multiplier = 0.05,
    level_speed_multiplier = 0.03,
    on_activate = function(self, staticdata, dtime_s) end,
    on_deactivate = function(self, removal) end,
    on_punch = function(self, puncher, time_from_last_punch, toolcaps, dir, damage)
        return false -- true handles the punch instead of native damage
    end,
    on_death = function(self, killer) end,
    get_staticdata = function(self) return "" end,
    on_eat = function(self, item_name) end,
    on_rightclick = function(self, clicker) end,
})

core.register_native_mob_spawn("example:grazer", {
    nodes = {"example:grass_soil", "group:soil"},
    biomes = {"grassland", "deciduous_forest"},
    allow_missing_biome = false,
    progression_min_radius = 1000,
    progression_max_radius = 5000,
    weight = 1,
    min_player_distance = 16,
    max_player_distance = 48,
    min_light = 8,
    max_light = 15,
    height_min = 0, -- absolute world Y, nodes
    height_max = 100,
    depth_min = 0, -- optional nodes below the highest local ground surface
    depth_max = 32,
    surface_search = 128, -- bounded upward scan; loaded nodes only
    roof_max_distance = 16, -- optional walkable cover above a chamber
    extra_headroom = 2, -- optional clear nodes above the mob collision box (0..16)
    entrance_max_distance = 24, -- optional reachable surface path; 1–24 nodes
    surface_slope_min = 1, -- optional local surface relief across eight neighbors
    surface_slope_max = 3, -- optional maximum relief; both fields allow 0..8 nodes
    natural_stone_patch = false, -- require at least five natural rock floor nodes in a 3x3 sample
    chamber_radius = 2, -- optional clear chamber radius, paired with chamber_height (1..4)
    chamber_height = 3, -- optional loaded clear height (2..8)
    requires_dark = false, -- additionally reject light above 7
    requires_adjacent_water = false, -- water at a cardinal neighbor of the ground
    prey_species = {"freeminer:fish"}, -- optional live native prey required nearby
    prey_radius = 24, -- required prey search radius; 1..64 nodes
    prey_min_count = 1, -- matching living prey required; 1..128
    prey_lua_entities = {"mobs_animal:bee"}, -- optional exact registered Lua prey names
    prey_lua_radius = 24, -- Lua prey search radius; 1..64 nodes
    prey_lua_min_count = 1, -- matching active Lua prey required; 1..128
    time_min = -1, -- optional normalized world time, 0..1; pair with time_max
    time_max = -1, -- a min greater than max wraps through midnight
    max_population = 48,
    group_min = 1, -- natural spawn group size lower bound
    group_max = 1, -- upper bound; each member is checked separately
    cooldown = 1800, -- optional game seconds before this species can spawn in this mapblock again
    category = "ground_herbivore", -- shared natural-spawn quota category
    max_category_population = 128, -- all wild species with this category
    max_per_block = 4,
    max_per_region = 16, -- optional limit in the surrounding sphere
    region_radius = 96, -- radius in nodes; both region fields are required
})

-- The Freeminer game calls this after all mods have registered their content.
-- Mods using this API should register species and spawn rules during init.
core.register_on_mods_loaded(function()
    core.validate_native_mob_definitions()
end)

-- Optional global observer. Called after the species on_death callback and
-- before removal; ordinary unload or explicit removal does not trigger it.
-- Registration is limited to 128 callbacks per server.
core.register_on_native_mob_death(function(object, killer, species, data)
    local info = core.get_native_mob_info(object)
    if info and info.name == "example:grazer" then
        -- Use info.guid to match a persistent source or owned actor.
    end
end)

-- Global interaction/lifecycle hooks are useful for mod-owned behavior that
-- should not keep one Lua instance table per native mob. The metadata table
-- contains native integration fields such as display_name, earth_citizen,
-- earth_home_key, village_id, and resident_id when those fields apply.
core.register_on_native_mob_rightclick(function(object, clicker, species, data)
    return false -- return true when an interaction was handled
end)
core.register_on_native_mob_punch(function(object, puncher, elapsed, toolcaps,
        direction, damage, species, data)
    return false -- return true to suppress ordinary punch damage
end)
core.register_on_native_mob_deactivate(function(object, species, guid, removed, data)
    -- Called for unload and removal; `removed` distinguishes explicit removal.
end)

local mob = core.add_native_mob(pos, "example:grazer")
local wild_mob = core.add_native_mob(pos, "example:grazer", {wild = true})
local capped_wild_mob = core.add_native_mob(pos, "example:grazer", {
    wild = true,
    population_region_limit = 4,
    population_region_radius = 128,
})
local initialized_mob = core.add_native_mob(pos, "example:grazer", {staticdata = "initial state"})
local individual = core.add_native_mob(pos, "example:grazer", {
    initial_hunger = 45, -- clamped to the effective hunger_max
    initial_stats = {energy = 20}, -- clamped to the declared stat bounds
    level = 3, -- integer, bounded by the species level range
    visual_scale = 1.5, -- 0.1..4, visual only by default
    scale_collisionbox = true, -- also multiply physical and selection boxes
    home = {x = 10, y = 20, z = 30},
    faction = "player_farm:alpha",
    groups = {"herd", "owned"}, -- replaces species groups for this instance
})
-- Managed-villager IDs use native versioned state rather than a Lua staticdata
-- payload. These options are restricted to freeminer_villagers:villager.
local villager = core.add_native_mob(pos, "freeminer_villagers:villager", {
    village_id = "village_1", resident_id = "resident_2",
})
Natural spawners can override the species regional population cap per spawn
with the paired `population_region_limit` and `population_region_radius` options.
The insertion gate counts active mobs and saved static mobs in the candidate
centered 3D sphere; supplying only one option is an error.
The converter-only `legacy_migration = true` option bypasses species, category,
region, mapblock, and global active-object quotas so pre-existing saved mobs can
be migrated even when native spawn caps are lower. It is intended for replacing
an already-active legacy object one-for-one. Migrations may also set
`legacy_source_guid` to the old object's stable GUID (1–128 bytes); the native
mob persists this independently of species-owned static data, and
`core.get_native_mob_info` returns it as `legacy_source_guid`. This lets a
converter recognize a native replacement after a restart that interrupted
removal of the old object. These are trusted-mod migration options; ordinary
and natural native spawns remain subject to all caps.
local info = mob and core.get_native_mob_info(mob)
local changed = mob and core.set_native_mob_stat(mob, "energy", 55)
-- For behavior = "npc": reach is optional and defaults to one node.
local started = mob and core.set_native_mob_task_target(mob, pos, 1)
local task_status = mob and core.get_native_mob_task_status(mob)
local cancelled = mob and core.set_native_mob_task_target(mob, nil)
```

On success `core.add_native_mob` returns the ObjectRef. On a rejected insertion
it returns `nil, reason`; population rejections use `population_limit:` followed
by one or more `current/maximum` buckets. Existing callers that only inspect the
first return value remain compatible.

`core.native_mob_has_ground_path(from, to, max_jump, max_drop)` returns
`reachable, path_node_count`. Existing callers may keep using the boolean first
result; route-aware schedulers can use the second result to compare reachable
destinations by their estimated ground-route length. A failed or invalid query
returns `false, 0`.

`core.native_mob_ground_path_costs(from, targets, max_jump, max_drop)` submits
one worker-backed route-cost request for one to 16 destinations and returns a
request ID. Poll it with `core.native_mob_ground_path_costs(request_id)`; this
returns the ordered cost array when ready, or `nil` and a status such as
`pending`, `stale`, `missing`, or `failed`. Costs below zero mean unreachable. Call
`core.native_mob_cancel_ground_path_costs(request_id)` when the request is no
longer useful; this cancels the worker search when possible and releases its
poll handle. Terrain snapshots are captured on the server thread, and workers
receive only immutable snapshot data.

`core.set_native_mob_task_target` starts a task when the NPC is idle or its prior
task has finished. It rejects a second target while the current task is moving;
after `arrived`, a new target can start the next leg without an intermediate
cancel call. Passing `nil` cancels the current task.

`core.set_native_mob_sleep_pose(mob, sleeping)` requests or clears the optional
`animation_sleep_*` pose. It returns false for a removed/non-native object or
when the species has no sleep animation configured. The request is process
local, not another persistent-record version. Rendering uses the pose only
while the task is `arrived` and horizontal speed is below 0.1 node/s. Attacks,
roosting, flight, and ordinary movement replace it as appropriate; clearing the
request or canceling the task restores ordinary gait selection on the next mob
step. `animation_sleep_start/end` must be ordered, and a positive FPS requires
valid idle and walk animations. The existing `freeminer:npc` uses the bundled
player model's lying-down frames 162–166 at 10 FPS without looping.

`core.find_native_nodes_in_area(minp, maxp, selectors)` returns loaded node
positions matching node names or group selectors. It reads through the native
wide-position map API without emerging mapblocks. Each axis may span at most 32
nodes, the whole query is limited to 8,192 nodes, and at most 64 selectors are
accepted. Coordinates outside `core.get_native_mob_position_limit()` are
rejected. Unloaded positions are ignored.

`get_native_mob_info` returns nil for other or removed objects. For a native mob it
returns its persistent `guid`, plus `name`, `goal`, `target`, `hp`, `hp_max`, `hunger`, `stats`, `level`, `wild`,
`wild_age`, `wild_despawn_timer`, `distance_tier`, `position`, `last_failure`,
`birth_identity` as a decimal string, `birth_count`, and the two-entry
`parent_guids` array (empty for founders),
`breed_cooldown`, `gestation_remaining`, `gestation_started`, and `birth_pending`,
`heat`, `thermal_exposure`, `node_contact_exposure`, `breath_remaining`,
`seeking_air`, `water_immersion`, `water_immersion_available`, `seeking_water`,
`growth_scale`, `growth_age`, `growth_duration`, and `adult`,
`faction`, `groups`, `home`,
`instance_visual_scale`, `scale_collisionbox`, and a `scores` table containing
`flee`, `food`, `return_home`, and `wander`. NPC task statuses are `idle`,
`moving`, `arrived`, `interrupted`, or `blocked`. A punch or threat can interrupt
an active task; tasks and paths themselves are not persisted.
It also returns `home_is_den`, plus `genome`, with two integer per-mille alleles and their rounded
mean expression for `size`, `speed`, `metabolism`, and `thermal_tolerance`.

`core.find_native_mob_by_guid(guid)` returns the unique active native mob with
that persistent GUID as an ObjectRef, or nil when no unique active match exists.
It does not search mobs stored in inactive mapblocks.
`core.find_native_mob_by_legacy_source_guid(guid)` does the same lookup for the
source GUID retained by a compatibility conversion. It lets converters detect
an already-active replacement even after that mob has moved away from its
original position; duplicate source GUID matches return nil.
Species without a configured genome expose neutral zero values.
`core.native_mob_remembers_player(object, player_name)` returns true while an
active native mob has an unexpired attacker-memory entry for that player. It
lets NPC mods suspend optional interactions without exposing or copying the
mob's full memory records.

Species `faction` and up to 16 `groups` are optional identities. Tags may use
ASCII letters, digits, `_`, `:`, and `-` and may not exceed 64 bytes; faction may
be empty. An instance's `faction` or `groups` option replaces the corresponding
species default. An omitted option preserves it. Saved instance identity and
position state take precedence over current species defaults on restart.

`visual_scale` affects visuals independently. When `scale_collisionbox` is true,
it also scales the collision box, selection box, step height, and spawn/clearance
checks. These adjustments happen before activation; subsequent natural growth
continues from that adjusted adult base. Existing HP, hunger, level, home, and
position are preserved on restore rather than replayed from initial options.
Invalid types, non-finite numbers, fractional levels, oversized lists, or tags
reject creation.

The optional `staticdata` string is delivered to `on_activate` on initial
spawn, as it is when an existing mob is restored. It is limited to 16384 bytes.
`village_id` and `resident_id` are paired, validated options for managed
villagers; they are stored in native static data and are not passed through
Lua's `get_staticdata` callback.

### Optional brain evaluation

The rat pilot accepts `brain_mode = "rules"`, `"shadow"`, or `"active"` and a
server-configured `brain_model` file path. The other behaviors currently require
`"rules"`. Model files use the bounded 644-byte, versioned FMB1 format decoded by
`fm_mob_brain`; malformed or unavailable models fall back to rules. Models are
exportable with `python3 util/fm_mob_brain_tool.py export model.json model.bin`.
The JSON contains an integer `id` and `parameters`, a list of 310 quantized
coefficients in the order documented by `src/server/fm_mob_brain.h`.
`python3 util/fm_mob_brain_tool.py evaluate model.bin inputs.json` evaluates a
list of 12 quantized inputs using the same fixed-point rounding. This utility
also accepts `select model.bin snapshot.json`, where the JSON object contains
`inputs`, six `base_scores`, an integer `eligible` bitmask, and optional integer
`current` and `switch_margin` fields. It reports residuals, adjusted scores,
and the chosen goal ID. This utility does not train a model or establish
gameplay quality. Models are
loaded once per path per world and then remain immutable.

For bundled species, place the model in the world's `mob_models/` directory,
then set `fm_mob_rat_brain_mode = shadow` and
`fm_mob_rat_brain_model = rat.fmb` in the server configuration. Model settings
accept a filename only; path separators are rejected.
The cave rat uses separate `fm_mob_cave_rat_brain_mode` and
`fm_mob_cave_rat_brain_model` settings. Both default to rules; an invalid mode
or missing/unsupported asset falls back to rules. Restart the server after
changing them.
Inference and inheritance are independent. A species can set
`brain_inherit = true` with a valid `brain_model` while leaving
`brain_mode = "rules"`; eligible offspring then copy the lower-GUID parent's
loaded model. `brain_mutation_chance` sets the chance per thousand for one
non-idle output-layer coefficient to mutate on a birth; it defaults to zero.
The coefficient changes by 8–32 integer units, stays within 256 units of its
founder value, and the whole model stays within 1024 units of total founder
drift. A stable parent birth counter seeds the draw, so a retry uses the same
child model.
The bundled rat and cave-rat settings expose inheritance and mutation chance as
`fm_mob_rat_brain_inherit` and `fm_mob_cave_rat_brain_inherit`, both false by
default, and `fm_mob_rat_brain_mutation_chance` and
`fm_mob_cave_rat_brain_mutation_chance`, both zero by default. Inherited current
and founder parameters, birth identity, and parent birth counter are stored in version 11
mob static data, so restoring offspring does not require the original model
file. Mutations use the stable parent identity and birth counter; the parent
model is immutable.

`python3 util/fm_mob_brain_tool.py replay model.bin server.log --limit 1000`
replays captured `brain_submitted` trace records as JSON lines, retaining the
species, GUID, and job ID. This compares proposed decisions for those recorded
snapshots; it does not reproduce subsequent world events or measure outcomes.
Use `verify-trace model.bin server.log` to compare matching submission and
result records for that model ID; it exits unsuccessfully if a comparison
differs or no matching pair is found.
The verifier reports unmatched, duplicate, evicted, and pending records on
standard error. It skips duplicate outstanding decision IDs rather than guessing
which submission produced a result; a partial log cannot prove full coverage.
`dataset server.log --scenario <name>` extracts submissions with a
zero-residual score-selection label and a scenario identifier for held-out
splits. That label is a baseline decision, not a measured outcome or proof
that the rule-driven mob committed the same action.
`evaluate-dataset model.bin examples.jsonl --scenario <name>` reports agreement
with those labels, per scenario, along with the model file's SHA-256 digest.
It also reports eligible-goal counts and a confusion matrix whose rows are
baseline goals and columns are model-selected goals.
Keep training and held-out scenarios separate. Agreement is an imitation metric,
not evidence that the model improves gameplay.

`fm_mob_workers = 0` evaluates submitted goals and ground paths inline. Values `1..32` enable that
many worker threads with a bounded queue; larger configured values are clamped
to 32. Workers handle optional brain goal evaluation and bounded ground path searches.
The server snapshots loaded terrain before path submission; workers do not access the
live map, Lua callbacks, or physics. Path results are discarded if the mob or target
has moved, and movement checks continue to validate the route. Each path search
is limited to 4,096 expanded nodes; budget exhaustion defers the request and retries
after three active seconds. Superseded searches are cancelled cooperatively. Brain jobs carry
immutable model data and quantized observations. Expired, superseded, or invalid results
fall back to rules. Shutdown joins workers before object and Lua cleanup.

`server_lua_async_threads = 0` keeps the server Lua async engine's automatic
worker scaling. Values `1..32` select a fixed worker count at startup; other
values are clamped to that range. This setting controls isolated
`core.handle_async` workers. `server_async_threads` is a separate pool for
generic C++ server tasks.

Built-in Earth route and villager gather rankings use bounded native C++ computation
on the server thread. Third-party mods use the upstream Lua async contract.

The mapgen, native-mob, server Lua async, and generic server-task pools share a
startup worker budget. `server_worker_thread_limit = 0` derives that budget
from processor count minus `server_worker_reserved_threads` (2 by default);
set a positive limit to choose a total directly. Configured pool sizes are
treated as requests and proportionally reduced when their sum exceeds the
budget; positive limits below three are raised to three to retain required
service workers. Mapgen, Lua async, and generic server-task pools each retain
one worker;
the native mob pool may fall to zero and run its supported jobs inline.
`fm_mob_workers = 0` continues to request inline mob jobs. The effective counts
are logged at startup. These controls take effect on startup and do not resize
live pools.

`"shadow"` traces a proposed optional goal without changing movement.
`"active"` permits idle, wander, or foraging when food is observed, after
threats and assigned tasks, using a bounded score contribution and a
two-active-second goal dwell threshold. Food actions use the normal checks.
Both modes preserve ordinary collisions,
protection, sensing, and mutation checks. Full model training and gameplay
rollout acceptance remain separate from the evaluator.

Natural spawn candidates must have `core.get_native_mob_heat(pos)` within the species'
inclusive `spawn_min_temperature` and `spawn_max_temperature` bounds. A species
with a natural spawn rule must set both bounds explicitly; registration rejects
omitted bounds so a missing climate definition cannot silently allow spawning
at every temperature. An explicitly configured full range remains valid. These
bounds filter natural spawning only; explicit `core.add_native_mob` calls are
unaffected by climate filters but still obey world, species, mapblock, and
configured region population caps. The heat API
returns nil for unloaded blocks or unavailable climate data, so those candidates
are deferred instead of being treated as zero temperature.
Species may also set inclusive `spawn_min_humidity` and `spawn_max_humidity`
bounds on the 0–100 scale. The default 0–100 range does not require a humidity
sample; narrower ranges defer spawning if `core.get_native_mob_humidity(pos)`
cannot obtain a valid loaded-block sample.

Spawn rules may also set `max_per_region` and `region_radius` together. The
radius is in nodes and is limited to 256; the limit counts active and saved
individuals of that species inside the candidate-centered 3D sphere. This cap
is checked again when the server commits each spawn. It is enforced in addition
to any species-wide regional cap. Omitting both fields disables the rule-specific
regional cap without relaxing the species definition's cap.

Natural spawn rules may specify `biomes` as a nonempty list of exact registered
biome names. When the biome cannot be resolved, the rule rejects the candidate
unless `allow_missing_biome = true` explicitly permits a fallback. The existing
biome lookup uses signed 16-bit coordinates, so positions outside that range
are treated as unavailable rather than wrapped. Omitting `biomes` disables the
biome check. Biome generation data is separate from current heat and humidity.

Natural spawn rules may also set inclusive `depth_min` and `depth_max` in nodes
below the highest supported surface found within `surface_search` nodes above
the candidate. The default search height is 128 and valid values are 1–512.
This relative depth filter reads loaded nodes only and rejects candidates when
any part of the column is unavailable or no supported surface is found.
Omitting both depth fields skips the scan, preserving existing rules. This
bounded terrain-relative measure does not establish cave connectivity or water
depth. Aquatic rules may combine these terrain-depth bounds with
`water_depth_min` and `water_depth_max`; those independently measure the safe
water column above the candidate. A configured `roof_max_distance` is also
checked for swimmers, while unconfigured roof and terrain-depth fields preserve
the existing aquatic behavior.

Rules may require a loaded walkable roof with `roof_max_distance`, an integer
from 3 to 64 nodes above the mob's spawn position. Missing nodes fail the roof
check. Omitting the field skips it. `entrance_max_distance` optionally requires
a loaded ground path from the candidate to the local surface within 1–24 nodes;
the spawn scheduler caps these path checks per attempt. Missing terrain and
unreachable surfaces fail the check. This verifies a local escape route, not a
complete cave network.

Lava-edge species may set `lava_edge_radius` from 1 to 6. The candidate must
have actual lava within that spherical radius and a reachable cardinal bank
with safe solid footing and clear, non-liquid space above it. The bounded scan
requires every sampled position to be in active, loaded terrain, so incomplete
terrain rejects the candidate. A short ground-path check validates access to the bank;
this field does not permit the species to enter or survive lava.

Land rules may optionally set `surface_slope_min` and `surface_slope_max` as
the allowed height difference, in nodes, across the eight neighboring surface
columns around the candidate. The rule rejects unloaded or missing neighboring
surface data. This supports species that prefer a moderate slope without
spawning on flat ground or a sheer face. Values range from 0 to 8; when only
one bound is provided, the other defaults to 0 or 8.

`natural_stone_patch = true` requires at least five natural-stone support nodes
in a loaded 3×3 sample around the candidate. Default Game stone, sandstone,
and stone-bearing nodes are recognized; other mods can opt in with the
`mob_natural_stone` node group. Constructed stone nodes are not accepted by the
built-in name list. `chamber_radius` and `chamber_height` must be supplied
together; they require a loaded, clear, non-liquid volume around and above the
candidate. Radius is limited to 1–4 and height to 2–8 nodes. These bounded
filters describe local rock and space, not a landmark identity or an escape
route.

`extra_headroom` requires that many additional loaded, safe, collision-free
nodes directly above the mob's full horizontal footprint. It is zero by
default and accepts integer values from 0 through 16. Use it for a species that
needs room to take off or turn; it checks local vertical clearance only and
does not prove a connected flight route. Cave bats request two extra nodes.

`requires_adjacent_water = true` requires a loaded water-group liquid within one
cardinal node horizontally of the candidate ground, at vertical offsets -1
through +2. Missing nodes do not satisfy the rule. This is a bounded shoreline
check for species such as gulls; it does not measure water depth or establish a
swimmable route.

`prey_species` optionally requires nearby living native mobs from an exact list
of 1–16 registered species. The default radius is 16 nodes and the default
minimum count is one; `prey_radius` accepts 1–64 nodes and `prey_min_count`
accepts 1–128. Admission checks active mobs and saved records in already-loaded
mapblocks, without emerging terrain. The query checks at most 400 active mobs,
the blocks intersecting the radius, and 4,096 saved objects; it fails closed if
the active-object or saved-object scan exceeds its cap. It does not count
unloaded mapblocks or Lua-entity prey. Use this for
predators whose natural population should follow nearby native prey; it does
not affect explicit spawning or rules that omit the field.

`prey_lua_entities` applies the same exact-name requirement to registered Lua
entities, with its own radius and minimum count. The current active-object query
is capped at 256 objects and fails closed if that cap is exceeded. It does not
count unloaded entities or saved Lua entity records.

Default Game aquatic predator rules build their exact prey list from the
registered `aquatic_prey` species group, and the deep cave spider rule uses
`cave_prey`. Group membership is resolved when those rules register; the
native spawn filter still receives and validates an exact species list.

Rules may set `time_min` and `time_max` as a pair of normalized world-clock
fractions from 0 through 1. The lower bound is inclusive and the upper bound is
exclusive. If the minimum exceeds the maximum, the interval crosses midnight.
Omitting both fields allows spawning at any time. This gate is separate from
light checks, so dark cover during the day cannot satisfy a nighttime rule.

Natural spawn rules may also specify inclusive `progression_min_radius` and
`progression_max_radius` in horizontal nodes from the world's fixed progression
center. The center defaults to `(0, 0)` and can be configured before the mod is
first loaded with `fm_mob_progression_center_x` and
`fm_mob_progression_center_z`; its saved value takes precedence afterward.
Coordinates must be integers within the current native spawn envelope: ±200000
nodes with `USE_POS32`, or ±30000 nodes without it. The limit is exposed by
`core.get_native_mob_position_limit()`. The scheduler also rejects candidates before terrain probes when
their ground, feet or head positions fall outside this envelope, avoiding
coordinate wrapping in the existing Lua terrain APIs. A missing or invalid
center rejects rules that require a radius;
unconstrained rules do not need it. Rules can also specify inclusive
`region_min_band` and `region_max_band` integers from 0 to 15. The shared band
is the horizontal distance divided by the band's width, rounded down and
capped at 15. `fm_mob_progression_band_width` defaults to 2048 nodes and may
be set to an integer from 1 to twice the active position limit before the mod is first loaded; the saved
width takes precedence afterward. Invalid saved or configured values reject
band-constrained rules only. Radius limits remain independent and always apply.
`/mob_level` shows the sampled biome, current temperature and humidity, distance
and band alongside the species-specific level. It also reports the species
level and climate ranges, the rule's minimum/maximum progression radius and
regional band, and whether that natural rule is enabled. Unavailable samples
are labeled as such. Neither regional gate depends on player distance or
individual level.

### Bounded stat slots

A definition can declare up to 16 generic scalar slots in `stats`, keyed by a
stable ID of at most 64 ASCII identifier characters, digits, `_`, `:`, or `-`.
The exact IDs `hp` and `hunger` are reserved for their dedicated systems. Slot
keys are sorted for deterministic indexing. Each slot supports `min` and `max`
(-1000 to 1000), `initial`, `rate` per active second, `seek_food`, and `seek_below`.
Defaults are 0, 100, the slot minimum, 0, false, and `food_seek_fraction` of the
slot's range above its minimum. The bounds, initial value, rate, and threshold
are finite and clamped to safe limits; the initial value and threshold must lie
within the slot bounds. Stat updates occur no faster than the ordinary stat tier
and use the same bounded elapsed active time as hunger. Empty stat declarations
add no scheduled decision or update work of their own.

`food_stats = {energy = 15}` applies a positive or negative bounded amount to a
slot after any successful committed meal, independently of HP and compatibility
hunger. Every effect must name a declared slot. Positive effects below the
slot's maximum also allow player feeding. `seek_food = true` makes a logical
food need while the slot is below `seek_below`, including with hunger and HP
recovery disabled, and therefore requires a positive matching `food_stats`
amount. Effects are clamped to the slot bounds after the existing item/node
transaction succeeds; they never bypass its source check, protection, claims,
or reach validation. The dedicated `hunger_max` settings and sequencing retain
their existing meaning. Generic slots do not alter the immutable FMB1 worker
input schema; adding them to model inputs requires a separately versioned model.

`initial_stats` in `core.add_native_mob` overrides initial values only on fresh
creation, clamped to the effective definition bounds. Unknown stat IDs reject
the spawn. Saved values take precedence on restore. `info.stats` maps declared
IDs to current values, and `core.set_native_mob_stat(object, id, value)` sets an
absolute value, clamping finite input to the slot range. It returns false for
removed objects and unknown IDs; non-finite input is rejected.

Food item selectors accept exact registered item names and `group:<name>`.
For node forage, `food_node_level_step` optionally subtracts 1–255 from a
node's `param2` on each bite; at or below that step the configured regrowth
node is used. Configure it only for nodes whose `param2` encodes a compatible
level. Swimming mobs require water around their body and above the forage node.
Default Game fish use a step of 16 for rooted kelp and leave sand when the
last section is eaten.
Land species can set `herd_strength` (0–1), `herd_radius` (1–32 horizontal
nodes), `herd_vertical_radius` (0.5–32 vertical nodes, default 4), and
`herd_spacing` (0.5 nodes up to the horizontal radius). A mob can move toward a nearby
same-species mob when separated; food, danger and assigned tasks take priority.
Definitions can set `herd_groups` or `herd_factions` to opt into nearby native
mobs whose registered `groups` or faction match one of those tags. The setting
is directional: the herding species selects tags on its neighbors.
Zero strength disables this behavior. A mob with no neighbor in range continues
its normal routine. `juvenile_herd_strength` optionally sets a stronger value
for a growing mob; it eases linearly to `herd_strength` over `growth_seconds`.
It must be at least the adult strength and requires growth to be enabled. Cows
and sheep use stronger juvenile settings than adult settings.

`flee_species` lists native mob species that trigger fleeing within
`flee_radius` when visible. It is independent of `flee_players`. Cows and
sheep recognize native wolves, and the sample fish recognize native sharks.
`flee_exit_radius` optionally keeps an already fleeing mob in flee behavior
until threats leave the larger radius. It must be zero or at least
`flee_radius`; zero keeps the original enter-and-exit behavior. Rats use five
nodes to start fleeing and seven nodes to resume ordinary behavior.
`flee_all_native_mobs` makes every other native mob a threat, including members
of the same species; the rat definitions enable it.
`flee_ignore_visibility` allows configured threats to be detected through
terrain within the flee radius; rats enable this setting.
`flee_to_cover` makes a physical ground mob score short, supported escape
routes away from the threat and prefer destinations with a walkable roof within
four nodes. It retains immediate flee steering when no safe route is found.
`flee_to_den` lets a den-dwelling mob revalidate its saved den during threat
response and route there when the den is farther from the threat. If that path
fails, the mob falls back to local cover and then direct fleeing. The rock
hyrax enables this behavior.
The sample rats also recognize registered Mobs Redo animals, monsters and
NPCs through their entity marker and type when the definitions are registered.
`flee_lua_entities` can list exact registered Lua entity names as additional
threats. Items are never treated as threats. The list is explicit; ownership
and faction relationships for Lua entities remain the game's responsibility.
`flee_memory` specifies up to 60 active simulation seconds to continue fleeing
from the last observed position after a threat leaves sensing range. It defaults
to zero and is transient across unload; rats use two seconds.

`avoid_nodes` accepts exact node names and `group:<name>` selectors. Ground and
swimming steering reject candidate footprints that intersect a configured node;
ground mobs also reject support nodes in that set. Jump and drop routes use the
same check. Birds check the list during takeoff and ahead during flight;
nonphysical movement does not currently consult it.
Ground walking, jumps and bird flight also check body space for damaging or
unloaded nodes.
This is a hard local exclusion over the mob's body and support footprint.
`hazard_avoid_radius` (0 to 12 nodes, default 0) and `hazard_avoid_cost` (0 to 8,
default 2) add a soft distance penalty around loaded nodes with
`damage_per_second` and nodes in the `lava` group. The server scans a bounded
sphere at most once per two active seconds, independently of object perception,
keeps the 32 nearest hazard nodes, and scales their cost by contact damage and
lava membership. Heading and flight
choices prefer safer positions; ground and water route searches apply the same
field to their local snapshot. Hard body-contact checks still reject damaging
or unloaded cells. Definitions can also set
`avoid_soft_nodes` with the same node and `group:<name>` selectors, plus
`avoid_soft_cost` from 0 to 8 (default 1). Local walking and swimming compare
the heading deviation and the selected candidate's body/support overlap cost;
hard exclusions still win. Ground path searches snapshot hard exclusions and
soft node costs before worker dispatch; routes avoid the former and prefer
lower-cost corridors for the latter. Aquatic routes also apply hard selectors
and soft node costs across the swimmer's body footprint. Flight steering checks
short sampled arcs and chooses a clear heading using the same hard checks and
soft node costs. Birds first select safe direct flight arcs up to their
configured `flight_distance`. If every direct candidate is blocked, they can
use a bounded 3D six-neighbor search through loaded clear space, capped at 512
expanded nodes and a local radius no greater than the powered flight distance.
The resulting route is compressed into at most 32 collision-checked waypoints.
On longer ground routes, the bird can take another bounded flight after landing
and cooldown while following the retained ground path. This does not provide a
global 3D flight route; each powered flight and each ground-path leg remains
local and budgeted.

Object avoidance can select native mobs by `avoid_species`, `avoid_factions`,
or `avoid_groups`; compatible Lua entities can be selected by
`avoid_lua_entities` or `avoid_lua_groups`, and `avoid_players` opts into player
avoidance. `avoid_radius` sets the detection distance in nodes. `avoid_cost`
adds a bounded local steering penalty that increases as a selected object gets
closer. With `avoid_hard = true`, local walk, swim, jump, and drop candidates
inside that radius are rejected. This uses the bounded nearby-object perception
snapshot, so the perception interval controls how quickly newly arriving
objects are noticed. Ground and aquatic path searches add soft proximity costs
for up to the 32 nearest selected objects from that snapshot. With
`avoid_hard = true`, those object radii are blocked in ground and aquatic path
searches too; a mob already inside a radius may route outward without taking a
step closer to its center. Hard node selectors also apply to water routes, and
soft node costs affect their full movement footprint. `avoid_flee_radius` can
make selected objects urgent flee threats within its radius; it defaults to
zero and requires at least one object selector. Birds apply hard object checks
and soft object and terrain-hazard costs along sampled flight arcs to a safe
landing within their configured powered-flight range. An obstructed direct arc
can use the bounded local 3D waypoint search described above; a long trip still
depends on successive local flights or the ground route follower.

`food_interval` delays the next automatic meal after a successful feeding;
`food_seek_fraction` defaults to 0.85 and can be raised to 1 for grazers that
need to reach full satiety. Player feeding remains available during the delay.
Node food selectors accept exact node names and `group:<name>`; protected nodes
are not consumed. The bundled grazers include `group:mob_forage`, allowing a
game to opt additional nodes into their diet. Top-only selectors also accept
groups; the bundled grazers use `group:mob_cactus` so stacked cactus variants
can opt into safe top-segment grazing. The node directly above the target must
be loaded and must not match any configured top-only selector. Configure
regrowth replacements by exact node name.
Dropped stacks are decremented by one through either the Lua item entity's
`set_item` method or the C++ `ItemSAO` take operation. Food effects are applied
only after that take succeeds. When `food_handle_seconds` is positive, a mob
reserves one target and stops to handle it for that many active seconds. Other
mobs skip a reserved source. The claim and action are transient, not saved.
Identity, range, protection, current source contents, and visibility are checked
during handling and at commit; food effects still follow the successful take or
node replacement. Cancellation caused by a threat, punch, changed target,
satiety, timeout, or unload grants no effects and releases the claim. Use zero
for the original immediate-consumption behavior. `core.can_feed_native_mob(object, item)` checks
the diet and whether the mob can benefit; `core.feed_native_mob(object, item)`
applies the effects after the caller commits the inventory change. A node is
re-read and protection-checked before it is replaced with air. Callers that
need restart-idempotent scripted feeding can use
`core.feed_native_mob_once(object, item, receipt_id)`. The bounded receipt ID
is saved with the native mob; repeated calls with the same receipt return
success without applying food effects again. The mob retains the 32 most recent
receipt IDs, so a delayed retry can follow newer successful receipts. Serialize
operations per mob and finish pending transactions before the retained receipt
window expires. Static-data version 23 adds the bounded receipt history while
retaining readers for earlier versions. The effect and receipt are checkpointed
before the Lua food callback; a failed checkpoint restores the previous
in-memory food state. Player
right-click callbacks can add species-specific interactions. Configure
`food_node_regrowth` as a map from edible node names to replacement nodes; food
without a configured replacement becomes air.
`food_nodes_top_only` prevents consumption when the same node is directly above
or that position is unloaded; the check runs again immediately before removal.
Food consumption also checks protection and an unobstructed path to the source;
unloaded and walkable nodes block the interaction, while non-walkable plants do
not. These checks run again at consumption. Bites use the same voxel visibility
check.

Land mobs can opt into a separate water need. `water_drain` adds need per active
second up to `water_max`, scaled by an enabled metabolism genome trait; at
`water_seek_fraction` of the maximum, the mob looks
within `water_seek_radius` for loaded `group:water` with a safe supported bank.
It remembers a validated watering location in static data and reduces need by
`water_drink_amount` at the bank. Lava, damaging liquids, unloaded nodes, and
unsafe banks are rejected. `water_damage` is optional damage per active second
after `water_damage_start_fraction` of maximum need. Water need and damage pause
while the mob is unloaded. `/mob_info` reports current water need. Water fields
default to disabled for species that do not configure `water_max`.

Hungry native predators can set `hunt_species` to a list of native species
names, with `hunt_radius`, `hunt_reach`, `hunt_damage`, and `hunt_interval`.
They prefer detected food before choosing a native target. Bites use the normal
native punch path, check protection and line of sight, and do not feed the
attacker. `hunt_when_satiated = true` allows the hunt branch to run even when
satiety is above the ordinary food-seeking threshold. `hunt_duration` limits a
pursuit in active seconds and `hunt_leash` limits travel from its start.
`hunt_territory_radius` optionally limits both hunter and prey to a sphere
around the mob's saved home; zero disables this boundary. It is checked again
on each hunt decision, so a chase ends when either leaves the territory. This
boundary is independent of the distance-from-start leash.
`hunt_warning_seconds` pauses after prey acquisition before pursuit, giving the
target time to move away; the range is 0–10 seconds and defaults to zero. The
warning pause does not extend `hunt_duration` or `hunt_leash`. Definitions may
provide `on_hunt_warning(self, prey)` for a one-shot signal when a new hunt
starts its warning pause; the prey argument is its ObjectRef. The bundled crack
spider uses this callback to play its warning sound. Hunters may set
`hunt_requires_line_of_sight = true` to require voxel visibility when acquiring
a new target; a retained pursuit may move around intervening cover, while bites
still require visibility. This flag defaults to false. Hunters may set
`hunt_withdraw_seconds` (0–30, default 0) to retreat from the last prey position
after one committed bite. The active-time retreat interrupts lower-priority
goals, but urgent threats and thermal safety still take precedence. The crack
spider uses a three-second withdrawal and remembers that target as a failed
pursuit so it does not immediately repeat the strike. Hunters may set
`hunt_recovery_seconds` to rest after an exhausted pursuit,
`hunt_recovery_below_hp` to break off below a fraction of maximum HP, and
`hunt_recovery_heal` to regenerate HP per second while resting. Recovery seeks
a loaded, supported spot under a roof and remains interruptible by threats.
Prey animals may publish a short-lived alarm when they directly detect a threat:
`alarm_radius`, `alarm_strength`, and `alarm_interval` control the call. A listener
uses `hearing_radius` and `alarm_threshold`; a heard event shares the reported
threat position with nearby mobs and activates their existing flee goal. Events
keep a bounded source species and position, retain no live object references,
and decay after 2.5 seconds. `hearing_species`, `hearing_factions`, and
`hearing_groups` can filter mob alarms; a match in any configured list accepts
the call. When all three lists are empty, any source species is accepted.
Player footsteps use their separate hearing radius and are not filtered by
these lists. Heard calls are not
rebroadcast, so they cannot chain indefinitely. Fast grounded players also
publish footstep events; rats opt in with `footstep_hearing_radius` and
`footstep_threshold`. Footstep events are limited to one every 0.45 seconds per
player and only originate on safe walkable ground. A species may define
`on_alarm(self)` for an audible response; bundled cows and sheep play their
species call at the mob's position when they publish an alarm. Definitions may
set `alarm_on_impact = true` to publish an alarm after a landing at or above
`alarm_impact_speed` nodes per second (default threshold 6); this shares the
species alarm cooldown, requires a positive `alarm_radius`, and works
independently of fall damage.
Failed
targets are skipped for ten active seconds,
with up to 16 recent targets remembered. A path-budget deferral preserves the
current pursuit. One failed route can be retried after the normal three-second
cooldown; invalid or repeatedly obstructed routes release the target.
Definitions may set `hunt_time_min` and `hunt_time_max` using the same normalized
world-clock interval. The interval is start-inclusive and end-exclusive, and
may wrap across midnight. Outside it, the mob drops its hunt and immediate
retaliation target. With `return_home_outside_hunt_time = true`, a mob with a
saved home and positive `home_radius` returns home before resuming ordinary
behavior once it leaves that radius. `return_home_at_hunt_end = true` instead
returns the mob to its saved home whenever the hunt window closes and keeps it
resting there until the window opens; urgent threat escape and thermal safety
still interrupt. The time gate is checked again at bite commit, after reach and
line-of-sight checks.

`retaliation_seconds` is zero by default and accepts up to 30 active simulation
seconds. When positive, receiving a punch remembers the latest registered
attacker's ID and GUID and refreshes that immediate retaliation duration. The
mob may then hunt that attacker even when its hunger does not require food, but
only using the attack parameters and prey/player policies already configured
for its species. Allied factions, owned/tamed Lua entities, player PvP and
callback gates, protection, visibility, range, leash, and pursuit-failure
cooldowns still apply; an ineligible attacker does not make arbitrary nearby
prey hostile. Food remains the priority for a hungry mob, while configured
fleeing takes priority over retaliation.

`attacker_memory_seconds` defaults to 60 active seconds (0 disables the longer
memory) and `attacker_memory_radius` defaults to 12 nodes (maximum 64). A mob
remembers up to four recent attackers by typed identity, last observed node,
severity, and remaining time. Accepted punches count even when armor prevents
HP loss; confirmed damage raises severity more. Repeated attacks refresh and
strengthen that entry. Severity and time decay during active simulation. A mob
opts into passive avoidance with `attacker_memory_flee = true` and flees a
remembered attacker in this larger radius. It reacquires the actor only from the current nearby-object
snapshot and never follows the saved position through unloaded terrain. Player,
native-mob, and Lua-entity memories are stored in static mob state using their
account or serialized active-object GUID. A Lua attacker can be reacquired after
reload only if its own entity persists and restores that GUID. Immediate
retaliation remains separate: a different attacker replaces that one target,
and its timer does not extend when the longer memory is refreshed. Once the
immediate timer expires, a remembered attacker receives priority among prey
already allowed by the species' selectors and player policies. The ambient
`freeminer:npc` flees a remembered attacker within its configured memory radius.
Projectile Lua entities can opt into owner attribution by preserving the string
field `fm_mob_attacker_owner` in their Lua entity state. When set to a nonempty
player name of at most 64 bytes accepted by the engine's player-name validator,
attacker memory uses that player's account identity, so a later
encounter with the player matches the projectile hit. Ownerless projectiles
continue to use their own serialized GUID; ordinary owned animals are not
attributed to their owner.

A predator remembers the last node where it observed an eligible native or Lua
prey when that target disappears or its route is rejected. For up to ten active
seconds it investigates that loaded, unprotected location while still hungry,
subject to its hunt radius and territory. The memory stores only a position,
never an object ID or player location; it expires on arrival, route failure, or
timeout. Static-data version 30 preserves this short search across unloads.
`ally_factions` optionally lists up to 16 faction tags that native prey may not
be attacked under any selector. Death and invalid or replaced retaliation targets
clear the immediate target. Lua prey
require explicit names in `hunt_lua_entities` and a `can_hunt_lua(self, object,
entity)` callback returning true. Native `hunt_factions`, `ally_factions`, `hunt_groups`,
`flee_factions`, and `flee_groups` use the saved faction and group lists described
above. `hunt_lua_groups` and `flee_lua_groups` check the Lua entity's `groups`
table for a truthy boolean or positive numeric value. Every faction/group selector
list accepts up to 16 tags. Explicit species selectors take precedence over broader
faction or group selectors. A native mob cannot attack another native mob with the
same nonempty faction or a faction listed in `ally_factions`, including when it
also matches a broader selector; an empty
faction is neutral, not an implicit alliance.

Native mobs can opt into bounded ally defense with `defend_allies = true` and
`defend_radius` (default 12 nodes). The mob considers up to 16 nearest nearby
native allies in its own nonempty faction or a faction listed in
`ally_factions`, then checks nearby possible attackers against those allies'
recent attacker memories and faction-filtered alarm events. Alarm events carry
the exact attacker GUID; the candidate must still be active and within two
nodes of the reported threat position. A match joins the normal hunt path and is
revalidated for target identity, range, visibility, PvP, Lua eligibility, and
protection before a bite. Player attackers still require `hunt_players`, global
PvP, and `can_hunt_player`; Lua attackers still need an explicit Lua prey
selector and `can_hunt_lua`. The feature needs a nonempty faction or at least
one `ally_factions` entry, a positive `defend_radius`, and positive
`hunt_damage`. It is disabled by default.

Predators can also opt into bounded pack hunt assistance with
`assist_allies = true` and `assist_radius` (default 12 nodes). The mob checks up
to 16 nearby allies in its own or an explicitly allied faction, prioritizing
allies with a live hunt target. It prefers a prey that an ally is already
hunting only when that prey independently matches this mob's configured hunt
selectors; the assistance radius can extend the usual hunt radius. Target
identity, visibility, time window, territory, PvP, Lua eligibility, and
protection checks remain part of the ordinary hunt path. Candidate matching is
capped at 64 checks per decision. The feature requires a nonempty faction or
`ally_factions`, positive `hunt_damage`, and at least one prey selector. It is
disabled by default; wolves enable it for the `wolf_pack` faction.

`hazard_memory_seconds` defaults to 60 active seconds and
`hazard_memory_radius` defaults to 3 nodes; zero disables the corresponding
setting. Contact-node damage, lava or temperature damage, out-of-water damage,
drowning, and fall damage record the affected location and source for the mob
that took damage. Starvation does not create a hazard memory. While the warning
remains, local movement and ground or water path snapshots reject steps that
move closer to that location inside the configured radius, while allowing the
mob to move away if it was hurt there. Water paths apply live hazard and memory
avoidance even when the species has no object-avoidance selectors. Hazard
memories decay, are saved with persistent mobs, and do not cause nearby
bystanders to react.

Player hunting is opt-in: set `hunt_players = true`, provide
`can_hunt_player(self, object) -> boolean`, and enable global PvP. Players are not
eligible without all three gates. Callback decisions, protection, and visibility
are rechecked before pursuing and biting. The bundled wolf reads
`fm_wolf_hunt_players`, which defaults to false.
Lua entities with an owner or `tamed` flag are excluded.

Breeding remains opt-in. Wild and resident adult cows reproduce when both
parents are adults at or above 85% satiety. After they meet, cows wait 300
active seconds before birth. Each birth costs each parent 20% of its hunger
maximum and starts a 3600-active-second cooldown for that parent.
Calves spend 1200 active seconds growing from half adult scale. They follow a
visible parent when more than four nodes away; hunger, threats and safety goals
still take priority over following. Cows inherit size, speed and metabolism
genomes with bounded mutations, and wild births remain subject to wild
population quotas. Other mods can implement ownership rules through
`can_breed`; the engine invokes it for both parents during pairing and at the
birth commit. An absent callback imposes no extra ownership policy.

Dropped food whose attempted route fails is skipped for eight active seconds,
allowing another food source or prey to be selected. A path request deferred
by the per-step budget or retry timer does not count as a failed route.

## Two-parent reproduction

`reproduction` is an opt-in table. Its `enabled` flag defaults to true when the
table is supplied; without the table, breeding stays disabled.

```lua
reproduction = {
    enabled = true,
    radius = 8,          -- partner search/leash in nodes, <= 32
    reach = 1.5,         -- mating and nearby-birth distance, <= radius and <= 4
    satiety = 85,        -- required percent of hunger_max, for both parents
    cost = 20,           -- percent of hunger_max deducted from each parent
    cooldown = 60,       -- active simulation seconds for each parent
    gestation_seconds = 0, -- active seconds after parents meet; 0 means immediate
    child_level = 1,     -- explicit fresh-instance level; parent level is not inherited
},
can_breed = function(self, partner) -> boolean,
```

An optional `genome` table enables numeric inheritance. Each supported trait is
an optional table with integer per-mille `minimum` and `maximum` bounds,
`founder_minimum` and `founder_maximum`, `mutation_chance` from 0 to 1000, and
positive `mutation_step_minimum` / `mutation_step_maximum`. For example:

```lua
genome = {
    size = {minimum=-100, maximum=100, founder_minimum=-40, founder_maximum=40,
        mutation_chance=20, mutation_step_minimum=2, mutation_step_maximum=8},
    speed = {minimum=-100, maximum=100, founder_minimum=-30, founder_maximum=30,
        mutation_chance=10, mutation_step_minimum=1, mutation_step_maximum=5},
    metabolism = {minimum=-100, maximum=100, founder_minimum=-20, founder_maximum=20,
        mutation_chance=10, mutation_step_minimum=1, mutation_step_maximum=3},
},
```

The supported traits are `size`, `speed`, `metabolism`, `thermal_tolerance`,
`caution`, and `herd_range`. Founder alleles use the world seed and persistent
GUID. Caution scales the configured flee radius from 0.5 to 1.5 and does not
change threat selectors. Herd range scales configured herd spacing from 0.7 to
1.3.
Birth allele choice and mutation use a versioned deterministic draw order and
canonical parent GUID order, so retrying one birth ID reproduces its genome.
New trait schemas extend the static mob state version and retain readers for
existing versions. State version 25 adds caution alleles, version 26 adds
herd-range alleles, and version 27 stores water need plus an optional remembered
watering location. Version 28 adds consecutive lava-contact exposure. Version
29 records whether a configured lava-edge habitat was lost and, while exiting,
the origin needed to resume the route after unload. Version 30 stores a short
last-known prey position and remaining investigation time. Older genome records load
with neutral new traits; older mob states begin with the species' configured
water need and no prior lava exposure or habitat-loss state.

Both native parents must share a species, be alive adults at `growth_seconds`,
meet the hunger threshold when pairing begins, have no remaining cooldown, and
be within range. Satiety is checked again when the birth request commits; it
does not have to stay above the pairing threshold throughout gestation.
They must also be compatible with each other's current mate reservation. Empty
factions are neutral; different nonempty factions are incompatible. The child
keeps the nonempty parent faction and inherits the sorted union of the parents'
groups. If that union exceeds the existing maximum of 16 tags, the birth is
rejected rather than silently dropping identity tags.

`can_breed` is optional and is evaluated for both parents on the server thread.
A missing callback permits otherwise eligible pairs. Any other callback result,
a false return, or a callback error rejects breeding. This is the point for a
mod to add private-farm or other ownership rules; parent IDs and GUIDs are
checked again around callback boundaries. Wild parents require
`allow_wild = true` in the reproduction table. Explicitly wild breeding marks
the child wild if either parent is wild. Named/resident pairs are the initial
use case and do not require a presence-tracking callback.

Feeding, assigned tasks, and flight retain priority over mating decisions.
Punches, threats, death, expiry, or deactivation release the paired reservation.
The pair has five active seconds to reach breeding distance. The configured
gestation then advances on active simulation time, with a five-second commit
margin; neither the mate target nor timer is saved, so unload cancels it. A
selected pair drains no resources until a newborn has
actually registered and both parents are still eligible. Birth costs and
cooldowns are applied to both parents after that registration. The child starts
with fresh species state, including normal hunger/stat initialization and
juvenile clearance, rather than a parent's combat memories, food operation,
static Lua payload, or HP. An optional `genome` definition can enable `size`,
`speed`, `metabolism`, `thermal_tolerance`, `caution`, and `herd_range`. Each
trait defines per-mille
allele bounds, founder variation, mutation chance per thousand, and a bounded
mutation step. Founders receive stable alleles from the world seed and GUID.
Each child receives one allele from each canonically ordered parent, then
applies configured mutations using a versioned seed mix based on world seed,
birth ID, and parent GUIDs. The two-allele genome is saved with the mob. Size
affects visual and collision scale, speed affects walking speed, metabolism
affects hunger drain, thermal tolerance widens or narrows configured thermal
damage thresholds, caution scales flee distance by 0.5–1.5, and herd range
scales separation spacing by 0.7–1.3. The explicit birth level is still bounded by the
species' declared level range.

Mating and birth selection are bounded: at most 64 nearby candidates are
considered, nine bounded child positions are searched, and the environment
keeps at most 256 pending requests with one pending request per parent pair.
Parent IDs/GUIDs are revalidated at commit rather than retaining object pointers
across callbacks or asynchronous work. Child creation is committed only after
active-object iteration, using normal native registration. Failed candidate
positions are retried within that bounded list without deducting parent food.
If parent context or policy changes after registration but before the cost
commit, the rejected child is removed; completed births are never duplicated
by a second parent's tick in the same frame.

Both parent mapblocks must be loaded. The accepted child position remains in the
initiating parent's mapblock, and the other parent may occupy an adjacent
mapblock. The child block holds a prepared birth journal; the server checkpoints
the parent locks and exact child record, applies receipt-based parent costs,
saves participant blocks, then clears the journal. Failed checkpoints enter a
bounded replay queue, and stored native mob activation can be retried before
replay. Child support, physical footprint, current protection, reach,
species/world population caps, including stored native mobs in mapblocks held
in the map cache, and stored residents in the child block are checked at commit.
This supports nearby cross-block parents, not arbitrary multi-region or group
transactions. A pending mating request is transient and is canceled on unload;
only an already prepared birth is replayable. Storage-backend crash durability
and failed-object activation recovery still need end-to-end validation. The
candidate position is not a trusted spatial index or worker input. Climate,
food, geometry, visibility, and protection are still evaluated by server-owned
code.

The committed birth writes a `[fm_mob] event=birth` diagnostic containing the
species, both parent GUIDs, and the child's persistent GUID. It follows the
existing species/GUID log filters instead of producing unfiltered herd spam.

## Persistence and simulation

With verbose logging enabled, native mobs emit `[fm_mob]` activation,
deactivation, committed feeding, goal-change, and completed-birth events. Goal-change messages
are limited per mob, with suppressed transitions counted and reported. Trace
logging adds sampled decision state at most once per four simulation seconds per
mob. Set `fm_mob_log_species` to an exact species name and/or `fm_mob_log_guid`
to a persistent GUID to restrict these verbose and trace events. Empty or
omitted filters match all mobs; when both are set, both must match. Filters are
read when a mob activates, so changes take effect on its next activation. Normal
warnings and errors are not filtered. Path-worker trace events correlate ground
and water submissions with accepted or rejected results by per-mob request
sequence and include endpoints, outcome, waypoint count, elapsed search time,
expansion count, and the first waypoint segment rejected by live terrain or
movement checks. Trace mode also writes a ten-second queue summary with
decision backlog by distance/population class, decisions served, remaining path
budget, and aggregate worker queue, in-flight, and worker counts. Native worker
queue reports include queued, running, and rejected jobs by mod namespace and
brain, path, or route-cost class. Region and event-family filters, full spawn
gate traces, Lua async owner/reason reports, and broader stale-result/route
lifecycle details remain unfinished.

Static state v20 appends up to 16 failed dropped-food memories after v19's
pending death-drop flag. Each entry stores the item GUID, node position, and
remaining active-time expiry, capped at eight seconds. Static state v19 added
the pending death-drop flag after the v18 carried-food stack. The validated-home
flag followed the v12 genome in v17. It saves the fallback home anchor and
stores at most one carried food item. Older versions use the saved object
position as the fallback anchor when their home was already a den.
Versions 1-15 remain readable and treat saved home positions as provisional
unless they contain the validated-home flag.
Versions 1-11 receive founder genes when their species enables a genome. The
active-time reproduction cooldown was introduced in v9. No mate target or queued
birth intent is stored in a parent, and a child receives a fresh static record.
Older states restore with species defaults for fields they did not contain.
Saved stat IDs and values are bounded and validated; recognized values are
clamped to current slot bounds, while IDs no longer present in a definition are
ignored. Needs and climate pause while a mob is unloaded, including stat rate
updates. Malformed/future payloads remain retained for recovery. Level
sampling uses an integer-lattice value-noise field keyed
by world seed and species, including negative coordinates, then clamps and
quantizes to the declared level range. The resulting level is saved and drives
the bounded HP and speed multipliers.

Growth is opt-in through `growth_seconds` and `growth_initial_scale`. New mobs
start at the configured fraction of their adult visual and physical size and
grow over active simulation time. Existing v1-v4 saves remain adult-sized.
Physical mobs postpone an increase if the larger footprint lacks safe ground or
the larger body is obstructed, and retry later. Growth pauses while unloaded.
Definitions can set `parent_follow_distance` for growing offspring. Births save
both parent GUIDs with the juvenile; while it is still growing, it follows a
visible same-species parent when farther away than that distance. Hunger,
threats, and safety goals interrupt following, and an unloaded parent is not
tracked through unknown terrain.

Native species can define ordinary directional following with `follow_species`,
`follow_factions`, `follow_groups`, `follow_lua_entities`, or
`follow_lua_groups`, plus `follow_radius` and `follow_distance`. The mob selects
the nearest matching active native or Lua mob from its bounded perception
snapshot and follows it through the normal route follower. `follow_players`
enables player candidates and requires a `can_follow_player(self, player)`
callback; players remain neutral by default. `follow_switch_margin` (default
1.5 nodes) and `follow_target_dwell_seconds` (default 3 seconds) prevent small
distance changes from repeatedly switching the followed actor. A lost or
ineligible target is released immediately. Food, threats, mating, juvenile
parent following and an active brain decision take priority; following resumes
when those goals finish.

AI decisions run at 4 Hz within 32 nodes, 1 Hz through 64 nodes, and 0.25 Hz
beyond that while the active object manager continues normal movement and
replication. Stat and weather updates run at 1 Hz, 0.5 Hz, and 0.25 Hz. Hits and
right-clicks temporarily promote the mob. Native object static positions are
currently limited to 200,000 nodes with `USE_POS32`, or 30,000 nodes without it.
The 32-bit bound stays below the signed F1000 world-position limit at the
default block scale.

Ground steering checks collision clearance and support under the projected
footprint using node collision shapes. Natural spawns use the floor shape to
choose their height, then check support across the mob's footprint. Steering
tries nearby directions when blocked and stops when no checked direction is
safe. Configured ground mobs can jump toward a supported, unobstructed higher
landing; `jump_height` limits the maximum apex in nodes. A blocked food or home
route can use a short ground path with upward jumps and configured downward steps;
one search is allowed per server step. Paths have a retry delay and each
upcoming segment is checked again. Downward movement requires a supported landing
and a clear, non-liquid, non-hazardous route. Birds use a bounded lift phase,
sample nearby supported landing spots, and steer to a safe candidate before
restoring gravity for descent. Birds can prioritize safe home-adjacent supports
in group `mob_roost` or listed in the species' `roost_nodes`; a roost return
uses the normal route follower.
