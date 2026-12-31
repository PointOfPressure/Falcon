# Falcon vs Vanilla Minecraft 26.3/26.4 — Parity Gap Report

Read-only audit from `docs/` (newest: `GAMEPLAY.md`) plus spot checks in `src/`. Date: 2026-12-28.

Caveat: the docs are partly stale or self-contradictory; exact conflicts are listed at the end. Items marked "written, not built/run/captured yet" or sounds/particles "wired but unheard/unseen" are **unverified**, not confirmed parity.

## Worlds, menus, saving

- **No reading vanilla region files**: a Minecraft world opens as a generated same-seed world; nothing in its folder is written.
- **Edit** is missing; **Re-Create** is a log-only stub.
- Create New World **Customize** editors missing (Superflat / Single Biome); **Debug Mode** world type absent.
- **Realms** locked/missing; LAN world discovery, blocked-server list, pre-1.7 ping, IDN/punycode hostnames missing.
- No **Saved Hotbars** tab, Tab keyboard focus navigation, `<NAME> IS YOU` splash, italic text, or RTL text shaping (Arabic/Hebrew unshaped).
- Options: Telemetry & Data and Credits & Attribution replaced/absent; some buttons route to stub handlers.
- F3 chords missing: P, T, S, V, L, I.

## World generation, structures, features

- Overworld is close but not exact: ~93.8% terrain match generator-only (98.8% surface columns); biome ties remain; ore positions not seed-exact; placed features, ores/blobs, dripstone, trees/leaf litter and structures differ. Trees and some large growths are approximations.
- **Nether/End terrain and Nether caves were never compared against the real game**; End cities never compared block-for-block.
- Hand-built structure approximations rather than vanilla layouts/templates: **nether fortress**, **stronghold** (also non-vanilla RNG, so not vanilla coordinates), villages fallback, desert pyramids, swamp huts, woodland mansions, jungle temples, trail ruins, abandoned camps, ocean monuments, buried treasure.
- Worldgen chests have **no loot** and **spawners/chests carry no block entities** (monster rooms, fortresses, etc.); spawners do not spawn.
- End City: empty chests, no shulkers, no elytra in the ship frame.
- **End dragon** body takes full damage (no vanilla body/neck reduction).
- Feature gaps still real: `multiface_growth` spread (glow lichen etc.) missing; standalone `sculk_vein` spread missing; sculk patches stop at chunk borders; pale moss/shelf mushrooms/creaking heart absent in tree decoration; frogspawn absent; large shapes approximate (azalea/mangrove, moss patch).
- `end_podium`, `bonus_chest`, `void_start_platform` not in feature dispatch (podium built ad hoc on dragon death).
- LODs: surface only (no caves/underground); mineshafts, trial chambers and ancient cities not stamped.

## Mobs, AI, animals, villagers

- Mob AI is Falcon's own A* brain, not vanilla goal selectors; many special species are short-form implementations.
- Missing/limited: spawn costs and structure spawn lists; creaking heart; mob use of doors, boats, minecarts; pathfinding through open doors; fire on burning mobs; mobs freezing in powder snow / wearing freeze-immune boots on it; raids and patrols; pillager waves.
- **Mobs have no status effects**; only a small splash/cloud subset affects them; other potion effects do nothing to creatures.
- Mobs killed give XP straight to the bar (no XP orb entities for kills); server mobs wear nothing and have limited equipment/animations/babies.
- Villagers: no bed claiming/sleeping, no farmer harvesting/sharing, no biome variants/clothes, no reputation/gossip; missing offers (`exploration_map`, random dyes/potions, suspicious stew, librarian enchanted books, enchant extra pricing); `merchant_predicate` and double-trade-price tag ignored; profession and offers lost when workstation disappears; restock resets demand history.
- Mounts/animals: llama caravan and carpet missing; mounts don't throw riders in water; camels/skeleton horses/zombie horses listed but riding says not done; dispensers can't equip horses/donkeys/brush armadillos/build golems or withers.
- Fish buckets: axolotl/tadpole buckets missing; fish don't swim/flop; tropical fish pattern layer and salmon/pufferfish sizes missing.
- Loom/banner patterns aren't drawn on cloth; armor trims aren't drawn or replaced; shield patterns not accepted.
- Loot: mob rare-drop chances are rolled before Looting is applied, so Looting cannot raise them.

## Blocks, redstone, interactions, weather

- Sign text is not copied by `/clone` and cannot be read or written by `/data`; scaffolding climbing not done; mobs don't trample farmland; sculk sensors hear sneaking/spectating players.
- Cauldron gaps: leather-dye washing, mob damage from lava cauldron.
- Powder snow gaps: doesn't melt near light, bucket doesn't leave a block, mobs don't freeze.
- Snow/ice: `frozen` snowy-grass texture missing; blowing snow, frost-walker/snow-golem trails missing; frosted ice aging/melting not modelled.
- Dropped items: netherite not fire-immune; burning item not drawn alight.
- Dispensers/droppers: no saddle/armor onto horses, chest onto donkeys, brush on armadillo, golem/wither building; dispenser animation missing; unopened dispenser has no storage; dispensed lingering potion leaves no cloud.
- Pistons move in one tick: no moving-block entity/animation, no pushing entities.
- Minecarts: chest/hopper/furnace/TNT/command-block carts are plain inert carts drawn as plain carts; activator rail does nothing.
- Fishing bobber cannot hook/pull entities.
- Item frames/paintings cannot be placed on floors or ceilings.
- Random ticks: no frogspawn; large azalea/mangrove/moss shapes approximate.
- Weather gaps: multiplayer ignores server weather; no thunder frame flicker beyond 8 ticks; no lightning rods or charged creepers; biome `downfall` doesn't shorten fire; biome `frozen` temperature modifier not applied.

## Items, crafting, stations, inventory

- No enchantment glint.
- 62 code-drawn items use stand-in icons (banners, shield, chests/shulkers, skulls, conduit, decorated pot, copper golem statues); patterned banners/trims not visible on pictures or cloth.
- Map gaps: no decorations (banner/frame markers), no player cursor/arrow; held map is flat parchment.
- Anvil: arithmetic is documented, not decompiled; missing break particles, level-up sound, creative rename edge, server-side result beyond cost.
- Grindstone arithmetic similarly documented, not decompiled.
- Beacon: effects only for local player; no ambient hum or beam scroll.
- Crafter placement orientation not exact.
- Server anvil/enchanting result handling limited to what server sends; enchanting clues numeric not runes (no `minecraft:alt` font).

## Enchantments, potions, effects

- Inert enchantments: power, punch, flame, infinity, multishot, quick charge, piercing, loyalty, riptide, channeling, lunge, wind burst, breach, second halves of both curses, all data-pack enchantments.
- No player bow/crossbow/trident in flight in singleplayer (server handles them); shield in own hand does nothing (no use state, block, axe disable).
- Approximate: enchant seed uses `mt19937` not Xoroshiro128++; knockback has no vertical component; sweeping-edge damage uses weapon damage not scaled blow; thorns melee-only and ignores arrows; frosted-ice melting missing.
- Potion gaps: splash potions don't break on water; thrown potion not saved; lingering cloud not saved; only limited effects affect creatures (instant health/damage, poison, regeneration, wither, speed, slowness).
- Effects that only show an icon/do nothing: weakness, nausea, glowing and others; hunger effects incomplete; darkness simplified; invisibility only local player third-person; other players'/mobs' invisibility absent.

## Commands, advancements, statistics

- Missing commands: `/compute`, `/dialog`, `/fillbiome`, `/forceload`, `/place`, `/waypoint`, admin commands, `predicate=` selector.
- Advancements use a simple layout, not vanilla positions; only inventory/dimension/tick criteria fire, so kills, trades, structures, potions etc. stay locked.
- Statistics missing: items crafted, used, broken, dropped; arrow/TNT mob kills; climbing.

## Rendering, UI, HUD, resource packs, particles

- No enchantment glint pass; exact stairs/slabs transparency reported missing; some client resource-pack changes don't reload block textures in an open world.
- Shader-pack gaps: compute shaders, 3D/raw custom textures, `flip.` unsupported; `setup`/`begin` order differs; basic/textured/glint/spidereye/beacon-beam/glowing/entity-shadow programs still game shaders; shadow map terrain-only; buffer-size directives ignored; sRGB on colortex0 not applied; skybox is a box, no pack stars; Chunk Fade off under packs; 7 tested packs draw wrongly (Bliss, Kappa, MakeUp Ultra Fast, Mellow, Nostalgia, Solas, Sundial Lite); Vulkan cannot run packs.
- Vulkan backend gaps: no on-disk pipeline cache, per-object memory allocations, no transfer queue, only measured on one GPU, validation layer unmeasured.
- Boss bars: flags dropped (darken sky, dragon music, fog); no fill easing; notched styles approximate.
- Displays: no shadow (`shadow_radius/strength`), width/height box, glow override or vanilla shadow.
- Particles: server particle packet not handled; game particle types approximated; no `ParticleGroup`s or per-type velocity functions; emitters not saved.
- Resource packs: incompatible-pack confirmation skipped; pack overlays and `pack.mcmeta` filters not read; no drag-and-drop.
- No `minecraft:alt` Galactic Alphabet; no `<NAME> IS YOU` splash; quick-actions (G) and social-interactions (P) screens missing; spectator attack sends nothing.
- Gameplay action gaps in a local world: use-repeat 5 ticks vs vanilla 4; missTime 5 vs 10; adventure `can_break` ignored; creative outside-click drop sends no server packet; base sword sweep listed missing; no player bow/crossbow/trident behavior.

## Multiplayer

- Only tested against a Paper 26.3 server in offline mode; online mode, containers, attacks, riding, trading and chat signing written from packets but untested.
- Known differences: server lectern/crafter windows reportedly closed (conflicts with GAMEPLAY); local player can't steer non-boat mounts; eating shows hand only; loaded crossbow item not drawn; bubble columns don't move boats; limited mob animations/equipment from server; server weather ignored; enchantment clue shown numerically; player/mob lightmap full sky; old docs list more (likely stale).

## Doc contradictions / likely stale entries

- `SINGLEPLAYER.md` is substantially older: claims offhand, recipe book, remainders/special recipes, cartography/lectern/crafter, weather/clouds, powder snow, lava flow/waterlogging and food effects are missing; several are now implemented per `GAMEPLAY.md` or source.
- `GAMEPLAY.md` itself has stale sections vs code:
  - says `large_dripstone` not ported, but `src/world/feature_large_dripstone.cpp` exists and `features.cpp` lists it as done;
  - says `fallen_tree`, `fossil`, `vines`, `spike`, `underwater_magma`, `blue_ice` not read, but all are in `features.cpp`'s done set;
  - says bastions/nether fossils not done (line 113) and also says they are read/placed (line 120);
  - says `end_podium` not placed (line 185) but dragon death builds exit podium (line 138);
  - lists camels, axolotls, tadpoles and skeleton/zombie horses in `mob_special` yet elsewhere says they are not done / absent;
  - says sword sweep missing, while the sweeping-edge enchantment description says a sweep is added;
  - MULTIPLAYER says lectern/crafter closed on servers; GAMEPLAY says they open.
- Many recent passes explicitly note "written, not built/run/captured yet" or sounds/particles wired but unheard/unseen; treat those as **unverified** rather than confirmed parity.
