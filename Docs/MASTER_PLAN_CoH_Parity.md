# WW3 Master Plan: Matching the "Company of Heroes MW3 Mod" Look & Feel

## 1. What the target actually is

All three videos (Gabriel Gameplays: *Desert Storm*, *Terrorist Offensive*, *Operation Firestorm*) show the **paid "MW3 / World War 3" mod running on Company of Heroes: Opposing Fronts**, which uses the **2006 Essence engine**.

> [!IMPORTANT]
> The target game runs on a 20-year-old engine. **It does not look good because of polygon count or UE5 features.** It looks good because of a few disciplined art and design rules. We already have more raw rendering power (Lumen, Nanite, virtual shadow maps). What we're missing is the *content* and the *rules*.

````carousel
![Compound, cover shields, sandbags, tire tracks](C:/Users/abdul/.gemini/antigravity/brain/54989c45-f318-4fdc-a22a-8a4943bf65b9/reference_frames/ref1_compound_cover.png)
<!-- slide -->
![Combined-arms push: squads, LAVs, Black Hawk, palms](C:/Users/abdul/.gemini/antigravity/brain/54989c45-f318-4fdc-a22a-8a4943bf65b9/reference_frames/ref2_combined_arms.png)
<!-- slide -->
![Suppression: Pinned!, +XP, dust haze, fireball](C:/Users/abdul/.gemini/antigravity/brain/54989c45-f318-4fdc-a22a-8a4943bf65b9/reference_frames/ref3_suppression.png)
<!-- slide -->
![M777 crews behind Hesco, long shadows](C:/Users/abdul/.gemini/antigravity/brain/54989c45-f318-4fdc-a22a-8a4943bf65b9/reference_frames/ref4_artillery_hesco.png)
<!-- slide -->
![Layered strike explosion and smoke columns](C:/Users/abdul/.gemini/antigravity/brain/54989c45-f318-4fdc-a22a-8a4943bf65b9/reference_frames/ref5_strike_explosion.png)
<!-- slide -->
![Frontline: T-72s, repair wrench, sector line, barrels](C:/Users/abdul/.gemini/antigravity/brain/54989c45-f318-4fdc-a22a-8a4943bf65b9/reference_frames/ref6_frontline_t72.png)
<!-- slide -->
![Persistent battle scarring: ruts, craters, smoke](C:/Users/abdul/.gemini/antigravity/brain/54989c45-f318-4fdc-a22a-8a4943bf65b9/reference_frames/ref7_battle_scarring.png)
<!-- slide -->
![Ground-level zoom: 1:1 infantry/technicals](C:/Users/abdul/.gemini/antigravity/brain/54989c45-f318-4fdc-a22a-8a4943bf65b9/reference_frames/ref8_ground_level.png)
````

### The 10 rules that make it look and feel right
| # | Rule | What you see in the videos |
|---|---|---|
| 1 | **One coherent, desaturated palette per map** | Ochre sand, grey concrete, olive steel, black scorch. Nothing saturated except faction markers. |
| 2 | **Ground is never empty** | Wind ripples, tire and track ruts, craters, scorch, scrub, pebbles, planks, barrels, all blended into the terrain. |
| 3 | **Battle scars persist** | Every shell leaves a crater, every vehicle leaves tracks, and wrecks keep smoking. The map tells the story of the fight. |
| 4 | **Hard sun plus haze** | One strong directional light, crisp long shadows, and ground-hugging dust and smoke haze. Fixed exposure, never washed out. |
| 5 | **Real, animated people** | Skinned soldiers that walk, crouch, go prone, fire, crew guns and repair. Squads cluster loosely and snap to cover. |
| 6 | **True military scale** | Infantry is small, about a quarter of a building's height. Readability comes from **icons and rings**, not oversized models. |
| 7 | **Layered VFX** | Flash, fireball, dust shockwave, debris, then a lingering black column that drifts and fades over 30–90 s. |
| 8 | **Clear tactical feedback** | Green/yellow/red cover shields, `Pinned!`, `Immobilized`, `Driver Killed`, `+XP`, repair wrenches, sector lines, strike corridors. |
| 9 | **Compact, heavy, riveted HUD** | A gunmetal bottom bar. Tilted circular minimap, resource stack, call-in strip, portrait plus stats, 4×3 grid, rich tooltips. Nothing floats over the battlefield. |
| 10 | **Deliberate squad tactics** | Territory sectors, cover, suppression, garrisoning, vehicle facing and criticals, engineers building wire and sandbags, off-map strikes. |

---

## 2. Honest gap analysis (measured in `C:\WW3_Build` today)

| Area | Target | WW3 today | Severity |
|---|---|---|---|
| Characters | Skinned, animated squads | **0 skeletal meshes.** Every soldier is a static statue. | 🔴 Blocker |
| Terrain | Heightfield with blended layers and decals | **No real Landscape.** DEM static mesh with a flat-tinted surface. | 🔴 Blocker |
| Ground detail | Thousands of decals and clutter | **7 decal assets**, sparse props | 🔴 Blocker |
| Maps | Hand-built, playable, dense | 144 "maps" are JSON spawn lists inside **one** `WW3_Main` level | 🔴 Blocker |
| VFX | Layered, persistent | **7 Niagara systems** | 🔴 Major |
| Audio | Per-weapon layered SFX and voice barks | **27 SFX** in total (and 236 music files) | 🔴 Major |
| Building and vehicle art | Consistent realistic kit | Mix of good assets and AI-generated blocky Blender meshes | 🟠 Major |
| Mechanics | Cover, suppression, garrison, criticals, sectors | Partial (towns and stances exist), with no real cover or suppression model | 🟠 Major |
| HUD | Compact CoH bar | Feature-rich but busy and dev-panel heavy (Test Lab, button rows) | 🟠 Major |
| Code health | Maintainable | `WW3GameMode.cpp` 377 KB, `WW3Entity.cpp` 284 KB, `WW3HUD.cpp` 274 KB monoliths | 🟠 Risk |

> [!WARNING]
> **Why Cycles 1–11 didn't close the gap:** each cycle added *more* (maps, landmarks, HUD widgets) but never fixed the *foundations* (animated characters, real terrain, decals, VFX, audio). The AI-generated Blender meshes also hit a quality ceiling. **Procedurally scripted meshes can't reach CoH-level characters or animation.** This plan stops adding breadth until the foundations are right.

---

## 3. Strategy: one perfect Vertical Slice, then scale

1. **Freeze breadth.** No new maps, landmarks or HUD widgets until the slice passes.
2. **Build ONE map to reference quality.** Recommended: **"Desert Storm"**, a desert compound, oasis and refinery map. It matches the reference frames directly.
3. **Build ONE matchup to reference quality:** US/Coalition vs. Irregular/OPFOR (the GLA-style faction from *Terrorist Offensive*).
4. **Score it side by side** against the 8 reference frames (rubric in §6). Only then roll the pipeline out to the other factions and maps.

> [!IMPORTANT]
> **Source real assets; don't generate them.** The single biggest lever is licensed production content, not more agent-generated meshes. Examples: Quixel Megascans (free with UE via Fab), the UE Game Animation Sample (free), MetaHuman (free), and Fab military packs (paid). Agents then integrate, kitbash, retexture and wire it. See the decisions in §7.

---

## 4. Phased roadmap

```mermaid
flowchart LR
  P0["P0 Reset & Style Bible"] --> P1["P1 Look: Light, Terrain, Decals"]
  P1 --> P2["P2 Units: Animated Squads & Vehicles"]
  P2 --> P3["P3 Combat Feel: Cover, Suppression, Ballistics, VFX"]
  P3 --> P4["P4 Audio"]
  P1 --> P5["P5 HUD, Minimap, Menu"]
  P4 --> GATE{"Vertical Slice Gate"}
  P5 --> GATE
  GATE --> P6["P6 Scale Out: Factions & Maps"]
  P6 --> P7["P7 Perf, Polish, Ship"]
```

### P0: Reset, style bible, code triage
- **Style bible** (`Docs/STYLE_BIBLE.md`): per-biome palette hex values, light angle and intensity, fog settings, an exposure lock, decal density targets, unit-to-building scale, and the icon language. Every reference frame is annotated.
- **Kill dev clutter in player builds.** Move the Test Lab panel and debug button rows behind `-WW3Dev`.
- **Break up the monoliths.** Split `WW3GameMode` (map spawn, AI, economy), `WW3Entity` (visuals, combat, movement) and `WW3HUD` (minimap, unit card, command grid, overlays) into focused files. Behaviour stays identical, verified by the existing W4/W5/W6 and Stress500 gates.
- **Asset audit.** Tag every current mesh `KEEP / RETEXTURE / REPLACE`. The blocky AI-generated statues and buildings are `REPLACE`.

### P1: The Look (lighting, terrain, ground detail)
- **Lighting and post:** one directional sun at a 35–45° elevation, Sky Atmosphere plus Exponential Height Fog (warm dust haze), **manual exposure lock** (no auto-exposure pumping), per-biome LUT colour grade (desaturated, warm highlights, cool shadows), mild vignette, sharpen, no bloom blowout. Lumen stays on and VSM shadows stay crisp.
- **Real Landscape per map,** with heightmaps from our existing AWS DEM data, resampled to the playable size (around 512 m–1 km, like CoH).
- **Landscape auto-material:** sand-ripple, packed-dirt, rock, gravel, asphalt and rubble layers using Megascans surfaces. Slope and height auto-blend, macro variation, and a detail normal for close zoom.
- **Runtime Virtual Texture (RVT) ground layer.** Craters, scorch, tire and track ruts, and oil stains are written into the terrain so they blend perfectly and stay cheap.
- **PCG scatter graphs:** scrub, dry grass, pebbles, palms in clusters, debris, planks and barrels. Density follows biome rules and avoids roads and buildings.
- **Persistent battle-scar system:** every impact stamps an RVT crater/scorch decal, and every moving vehicle stamps track or tire ruts. A pooled, capped ring buffer keeps it at zero GC cost.

### P2: Units (animated squads and vehicles)
- **Infantry:** modern soldiers on the UE5 Manny skeleton (Fab/Megascans gear, or MetaHuman-derived bodies). One base body with per-faction uniform, gear and headgear swaps.
- **Animation set:** idle, walk, run, crouch, prone, fire (rifle, MG, RPG/Javelin), reload, throw, crew-serve, repair, build, die, and pinned/cower.
- **Scale strategy for 1,000 units:** close range uses skeletal meshes with the Animation Budget Allocator. Mid and far range uses **vertex-animation textures** (`AnimToTexture` plugin) on instanced static meshes driven by Mass. This keeps the 1000-unit / <4 ms invariant.
- **Vehicles:** licensed modern kits (Abrams, Bradley, LAV/Stryker, T-72/T-55, BMP/BTR, technicals, Little Bird, Cobra, Black Hawk). Turret yaw and gun pitch bones, track UV scroll, wheel spin, suspension bob, rotor blur and exhaust.
- **Buildings and props:** a modular desert kit (compound walls, Hesco, sandbags, hedgehogs, wire, tents, Quonset huts, watchtowers, refinery silos and pipes). Destruction states: intact, damaged, ruined.

### P3: Combat feel (mechanics, physics, VFX)
- **Squads:** CoH-style squads (2–9 models) that move in loose, natural spacing, plus reinforcement and veterancy.
- **Cover system:** cover points baked from props and walls (green = heavy, yellow = light, red = exposed). Squads auto-snap to cover near their move target, with a ghost preview of the cover shields.
- **Suppression:** suppressed → `Pinned!` → retreat. MGs and explosions add suppression; prone reduces incoming fire.
- **Garrisons:** buildings hold N squads and fire from windows and rooftops, with a `Capacity x/y` card.
- **Vehicle model:** directional armour (front/side/rear), criticals (`Engine Damaged`, `Immobilized`, `Driver Killed`, `Main Gun Destroyed`), repair by engineers, smoke dischargers, HE/HEAT toggles, and Javelin top-attack mode.
- **Ballistics:** real projectile arcs per weapon class (tank AP/HEAT, ATGM wire- or fire-and-forget flight, mortar and howitzer arcs, rockets). Hit or deflect based on angle and armour.
- **VFX library (Niagara)**, every effect layered and surface-aware (sand, concrete, metal, water):
  - muzzle flash and tracers
  - bullet impacts with a dust puff
  - tank blast with a ground dust ring
  - ATGM motor plume and smoke trail
  - artillery impact sequence: flash → fireball → dust shockwave → debris → lingering column
  - vehicle explosion leaving a burning wreck
  - vehicle dust trails
  - smoke screens
  - fires
- **Feedback overlays:** cover shields, `+XP`, status text, repair wrench, sector lines, strike corridors.

### P4: Audio ("the sound of each bullet")
- **Weapon audio as MetaSounds:** each weapon gets layered **mechanical / close crack / mid body / distant tail**, crossfaded by distance, with randomized pitch and sample selection.
- **Environment:** the tail changes with the area (open desert, urban canyon, interior). Supersonic crack and whiz for rounds passing near the listener.
- **Explosions:** close thump plus debris rattle, and a distant rolling boom with a speed-of-sound delay for far blasts.
- **Vehicles:** engine RPM loops, track clank, turret servo, rotor wash (Doppler), and jet flyby.
- **Voice:** unit acknowledgements and combat barks per faction ("Contact front!", "We're pinned!", "Moving!"), plus a radio filter for off-map calls.
- **Mixing:** concurrency limits (for example a maximum of 24 gunshot voices), priority, submix compression and a battle-intensity ducking curve. Music adapts to combat intensity (we already have 236 music files).
- **Sources:** royalty-free libraries (for example the Sonniss GDC bundles and Fab audio packs), plus TTS-generated barks if an API key is provided.

### P5: HUD, minimap, menu
- **CoH-style bottom bar** (CommonUI/UMG, replacing the canvas-drawn clutter):
  - tilted circular minimap with territory sectors, pings and strike overlays (bottom left)
  - resource stack and population (bottom left)
  - commander call-in strip (top of the bar)
  - portrait, unit stats, kills and squad badges (centre)
  - 4×3 command/build grid with rich tooltips showing cost, hotkey and description (bottom right)
- **Top of screen:** only the score/VP bars, match timer and event notifications ("Infantry Attacked!", "Losing Territory!").
- **World-space icons:** squad role badges and health pips at fixed screen size, readable at any zoom.
- **Minimap:** rendered top-down capture of the real map with sector polygons, fog of war, unit blips and a camera frustum trapezoid.
- **Main menu:** a live 3D battlefield backdrop (slow cinematic camera over the slice map). Clean typography, Campaign / Skirmish / Multiplayer / Army / Options. Skirmish setup has a map preview, faction cards and commander selection.
- **Camera:** 40–50° tactical default, smooth zoom down to a low cinematic angle (as in ref 8), edge-pan, and optional rotate.

### P6: Scale out (only after the slice gate passes)
- Roll the pipeline out faction by faction (US, Russia, China, Iran, Irregular/OPFOR, Europe and others), each with unique silhouettes.
- **Curate maps: about 12–16 hand-built maps instead of 144 JSON variants.** Pick real conflict zones (Fallujah, Donbas, Taiwan Strait, Golan, Baltic, Persian Gulf refinery, and others) plus a few fun maps. Quality over count.

### P7: Performance and ship
- Keep the existing gates: W4/W5/W6, **1000-unit soak < 4 ms sim**, plus a new **render budget gate (60 fps at 1080p on the target GPU in a 300-unit battle)**, 0 critical warnings, and a Shipping package with a live boot check.

---

## 5. How the work runs (lanes and models)

| Lane | Owns | Model |
|---|---|---|
| **Look** | Landscape materials, PCG graphs, RVT decals, lighting and post | Neon High (tech-art logic) |
| **Units** | Asset integration, retargeting, VAT bakes, faction kits | Flash (mechanical), Neon High for the VAT/Mass bridge |
| **Combat** | Squads, cover, suppression, ballistics, criticals | Neon High |
| **VFX/Audio** | Niagara library, MetaSounds, mix | Flash for asset wiring, Neon High for the systems |
| **UI** | CommonUI HUD, minimap, menu | Neon High |
| **Content queue** | All `.uasset`/`.umap` edits, run one at a time through headless Editor | Flash |

Same workspace rules as before: code worktrees never touch `Content/`, the Editor and UBT run strictly one at a time, and there's no Live Coding.

---

## 6. "Done" = side-by-side scoring, not self-praise

Every gate produces matched screenshots (same camera angle and zoom as each reference frame). Each is scored 0–10 on the 10 rules in §1, by an independent reviewer subagent that has **not** seen the build notes.

| Gate | Pass bar |
|---|---|
| Vertical Slice | Average **≥ 7/10** on all 10 rules, no rule below 5, all perf gates green |
| Scale-out per faction/map | Same bar, measured on that faction's or map's screenshots |
| Ship | Average **≥ 8/10**, plus a 30-minute AI-vs-AI soak with no crashes |

> [!CAUTION]
> Earlier cycle reports called screenshots "stunning" when they weren't. From now on, **every visual claim needs a side-by-side image next to its reference frame**, and the scoring is done by a separate reviewer.

---

## 7. Decisions (locked 2026-12-26)

| # | Decision | Consequence |
|---|---|---|
| 1 | **\$0 asset budget** | Free and CC0 only (table below). Hard-surface gear and props are modelled in Blender; organic and photo surfaces come from CC0 scans. |
| 2 | **Cut maps** | 144 JSON variants are retired from the menu. Build 1 slice map, then about 12–16 hand-built maps. |
| 3 | **Pop cap 150–200** | Full skeletal animation everywhere (Animation Budget Allocator plus URO). The VAT pipeline is dropped. The Stress500 gate is replaced by a **400-model full-fidelity battle gate**. |
| 4 | **Gemini API key: yes** | Unit voice barks (TTS), frame analysis of the reference videos, texture and icon generation. |
| 5 | **Slice = US/Coalition vs. Irregular/OPFOR, desert** | Map `L_DesertStorm`: compound, oasis, refinery edge, wadi. |

### \$0 sourcing map (verified reachable from this PC)
| Need | Free source |
|---|---|
| Soldier bodies and animation | UE 5.8 **Mannequin** set already on disk (rifle walk, jog, fire, reload, aim offset, hit reacts, 6 deaths). **MetaHuman, MetaHumanCrowd and Mutable** plugins are in the engine. Crouch, prone and crew poses get authored or sourced as CC0. |
| Terrain and surface scans | **Poly Haven** and **ambientCG** (CC0, API reachable): sand, dirt, gravel, rock, asphalt, concrete, rust, HDRIs |
| Scatter, vegetation, rocks | Poly Haven CC0 models, the **ProceduralVegetationEditor** and **PCG/PCGBiome** plugins (in engine) |
| Vehicles and buildings | Kitbashed in Blender from real dimensions, textured with CC0 scans. Existing `KEEP`-tagged HD meshes are reused. |
| VFX | Niagara plus flipbooks baked in-house. Smoke and fire sims run in Blender (Mantaflow) and are rendered to flipbooks. |
| SFX | CC0 libraries and the Sonniss GDC bundle (royalty-free), layered in MetaSounds |
| Voices | Gemini TTS barks with a radio filter |

## 7b. Original decision questions

1. **Asset budget.** Can we buy Fab military packs (modern soldiers, vehicles, desert buildings, VFX and SFX packs)? Rough guide: \$300–\$1,500 total gets a strong starting kit. With \$0 we're limited to free Megascans, free Epic samples and free SFX bundles, which still beat today's assets but leave gaps for modern vehicles.
2. **Map count.** Agree to cut from 144 JSON variants to about 12–16 hand-built maps, starting with one Vertical Slice map?
3. **Unit cap.** Keep the 1000-unit target (needs the VAT pipeline), or move to CoH-like ~150–200 population, which allows full skeletal animation everywhere and higher fidelity?
4. **Gemini API key** (optional), for TTS unit voice barks and video/screenshot analysis. Without it we use licensed voice packs.
5. **Slice matchup.** US/Coalition vs. Irregular/OPFOR in a desert (closest to the references), or another pairing?
