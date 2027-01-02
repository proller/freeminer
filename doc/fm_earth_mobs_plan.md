# Earth citizens and wildlife

Use Earth mapgen data to decide **where citizens and wildlife belong**, then let the server decide **which actors to simulate**. Bind citizens to real mapped places such as entrances, streets, markets, farms, and parks. Bind wildlife to geographic ranges and the terrain, water, vegetation, and current climate at each site. Keep both as sparse, reproducible game populations. Buildings, roads, and landforms retain their intended real-world scale, while citizen identities and routines are fictional.

Start evaluation with a flat Earth world containing one dense district, one village and an adjacent natural area. The existing Earth mod provides bounded citizen and wildlife pilots using generated anchors. Use its README for settings and commands, and the stage table below for acceptance at larger scale. [Earth mob mod README](../mods/freeminer/freeminer_earth_mobs/README.md)

## What Earth mapgen can provide

| Source | Use for mobs |
| --- | --- |
| Earth projection and elevation | Convert between latitude/longitude and world coordinates with Earth’s existing projection functions. Use projected altitude and terrain surface to place candidates. Use the same conversion as the generated buildings and roads. [Earth geometry](fm_earth_projections.md), [Earth Lua projection API](../src/script/lua_api/fm_l_mapgen.cpp) |
| Arnis building and road data | Derive building approaches, public destinations, walkable connections, and activity areas during the existing OSM extract and generation pass. Arnis already has cached processed elements, building footprints, and road or bridge context. A dedicated mob export can reuse those inputs while checking the final rendered result. [Earth Arnis integration](../src/mapgen/earth/osmium.cpp) |
| Settlement and land-use tags | Use `place=city/town/village/hamlet` as settlement hints. Use connected streets, built land and buildings to estimate the populated footprint. `place` points commonly mark settlement centers. Use `building`, `landuse`, `shop`, `amenity`, parks and farms to suggest roles and destinations. [OSM place tagging](https://wiki.openstreetmap.org/wiki/Key:place), [OSM map features](https://wiki.openstreetmap.org/wiki/Map_Key) |
| Entrances and access | Prefer mapped `entrance` locations where they match the built frontage. Read access separately and validate the actual route and door. Where no usable entrance exists, a checked public approach outside the building is sufficient for a sidewalk routine. [OSM entrances](https://wiki.openstreetmap.org/wiki/Key:entrance) |
| Terrain, climate, and habitat | Use Earth elevation, the water surface, available land use and the generated ground and vegetation. Filter by live temperature and humidity, then check the actual substrate, elevation, water depth or cover. A regional raster such as ESA WorldCover can fill broad habitat gaps later. It is a land-cover input with 10 m resolution. Validate one-metre placement against the world. [Earth mapgen](../src/mapgen/mapgen_earth.cpp), [ESA WorldCover](https://esa-worldcover.org/en/data-access) |

Start with the same local OSM data and data revision used to build the world. Keep attribution and source provenance in the Earth data pipeline. Allow settlement class and observed building density to drive the first crowd estimates. An optional aggregate population layer can refine those estimates later. [OpenStreetMap licensing and attribution](https://www.openstreetmap.org/copyright)

## City and village residents

Use a small roster of roles with distinct destinations and schedules. A `building=yes` footprint alone supports a generic exterior approach when safe. Assign specific jobs only when the map data or a game-authored site identifies a suitable destination.

| Role | Typical location | Routine |
| --- | --- | --- |
| City resident | Apartment frontage, residential streets, public paths | Walk a short neighborhood circuit between a home approach, local shops and a park. Seek cover or shorten the route in severe weather. |
| Commuter or station passenger | Sidewalks, station entrances, accessible plazas | Walk toward a station entrance during a time window, wait at a safe public point, and continue along a known connection. Start with outdoor station approaches. |
| Shopkeeper or market worker | Shopfront, marketplace, public commercial area | Work within a small home territory, open a simple greeting or trade where the game provides it, and close at the end of the shift. |
| Park visitor or groundskeeper | Park paths, benches, entrances | Walk a park loop, pause at a destination and avoid crossing unsafe traffic lanes or water. |
| Village resident | Village lane, dwelling frontage, meeting place | Walk between home and a shared destination, greet visitors, and remember nearby neighbors when persistent. |
| Farmer or herder | Farmhouse, pasture, field boundary, accessible village track | Tend approved plots or move livestock between mapped or game-authored work areas. Keep a small roster and short trips. |
| Rural caretaker or trader | Shop, inn, dock or other mapped public destination | Move between a few known places and optionally accept supplies or offer trade. A remote hamlet can have a few residents and no dedicated shopkeeper. |

Use the [village planner](fm_villagers_plan.md) for managed farm work, stockpiles, and defense where enabled. Earth villages should begin with mapped buildings and streets. Let construction or expansion happen only in designated game-managed plots where the world owner allows it. That keeps imported settlements recognizable. Use short, repeatable schedules for the first city pilot and assign persistent residents where identity or history matters. Generic street activity can use short-lived actors derived from a repeatable district roster.

Names, appearance, language packs, and routines are authored game content. Regional customization can select suitable names, clothing for the weather and activity, and dialogue without inferring personal identity or behavior from an address or neighborhood.

For player interactions, start with a city resident who can give directions to a mapped station, park, or shop, a shopkeeper with a small stock of goods, and a village resident who can explain what the settlement needs. Use verified public approaches when giving directions or offering a short escort. Offer entry or indoor services only where the generated world and game policy support them. [Player interactions for villagers](fm_villagers_plan.md#player-interactions)

### Daily routines and weekends

Give each resident a stable home, a workplace or regular work area where applicable, and a short list of favorite destinations. Use those places repeatedly so a player can learn where to find someone. Choose from morning, daytime, evening, and overnight shifts according to the role. Leave travel time between activities and vary departures and optional stops within each window.

| Resident | Typical workday | Day off or weekend |
| --- | --- | --- |
| City commuter | Sleeps at home around 23:00–07:00, walks to work or a station, takes a midday lunch break, and sometimes stops at a shop on the way home. | Starts later, visits a park, museum, café, or friend, and returns home in the evening. Pick from places reachable from the neighborhood. |
| Market seller or shopkeeper | Walks to the stall or shop before opening, takes a break, and goes home after closing. Restocks or accepts deliveries during an assigned window. | Opens on a scheduled market day if the venue hosts one. On a quiet day off, visits the market as a customer or spends time with neighbors. |
| Evening worker | Sleeps later, runs errands in the afternoon, works an evening shift at an inn or station, and walks home on a verified route after closing. | Takes a walk near home, meets a friend, or visits an open venue before the next shift. |
| Villager or farmer | Checks crops or livestock after dawn, works in a nearby field or workshop, meets neighbors near the village center, and goes home after dusk. | Keeps short daily chores such as feeding animals. Uses the rest of the day for a market trip, a family visit, fishing at an approved bank, or a gathering at the village square. |

- **Use a world calendar.** Build schedule windows from `core.get_timeofday()` and `core.get_day_count()`, with a configurable weekday origin and weekend mask. Start with the world clock. Add configured district offsets later if the Earth world also supports local time for schedules. For variation, pick optional outings and short stops from a seed based on the resident and the game day. Keep the choice stable through repeated decisions, reloads, and two players observing the same resident. [Freeminer Lua time API](lua_api.md)
- **Make destinations matter.** Give venues opening hours, reachable public approaches, and a reasonable capacity. A weekly market can draw vendors and shoppers to the same square for a few hours. A park visit can include sitting, chatting with a neighbor, or a short walk. If the venue is closed, crowded, behind a blocked route, or unsuitable in the current weather, choose a familiar alternative or stay near home. Keep social visits tied to a reachable meeting spot and compatible schedules.
- **Make sleep and interruptions visible.** At bedtime, let the resident walk home and use a bed or rest point where a usable interior exists. For exterior-only buildings, end and resume the routine at the home approach, with any visibility change out of nearby players' sight. A threat can send a resident to shelter, and a conversation can delay an optional errand. Afterward, resume the current time window or pick its fallback. Players can ask for the resident's usual hours to plan a visit.
- **Advance quiet districts without simulating every trip.** Persist a named resident's anchors, role, and any active commitment that matters to gameplay. On district activation or a server clock change, resolve the current schedule window and place or route the resident from a plausible loaded location. Avoid replaying expired errands or creating duplicate household members. Keep visible movement continuous while players are nearby, and use the existing path and crowd budgets for the schedules that overlap.

#### Current calendar and shelter pilot

- A tracked resident has a stable home and a nearby workplace preference. Typed workplaces cover office, retail, education, healthcare, food, civic, marketplace, transit, and farmland destinations. Outdoor station approaches from `railway=station/halt/tram_stop`, `public_transport=station`, and `amenity=bus_station` create transit commuters who wait at the checked approach during the ordinary work window and return home afterward; vehicle rides and unverified station interiors are not simulated. `landuse=farmland` supplies bounded farm-work approaches when a real generated field with a safe soil or farmland floor is present. Farmers work there weekdays from 06:00 to 18:00 and use the same meals, weather, interruption and return-home policies; this does not enable generic construction or unapproved crop changes. Weekday trips use reachable open workplaces, with staggered starts keyed to home. Marketplace workers instead work on the configured weekday from about 08:00 to 13:00 and respect the mapped venue's opening hours. A stable, configurable cohort of retail and food workers has weekday evening shifts from 16:00 to 22:00, with a dinner break at home; mapped opening hours, urgent meal trips, and rain shelter still apply. When home longitude is available, `fm_earth_mob_local_solar_time` shifts the resident's calendar, meals, market day, and venue checks from the configured `fm_earth_mob_clock_longitude` reference meridian. This is local mean solar time, not a civil daylight-saving or political timezone database. Citizens use shorter, later routes on weekends and return to their saved home approach at night. Common OSM opening-hours rules gate work and public venues, with permissive fallback for missing or unsupported rules.
- Weekend outings prefer an open food venue, then a park, recreation ground, or public garden. Four cohorts per mapped street segment give neighbors overlapping outing times. A shared venue visit within four nodes can create one persistent mutual friendship per resident. Friends can share an outing window and prefer the same venue if it still passes opening-hours, capacity, site, and path checks.
- Lunch and weekend outings share persistent day-scoped seat reservations keyed by home. The two alternating day buckets each hold up to 64 venues with up to 16 seats per venue. Unloaded visitors still count against capacity. Interrupted or blocked trips release their seats, and unavailable reservation storage defers new visits.
- Rest holds the resident at a verified bed-side position or the saved outdoor approach until the schedule changes. The controller checks nearby loaded paired beds, player occupancy, safe support, a clear room, and a native path, and reserves usable bed positions. Threat movement can interrupt rest. A citizen at its nighttime rest position is hidden when no player is within the configurable 64-node visibility radius; it is restored when a player approaches. Rain shelter and interrupted rest remain visible and do not use the sleep pose. During settled nighttime rest the controller requests the native NPC lying-down animation at frames 162–166 from the existing player model. Native rendering requires an arrived task and negligible horizontal speed; movement, roosting and attacks take priority. The request is process-local and resolved again from the current schedule after reload. With the optional weather API, heavy rain sends the resident to shelter near home. It prefers a usable bed-side position, then a checked roofed room, then the outdoor approach. Native loaded-node scans keep this search bounded and support wide node positions.

Marketplace anchors now have a distinct workplace category. Residents assigned to one work a configurable weekday shift, with deterministic start staggering and mapped opening-hours checks. On a configured market day that is also selected by the weekend mask, other residents without an active work trip can visit an open marketplace in a stable morning window before lunch, using persisted venue-capacity reservations; the normal weekend outing is suppressed that day. An on-shift seller offers up to four configured item-for-item sales with finite stock saved per mapped market. Purchases check player proximity, seller identity, venue hours, offer configuration, payment, and output capacity; a prepared receipt records exact inventory changes and market stock for replay after interruption. Conflicting player edits require operator review, and market stock can be restocked by a server administrator at the venue. Retail and food workers can also receive stable weekday evening shifts from 16:00 to 22:00, with a dinner break at home. Local-mean-solar-time scheduling is implemented from mapped home longitude and an adjustable reference meridian; political timezones and daylight-saving transitions are not modeled. Additional shift types remain design work. Observe a commuter, a market seller, an evening worker, and a villager at dawn, midday, evening, after dark, and on a market weekend. Check that residents are predictable without moving in lockstep and that rain, blocked entrances, urgent meals, threats, longitude offsets, and clock skips lead to plausible fallbacks.

Mapped Earth citizens now answer a right-click with their usual work or walking
hours and the nearest reachable park, food venue, shop, marketplace, or station within
the native path probe. The reply gives approximate distance and X/Z offset;
destinations with invalid sites, missing route support, or blocked paths are
skipped. Market sellers can open their trade interface during a valid shift.
The schedule uses local mean solar time when home longitude exists, relative to
the configured reference meridian; political timezones and daylight-saving
changes are not modeled. Local-calendar shifting
(`native_earth_mob_local_calendar`) and schedule-state transitions are native;
Lua supplies the settings and rain state. These are schedule hints and directions rather than a
full escort. Mapped-citizen identity is carried in native static data so the
interaction survives
unload and restart. Live interaction, trade replay, reload, and route fallback
checks, especially at longitude and weekday boundaries, remain open. The Earth
controller reapplies the nighttime lying-down pose from its current schedule
after reload. Additional shift types remain design work.

### Hunger and meal routines

Give Earth citizens optional hunger using the native mob satiety state. Use the schedule to decide **when a meal fits** and satiety to decide **whether it is needed**. A commuter might eat breakfast at home, visit a café on some workdays, bring lunch on others, and stop for groceries on the way home. A villager can eat from household supplies and visit a market on its scheduled day. Low satiety can bring a meal forward when a citizen can safely pause or finish the current job. [Native mob food and hunger API](fm_mobs.md)

| Food destination | What the citizen does |
| --- | --- |
| Home or workplace | Eat from a prepared meal or basic household supply if available. Use a reachable meal point, such as a home approach or authorized break area. |
| Café, restaurant, canteen, or food stall | Reserve a place at an open venue, walk to its verified approach, stop briefly to eat, then resume the current schedule. A weekend outing can include a meal with another resident. |
| Bakery, grocery shop, or market | Pick up food or ingredients. Ready-to-eat food can be carried to a nearby meal point. Groceries go to household storage for a later meal. Buying supplies and eating are separate actions. |
| Village stockpile or inn | Use the shared food reserve or purchase a meal under the village's normal stock and service rules. [Village food production](fm_villagers_plan.md#food-production) |

Use mapped food destinations from the Earth or Arnis data, such as `amenity=cafe` or `shop=bakery`, and let the Earth mod supply opening hours, capacity, and service rules where needed. Rank nearby options by walking time, usual preferences, current stock, and the remaining meal window. Use a carried meal or go home when a venue is closed, full, or unreachable. Give the citizen a retry delay after failed attempts. Route only to authorized approaches and use indoor seating when an accessible interior exists. [Arnis venue categories](../src/mapgen/earth/arnis-cpp/src/decals/pictograms.cpp)

#### Current meal pilot

The ambient roster uses native satiety with starvation damage disabled. It eats breakfast and dinner at the saved home approach and routes to mapped food venues for lunch, with home fallback when it cannot arrange a visit. The early-meal threshold permits a missed meal when the resident is already near home. When satiety falls to `fm_earth_mob_emergency_meal_hunger_limit` outside scheduled meal windows, a resident without an active workplace, weekend, or lunch trip can route home if a native path is available; blocked routes retry on a delay. Residents already committed to those trips finish them before taking an emergency meal. Food venues need a generated pedestrian approach within 25 nodes and must pass live site, native path, opening-hours, and seat checks.

Home meals and unregistered venues provide simulated food. An explicitly registered venue chest supplies one NPC-edible item per granted lunch. Empty or unavailable registered stock defers the meal. Registration and recovery enforce ownership and protection, and unlinking is blocked while a withdrawal is pending. See the [mod README](../mods/freeminer/freeminer_earth_mobs/README.md) for stock commands.

The daily ledger records one meal per home and window. Before feeding, the mod persists the citizen GUID, day, window, item, and receipt ID. A stock-backed withdrawal records the exact before and after slot state and the lunch transaction records its venue so replay can also complete seat release. Recovery accepts only the recorded inventory states and retries the same native receipt. The native feed checkpoints the effect and receipt in the mob's static data before committing the meal ledger. A replacement citizen cannot consume the old GUID's receipt, and an already charged stock-backed window is treated as spent on retirement. Inventory, native mob state and mod storage persist separately, so restart behavior still needs live validation.

Test packed food and a café visit, a closed or full venue, an empty registered chest or village stockpile, and a weekend market where residents should resume their usual destinations after eating.

### Neighborhood life and changing routines

Extend individual schedules with favored cafés, parks, markets, friends and recurring community events. A resident can select a different stop or take a day off according to their preferences, current needs, weather and venue availability. Use the existing opening-hours and seat reservations. Gather only at compatible mapped public destinations or explicitly authored venues. Market sellers can vary their goods according to available stock, and travelers can use reachable station or inn approaches for their regular trips.

Local events should have visible causes. A blocked road changes commuters' routes, a rainstorm moves visitors toward shelter, and a market day increases activity near its actual venue. Use fictional identities and social relationships with stable resident IDs. Persistent residents remember a limited number of familiar people, successful trips and useful destinations. Player assistance can affect a resident's trust and dialogue through verified interactions. Regional traditions and seasonal events can be authored as optional calendar and venue definitions.

When a district reactivates, resolve the current time window and any saved commitments against the latest route and venue state. Preserve the existing capacity checks and avoid duplicate residents or visits. Validate one neighborhood over workdays, weekends, a weather change and a blocked road, then check fictional identities and venue reservations across reload. Apply the [shared encounter design](fm_mobs_plan.md#emergent-encounters-and-a-changing-world) to resident activities.

## Animals near people and in the wild

Use the [native mob species and relationship rules](fm_mob_species.md) for feeding, avoidance, following, herding, and hunting. Attach spawn rules to meaningful habitat. Begin with broad species categories that can use existing movement and diet, then add regional variants as data and models become available.

| Habitat | Example animals | Placement and behavior |
| --- | --- | --- |
| Alleys, service yards, parks | Rat, domestic cat, city bird | Rats use small sheltered approaches, forage for dropped food, and flee players and other mobs. Cats patrol quiet yards and can hunt rats. City birds forage in parks and use safe open perches. |
| Village lanes and managed farms | Cat, dog, chicken, sheep, cow, or goat | Dogs and owned cats can follow assigned NPCs. Livestock stay within usable pasture or a managed home range and use herd spacing. A pasture or explicit farm anchor supports stock. A generic village house can support a domestic pet when configured. |
| Fields, hedgerows, and forest edges | Rabbit or hare, fox, deer, woodland bird | Choose by actual cover and regional range. Hares browse vegetation, foxes hunt small prey, and deer graze near cover. |
| Riverbanks, wetlands, and estuaries | Freshwater fish, water bird, regionally appropriate amphibian | Check shore clearance, water type and depth, vegetation, and reachable refuge. Fish use the underwater locomotion profile. |
| Coast, mountains, or cold regions | Gull in suitable coast regions, cliff goat or other regional grazer, cold-adapted wildlife | Require a suitable habitat and a region profile. Parked or decorative structures can provide a checked perch, while breeding and territorial ranges use natural habitat unless a game adapter explicitly allows otherwise. |

A wildlife rule should specify a geographic range or region allowlist, named biome where available, actual substrate and cover, elevation or depth, and preferred heat and humidity. Large predators also need suitable prey and enough connected habitat. Use climate and habitat as eligibility or activity conditions within that range. For Earth realism, a mob level can vary size or vigor within species limits. Distance from the world's map origin should have no effect on ordinary wildlife distribution. Keep fantasy encounters as an optional separate world profile.

### Current mapped wildlife

| Anchor | Pilot population | Additional checks |
| --- | --- | --- |
| Pedestrian street | Cats and rats | Low local density. Cats hunt native rats and cave rats. Rats retain native fear, den selection, and food caching. |
| Park, recreation ground, or garden | City birds | Use a validated public approach and its local population budget. |
| Mapped freshwater or wetland shore | Reed birds and reed fish | Export up to 16 bounded wetland/coast approaches per chunk using generated standing land and clearance. Birds require soil and adjacent non-lava water. Fish use nine nearby horizontal positions at three vertical levels, require safe water through the full collision box, and use the native depth probe with depth 1–5. Both check climate, protection and physical occupancy. Full-body safe-water, protection, hazard and physical-occupancy admission is now native-primary through the shared spawn candidate validator; the Lua aquatic module retains its tested fallback. |
| Mapped coastline | Gulls and clownfish | Use checked standing shoreline approaches for birds. Gulls require adjacent non-lava water and sand or gravel substrate. Clownfish use the same bounded underwater collision and occupancy gate with native depth 1–8 and warm-climate checks. |
| Meadow or grassland | Cows, sheep, rabbits, snow hares, dune hares, and desert foxes | Test the anchor and eight nearby positions within two nodes. Require live terrain, clearance, climate and forage substrate. Retain the source anchor as the saved home. |
| Mapped highland pasture | Cliff goats | Reuse the nine-cell probe. Require mapped coordinates, standing elevation at least 47 by default, native-measured slope 1–3, nearby unprotected exposed natural rock, forage, climate and clearance. Missing slope or rock data defers admission. |
| Terrain cell with no nearby mapped pasture | Rabbit fallback | Optional and capped. Reuse climate, collision, occupancy, and persistent respawn checks. |

Regional snow hares require an absolute source latitude of at least 45° by default. Dune hares default to at most 25° and desert foxes to at most 30°. Each also uses its native temperature and humidity limits. Missing required climate or geographic data defers regional admission. Ordinary pasture profiles can still use legacy anchors without coordinates. The desert fox defaults to one nearby. Cliff goats use a separate cap of two and `fm_earth_mob_cliff_goat_min_elevation`; their mapped pasture candidates additionally require the native 1–3 slope check and a bounded exposed-natural-rock probe.

On flat Earth in GeoTerrain or GeoOnly mode, the adapter takes over mapped populations with matching generic spawn rules only after disabling each matching rule successfully. An unavailable policy API or failed suppression leaves the affected mapped profile disabled and logs the reason. Cats have no generic rule. Curved projections and unsupported Arnis modes retain generic rules. The global natural-spawning setting gates Earth spawning too.

Regional animals use the [individual habits and changing habitat rules](fm_mob_species.md#individual-habits-social-life-and-changing-habitats) within their appropriate Earth geography. Permit movement between adjacent suitable habitats when available food, cover or weather changes. Recheck source identity and saved animal home through the existing marker system when a durable relocation is supported. Preserve regional eligibility and wildlife population budgets.

## Mapgen handoff and existing worlds

The native core owns anchor indexing, population admission, schedules, routes and actor recovery in the target implementation. Lua supplies Earth-specific citizen and species definitions. Existing Earth Lua controllers remain migration work under the [general architecture requirement](fm_mobs_plan.md#general-architecture-requirement).

### Export and admission

Publish a bounded batch of typed anchors after terrain placement using Earth generation notifications. Carry the stable source ID, anchor kind, projected position, and available route or geographic data. Use one canonical source chunk per feature to avoid duplicates across overlapping extracts. Publication supplies hints for loaded-world checks by the Earth-only mod, which requires the Earth game and mapgen. Extend the schema as needed for district identity, access flags, or habitat references. [Earth generation callback](../src/mapgen/mapgen_earth.cpp), [Arnis notification helper](../src/mapgen/earth/fm_arnis_rail_notify.h), [Earth game configuration](../games/earth/game.conf)

At admission, check the candidate's actual floor or water, collision box, support, body clearance, hazards, protection, and nearby physical occupancy. Allow citizens only at supported settlement sites. The shared native spawn gate rechecks terrain and occupancy immediately before insertion. Try another pasture or street candidate only on a position-specific insertion failure. Global rejections end the attempt.

### Cache and rebuild

The versioned cache holds up to 512 anchor batches and restores the newest 128 eagerly. Its identity includes Earth projection and generation settings, seed, source configuration, and the administrator-managed `fm_earth_mob_source_revision`. Bump that revision when changing input data. Cache identity v9 adds bounded farmland workplaces and invalidates v8 batches. Cache identity v8 invalidated v7 batches for transit workplace reclassification; anchor batch version 5 and saved serialized fields remain unchanged. Cache identity v7 introduced wetland and coastline approaches. Cache identity v6 invalidated cached workplace classifications from before marketplaces received their own category. Earlier cache identity v5 batches lack the street source IDs needed for cross-layer connectors. Conflicting source IDs in cached batches are excluded.

The existing-world rebuild can reconstruct older chunks from matching source data, including chunks that are not loaded. The emerge worker generates into a temporary buffer and returns only anchors. It does not commit terrain or call `on_generated`. A bounded background queue starts near connected players, and administrator commands rebuild a single chunk or a bounded district farther away. Work is checkpointed and resumed after restart. Deferred retries are removed only once included in a persisted batch or already present in the cache. Completed empty chunks are cached too. See the [mod README](../mods/freeminer/freeminer_earth_mobs/README.md) for commands, queue limits, and retry settings.

Cache and route-index writes require read-back before replacing in-memory indexes. Obsolete blobs are deleted through a bounded persistent retry queue when immediate cleanup fails. Keep valid index entries authoritative during cleanup.

### Actor identity and recovery

- Key spawns by the mapped source anchor. Save a pending marker before native insertion. Commit the persistent native GUID and reverse lookup after insertion. Matching saved homes support bounded recovery of legacy records and interrupted insertions.
- A citizen reattaches to the route controller only when its source record and GUID index agree. Restore home and route IDs from that anchor. Ambiguous identities, failed storage reads, or failed native lookups defer recovery.
- An unload keeps the spawn reservation. Only a confirmed matching removal or an eligible nearby empty-site check can begin replacement cooldown. Native GUID lookup can locate tracked wildlife beyond the local home scan. Absence from the local scan alone is insufficient to retire a citizen.
- Failed identity commits attempt verified removal and clear only matching markers. If removal or cleanup is uncertain, keep the reservation for reconciliation. Citizen rollback intent persists across restart, and bounded cleanup retries compare the stored marker before deleting it. A failed transition must never admit a duplicate actor.

### Routing and simulation limits

Build a pedestrian route graph from mapped paths, sidewalks, crossings, and usable building approaches. Partition the graph into districts that can load independently. Keep bridge decks, tunnels, stair links, and road crossings distinct. For a first pilot, use short validated street segments and the existing local mob steering and pathfinder between adjacent waypoints. Add long routes or interior navigation after verifying urban routes at actual generated heights. If a route goes into unloaded terrain, pause or select a reachable destination.

The current pilot uses generated pedestrian ways and their effective OSM layer, including bridges and tunnels. Street anchors preserve shared source OSM node IDs. Same-layer ways can connect at mapped junctions. A cross-layer connector requires a shared source node, the same generated X/Z, and standing positions within one Y node. Native ground-path queries validate actual travel. Reject ambiguous route IDs that occur on conflicting layers.

The graph uses local street samples and a bounded set of persistent anchor batches loaded without emerging mapblocks. Defaults are a 1,024-node search horizon, up to 128 cached batches per query, and 2,048 selected street anchors. Distance bands reserve part of the selection for farther areas. Versioned component caches are tied to the source identity and a fingerprint of selected anchors and links. Cached reachability across district boundaries is possible where anchors connect. Workplace trips and nighttime, dinner, urgent-meal, and lunch-fallback home returns advance through bounded native-checked legs; blocked home legs have a separate 30-second skip list. Venue discovery is now separated from the short roaming radius and uses a bounded
`fm_earth_mob_venue_radius` for connected cached markets, food venues, and parks.
Native C++ filters candidate kind, radius, route-component membership, and park
opening hours; Lua supplies cached anchors and executes the existing multi-leg
venue assignment, which still validates every leg. Live testing of parallel
decks and ramps remains open.

Workplace-leg and indoor-rest candidates use the native batched route-cost
worker request, with up to 16 destinations per captured origin. Indoor-rest
searches keep the bed-before-shelter order across batches and revalidate the
selected bed, shelter, occupancy and reservation after the worker result. The
128-entry batch cache and 512-entry single-route cache expire old records and
evict the oldest completed result when full; pending requests are retained for
polling. If every cached entry is still pending, the route attempt waits for a
later controller pass instead of issuing synchronous searches or exceeding
the cache bound. Indoor-rest route requests are cancelled when their route
owner becomes invalid or leaves the active simulation set.

Casual roaming stays local. A commute defaults to a 128-node radius from home and advances through connected waypoints. At junctions, bounded route-hop distances help it negotiate bends. Every leg rechecks live placement and the native ground path. Blocked legs are skipped briefly while the controller seeks another approach. Isolated Lua workers can rank a bounded list of positions by distance, with inline fallback. Live checks and actor updates stay on the server thread.

Allocate separate caps for city pedestrians, village residents, domestic animals, and wildlife. Derive a local crowd target from nearby anchors, time of day, and usable route space. The Earth citizen estimator is native (`native_earth_mob_population_target`); Lua supplies only the configured maximum and schedule state. It samples up to 128 nearby street hints, targets about one resident per four sampled approaches, distinguishes mapped ways from repeated samples on one road, and limits low-route or small sampled areas to four. Nighttime and weekend new admissions use 50% and 75% of that estimate without retiring existing residents; the configured maximum remains a hard cap and native route/site checks still decide insertion. Use the nearest player for activity and count overlapping player regions once. Keep the actual simulation radius in metres or nodes, independent of the render distance. Start with modest pilot caps, for example 12 ambient pedestrians in a city district, 4 active villagers in a small village, and only a few animals in each local habitat. Promote nearby actors and engaged mobs using the existing distance tiers. Background districts store schedules or rosters. They can resume a time-appropriate routine when activated without simulating every trip off-screen. Persist a named citizen, owned pet, or tracked herd member with a stable identity, home and limited state. Keep ordinary ambient actors disposable under a distance grace period.

### Whole Earth coordinate requirements

The first pilot should use flat Earth because the current `MapgenEarth::generateBuildings()` returns early for curved projections. Flat Earth uses linear latitude/longitude conversion. Use its own projection for anchors and report local scale distortion where it matters. A curved whole-Earth population would also need generation, movement, collision and routing to work with local up. [Earth mapgen implementation](../src/mapgen/mapgen_earth.cpp), [Earth geometry](fm_earth_projections.md)

**Target 32-bit coordinate worlds.** Use `pos_t` and `v3pos_t` for nodes, `v3bpos_t` for mapblocks, and `opos_t` and `v3opos_t` for continuous object positions through the full mob lifecycle. P5 uses signed 32-bit node and block coordinates with `USE_POS32`. Object precision is selected separately by `USE_OPOS64`. Use double-precision absolute positions or bounded local offsets where sub-node precision is required at Earth scale. [Position types](../src/irrlichttypes.h)

The native mob runtime gates spawn, query, and saved node coordinates to **±200,000 nodes with `USE_POS32`** and **±30,000 nodes otherwise**. Lua natural-spawn and habitat probes use the same reported limit. The current constants are in [native mob position limits](../src/server/fm_mob_limits.h). The wide limit fits the current outer F1000 static-object record at the default block scale, while the runtime uses `v3f` storage and F32 movement packets; these can lose sub-node precision at large coordinates even when they encode the magnitude. The coordinate bound leaves movement and persistence checks open. Verify movement, collision, indexing, client interpolation, interaction, unload, save and restart on both sides of the origin before treating Earth-scale mob lifecycle support as complete. If those checks require more precision, carry wide types through shared movement and add versioned disk and packet encodings while keeping legacy records readable. [Native mob spawn validation](../src/script/lua_api/fm_l_mob.cpp), [Active object position storage](../src/server/serveractiveobject.h), [Position update packets](../src/server/unit_sao.cpp), [Static object codec](../src/staticobject.cpp), [Native ground routing](../src/server/fm_mob_path.cpp)

For acceptance, spawn and move a mob beyond both signed 16-bit boundaries, route around an obstacle, verify client interpolation and interaction, and unload, save, restart and restore it without a position shift. Repeat at representative 1:1 Earth coordinates on both sides of the origin. Check Lua position access, AO indexing, sub-node movement, and tile and longitude seams in the same 32-bit build. Keep the centered pilot within the current range until those paths pass.

## Implementation stages and acceptance

| Stage | Deliverable | Acceptance |
| --- | --- | --- |
| 1 | Flat Earth city district with outdoor anchors, basic pedestrian routes, and a small roster with home, work, meals, sleep, and day-off routines. | Citizens appear on valid sidewalks and plazas, stay on the correct bridge deck or roadway level, and do not duplicate at tile seams or when players overlap. Compare workday and weekend activity, staggered departures, café availability, and sensible behavior after dusk or a clock skip. |
| 2 | A village and adjacent rural area with residents, farm or pasture anchors, rats, cats, and one regional wild animal. | Village and city routines differ. Farm animals stay near usable pasture, cats pursue rats within a local range, and wildlife stays in its intended habitat. Player builds and protected sites remain usable. |
| 3 | Persistent residents, existing-world indexing, and multiple regional profiles. | Save/reload keeps named residents and pets stable. Import refresh or chunk regeneration avoids duplicate actors. Missing data, changed doors, and blocked roads degrade to bounded behavior. |
| 4 | Distant-region validation and larger population tests. | Validate near and far coordinate round trips, tile and longitude seams, climate transitions, and overlapping player activity. Measure server step latency, path queue pressure, actor count, and added mapgen time before lifting pilot limits. |

### Diagnostics and live checks

Use `/earth_mob_anchor_info` to inspect the nearest unambiguous cached feature, source revision, projected and available geographic coordinates, live site checks, and known spawn gates, including the regional pasture profiles. The native route probe has a 24-node extent. Beyond that extent the command reports `out_of_probe_range`. Diagnostic and pasture admission use the same nine-cell probe and marker recovery rules. Use `/earth_mob_rebuild_status` to inspect indexing progress and deferred failures. [Verbose and trace logging](fm_mobs_plan.md#logging-decisions-and-events)

The cached route graph, cross-district venue discovery, workplace-leg, multihop home-return, cliff-goat habitat, wetland/coast habitat, anchor validation/admission, and street wildlife fixtures pass in standalone Lua. The route fixtures exercise both geometric progress toward a distant workplace and progress through connected route junctions. The home-return controller fixture covers consecutive nighttime legs, bounded blocked-leg retry, dinner, urgent meals, and lunch fallback. The cliff-goat fixture covers geographic data, elevation, native slope bounds, exposed rock, protected or unloaded rock, and shared nine-cell pasture admission. The shore fixture covers substrate, adjacent-water failures, unavailable probes, kind/species mismatch, and wetland spawning. The aquatic fixture covers full collision-box water coverage, depth, hazards, protection, unloaded nodes, swim capability, and physical occupancy; a scheduler regression covers all 27 candidates and separate fish markers. The anchor and street wildlife fixtures use the current node/item-group stubs, multiple mod-loaded callbacks, hazard assertions, per-species rat admission markers, and transit/farm-category validation. Native serialization tests cover version 5 wetland/coast kinds, geographic coordinates, and the transit and farmland workplace categories; native polygon tests cover rectangle, concave, and degenerate inputs.

Use the stage table for live acceptance, including real city routes and closures, weather and venue behavior, restart and cache recovery in existing districts, wildlife population behavior, and 32-bit movement and persistence.
