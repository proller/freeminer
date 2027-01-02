# Freeminer mob species and habitat variants

The species designs below cover the initial rat, cow, bird and NPC, followed by the wolf, fish and shark. Species profiles include both bundled definitions and proposed encounters. Check their implementation notes before using an example as a runtime requirement. See the [core implementation plan](fm_mobs_plan.md) for engine work and the [native mob API](fm_mobs.md) for the features already exposed. [Earth regional wildlife](fm_earth_mobs_plan.md#animals-near-people-and-in-the-wild) describes the map-derived populations and their shared habitat requirements.

## First mobs

Species definitions configure shared native behavior. Implement new built-in behaviors as reusable C++ components under the [general architecture requirement](fm_mobs_plan.md#general-architecture-requirement).

Put the initial definitions in the Freeminer game mod so the core can exercise the same API future mods will use. Start each species with explicit spawn and use natural rules once the spawn scheduler is ready.

| Mob | First behavior | Candidate natural spawn and acceptance |
| --- | --- | --- |
| Rat | Timid ground forager. Avoids every nearby player and other mob, including other rats. Searches for dropped food when the area is quiet and can carry surplus food home. | Sheltered dark ground with clearance. Finds and consumes one unit and escapes along walkable terrain. Use it to validate the first SAO, small hitbox and fast steering. |
| Cow | Larger passive grazer. Eats green vegetation, grazes grass-covered ground down to dirt, and seeks a mate when well fed. | Grassy land in small groups. Its full footprint fits the spawn and path, protected forage survives, and two well-fed adults can produce a calf where there is room. |
| Bird | Ground forager with bounded autonomous flights. Species set maximum flight distance, powered duration, and cooldown. Take off toward a loaded, supported landing site after checking the full body and sampled flight arc, with a bounded 3D A* route when the direct arc is blocked. | Spawn on safe outdoor ground or a perch. Validate clearance throughout flight, landing support, and recovery from a removed target or blocked route. Flee, return-home/roost, thermal seeking, and free wandering can trigger flight. Persist the selected safe roost near home; longer-range global flight routing remains future work. The detour search consumes the shared per-step mob path budget and is capped at 512 expansions, 32 nodes per axis, and 32 simplified route segments. |
| City cat | Small settlement wildlife. Keeps a short home range and hunts native rats and cave rats. | Earth street anchors, with one persistent source marker per anchor, a nearby active cap, and a delayed replacement after a missing cat is observed. |
| City rat | Small urban forager with the rat's existing fear and food-cache behavior. Searches nearby street approaches for a safe den. | Earth street anchors, with a separate local cap and persistent source markers; existing general natural rules remain in effect. |
| NPC | Named, non-hostile resident. Remembers its home and bounded repeat-visitor familiarity, walks a short route, and can be greeted through right-click. | Place by script or an explicit settlement rule. Retains name, home and familiarity through unload and restart, and resumes interaction promptly when a player approaches. |

### Rat den discovery and food cache

Extend the rat with a configurable den search and hoarding behavior. P5 already saves a home position, initializes it from the spawn location, and supports short ground paths for food and home routes. Use that saved position for the chosen den and distinguish a provisional spawn anchor from a validated den. Enable the hoarding behavior by species so the basic rat can still run with its current goals.

The current implementation samples up to 256 loaded candidates every 15 active
seconds in deterministic rings spanning the configured 24-node radius. It
checks the anchor height and nearby vertical offsets, then evaluates ground
routes for at most 16 structurally valid candidates: the eight nearest and
samples distributed across the remaining radius. This keeps route work bounded
while allowing a blocked near area to fall back to farther shelters. A candidate needs a dry, safe
floor, darkness, a nearby solid roof, body clearance, and a bounded loaded ground
route from the rat. The accepted position replaces the provisional spawn anchor
as the current home, while the original spawn or configured home is retained as
a fallback. The den and fallback are saved in static-data version 17;
`/mob_info` exposes `home_is_den`. Every search interval, a loaded den is checked
for floor support, dryness, darkness, and roof cover. An unloaded site is
treated as unknown and checked later. A den that fails structural checks is
abandoned and the rat returns to its fallback home. A carried-food return
abandons the den after three completed path failures and restarts the search
from its fallback anchor.

Hungry rats return to their den for cached food when it is closer than any
reachable dropped item or edible node. They wait briefly for the next cache
count refresh if that cached food was removed. Rats collect one eligible
dropped-item unit when their satiety reaches the
configured `den_collect_fraction`, the den cache has room, and the item is
outside the cache radius. Pickup uses the existing food reservation and diet
checks, keeps the exact item stack and metadata, and does not grant eating
effects. A rat returns the unit to its den and drops it as a normal item; it
eats the carried unit if hunger rises during the return. Cache capacity counts
eligible item units within `den_cache_radius`, with a bounded nearby-object
scan. When the cache fills en route, the rat waits with its food until space
opens. The carried unit and pending death-drop state are saved in static-data
version 19. If dropping on death fails, the mob retries before removal and
restores that retry after activation. Native item stacks now use a tagged
static-state payload owned by `ItemSAO`; the matching Lua item entity is also
updated so its merge and pickup callbacks see the remaining stack. Item and mob
static snapshots refresh as food is taken, carried, or dropped. Eating a carried
unit applies its needs and clears the carried stack in one mob static-state
checkpoint before the Lua consumption callback. Before pickup changes either
participant, the server writes a prepared record containing both exact
pre-transfer snapshots to each affected block. It then changes the source and
mob in memory, saves both final snapshots, and clears the record. A saved copy
can therefore restore both sides if a crash interrupts sequential cross-block
writes. Activation replays the record against stored objects before activating
them, saves both reconciled blocks, then clears the record. If replay waits on
an already-active counterpart, activation is deferred and retried with a
four-block-per-step budget. If a final checkpoint or journal cleanup fails
after either participant changes in memory, both participants freeze while
the server retries the commit forward. A process restart discards this
transient retry state and replays the durable prepared snapshots, rolling the
transfer back. The in-memory retry carries the deferred `on_eat` hook and
delivers it after a successful commit; a crash between journal cleanup and
hook delivery can skip that callback. An unreadable journal releases the
in-memory freeze and remains preserved for operator repair. The framed journal
codec accepts version-1/2
two-parent birth entries, version-3 one- or two-parent birth entries, and
version-2 food-transfer entries, including removal markers. Backend crash
behavior and live
two-rat/player contention validation remain open.

Rat definitions can enable `activity_time_enabled` and set a half-open
`activity_time_start`/`activity_time_end` interval in the 0–23999 world clock.
`activity_time_variation` applies a stable per-rat shift to both bounds. The
rat and cave rat forage during the night interval, with up to 900 clock units
of individual variation. Outside that interval, a rat with a valid den and no
urgent food need returns to the den and rests there. Threat response, carried
food, eating already in progress, and urgent thermal seeking retain priority;
a rat without a valid den continues its ordinary behavior. Live day/night
behavior tuning remains open.

Cows with `home_rest_hot_above` set enter a shade-rest routine when sampled
heat reaches that threshold. They search within eight nodes for loaded,
supported ground under a walkable roof, then use the normal ground follower to
reach and rest at the nearest safe cover. The routine resumes ordinary behavior
after heat falls two units below the threshold; food, threats, assigned tasks,
and urgent comfort seeking take priority. If no cover is available, the cow
continues its normal goals and retries the bounded search later.

Wolves use the same optional threshold and safe-cover search. The bundled wolf
and snow wolf set `home_rest_hot_above = 38`; when hot, a satiated wolf drops an
ordinary hunt only after a reachable shade site is found, then rests until heat
falls below 36. Hunger, retaliation, threats, and hunt-recovery behavior keep
their higher priority.

All rat variants use the same fear rule. Any player or other living mob within the configured range triggers avoidance, even a passive animal, villager, or another rat. Rats enter flee behavior within five nodes and retain it until threats leave the seven-node exit radius; the optional `flee_exit_radius` defaults to the existing `flee_radius` for other species. Include native mobs and Lua entities explicitly typed as `animal`, `monster`, or `npc`, entities listed by the game adapter, and Lua entities tagged in an `animal`, `mob`, `monster`, or `npc` group. Unmarked helpers and decorative Lua entities stay neutral. Dropped food remains eligible for foraging.

Fleeing takes priority over eating, collecting, and returning home. Prefer a safe route away from nearby threats and toward reachable cover. If a threat blocks the den entrance, use another escape route or hide in safe cover. Resume the interrupted task after a short period without a nearby threat. Test with a player, a passive cow, another rat, and a Lua mob. Verify that an edible dropped item can still be approached when the area is quiet.

**Current behavior.** Rats and cave rats sample short horizontal escape routes when fleeing. Candidate routes must stay loaded, supported, collision-safe, free of avoided or damaging nodes, farther from the threat, and inside the configured home radius. A roof within four nodes gives a shelter preference; if no safe candidate exists, the rat uses its ordinary immediate flee steering. The route is selected again as the rat or threat moves, so testing should still cover blocked den entrances and live escape behavior.

1. **Choose an existing shelter.** Probe nearby loaded terrain incrementally for a dark, roofed pocket with dry floor, enough clearance for the rat, a safe food drop spot and a walkable entrance. Prefer small chambers with some cover over large open caverns. Check daytime light or sky exposure so an open field at night does not qualify. Score reachable candidates by shelter, distance and nearby threats. Start with dens reachable by the current short, same-height ground follower. Keep the best valid den until it floods, becomes exposed or remains blocked after retries. Treat an unloaded block as unknown and defer validation until it returns. If there is no valid den, keep foraging and retry the search later.
2. **Choose between eating and carrying.** Reuse the rat's current dropped-item diet and food radius. When hungry, look for reachable food, including any food already cached in the den. When comfortably fed, choose `collect_food` if a den exists and its cache has room. Search for food outside the cache radius and carry at most one unit at a time. Use separate eat and collect thresholds to keep the rat from switching goals around a single hunger value. Fleeing can interrupt a return trip, and renewed hunger can make the rat eat the food it is carrying. The reserved one-unit pickup, carried-food persistence, bounded cache counting, return, drop, hungry-carrier eating, and persisted death-drop retry are implemented. Live contention validation remains open.
3. **Transfer the item.** Recheck reach, identity, item type, count and protection when picking up the unit. Reuse the existing single-unit take operation with a carry outcome. Keep the exact item and its metadata, and leave the remaining stack in place. Only eating gives a stat reward. Return via the existing waypoint follower and drop the food as an ordinary item at the den. Limit nearby cached units, keep them available to players, and apply normal item expiry. If the den becomes unreachable, keep the carried unit while seeking another den or release it at a safe position. Release it on death through the normal drop path.
4. **Persist and test ownership.** Save the selected den and optional carried stack in bounded, versioned mob state. Keep paths and short-lived claims transient. Each pickup or drop has a single server-thread commit. Clear the carried stack after a successful drop and preserve it when spawning the item fails. The paired transfer journal now records exact snapshots, replays them idempotently before static activation, and clears only after both blocks save; test this with forced interruptions at each checkpoint. Also test two rats competing for one item, a player taking it first, a changed or flooded den, an unload mid-carry, and a hungry rat returning to eat its cache.

### Cow grazing and breeding

Expand the cow diet in `freeminer_mobs`. P5 already lets cows eat the five Default Game grass stages and replace taller grass with the shortest stage. Reuse `food_nodes` and `food_node_regrowth` for the broader diet. Resolve vegetation by registered names or explicit game-maintained forage groups so modded plants can opt in.

| Forage | Result of one bite |
| --- | --- |
| Grass and other green ground plants | Shorten taller grass to its smallest stage. Consume the smallest stage or a single plant unless it has a configured regrowth stage. |
| Flowers of every type | Graze one reachable flower of any variety or eat one dropped flower item. |
| Leaves | Consume one reachable leaf node. Include Default Game's leaf variants and allow game overrides for orchard or decorative foliage. |
| Cactus | Consume one reachable segment. Prefer the top of a column and skip a lower segment if removing it would leave cactus above unsupported. |
| Grass-covered dirt | Replace `default:dirt_with_grass` with `default:dirt`, and dry grass-covered dirt with its matching dirt node, leaving the solid floor in place. Let the game's grass spread rules handle recovery. |

Select a standing position within reach of the plant or ground surface. In particular, a cow can graze the top of a solid grass block from above or beside it. Recheck the node, reach and protection on commit and grant satiety only after the replacement succeeds. Give nearby suitable forage priority and keep configurable grazing intervals so a herd can feed without clearing a pasture in one pass.

For `food_nodes_top_only`, reject a target when the loaded node directly above
is another configured top-only forage node, even if it is a different node
name. If that support sample is unloaded, defer the bite rather than assuming
the target is at the top. Cows also accept `group:mob_cactus` for both forage
and top-only selection, so games and mods can mark stacked cactus variants
without editing the species adapter. This prevents a lower cactus segment from
being removed beneath another configured cactus type.

Use satiety to trigger a shared mating goal. Start tuning at **85% satiety for each adult**, with the threshold and satiety cost configurable. P5's current forage goal stops at 85%, so keep any higher breeding threshold reachable by ordinary grazing. Allow one pending mate reservation per adult. Both cows must still be well fed, eligible and within reach when the server places a calf. Require safe space and a free population slot. Deduct satiety from both parents and start their breeding cooldowns after successful placement. The calf starts small and becomes eligible to breed after maturation. Natural grazing can feed the entire cycle, and player feeding can help through the existing food action. Use the [shared reproduction plan](fm_mobs_plan.md#reproduction-and-inherited-traits) for persistence and inheritance.

Cows also use a versioned two-allele genome for size, speed, metabolism,
thermal tolerance, caution, and herd range. Sheep inherit bounded caution and
a separate herd-range trait, so their flee distance and preferred spacing vary
independently of their cow-derived behavior settings.
Founder variation is seeded from the world seed and persistent GUID; calves
inherit one allele from each parent with bounded, per-trait mutation. Size
changes visual and collision scale, speed changes walking speed, and
metabolism changes hunger drain, caution scales flee distance by 0.5–1.5, and
herd range scales separation spacing by 0.7–1.3.
Cow thermal tolerance widens its comfort
interval around the midpoint: an expressed +200 changes 12–30 to 10.2–31.8.
For species with weather or liquid-temperature damage configured, it also
reduces that damage rate by the inverse multiplier; direct node-contact damage,
including lava contact damage, is unchanged. `/mob_info` exposes both alleles
and the expressed per-mille mean so breeding outcomes can be inspected.

Cows and sheep also track water need independently from hunger. Their configured
water drain raises need over active time and scales with the inherited metabolism
multiplier; once it crosses `water_seek_fraction`,
they look within `water_seek_radius` for loaded group-water nodes with a safe,
supported bank. Water nodes can set the `mob_water_quality` group from 1 to
100; untagged water defaults to quality 100 for compatibility. Nodes with a
positive `mob_water_unfit` group are always rejected. Each species can set
`water_min_quality` (0–100; default 0) to require cleaner water. These quality
groups affect drinking-site selection only, not swimming or aquatic habitat.
A validated watering node is retained in versioned static data.
At the edge they lower need by `water_drink_amount` per decision. Unsafe liquids,
unloaded nodes and unsupported banks are rejected. `/mob_info` reports current
water need. `water_damage` can apply gradual damage after
`water_damage_start_fraction` is reached; cows and sheep use a low rate, while
other species have water needs disabled by default. Need and dehydration pause
while the mob is unloaded.

Test leaves, standing grass, cactus, grass-to-dirt, protected terrain, and two cows trying to eat the same node. Test that one full and one hungry cow wait, two full adults produce one calf, and a failed placement leaves both parents' satiety available for a later attempt.

The cow and sheep definitions accept forage, flower, and leaves node groups.
Foliage registered by Default Game or another game mod therefore joins their
node diet without adding each node name to the species adapter.

New calves and lambs retain both parent GUIDs in native static data and follow
the nearest active parent when separated by more than their configured
`parent_follow_distance` (4 nodes for cows, 5 for sheep). Following ends when
the juvenile reaches its configured growth duration. Hunger, threats, and
other urgent goals still take priority; an unloaded parent is not pursued.
The native decision loop now resolves parent GUIDs only among its bounded,
validated nearby-object snapshot, and follows the nearest living matching
parent after urgent food and breeding work but before ordinary brain, herd,
and wandering choices. It does not use a remembered parent position.
Growth age now advances only as the next physical size step is reached. If the
larger collision box lacks support, water clearance, or object clearance, the
mob keeps its current age and retries that step later instead of accumulating
blocked growth and suddenly jumping to a much larger size. Live narrow-space
and long-term maturation behavior still need gameplay validation.

### Cow and sheep herding

Give cows and sheep an adjustable preference for staying near their own species. Start with a loose herd for cows and a tighter flock for sheep. Animals spread out to graze and gather again when they drift too far apart. A lone animal continues its usual routine.

| Proposed species setting | Cow starting value | Sheep starting value |
| --- | ---: | ---: |
| `herd_strength` from 0 to 1, with 0 disabling herding | 0.35 | 0.65 |
| `herd_radius` for horizontal neighbor range | 12 nodes | 10 nodes |
| `herd_vertical_radius` for vertical neighbor range | 4 nodes | 4 nodes |
| `herd_spacing` for preferred minimum distance | 2 nodes | 1.5 nodes |
| `juvenile_herd_strength` while growing | 0.55 | 0.85 |

Steer gently toward nearby herd members when there is room. Give each animal space and follow safe ground around fences and drops. Use reachable grazing spots within the herd's area when possible. An animal can split off for food, shelter or escape and rejoin later. Calves and lambs use `juvenile_herd_strength`, which decreases linearly to the adult setting over their growth duration. The setting is optional for other growing species.

**Current behavior.** Herd movement uses the mob's cached nearby-object snapshot
and considers up to 64 active same-species neighbors, plus explicitly selected
cross-species neighbors from `herd_groups` or `herd_factions`. Membership must
fall inside both the horizontal `herd_radius` and vertical
`herd_vertical_radius` (four nodes by default). Cow, sheep, highland sheep,
cliff goat, and savanna grazer profiles share the `grazing_herd` group. During wandering, food
approach, and grazing approach, direct local steering blends the chosen heading
toward the neighbors' center, or away from the nearest animal when it is inside
the preferred spacing. For growing mobs, the blend uses the linearly changing
juvenile strength. It still passes
through ordinary movement-safety checks. A computed ground route remains in
control until its next waypoint, and urgent goals such as fleeing, returning
home, hunting, or temperature seeking do not receive the herd adjustment.
During ordinary herd regrouping, the mob now follows the bounded center of
live same-species neighbors rather than trailing only the nearest individual;
close spacing still steers away from the nearest animal. The center is used as
a goal for the ordinary safe ground route follower, which retains its terrain,
collision, jump, and drop checks.
Grazing search samples up to twelve safe food nodes, then ranks them with the
bounded multi-target ground or water path worker and a herd-center preference.
The search uses the mob's configured jump, drop, clearance, hazard, and soft
avoidance costs. It runs only when a worker and the per-step path budget are
available; an incomplete search or unavailable worker falls back to the
straight-distance heuristic. Complete searches discard unreachable plants.
Before choosing a result, the server checks the sampled terrain revisions,
start position, current plant, protection and food reservation; the normal path
follower still validates travel to the selected plant. Live pasture behavior
validation remains open.

Sheep use the shared two-parent reproduction system with the same bounded
85-percent satiety threshold, 20-percent cost, five-minute gestation, and
one-hour cooldown as cows. Lambs inherit the sheep's caution and preferred
herd-range alleles, retain both parent GUIDs, and use juvenile flock strength
while growing. Highland sheep inherit these reproduction settings through
their species definition copy.

Test loose and tight groups in a pasture, through a narrow gate, and after a predator approaches. Verify that separated animals rejoin when a route opens, hungry animals can leave to find food, and a strength of zero restores independent movement.

## Wolf mod

Add the wolf as a follow-on species in `freeminer_mobs`. Register its model, movement, diet, prey selectors and spawn rules in Lua. Add a reusable native hunt goal to the core so other predators can use the same perception, pursuit and attack logic. P5 already supports dropped-item diets through `food_items`. Verify scavenging with that existing API first.

| Target | Eligibility | What the wolf does |
| --- | --- | --- |
| Dropped meat | A reachable item stack matching a configured item name or item group. If registered, `mobs:meat_raw` is added to the wolf diet by the Mobs Redo adapter. | Approach and eat one unit per feeding action. Apply the diet's hunger and optional HP effect after the take succeeds. Keep the rest of the stack available to players and other wolves. |
| Live mob | A configured native species or a Lua entity registered by another mod. Start with cows, savanna grazers, and optionally sheep. The adapter recognizes `mobs:sheep`, `mobs:sheep_*`, and `mobs_animal:sheep_*`; owned or tamed Lua mobs remain ineligible. | Acquire prey only when the hunter's configured visibility policy permits it; wolves require line of sight to start a hunt. Stalk, chase and attack through the target's normal damage and death path. Look for meat dropped by that path after the kill. A kill by itself gives no nutrition. |
| Player | World and species settings explicitly enable player hunting, and the player passes the game's eligibility and protection checks. Default to passive toward players except where the game explicitly configures a defensive response. | Chase and bite with the normal damage and armor hooks. Player combat and feeding remain separate. Only a regular, eligible dropped meat item can feed the wolf. |

**Behavior.** When hungry, prefer nearby reachable meat because it is cheaper to obtain than live prey. Otherwise score eligible prey by distance, reachability and the species' aggression rules. Switch from roaming to stalking or chase, then bite at short range after a cooldown. Recheck target identity, policy, reach and line of sight each time a bite lands. Break off when the target escapes the configured leash, the path fails repeatedly, the wolf is hurt enough to flee, or the hunt runs out of time. Return to normal roaming when fed. Cache failed targets briefly so several wolves do not repeatedly pursue unreachable prey.

**Game integration.** Give mods explicit prey registration or optional name-based adapters. The Mobs Redo adapter adds the raw meat item and sheep entity names only when those registrations exist. Unknown Lua entities, dropped items and decorative objects are ineligible as living prey. Keep prey tags independent of meat item groups. Use standard native and Lua mob combat hooks so armor, immunities, ownership rules, death callbacks and normal loot still apply. Check wolf-specific player eligibility before calling the damage path. P5's `PlayerSAO::punch` treats the PvP setting in the player-attacker case, so the wolf needs its own player-hunting policy check. Nearby engaged wolves use the normal combat update tier. Resolve attacks and item takes on the server thread.

After Lua eligibility and protection callbacks, the server rechecks that both hunter and prey are still registered at the same identities and positions, that prey still has HP, and that player hunting and PvP remain enabled before committing the chase.

**Rollout.** The current wolf uses a night-only natural rule with a population cap of 12 and one per mapblock. Its hunt window is the half-open time-of-day interval 18:00–06:00, including the wrapped night interval; target acquisition and every bite check the window, immediate retaliation ends when it closes, and the wolf returns to its saved home when it leaves its home radius during the day. Both hunter and prey must remain within 24 nodes of the wolf's saved home during a hunt. Wolves set `hunt_requires_line_of_sight`, so new native, Lua and player prey must be visible when the hunt starts; a retained target can be pursued behind cover, but every bite still checks visibility. Player hunting is disabled by default; `fm_wolf_hunt_players = true` enables the species selector, while global `enable_pvp`, callback eligibility, bite visibility and protection checks remain required. A wild wolf whose home route remains failed for 120 active seconds retires after it is more than 96 nodes from players. Live population balance and the suggested terrain-specific hostile species remain open. Test a native cow, a compatible Lua mob and a player with hunting disabled and enabled. Verify armor and protected-area behavior, leash and obstruction handling, prey death hooks and actual meat drops. Also test native and Lua item stacks, player pickup during feeding, two wolves competing for the last unit, and a bite after the original target unloads.

Natural wolf spawning requires one registered native prey species within 32
nodes; snow wolves use the same prey list within 48 nodes.

## Fish and shark

Add a herbivorous fish and a predatory shark as follow-on species in `freeminer_mobs`. They share a native swimming profile and use the existing diet, hunger and hunting systems. Fish now has a low-density natural spawn rule for loaded water columns 1–8 nodes deep. Clownfish now use a separate low-density rule in shallow `rainforest_ocean` water. Ordinary sharks use a rare coastal rule in `rainforest_ocean` and `savanna_ocean`, at 8–24-node water depth; the separate deep-water rule remains restricted to cold oceans.

| Mob | Food and behavior | Habitat and spawning |
| --- | --- | --- |
| Fish | Browses reachable aquatic greens such as kelp, seagrass and algae, plus configured green food items in the water. When hungry, searches for plants. When fed, roams nearby. Flees sharks toward cover or into a channel its own body can fit through. | Loaded safe water 1–8 nodes deep, with full-body clearance, a low per-block cap and bounded attempts. |
| Clownfish | Reuses the small fish's diet, swimming and shark-flee behavior with its reef model and coloring. | Low-density spawn in warm `rainforest_ocean`, in loaded safe water 1–8 nodes deep. Its spawn temperature range includes the Default Game tropical ocean climate. |
| Shark | Hunts fish and other configured aquatic prey. Patrols when fed. When hungry, pursues reachable prey, bites at close range, and can eat eligible meat drops through the normal item food action. Set `fm_shark_hunt_players = true` to opt in to player hunting; the player must be in water with full-body shark clearance, and global PvP and protection checks still apply. When outside its configured depth band, it returns to water 8–24 nodes below the surface before resuming ordinary goals. | Rare spawn in `rainforest_ocean` and `savanna_ocean`, in loaded water columns 8–24 nodes deep. |
| Swamp ambush predator | Reuses the shark mesh and swimmer, hunts fish and reed fish, and makes short warned pursuits with a strike retreat. Its preferred 1–3-node depth band draws it back toward shallow pool water after a chase. | Rare, single spawn in warm, humid `rainforest_swamp` water 1–3 nodes deep, sharing the aquatic-predator cap. |
| Deep-water shark | Reuses shark hunting and water navigation, with a cold-water texture and a preferred patrol band 24–48 nodes below the surface. | Low-density natural spawn in `tundra_ocean`, `icesheet_ocean`, or `snowy_grassland_ocean`, only in loaded water columns at least 24 nodes deep and within 32 nodes of registered aquatic prey. Deeper columns can admit a spawn; the mob then seeks its preferred patrol band. |

Fish and clownfish flee ordinary sharks, deep-water sharks, and the swamp
ambush predator, and enable `flee_to_cover`. When a live swimming predator is
also configured to hunt that fish species, the flee decision probes two
bounded water shells in 26 directions. A refuge must fit the fish's full collision box, increase
distance from the predator, and reject the predator's full collision box.
Avoided or hazardous cells and occupied physical space are rejected as well.
The fish follows the ordinary water path toward the best refuge; if no refuge
is found or its route fails, it falls back to direct fleeing.

`freeminer:swamp_ambush_predator` reuses the licensed shark mesh with swamp
coloring and the native shark swimming and hunting behavior. It hunts fish,
reed fish, and clownfish within an eight-node radius and twelve-node leash,
warns briefly before pursuit, and retreats for three seconds after a strike.
Its preferred depth band is one to three nodes below the local water surface.
The natural rule is rare, single-animal, and limited to loaded `rainforest_swamp`
water columns one to three nodes deep at warm, humid spawn climate. It shares
the existing aquatic-predator category cap with sharks. Live combat balance,
wetland placement, and ordinary-client model validation remain open.

Liquid node definitions can add the signed `fm_mob_liquid_heat` group to adjust
the Freeminer block-heat proxy for immersed mobs, comfort-route candidates,
and aquatic natural-spawn temperature checks. Swimmer spawn checks also apply
the species' `water_heat_offset`, averaging the candidate water nodes that
intersect the species collision box rather than using a mapblock-wide liquid
value. An unavailable cell defers the climate check. This supports explicit
hot or cold liquids; ordinary water has no added offset. Fish and clownfish set
low-rate water damage thresholds ten heat units outside their spawn ranges;
sharks use broad limits, while the deep-water shark has a lower hot limit
and a depth cooling gradient. These values use the Freeminer heat proxy,
not calibrated Celsius temperatures.
The engine does not yet derive liquid temperature from fluid simulation. The
deep-water shark also applies `water_depth_heat_per_node = -0.3`, so its bounded
depth sample contributes a cooling gradient to comfort seeking; this is a
species tuning proxy, not a simulated current or universal property of water.
Safe-water checks reject any node in the `lava` group even if it is also tagged
as water. This applies to direct swimming, water-path snapshots, immersion and
breathing samples, escape routes, natural spawning, and `/mob_spawn` placement.

- **Swimming.** Use horizontal and vertical steering with species-specific speed and full-body clearance checks along the next segment. Treat air, land, incompatible liquids and unloaded terrain as blocked during normal swimming. Fish and sharks use direct steering in open water and a bounded, asynchronous six-neighbor water search when a route is obstructed. The search shares the native path worker and per-step budget with ground paths, checks clearance for the mob's collision box, and revalidates each waypoint against live water and hazards. Longer goals chain local searches through safe-water waypoints near the projected route, and failed waypoints are skipped in favor of nearby alternatives. A selected endpoint must reduce maximum-axis distance to the requested target, so a safe projection cannot send the mob backward. If the projection falls on land and the nearest radius-two ring has no safe endpoint, the follower samples the 26 face, edge and corner directions at every radius from three through 24 to choose a water detour. Searches that hit their expansion budget retry the current endpoint; a completed search with no route tries another candidate. Flowing-liquid snapshots use bounded directional costs; they do not apply a physical current force. A species can set `water_depth_seek_min` and `water_depth_seek_max`; outside that band it selects a bounded nearby full-body water endpoint at a permitted depth and follows the normal water route. Ordinary sharks use 8–24 nodes; the deep-water shark uses 24–48. The search samples at most 48 candidate positions evenly across its four-node horizontal rings and nearby vertical offsets, chooses the closest valid depth, validates a retained target against the live water column, and skips up to eight recently failed depth targets before retrying them. Swimmers seeking breathable ground now consider bank heights within their configured step, jump and drop capabilities. Water rescue similarly searches supported banks across those bounded vertical limits, checks full-body clearance, hazards, and physical-object collision, and examines at most 512 bank candidates per search. That candidate budget is distributed across the horizontal search rings, so crowded nearshore terrain cannot consume it before farther rings are checked. It then routes to the nearest ring with a validated bank before entering the safe-water cell. Live steep-shore, unloaded-transition and stranded-mob behavior still needs gameplay validation. Species can set `out_of_water_grace` and `out_of_water_damage`; exposure to anything other than full-body safe water damages the swimmer after its grace period, and returning to safe water clears the exposure.
- **Grazing.** The Freeminer adapter includes Default Game kelp and the marinara kelp and seagrass nodes when registered, replacing an eaten plant with `default:sand` when its encoded height is exhausted and reducing `param2` by 16 while the plant remains tall enough. Other games and mods can opt in seabed plants with the `mob_aquatic_forage` item group and set the registered node definition's `fm_mob_regrowth` field to the node that should remain after grazing. Flowers remain in the fish diet. Fish also eat one configured seed, plant, or flower item unit through the normal reservation and stack-update path. All satiety follows a successful node or item mutation.
- **Hunting.** Reuse the wolf's target checks, cooldowns, damage hooks and loot path. Filter targets by reachable water and shark body clearance. End a chase when prey reaches dry land, escapes the leash, or enters a passage the shark cannot traverse. Test meat drops in water so currents and item movement still leave the feeding goal usable.
- **Acceptance.** Verify fish trim kelp while preserving sand, flee a shark, and take the configured effect when water drains. Verify sharks pursue fish across depths, give up at a shore or narrow passage, and honor player-hunting settings. Test flowing water, protected plants, unchanged terrain on a rejected bite, and fish populations under sustained predation before enabling broader aquatic natural spawning.

## Relationships between mobs

A relationship describes what one mob does when it encounters another. It is directional. A wolf can hunt sheep, sheep can flee wolves, and two species can have different reactions at the same distance. Use neutral as the default so adding a new species does not create unintended conflicts.

| Relationship | Behavior |
| --- | --- |
| **Neutral** | Continue the current routine. Leave enough room to pass and apply ordinary collision and terrain checks. |
| **Avoid** | Keep a comfortable distance. Bias movement and destination choice away from the other mob while continuing to graze, patrol, or travel. |
| **Flee** | Interrupt the current task and move toward safe ground or cover. Resume the task after the threat leaves range and a short quiet period passes. |
| **Follow** | Stay within a distance band of a selected mob, such as a juvenile following a parent. Slow down inside that band, use a reachable route, and stop following when the target leaves range or the route keeps failing. |
| **Herd or flock** | Stay near several compatible neighbors while giving each one room. Same-species membership is the default; `herd_groups` and `herd_factions` can opt into cross-species relationships. Membership is local and can change as animals split up or regroup. |
| **Ally** | Treat the other mob as friendly. With a shared alarm or job, help it or defend it if the actor is configured to do so. |
| **Compete** | Seek the same supplies, space, or shelter. Reserve a food item or den slot through the normal claim system, and look elsewhere if another mob gets there first. |
| **Hunt** | Seek a configured prey species when hungry. Pursue within the allowed habitat and leash, then attack through the normal damage hooks. Stop when the prey is lost or the pursuit becomes too costly. |
| **Hostile** | Approach or drive away an eligible enemy even when fed. A territorial mob starts this response only within its configured territory. |
| **Defend or retaliate** | Respond to an attack or an alarm that concerns the mob, its allies, or its territory. Use a bounded response and return to normal activity when the threat ends. |

### Default relationship examples

| Mob | Other mob | Reaction |
| --- | --- | --- |
| Rat | Any other living mob, including another rat | Flee within its fear radius. The same fear applies to players. |
| Cow | Adult sheep | Neutral. Both can share a pasture and compete for forage through ordinary food claims. |
| Cow or sheep | Adult of the same species | Herd at the species' configured spacing and strength. |
| Calf or lamb | Its own parent | Follow when separated. Continue grazing when already close enough. |
| Cow, sheep, cliff goat, rabbit, snow hare, or dune hare | Wolf or snow wolf | Flee to safe ground. Herding or foraging can resume once the predator leaves. |
| Rock hyrax | Wolf, snow wolf, bramble prowler, or player | Flee toward cover and its validated home den; resume nearby foraging when the threat leaves. |
| Wolf or snow wolf | Configured sheep, cliff goats, cows, rabbits, snow hares, or dune hares | Hunt when hungry, unless the target is excluded by ownership or other game rules. |
| Fish | Shark | Flee toward reachable cover, including gaps that fit the fish. |
| Shark | Configured fish species | Hunt within reachable water. Break off near shore or when the route is blocked. |
| Villager | Livestock | Neutral during ordinary movement, with handling delegated to an assigned job. |
| Village guard | Mob threatening a villager | Defend within the village leash. End pursuit when the threat leaves the area. |

### Rules and conflict resolution

- Author rules per source species. Match the other mob by exact species or registered Lua entity name first, then by a configured faction or tag, then by the default. Validate selectors at registration. Allow instance context such as parentage, ownership, a recent attack, or an active village alarm to qualify a rule. Use stable identities for persistent relationships such as parentage and revalidate transient targets after unload or removal.
- Resolve urgent flight and safety first. Check territory, valid targets, ownership and game protection before defense or hunting. Native mobs with the same faction are treated as allies; `ally_factions` adds bounded faction tags that remain protected even if `hunt_species`, `hunt_factions`, or `hunt_groups` also match. `defend_allies` lets a native mob hunt an attacker remembered by a nearby allied native or identified by a faction-filtered alarm event, with independent `defend_radius`; alarm events retain the exact attacker GUID and candidates must still match it near the reported position. Existing PvP, Lua prey callbacks, line-of-sight, protection, leash and damage checks still gate retaliation. It examines at most 16 nearby allies and 64 attacker candidates per decision. Among ordinary eligible prey, an exact native species or Lua entity selector and explicitly enabled `hunt_players` outrank a faction selector, which outranks a native or Lua group selector; distance breaks ties. A current hunt is interrupted only when another candidate has a higher relationship priority, while defender and remembered-attacker priorities remain higher than ordinary selector matches. Hunt-acquisition traces include the selected selector priority and whether ally defense came from an alarm. Lua entity and player ownership rules remain in the required species callbacks. Use the remaining preferences to score ordinary goals. Hunger can enable hunting and make a young animal pause following to eat. Avoidance and herd spacing can both shape movement. An avoidance-only definition with `avoid_flee_radius` now activates the same urgent flee selector without also needing a positive `flee_radius`. Keep separate enter and exit ranges where needed to prevent repeated switching at the edge of a radius.
- Reuse P5's current prey and flee selectors and the nearby-object snapshot. Native definitions can use `follow_species`, `follow_factions`, `follow_groups`, `follow_lua_entities`, and `follow_lua_groups`, with `follow_radius` and `follow_distance`, to follow the nearest selected active native or Lua mob. `follow_players` additionally opts into player candidates and requires a `can_follow_player(self, player)` eligibility callback; players remain neutral by default. `follow_switch_margin` and `follow_target_dwell_seconds` retain a still-eligible target across small distance changes; a lost or ineligible target is released immediately. This bounded follow goal runs after urgent behavior, mating, parent following, and the configured brain decision; it uses the ordinary route follower and revalidates callback targets. Selected trace samples report examined and matched nearby candidates, the winning selector class, and target distance and position without exposing player names. Optional ally defense responds to recent attacker memories and faction-filtered alarm events that carry the exact attacker GUID. `assist_allies` can prioritize an allied native mob's current prey when it independently matches the hunter's configured selectors. Wolves use the `wolf_pack` faction with both pack-defense and pack-hunt assistance. The ordinary prey selectors, PvP policy, leash, visibility, protection, and damage checks gate attacks. Non-hunt shared-task assistance, broader relationship scoring, live pack behavior, and territorial defense beyond attacker signals remain open. Keep relation checks bounded to nearby relevant mobs. Issue a new path only when a selected follow, hunt, or escape target needs one.
- Alarm listeners can set `hearing_species`, `hearing_factions`, and `hearing_groups`. Alarm events retain bounded source species, faction, groups, and threat position; any configured selector match reaches the listener, while three empty lists preserve the any-source default. Player footsteps remain on their separate hearing radius and threshold. Cows and sheep share alarm calls; other listeners can opt into their own sources or social groups.
- Verify both directions for a predator and its prey, neutral animals sharing a pasture, a juvenile following its own parent, a rat fleeing neutral mobs, and a guard distinguishing an attacker from friendly animals. Trace the matched rule and context when debugging why a target was chosen or rejected.

### Remembering who attacked

Give each mob and NPC a small list of recent attackers. P5 already supports short-lived retaliation against the latest attacker through `retaliation_seconds`. Extend that behavior into a shared memory that can also drive avoidance. Each entry tracks the attacker's identity, last observed position, severity, and time since the last hit. Begin with a cap of four attackers per mob. Let repeated or damaging hits raise the severity and let old entries decay. [Current retaliation behavior](fm_mobs.md)

| Victim | Reaction to a remembered attacker |
| --- | --- |
| Hostile mob | Give the attacker a higher target score, react sooner when it is seen again, and retaliate when the species allows it even if the mob is fed. A recent attack can make an otherwise neutral target eligible only when the game explicitly allows that kind of retaliation. Keep protection, player targeting, ally exclusions, attack cooldowns, and pursuit limits in force. |
| Passive mob | Flee an immediate attack. On later encounters, give that individual more space, approach food from another direction, or move to safe cover. A cow can still graze near other members of the attacker's species if those individuals have left it alone. |
| Civilian NPC | Move away or seek shelter when attacked. While the memory lasts, give that individual a wider berth and suspend optional conversation, trade, or escort offers near them. Other NPCs keep their own memories. Guards act through the existing village alarm and defense policy. |

Record a valid punch even when armor prevents HP loss. Give it a smaller effect than confirmed damage and respect game rules that cancel or disallow the attack. For damage attributed by the server to a projectile, trap, or spell, remember the responsible actor when it is known. Avoid counting a punch and its resulting HP change twice. For unattributed lava, falls, or other hazards, remember the hazardous location when possible. A nearby bystander remains neutral.

Save attacker memories when enabled for persistent mobs or named NPCs. Use player account identity, a native mob GUID, or a stable identity provided by the Lua mob's adapter. Keep memory transient when a stable identity is unavailable. Revalidate the attacker on reacquisition and use the last observed position as a short-lived warning, without tracking the attacker through unloaded terrain. The mob resumes normal behavior as severity fades. Keep the immediate reaction timer separate from the longer memory.

**Current behavior.** Native mobs remember up to four recent player, native-mob, or Lua-entity attackers. A valid punch is recorded even when it deals no HP damage.

Player memories use the account name; entity memories use the GUID already carried by static object data. Lua entity GUIDs are serialized with their static data and remain stable across unload and reload. Projectile adapters can opt in to owner attribution with `fm_mob_attacker_owner`; ordinary owned entities retain their own identity. Severity decays over active time, and versioned static data saves identity, last position, severity, and remaining lifetime.

Rats, cows, sheep, birds, gulls, rabbits, and civilians opt into fleeing remembered attackers; color and temperature variants inherit their base species setting. Higher severity increases the effective memory flee radius and the brief warning after an attacker leaves perception. The last threat position and remaining flee or alarm memory also survive unload and reload for species that still have a relevant flee or hearing behavior.

Predators prioritize remembered attackers by severity only among prey already allowed by their species selectors and player policies. Villagers also reject conversation with a player still present in their native mob's attacker memory and close an open conversation before processing a delivery, escort, or purchase. One recent damaging hazard location is also saved; local movement and ground or water path searches reject steps or cells that move closer while the mob remains inside its warning radius. Predators retain the last observed position of lost native or Lua prey for a ten-second active-time investigation, subject to hunt radius, territory, and protection checks; player positions and live object IDs are never stored. This position-only memory is saved in native static data version 30. Other species retain their current flee selectors.

More general memory types and live behavior validation remain open; the current explicit species, faction, group, Lua entity, and player selectors still need broader policy coverage.

Test a player and a mob taking turns attacking, one accepted punch that deals zero damage, a projectile with and without `fm_mob_attacker_owner`, and an unattributed hazard. Verify that a hostile mob prioritizes the remembered attacker, a passive animal avoids them, and a civilian resumes normal interaction after expiry. Test relog, unload and reload, active-ID reuse, and an attempted attack against a protected target. Include the matched memory and the resulting decision in filtered trace output.

## Individual habits, social life and changing habitats

Extend species definitions with optional activities and bounded personality traits such as caution, curiosity, sociability, territoriality, playfulness and preference for familiar sites. Keep diet, fear, climate and physical capabilities authoritative. Individuals discover and remember safe locations through experience. Use successful feeding, resting and escape outcomes to strengthen a location preference, and reduce the preference when the site becomes unsafe or depleted.

| Species | Optional activities and encounters |
| --- | --- |
| Rat and cave rat | Explore when quiet, revisit known food caches, avoid the location of a recent trap or attack, and move the den after repeated flooding. Retain the configured fear of other mobs and players. |
| Cow, sheep and other grazers | Maintain preferred grazing, watering and sheltered resting sites. Calves play and follow parents. Adults regroup after disturbances and gradually move toward greener ground when forage is depleted. |
| Wolf and other social predators | Maintain family or pack associations and a small set of territorial locations. Investigate prey trails, warn rivals, assist injured pack members where appropriate, and leave depleted or dangerous hunting areas. |
| Birds and bats | Use familiar roosts or nests, observe seasonal or weather-driven changes in suitable sites, and perform species-appropriate grooming, bathing, calls and juvenile play. |
| Fish and sharks | Use remembered safe pools, feeding areas and suitable water temperatures. Form schools where configured, follow changing food concentrations, and relocate through connected water when a habitat becomes unsuitable. |
| Underground and hostile creatures | Use lairs, recognizable warning cues and limited patrol territories. React to new lights, blocked passages, prey availability and established threats according to habitat and aggression rules. |

Use the existing relationship, habitat, hunger and pathfinding systems to resolve these activities. For territories and migration, record a small number of locations and check loaded terrain and destination suitability before travel. Avoid synchronizing entire populations on a single change in weather or forage. Ordinary resource consumption, reproduction and regrowth should cause gradual changes in population distribution. A player can influence these changes by planting suitable forage, providing accessible water, closing gates or disturbing shelters.

Accept the feature when repeated observations of the same individual reveal recognizable preferences, while changing food or habitat produces a sensible change in behavior. Verify that optional play and social activity yield promptly to urgent survival goals. Use existing population caps and verify that migration does not create duplicate animals during unload and restart. [Shared encounter design](fm_mobs_plan.md#emergent-encounters-and-a-changing-world)

## Habitat rules for species and variants

All flora-eating mobs can eat every flower type they can safely reach, including modded flowers. Land grazers and birds can browse flowers on land, and fish can eat accessible aquatic flowers or dropped flowers in the water.

Give each natural spawn rule a placement mode and a habitat. Resolve actual biome names at game registration and let game adapters map names such as `grassland`, `taiga`, `rainforest_swamp` and `grassland_ocean` to the categories below. Use current heat and humidity as separate conditions. The same biome can support different activity and spawn weights during a warm wet spell and a cold dry spell. Treat the climate descriptions below as starting preferences and calibrate numerical thresholds using sample readings from the game.

- **Height and depth.** Surface animals use ground cover and elevation relative to the local terrain or configured world datum. Cave animals use depth below a surface reference plus actual roof and chamber checks. Aquatic variants use depth below the local water surface, water type, and body clearance. Highland birds and dragons require a valid exposed roost or launch surface.
- **Level and distance.** Early, mid, high and boss refer to a shared regional difficulty band. Use the existing per-species level map to vary individuals within a band. A game can derive its regional band from a shared noise field, distance from a configured center, or both. A strict distance gate keeps a remote-only species out of the inner world even if the local noise score is high.
- **Behavior after spawning.** Current climate can change shelter seeking, grazing, travel or hunting. A dry spell can make reed fish seek deeper connected water, and heat can make wolves rest in shade. Give changed conditions a grace period and keep the animal's species and saved level stable. A stationary biome preference can guide home-range movement without causing frequent path requests.

### Suggested variants

| Variant | Named biome examples or game category | Current climate and height/depth | Regional band | Behavior that distinguishes it |
| --- | --- | --- | --- | --- |
| Cellar rat | Settlements, grassland, deciduous forest | Temperate, sheltered pockets close to the surface | Early | Caches dropped food in a den and ventures outside when it is quiet. |
| Cave rat | `grassland_under`, `deciduous_forest_under` | Mild and humid, below a roof with a dry floor | Early–mid | Forages farther underground and retreats into short side passages. |
| Meadow cow | `grassland`, forest clearings | Mild and moderately humid, open surface grass | Early | Grazes turf down to dirt and breeds after sustained access to forage. |
| Savanna grazer | `savanna` | Hot and dry surface, with shade or reachable water nearby | Early–mid | **Implemented pilot:** cow-derived herd behavior with a dry-grass-only node diet, including staged dry grass and dry grass-covered soil that recovers through the ordinary dirt/grass spread rules; flowers, leaves, and top-only cactus remain shared forage. It has warm comfort bounds and shade rest in stronger heat. |
| Dune hare | `desert`, `sandstone_desert` | Warm, dry loose-sand surface | Early–mid | Browses sparse plants and seeks cooler nearby ground in extreme heat. |
| Highland sheep | `tundra_highland`, cold highland meadows | Cool, open terrain above the local foothills | Early–mid | Uses safe ledges and shelters from prolonged cold. |
| Reed bird | `rainforest_swamp`, temperate riverbanks | Mild to warm and humid, near the local water level | Early | Picks up seeds on the bank and flies to a low perch when startled. |
| Cliff raptor | Highland and cliff habitats | Cool or mild, elevated exposed ledges with launch clearance and nearby small prey | Mid–high | Makes short hunting flights for rats and rabbits and returns to a roost. Natural spawning requires at least one configured native prey within 48 nodes. |
| Snow wolf | `taiga`, `snowy_grassland` | Cold surface with prey and some cover | Mid | Hunts grazers, including highland sheep and rock hyraxes, within its 36-node saved-home territory and scavenges meat when available. Natural spawning requires a configured native prey within 48 nodes. |
| Swamp ambush predator | `rainforest_swamp` | Warm and humid, shallow water beside a bank | Mid–high | **Implemented pilot:** reuses the available shark model and swim/depth behavior, hunts fish with short pursuits and strike retreats, and has a rare 1–3-node wetland-water spawn rule. |
| Reed fish | `rainforest_swamp`, `grassland`, `deciduous_forest` freshwater | Mild, humid water 1–5 nodes deep | Early | Eats aquatic greens and uses narrow channels to evade predators. **Implemented pilot:** reuses the native fish swimmer, diet, and shark-flee behavior with a shallow preferred-depth band and a low-density wetland/river spawn rule. |
| Cave beetle | `grassland_under`, `deciduous_forest_under` | Cool to mild, humid caves 24–95 nodes below the surface | Early–mid | Forages in damp cave pockets and supplies prey for deeper cave spiders. **Implemented pilot:** grounded cave prey with a bounded 24–95-node spawn band, local population caps, and a licensed small-insect mesh. |
| Reef fish or clownfish | `rainforest_ocean`, warm reef biomes | Warm seawater over shallow reefs with nearby greens | Early–mid | Browses around reef cover and retreats into gaps too small for sharks. |
| Coastal shark | `rainforest_ocean`, `savanna_ocean` | Warm or mild seawater, open columns beyond the shallows | Mid–high | Hunts fish but turns back before entering cramped reefs and shorelines. |
| Deep-water shark | Cold-ocean biomes, only where sufficient water depth and nearby aquatic prey exist | Cool water, deep below the local surface | High | Patrols a deeper band and intercepts prey entering open water. Its natural rule requires a registered `aquatic_prey` species within 32 nodes. |
| Cave crawler | Underground biome variants, deep caverns | Humid, dark chambers well below the local terrain surface | Mid–high | Emerges from covered passages and avoids exposed tunnel entrances. |
| Settlement keeper | Scripted village or outpost allowed by the game | Climate and elevation appropriate for the settlement, with a home marker | Any settlement band | Remembers visitors and changes its routine during severe weather. |
| Frontier dragon | Explicit mountain or volcanic biome allowlist | Elevated and exposed rocky roost, suitable temperature and humidity | Boss, with an independent minimum distance from the progression center | A rare territorial encounter. Patrols around a roost and returns when prey escapes its territory. |

The base sheep now serve as a mapped pasture grazer in flat Earth
GeoTerrain/GeoOnly worlds. Each pasture anchor has an independent sheep source
marker, the Earth sheep cap defaults to three, and the sheep's 48-node home
radius keeps it within the anchor's recovery scan. Cows now use the same checked
pasture anchors, with their own source markers and configurable local cap; their
48-node home radius keeps them near the mapped pasture. Other Earth generation
modes retain the generic livestock rules until they provide equivalent pasture
anchors.

The savanna grazer is a separate cow-derived species with a lower population
cap, a warmer comfort interval, and a higher shade-rest threshold. Its natural
rule is limited to the `savanna` biome and dry-grass ground, with warm, dry
climate bounds. It shortens taller Default Game dry grass to stage 1 and
replaces dry grass-covered dirt with the corresponding dirt node.

The current roster maps cows, the savanna grazer, birds, rabbits, wolves, fish, reed fish, the cave beetle, clownfish, sharks,
deep-water sharks, cave rats, rock hyraxes, highland sheep, cliff goats, cliff
raptors, desert foxes, snow hares, dune hares, reed birds, and the swamp ambush
predator to their first habitat rules. The reed bird uses
the existing bird flight and fleeing behavior, eats dropped seeds, and has a
low-density spawn rule for humid Default Game shore biomes beside water. The
cliff raptor uses the available Animalia owl mesh and bounded flight behavior,
with dedicated stand, flight, and fly-punch attack animations. It has a larger profile, roosts near
its saved home, and hunts only rats,
cave rats, rabbits, and snow hares when hungry. It has no player prey selector.
Natural spawning is limited to daylight rock ledges in `tundra_highland`, above
height 47, at least 6144 nodes from the saved progression center and in regional
band 3 or higher, with one to four nodes of local surface variation; world and
regional caps keep the pilot rare. The default 2048-node band width aligns the
distance and band gates, and administrators can tune the band width while the
minimum distance remains fixed. This is a first behavior and spawn pilot,
live flight, population, and ordinary-client validation remain open. Add
stronger predators once prey populations remain
stable under the local caps.

The desert fox uses the available Animalia fox mesh and the shared ground
hunter. It hunts rabbits and dune hares when hungry, scavenges configured meat,
and seeks local heat between 18 and 42. Its hunts stay within a 32-node sphere
around its saved home. It searches within 16 nodes for a dry,
roofed stone shelter with a safe approach and uses a four-item cache for carried
food; a shelter is abandoned when it becomes invalid or repeatedly unreachable.
It may rest there for eight seconds after a hunt when below 70% health; recovery
prefers the validated home shelter when its loaded route is safe, then falls
back to the existing nearby-cover search. The stone-roof check allows a shaded
daytime resting place without requiring darkness. The rat cache still uses the
shelter as its home. The fox rests in that den when sampled local heat reaches
38, resuming ordinary behavior after heat falls below 36; threat response,
urgent thermal seeking, and food needs retain priority. Live shelter and
rest-site behavior remain open.
Its rare natural rule requires desert
or sandstone-desert biome, stone ground, heat 20–75, humidity 0–45, a
moderate slope, and a rabbit or dune hare within 32 nodes; it shares the
predator category cap with wolves. The dedicated fox model and its matching
stand, walk, and run animation ranges are installed from the available Animalia
asset; live model, shelter, and desert-habitat validation remain open.

The cave rat, rock hyrax, highland sheep, cliff goat, reed bird, snow wolf,
snow hare, cave beetle, crack spider, bramble prowler, and frost stalker now cover initial
underground, rocky-gully, upland, water-edge, cold-forest, snowy-surface,
shallow-cave, temperate surface-hostile, and ice-surface hostile variants.
The cave beetle reuses the licensed small-insect mesh with a subdued shell tint.
It spawns under cover in humid grassland and deciduous-forest caves 24–95 nodes
below the surface, stays within a local home radius, and flees cave spiders.
It fills the `cave_prey` relationship used by the deeper spider variants. Cave
rats now carry that same prey group, so both shallow and deeper spiders can
select them without targeting surface rats. Its
natural rule
has a 36-mob species cap, three per mapblock, and a 12-mob local region cap.
`freeminer:crack_spider` uses the available Mobs
Monster spider mesh and grey texture, a short player-hunt leash, and a natural
rule limited to dark Default Game grassland and deciduous-forest caves 1–23
nodes below the local surface. It pauses for 0.9 seconds and plays the licensed
spider warning sound before a new hunt. Player hunting remains opt-in and requires the
global PvP setting. Both natural spawning and player pursuit require a walkable
roof within 16 nodes. The player-hunt callback checks depth, cover, and the
allowed underground biomes for both spider and target; it abandons the player
once either reaches an exposed area or leaves those biomes. It uses the shared direct
chase and bite behavior. A positive `hunt_cover_distance` requires cover at both
ends of a pursuit, rejects uncovered direct steps, and constrains ground path
search to standing cells with a walkable roof within that distance. Jump and
drop samples enforce the same roof constraint. The cave spiders use 16 nodes;
the copied sand scorpion disables this constraint. Wall climbing and live
validation remain open. The sand scorpion similarly limits hunts to 20 nodes
from home. `freeminer:bramble_prowler` uses the available Oerkki
model, texture and sound. Its rare natural spawns require dark grassland or
deciduous-forest surface terrain at night; player pursuits are limited to those
biomes and the top three terrain-relative nodes; a lit target area also breaks
the pursuit. It warns audibly before a bounded chase and plays the model's
frames 37–49 punch clip for 0.9 seconds after a bite. Player hunting is enabled
for this species by default but remains subject to global PvP and protection. Live balance and
ordinary-client behavior remain unverified. At dawn, the prowler returns to its
saved home and rests there; unfinished hunt recovery is interrupted so it
cannot remain at a temporary cover site through daylight. Threat escape and
urgent thermal safety still take priority.
`freeminer:frost_stalker` reuses the Oerkki-derived prowler model with a pale
blue coat and the shared bounded night-hunt behavior. It spawns rarely on soil,
packed snow, or permafrost in `icesheet`, `tundra`, and `tundra_highland`, with
spawn heat -25–12 and levels 2–4. A target must remain in the same icy biomes,
near the surface, and in darkness; global PvP and protection still gate player
damage. Its player-hunt setting is `fm_frost_stalker_hunt_players` (enabled by
default). It uses the available warning scrape sound and inherits the prowler's
dawn return and daylight rest behavior; live ice-boundary, balance, and
ordinary-client validation remain open.
`freeminer:highland_sheep` reuses the sheep model, grazing, fleeing,
herd behavior, and growth profile, but has a colder spawn-temperature range and
natural spawning only in Default Game's `tundra_highland` biome at or above
node height 47. Its smaller group and regional limits keep the upland addition
under the shared herbivore category cap. Its thermal comfort-seeking band is
0–14 on the Freeminer heat scale, with a longer seek delay and dwell than the
cow profile. `freeminer:reed_bird` copies the ordinary bird's
flight, fleeing, growth, and seed/flower item diet, browses flower nodes, and
spawns beside water in humid `rainforest_swamp` and `deciduous_forest_shore`
habitats. Birds use their saved home point as a roost area: during the
configured 18,000–6,000 night window they select a safe supported perch within
two horizontal nodes of home and up to two nodes above it, then return to it.
A stable per-bird shift varies both bounds while preserving the roost duration
across reloads. Daytime wandering stays within the configured 24-node home
radius. Threats, food needs and urgent thermal seeking take priority. The roost
target is derived from loaded terrain and the selected nearby perch is persisted
with the mob; it is rechecked for support, clearance and hazards after activation. A
route that cannot reach the perch falls back to the validated home point.
The bat holds frame 30 from the model's valid stand/flight range while settled
at a hanging roost during the daytime window; frames 30–59 animate ordinary
idle and flight. The roost pose is only selected after reaching the validated
perch; interrupted or traveling bats use the normal movement animation. The
asset has no authored sleep sequence. Distinct named roosts, route alternatives
and live behavior validation remain open.
`freeminer:snow_wolf` reuses the wolf's hunting, scavenging, and nighttime
behavior with a pale coat, levels 2–5, and a colder spawn range. It naturally
spawns at low density on soil in Default Game's `taiga` and
`snowy_grassland` biomes at night, seeks local heat 0–22, and shares the
predator category cap with ordinary wolves. It shares the ordinary wolf's prey
and player-hunting policy and also hunts snow hares.
`freeminer:snow_hare` reuses the rabbit's movement, diet, growth, and fleeing
behavior with a pale texture and a colder comfort band. It spawns at low density
on `default:dirt_with_snow` or `default:snowblock` in `icesheet`, `taiga`, and
`snowy_grassland`. Both wolf variants can hunt it, and it flees both.

### Ice, sand and stone habitats

Check the actual surface around a spawn position as well as the named biome. An ice mob should find a frozen surface or an ice edge, a dune mob should find loose sand, and a cliff mob should find natural rock with suitable ledges. A small bounded sample around the candidate can distinguish a patch of habitat from a single matching node. Match natural rock through an explicit adapter so stone brick floors and buildings do not qualify as cliffs.

| Surface | Suggested mob | Habitat and behavior |
| --- | --- | --- |
| Ice or packed snow | **Snow hare** | Early tier. Spawns on cold, snowy edges where exposed plants are within reach. Browses low greens and flowers, then bounds into cover when threatened. |
| Sea ice | **Seal** | Early–mid tier. Spawns at a cold ocean ice edge with open water and a usable resting shelf. Hunts fish and returns to the ice. Shares the swimming system and needs a short transition between water and land. |
| Frozen coast | **Polar bear** | High tier. Rare in a cold `icesheet` or `icesheet_ocean` habitat with seal or fish nearby. Patrols shore and ice edges, hunts within a fixed territory, and scavenges meat. Player aggression can use the game's opt-in policy. |
| Loose sand | **Sand lizard** | Early tier. Prefers warm, dry `desert` and `sandstone_desert` dunes with nearby shade. Forages in the cooler parts of the day and shelters along the edge of a rock or cactus patch. |
| Sand and sparse vegetation | **Dune hare** | Early–mid tier. Requires sandy ground plus reachable scrub or flowers. Browses green plants and retreats into shallow sheltered hollows. |
| Sandstone outcrops | **Desert fox** | Mid tier. Hunts dune hares and scavenges near the boundary between sand and rock. Rests in a shaded den during intense heat and leaves a chase when prey escapes the den's territory. Natural spawning requires rabbit or dune hare prey nearby. |
| Exposed highland stone | **Cliff goat** | Early–mid tier. Uses rocky slopes with secure footholds and nearby forage. Browses leaves and flowers on the edges of exposed stone and backs away from drops it cannot cross. |
| Rocky gullies and ledges | **Rock hyrax** | Early tier. Lives close to a low rock crevice with reachable greens nearby. Forages in short trips and darts back into cover when a raptor or other threat approaches. |
| Deep natural stone | **Stone guardian** | High tier. **Implemented pilot:** rare cave hunter at depths 256–511, gated by dark underground biome, a clear 5×5×3 chamber, a 3×3 natural-stone floor sample, and regional band 4+. The species has a global population cap of three; its natural-spawn rule imposes a stricter regional cap and reserves one fixed 384-node cell as its landmark. The persisted marker stays active while its recorded guardian exists and enforces the six-hour respawn cooldown after the last confirmed sighting. Its saved spawn home anchors a 20-node hunt territory; both prey and player pursuit remain inside that chamber's local area. Its attack has an audible two-second warning, a model punch animation, and a 2.5-second retreat after a bite; player hunting is opt-in. Live landmark and behavior tuning remain open. |

The snow hare now reuses rabbit movement, plant diets, and threat avoidance on
Default Game snow surfaces. The dune hare reuses the rabbit's movement, diet,
growth, and fleeing behavior with a warm sand-colored texture. It spawns on
Default Game desert sand in the `desert` and `sandstone_desert` biomes at heat
20–100 and humidity 0–45, seeks comfort between 18 and 42, and shares the
regional ground-herbivore cap. The cliff goat reuses the sheep mesh and grazing
profile, with a stone-surface spawn in `tundra_highland` above y=47, a 1.5-node
jump limit, a one-node voluntary drop limit, comfort heat 0–18, and the same
regional herbivore cap. This is an initial rocky-highland variant using the
available sheep mesh. Natural spawning now requires one to three nodes of
surface-height variation across the eight neighboring columns and rejects
unloaded terrain samples. Live foothold behavior still needs validation. The
rock hyrax uses the Animalia opossum mesh with its source stand, walk, and run
animations. It keeps the rat's den and home behavior, searches a
smaller radius for a low-roof shelter, and forages leaves and flowers in short
trips. It spawns on stone in grassland, deciduous forest, or tundra highlands,
fleeing configured wolves, snow wolves, bramble prowlers, and players. Its
den requires darkness, a stone floor, low stone roof, and one adjacent stone
wall, with a loaded route from its current home. The rock hyrax enables
`flee_to_den`, revalidates its saved den during threat response, and prefers it
when it lies farther from the threat. It routes with the ground follower and
falls back to the already-selected local cover route, then direct fleeing, if
the den route fails. The desert fox explicitly
allows light at its stone shelter to use it for shaded daytime recovery. The
cave bat uses the available Defense
Subgame mesh and texture under CC BY-SA 3.0, with its source flap frames 30–59
configured for standing, walking, and flight. It reuses bounded bird flight and
roosts upside down from a checked ceiling near its saved home during the day.
The ceiling and full body clearance are revalidated while roosting; the model
returns upright when it leaves the perch. Its low-density natural spawn rule
requires one active native cave beetle within 24 nodes of the spawn site.
Eligible caves are dark Default Game underground grassland and deciduous-forest
biomes 1–23 nodes below the surface with a roof within 16 nodes and two
additional clear nodes above its collision box. Bats hunt native insects at
night; when the optional `mobs_animal` bee and honey registrations are present,
they can also hunt bees and eat honey. Live prey behavior and habitat
validation remain open.
Seals follow once shoreline transitions
are validated. Test at biome boundaries and
after surface changes, including melting ice and sand or stone covered by new
terrain.

### Underground habitats by depth

Measure depth in nodes below the local terrain surface. Use the ranges below as tuning examples and require a roof and suitable space at the actual spawn site. A high mountain can have deep caves above sea level. Use registered underground biome names such as `grassland_under`, `taiga_under`, and `desert_under` to set regional preferences. Check current temperature and humidity, light, water, and footing to determine which mobs fit each chamber.

| Depth below terrain | Suggested mob | Habitat and behavior |
| --- | --- | --- |
| 0–23 nodes | **Cave rat** | Early tier. Lives in dry side tunnels near food. Avoids players and other mobs and carries spare food back to its den. |
| 0–23 nodes | **Cave bat** | Early tier. Roosts on ceilings in wide entrance chambers, makes short flights to hunt native insects at night, and avoids cramped routes. Its natural spawn rule requires an active cave beetle within 24 nodes; compatible Mobs Animal bees are an optional additional prey source. |
| 24–95 nodes | **Cave beetle** | Early–mid tier. Forages for fungi or plant litter in damp pockets and hides under ledges. Gives other cave predators a food source. |
| 96–511 nodes | **Deep cave beetle** | Early–mid tier. Extends the cave insect food web through deep chambers and supplies prey for deep crawlers and stone guardians. **Implemented pilot:** dark underground spawn rules, a cold-tolerant profile, and low local population caps. |
| 24–95 nodes | **Cave salamander** | Mid tier. **Implemented pilot:** Animalia tree frog mesh with a muted cave-green tint; walks on cave ground, swims only when its full body fits safe water, hunts cave beetles, and retreats to a nearby pool that is too narrow for its pursuer. Natural spawning requires a dark covered cave with adjacent water and an active cave beetle within 24 nodes in the 24–95-node band. Live shoreline transitions, predator escapes, pool depth, and model validation remain open. |
| 96–255 nodes | **Blind cavefish** | Mid tier. **Implemented pilot:** derives from the safe-water fish swimmer, browses aquatic growth, flees nearby players without a line-of-sight requirement, and can escape cave sharks and other predators into water too narrow for them. Its natural spawn range is cold and humid. Natural spawning requires an underground grassland or deciduous-forest pool 96–255 nodes below the local surface, a dark site with a roof within 32 nodes, and a water column 8–32 nodes deep. The cave shark is a rare, low-cap predator in the same habitat. It reuses the tinted fish mesh; a dedicated blind-fish asset and live habitat validation remain open. |
| 96–255 nodes | **Cave shark** | Mid–high tier. **Implemented pilot:** reuses a reduced shark model and safe-water predator behavior, hunts blind cavefish, and withdraws after short attacks. Its rare spawn rule shares the fish's underground biomes, depth band, roof and water-column checks, requires an active blind cavefish within 24 nodes, and has a low species and regional cap. Player hunting is disabled. Live predator-prey balance and model validation remain open. |
| 24–95 nodes | **Cave spider** | Early–mid tier. The implemented `freeminer:deep_cave_spider` hunts beetles and rats from dark alcoves, with short ground pursuits. Its natural spawn rule requires at least one registered `cave_prey` species within 24 nodes, so this predator follows the nearby cave food web. Wall and ceiling travel remain future behavior. |
| 96–255 nodes | **Deep crawler** | Mid–high tier. Hunts from sheltered passages in large, dark chambers and turns back near bright tunnels. The implemented pilot reuses the licensed spider mesh, with a deeper cave rule and longer warning and pursuit leash. Natural spawning requires registered cave prey within 32 nodes. Player hunting is opt-in. Live behavior and progression balance remain open. |
| 256–511 nodes | **Stone guardian** | High tier. Uses the available Mobs Monster stone monster mesh and CC0 texture with matching stand, walk, and punch animations. Defends a rare landmark in a stable rock chamber. The current pilot requires nearby registered cave prey within 48 nodes, a high regional level and a low local cap; natural spawn reservations use fixed 384-node cells and persist while the recorded guardian exists. |

Start with cave rats and beetles, then add hunters where prey can sustain them. Use a bounded roof or chamber check when the surface height is unavailable. Defer spawns with a required depth band until there is a reliable reference.

Aquatic spawn rules can also opt into the bounded local terrain-depth and roof checks; ordinary fish rules without those fields retain their existing surface-water behavior.

### Lava edge habitats

Treat lava as a local habitat feature that can occur in any suitable depth band. Check for nearby actual lava and a safe route to the pool edge, then use current heat, humidity, and regional level to select the variant. For example, start with a 6-node lava check for edge dwellers. Keep ambient heat tolerance separate from lava contact damage. Reserve lava itself for species explicitly configured to move and survive in it.

| Suggested mob | Habitat and behavior |
| --- | --- |
| **Ember beetle** | Early–mid tier. **Implemented pilot:** uses the available beetle mesh with an ember tint, ordinary walking, explicit spawn heat and humidity limits, low population caps, and a natural rule that requires actual lava within six nodes and a reachable safe dry bank. Cave and ember beetles drop the registered raw-insect food item on death. The beetle does not enter or gain immunity to lava. Live habitat, route, and model validation remain open. |
| **Basalt salamander** | Mid tier. **Implemented pilot:** reuses the available prowler mesh with a basalt tint, hunts native insect prey along warm rock shelves, and spawns rarely beside actual lava only when a reachable safe dry bank and an active registered insect within 24 nodes exist. A 1.5-second consecutive lava-contact grace is tracked separately from ambient heat damage and persists across unloads. Its 35–90 comfort band starts a safe-ground temperature route immediately on lava contact. It checks for actual lava within its configurable six-node habitat radius every five seconds; when a complete loaded sample finds none, it routes to a safe, supported, non-lava position at least two nodes beyond that radius and stays out until lava returns. Incomplete samples defer the decision. Live habitat tuning and model validation remain open. |
| **Cinder bat** | Mid–high tier. **Implemented pilot:** reuses the available bat model, checked ceiling roost, bounded bird flight, and the native insect-group hunting pipeline; uses a red ember tint, hot/dry spawn limits, dark covered-cave gates, low population caps, and requires a reachable safe dry bank within six nodes of lava. It eats raw-insect drops from native cave and ember beetles, plus Mobs Animal honey when that item is registered. It does not enter or gain immunity to lava. Live habitat, route, and model validation remain open. |
| **Magma elemental** | High tier. **Implemented pilot:** uses the available Mobs Monster lava flan mesh and texture with matching stand and walk animations, normally moves only through lava, ignores lava contact damage, disables breathing simulation, and has a rare deep-cave spawn rule with small population limits. It uses a lava contact heat floor of 900 and takes 0.1 HP per second only above a hot threshold of 1000, tolerating 100 heat units above its contact floor. When global PvP is enabled, it can pursue a player in lava or within six nodes of lava. For a dry target it routes through lava to a checked nearby water approach and safe dry bank, then switches to ground routing; ordinary swimmers do not use this behavior. If no safe bank exists, pursuit waits and retries. Live lava-pool movement, heat balance, shore transitions, and model validation remain open. |

Test a dry hot cave without lava, lava behind a solid wall, rising lava at an occupied ledge, a pool cooling into solid rock, and removal or restoration of lava while a salamander is active and unloaded. The current edge-dweller spawn rules fail closed when the six-node sample is incomplete and require a reachable safe dry bank. Basalt salamanders sample the same radius during life, defer when any required node is unloaded, and leave for checked safe ground when no lava remains; verify these transitions in a live world and check that retreat destinations do not strand them. Edge dwellers must obey ordinary population limits. The magma elemental has lava-only swim validation, contact immunity, a 900 contact heat floor, and a 1000 hot-damage threshold; live movement, heat balance, exits, and mesh still need gameplay validation.

### Remote dragon example

Use a configured, fixed progression center such as the world's initial settlement. As a starting example, require a horizontal radius of **at least 12,000 nodes** from that center, a boss-band regional level, an allowed highland biome, a valid exposed rocky roost, and a species-specific current heat and humidity range. Tune altitude relative to the terrain and use a hard minimum absolute elevation only where the mapgen can support it. Require all the gates to pass. Validate the radius and candidate heights against the server's supported spawn envelope.

Give dragons a small encounter cap, a persistent roost identity and a long respawn cooldown. A roost is eligible only in loaded active terrain near a player who has traveled there. Start with a limited patrol and chase leash, then test the boundary in both directions so a natural dragon cannot spawn in or pursue a player into the starter region. Keep the dragon's stored level stable as it flies.

## Hostile mobs by terrain and depth

### Surface hostiles at night

Require nighttime on the game clock for both natural surface spawns and surface aggression. Apply optional light, biome, ground cover, and shelter checks as additional gates. A shaded street or dark building during the day does not qualify. At dawn, a surface hostile stops pursuing and retreats to a reachable lair. A temporary mob can retire out of sight after a grace period if it cannot get home. Recheck the night gate for attacks already queued at dawn.

| Habitat | Suggested mob | Encounter |
| --- | --- | --- |
| Grassland or forest edge | **Bramble prowler** | Early tier. Stalks from tall grass or foliage, then gives a short hiss before lunging. The player can retreat into open, lit ground. |
| Ice sheet or frozen shore | **Frost stalker** | Mid tier. Patrols cold ice and packed snow. Scrapes the ice before a short rush, then turns slowly and breaks off when the target leaves its frozen territory. |
| Desert sand and dunes | **Sand scorpion** | Mid tier. Waits on or beside loose sand and raises its tail before a short strike. It hunts rabbits and dune hares, favors dunes, and gives up when prey reaches open rock. Natural spawning requires an active rabbit or dune hare within 24 nodes. |
| High cliffs in remote lands | **Ridge wyvern** | High tier. Makes short dives from exposed roosts, then climbs back to the ridge. Rock overhangs give players cover. Require high local relief, an allowed upland biome, a high regional level, and a minimum distance from the progression center. |
| Remote high mountain roost | **Frontier dragon** | Boss tier. A rare territorial version of the remote dragon described above. Use a recognizable warning before it takes flight and keep its patrol, pursuit, and respawn tied to the roost. |

Keep ice, sand, and highland hostiles subject to the same nighttime rule as grassland hostiles. Use separate minimum elevation or local relief and minimum distance gates for remote mountain encounters. Players should find them by traveling into the right habitat.

The bramble prowler and frost stalker set `return_home_at_hunt_end`. When
their night hunt window closes, they cancel any strike-withdrawal movement,
return to their saved home through the ordinary follower, then stop there until
the hunt window opens again. Threat escape and urgent thermal safety still take
priority. Other hunters retain their existing outside-window behavior unless
they opt in.

### Underground progression

Cave hostiles can be active at any time underground. Require reliable depth below the local terrain surface, actual overhead cover, and suitable light and clearance. Limit pursuit to their cave habitat, especially where a route opens onto the surface during the day. Use deeper bands to introduce tougher encounters and more demanding terrain. Tune damage and health gradually alongside these behaviors.

| Depth below local terrain | Suggested hostile | Encounter |
| --- | --- | --- |
| 0–23 nodes | **Crack spider** | Early tier. Makes one quick approach from a wall alcove, then withdraws. A scrape or rustle marks its approach before it strikes. Natural spawning requires an active cave prey species within 24 nodes. |
| 24–95 nodes | **Cave spider** | Early–mid tier. Hunts from a covered route and can follow into adjacent chambers. Give it a longer leash than the entrance spider and let increased light reduce its willingness to pursue. |
| 96–255 nodes | **Deep crawler** | Mid–high tier. Tracks disturbances across several passages. The player hears it approaching and can move quietly or retreat through a smaller opening. **Implemented pilot:** reuses the licensed spider mesh with a darker, smaller profile, a longer warning and pursuit leash, low-light/cave-cover gates, and a low population cap. Player hunting is opt-in. Live behavior and progression balance remain open. |
| 256–511 nodes | **Stone guardian** | High tier. A rare deep-cave pilot that detects cave prey and can be configured to hunt players. Uses a natural-stone floor, chamber clearance, depth and regional-level requirements, a global population cap of three, and a long retreat boundary. Its natural-spawn rule applies an additional regional cap and a persistent fixed-cell landmark reservation. It plays an audible warning and punch animation before attacking, then withdraws after each bite. Live tuning remains unfinished. |
| 512+ nodes | **Deep chamber warden** | Boss tier. Rare encounter in a large, verified chamber with a high regional level. It changes between patrolling, warning and charging, with clear pauses to retreat or reposition. This band needs a deeper surface reference than the current bounded local scan can provide. |
| Deep chamber with exposed lava | **Magma elemental** | High tier. A lava habitat variant. It pursues along the pool and its banks. Safe dry exits let a player disengage. Require actual lava, enough room, and the species' configured lava movement and tolerance. |

The first surface and cave pilots are the bramble prowler, frost stalker,
crack spider, deep cave spider, deep crawler, and stone guardian. The crack spider now gives
its warning, makes at most one bite, and retreats from the last prey position
for three active seconds before choosing ordinary behavior again. Its target is
briefly remembered as a failed pursuit to avoid an immediate second lunge. The
deep cave spider reuses
the available spider mesh with a dark tint and spawns rarely at depths 24–95 in
dark grassland and deciduous-forest caves. It shares the cave-hostile cap with
crack spiders. The deep crawler fills the 96–255-node band with a darker,
smaller spider profile, lower per-region cap, and longer warning and pursuit
timers. Player hunting is disabled unless the matching species setting is
enabled; hunter and target must remain in the corresponding depth band and
cave biomes, under cover and in low light, with PvP and protection checks still
enforced. Test dusk and dawn, daylight under a roof, a cave mouth, ice and
sand near biome boundaries, and chambers at the same world Y with different
terrain-relative depths. The stone guardian uses the dedicated stone monster
mesh and occupies depths 256–511; it
requires a 5×5×3 clear chamber, a natural-stone 3×3 floor sample, and regional
band 4; player hunting remains opt-in. The frost stalker supplies the first ice hostile,
and the sand scorpion is the first desert surface hostile. It reuses the
available spider mesh with a brown tint, spawns rarely on dark desert sand at
night near a rabbit or dune hare, and only hunts players when
`fm_sand_scorpion_hunt_players` is enabled. It also hunts rabbits and dune hares
within its short territory. Player pursuit requires both hunter and target to
remain at the surface on loose sand;
the normal PvP and protection checks still apply. The planned raised-tail
scorpion model and deeper progression tiers remain future variants. Keep even
the deepest encounters within regional and per-site population caps.
