# Flexible village construction

This document describes the current construction APIs and bounded layout implementation. The [villager plan](fm_villagers_plan.md) covers the survival goals, larger construction workflow and live acceptance.

## Material policies

Move built-in layout selection, material allocation, construction planning and execution into the shared C++ village core. Lua supplies template and material policy data. See the [general architecture requirement](fm_mobs_plan.md#general-architecture-requirement).

`register_flexible_build_template(base_id, roles)` attaches substitution policy
to an already registered template without changing its legacy ID. A role key is
the default item name. Its value defines `name`, optional exact `items`, and
optional positive item `groups` used to find other placeable nodes.

Only normal, placeable, undamaging, non-liquid, non-falling, regular-cube nodes
are discovered as substitutes. Roles cannot replace doors, beds, torches or
other special steps unless explicitly assigned to them. Stockpiles and active
reservations still use exact items; no virtual item is created.

The planner prefers one uniform item per role, but can mix materials when stock
is fragmented. Project admission freezes a real, saved template definition with
one item and expected node per cell. Repairs, prefetching and restarted
construction use that saved palette rather than allocating substitutes again.

### Stable concrete identities

Concrete houses and roads use
`core.native_village_template_identity(base_id, canonical)` to generate a
SHA-256-based, restart-stable template ID. The canonical definition includes
selected node names, construction-step order, positions and fixed functional
parts; map insertion order is canonicalized, and ordered steps remain ordered.
The native function accepts 1–64 ASCII bytes for the base ID and 1–131072 bytes
of canonical data. A 96-bit SHA-256 prefix gives 24 hexadecimal characters;
the family prefix is shortened to at most 39 bytes, so the complete template
ID fits the actual 64-byte durable identifier limit.

Creating the same palette again reuses the existing registered definition.
After restart, a different palette generated before an old project's definition
is restored cannot steal its ID, as could happen with the former process-local
`flexible_1` counter. The registration check occurs only when that digest's
definition is absent. Existing numbered saved IDs remain valid, and engines
without the native function retain the old compatibility counter. The identity
protects a frozen plan; it is not active-project material re-planning.
Cryptographic collision resistance is the uniqueness mechanism; no claim of
formal cross-store transaction atomicity is added.

```lua
local flexible_id = freeminer_villagers.register_flexible_build_template(
	"my_house", {
		["default:cobble"] = {name="masonry", groups={"stone"}},
		["default:wood"] = {name="planks", groups={"wood"}},
	}
)
-- Start the project with the base ID. add_build_project resolves and saves it.
assert(flexible_id)
assert(freeminer_villagers.add_build_project(
	"town", "my_house", origin, "admin", 0))
```

Starter houses and attached rooms have masonry and plank policies by default.
Available materials can vary from one step to another while preserving the
engineering protections of the original plan.

### Functional level/stair alternatives

Registered roofed houses have a bounded family: the normal entrance-stair
template and its existing unsuffixed level alternative.
`native_village_compile_layout_variants(origins, variants, rotations)` retains
each variant's identifier and geometry, ordering by origin, variant and supplied
quarter-turn, within 96 total candidates. The Lua survey resolves every feasible
variant against the same nondecremented stock snapshot, grades its actual floor,
and retains its resolved bill for grading-material selection. It does not call
`add_build_project` until one final site/path choice succeeds.

Preferred starter admission is deduplicated level first, then stair; expansion
uses native candidate order. Pending grading, road, clearance and project
records pin the exact chosen template and rotation. Sector targets accept only
members of the registered functional family. Saved `base_template` drives
room-extension aliases as well as frozen material recovery; SHA-suffixed
concrete IDs are not parsed to guess a family.

## Terrain fallback

`core.native_village_plan_pads(origins, floor_offsets, max_grade_shift,
max_fill_depth, max_edits)` returns bounded cut/fill proposals from loaded map
nodes. Limits are 32 origins, 64 floor offsets, a grade shift of 0–8 nodes,
fill depth 0–4, and 1–32 edits. The villager plot adapter currently uses at
most 16 edits, a one-node cut per column, and three-node fills.

Loaded soil/cracky/crumbly/sand surfaces are eligible; unsafe, liquid-adjacent
and unknown cells fail closed. Minimum-work grades are preferred, with a
height cost and roughness as tie breakers. The broader deterministic plot scan
moves construction to a more workable nearby site instead of increasing cuts.

Native results are advisory. Lua revalidates village bounds, configured and
public protection, actual expected nodes, supports, fluids, retained ground and
worker standing positions before queuing a saved plan. Every cut and placement
then goes through the ordinary journaled worker callbacks.

## Roads

House-access links can select regular-cube stone/gravel alternatives when the
usual gravel or oriented stairs are insufficient. The checked path alignment,
supports, protection and material bill are unchanged. Per-cell `road_surfaces`
are saved with the pending house link, allowing mixed surfaces to be verified
exactly before the road is registered for maintenance.

## Sector goals

Every newly authorized sector is assigned `sector:<sector_id>` on the next
sector-goal planning pass, with three durable steps: a shared verified road,
four habitable house receipts, and the sector's population target. House requests include their sector and stable slot in the
same project-record save as creation. The existing grading, road and flexible
material paths execute each request; goal reconciliation never places a node or
moves inventory itself.

A road receipt checks saved cells, their actual per-cell surface and param2,
protection, and a two-way native route. House receipts require usable beds.
Verified results persist only while these checks pass. A changed road invalidates
the road and dependent housing/recruitment results, without duplicate projects,
phantom worker jobs or extra recruitment. Once repaired, live verification can
complete the same goal again.

Use `/village_goal <village> [sector-id] [page]` to inspect progress, verified
receipts and current blockers. Use `-` in place of the sector ID for the paged
goal list. Current housing/project serialization still limits simultaneous
construction rather than admitting all four houses at once. Older sectors without
complete durable road metadata remain safely blocked rather than being presumed
connected. A failed saved grading plan may try one lower origin, still inside the
sector, with `sector_grade_retry` saved in that project. An incomplete project,
a failed alternate, or a project awaiting clearing or inspection blocks that slot
rather than creating another overlapping house. The lower proposal is not a
promise to excavate arbitrarily; ordinary grading and worker safety checks still
have to accept it.

## Adaptation as villages develop

Use the village's actual needs, available resources and site history when selecting new layouts. A growing community may need an additional meeting place, market stall, guest shelter, livestock pen or shared storage before another residential sector. Register these as functional templates with alternate materials and terrain-compatible variants. Their construction follows the existing goal, survey and material accounting rules.

On local damage or a sustained shortage, assess whether to repair an asset, extend it, or build a replacement on a more viable site. Preserve usable finished work and salvage authorized obsolete structures through ordinary worker actions. Keep safe access and existing shelter available during transitions. Test distinct village layouts under different resource constraints and verify that changing circumstances produce usable, materially consistent results. [Community life and settlement history](fm_villagers_plan.md#community-life-trade-and-settlement-history)

## Validation

```sh
lua mods/freeminer/freeminer_villagers/tests/test_flexible_build.lua
lua mods/freeminer/freeminer_villagers/tests/test_flexible_identity.lua
lua mods/freeminer/freeminer_villagers/tests/test_flexible_sites.lua
build_-20/freeminer --run-unittests TestFmInventoryPlanning
build_-20/freeminer --run-unittests TestFmVillagePlanning
```

These are planner and bounded fixture checks, not a claim of general schematic
support or completed ordinary-client acceptance.
