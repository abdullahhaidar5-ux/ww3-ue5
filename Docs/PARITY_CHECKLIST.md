# WW3 UE5 vs. Live Web Spec — Gameplay Parity Checklist

- **Target spec source:** `abdullahhaidar5-ux/ww3` (`main` @ `ac5c08d`, 2026-12-25) extracted into `Content/Data/Spec/*.json`
- **UE5 audit baseline:** `C:\WW3_Build\Source\**`, `Config/DefaultGame.ini`, and `Content/Data/ww3_spec_manifest.json` (generated `2026-11-30`)
- **Status values:** `match` · `differs` · `missing`
- **Master plan phases:** `P1` Economy & Power · `P2` Tech/Rank/Momentum · `P3` Rosters & Buildings · `P4` Combat Model · `P5` AI Styles · `P6` Test Range · `P7` HUD/Settings/Tutorial · `P8` Maps · `P9` Save/Continue/Replays · `P10` Multiplayer

---

## 1. Economy (12 rows)

| Mechanic | Target (spec value + source file) | UE5 current (value + file:line) | Status | Phase |
|---|---|---|---|---|
| Battle starting funds | `$1,200` (`economy.json`, `src/01i-econdata.js:7`, `src/03-sim.js:81`; classic non-territorial `$3,000`) | `$3,200` Battle / `$4,500` Tutorial (`Source/WW3/WW3GameMode.cpp:1515`); manifest `start_funds: 3000` (`ww3_spec_manifest.json`) | differs | P1 |
| Starting FOB / base buildings | `hq`, `gen`, `barracks`, `factory` (`economy.json`, `src/01i-econdata.js:8-13`, `src/03m-towncap.js:152`) | `SpawnStartingBase` spawns HQ + starter units (`Source/WW3/WW3GameMode.cpp:1620,3983`) | differs | P1 |
| Base HQ passive income | `+$120 / 10s` (`$12/s`) (`economy.json`, `src/01i-econdata.js:28`, `src/03m-towncap.js:432`) | `+$6/s` (`$60 / 10s`) (`Source/WW3/WW3GameMode.cpp:4960`) | differs | P1 |
| Supply Truck (`harv`) harvesting | Classic haul `160` base per `3s` (or bloc carrier `load*0.5`: 100–250), `-40%` if cut (`economy.json`, `src/03-sim.js:1070-1073`; disabled in live `ECON_TERR` Battle `01i-econdata.js:6`; P1 restores truck hauling) | Supply Truck earns `$0`; acts as mobile repair/ammo aura (`Source/WW3/WW3GameMode.cpp:4988-5013`), `SupplyTruckLoad = 150.f` unused (`WW3GameMode.h:234`) | differs | P1 |
| Oil Derrick income & capture | `$14 / 2s` (`$70 / 10s` base × `mods.oil`), `6s` cap, `1500 HP`, `-40%` if cut (`economy.json`, `src/03-sim.js:2205,2451,2461`) | `+$14/s` (`$140 / 10s`, 2× target) (`Source/WW3RTSCore/Private/WW3TerritorySubsystem.cpp:700`) | differs | P1 |
| Crossroads Outpost income & capture | `+$60 / 10s`, `8s` capture (`economy.json`, `src/01i-econdata.js:30-38`) | Tier 1 Outpost pays `+$16/s` (`$160 / 10s`), `~7.1s` capture (`Source/WW3RTSCore/Public/WW3TownEconomySubsystem.h:14,24`) | differs | P1 |
| Town / Urban Sector income & tiers | T1 `$150/10s` (`15s` cap), T2 Logistics `$260/10s` / Firebase `$200/10s` (`$300`, `15s`), T3 `$360/10s` (`$600`, `25s`) (`economy.json`, `src/01i-econdata.js:39-47,146-181`) | T1 `$16/s` (`$160/10s`), T2 `$30/s` (`$900`, `18s`), T3 `$48/s` (`$1600`, `26s`) — town-tier tax model (`Source/WW3RTSCore/Public/WW3TownEconomySubsystem.h:14-28`) | differs | P1 |
| Industrial Hub / Landmark / Village nodes | Hub `$240/10s`, Landmark `$100/10s` (+15% GXP, +10% sight), Village `$50/10s`, Hamlet `$35/10s` (`economy.json`, `src/01i-econdata.js:48-87`) | Authored sectors map to single town-tier tax pool (`Source/WW3/WW3GameMode.cpp:4965-4979`) | missing | P1 |
| Arms Export / Revenue Center (`econ`) | `$2,000`, `1100 HP`, `$3.5/s` (`$210/min`) with diminishing `ECON_RATE = [1, 0.75, 0.55, 0.4]` (`economy.json`, `src/01-data.js:129,158`, `src/03-sim.js:2469`) | Flat `EconIncomePerSec = 6.f` (`$360/min`), no diminishing curve (`Source/WW3/WW3GameMode.h:236`, `WW3GameMode.cpp:5015-5018`) | differs | P1 |
| Map tactical buildings (`TB`: Quarry/Mine/Hospital) | Quarry `$70/10s`, Mine `$90/10s`, Field Hospital `1.5%/s` inf heal + Vet 1 inf (`economy.json`, `src/03-sim.js:198,2216-2220`) | Only `OilDerrick` and `PowerPlant` in capturable economy (`Source/WW3RTSCore/Private/WW3TerritorySubsystem.cpp:627-704`) | missing | P1 |
| Territorial upkeep tax tiers | `softPopCap: 100`; `0/5/10/14/18%` upkeep at pop `0/26/51/76/100` (`economy.json`, `src/01i-econdata.js:120-145`) | Not implemented in UE5 town economy (`Source/WW3RTSCore/Public/WW3TownEconomySubsystem.h`) | missing | P1 |
| Supply line road cuts (craters, bridges, checkpoints) | Roads extend `1500` reach (`120` wide); craters/blown bridges/enemy checkpoints cut supply (`-40%` haul/oil, `-50%` depot ammo) (`rules.json`, `src/03c-logistics.js:2-72`) | 3-lane road graph + supply circles exist, no crater/bridge/checkpoint dynamic road cutting (`Source/WW3RTSCore/Private/WW3TerritorySubsystem.cpp:89-165`) | differs | P1 |

---

## 2. Power (8 rows)

| Mechanic | Target (spec value + source file) | UE5 current (value + file:line) | Status | Phase |
|---|---|---|---|---|
| Starting power | `0 / 40` (HQ `+10` + starting Gen `+30`, `economy.json`, `src/01i-econdata.js:8-13`, `src/01-data.js:165`) | Starts with HQ `+10` only unless FOB spawns Gen (`Source/WW3/WW3GameMode.cpp:5086-5087`) | differs | P1 |
| Command HQ power make | `+10` (`economy.json`, `src/01-data.js:165`) | `PowerMakeHQ = 10` (`Source/WW3/WW3GameMode.h:237`, `WW3GameMode.cpp:5086`) | match | P1 |
| Power Generator / Mobile Power Plant (`gen`) | `+30` power, `$500`, `700 HP`, `8s` (`buildings.json`, `src/01-data.js:113,165`) | `PowerMakeGen = 30`, `$500`, `700 HP` (`Source/WW3/WW3GameMode.h:237`, `ww3_spec_manifest.json`) | match | P1 |
| Captured map Power Plant (`plant`) | `+20` power (`economy.json`, `src/01-data.js:165`, `src/03-sim.js:2495`) | `OutBonusPower += 25` (`Source/WW3RTSCore/Private/WW3TerritorySubsystem.cpp:703`) | differs | P1 |
| Airfield power use | `10` power (`buildings.json`, `src/01-data.js:165`) | `power_delta: -10` (`ww3_spec_manifest.json`, `Source/WW3/WW3GameMode.cpp:5089`) | match | P1 |
| SAM & Coastal Battery power use | `8` power each (`buildings.json`, `src/01-data.js:165`) | `power_delta: -8` each (`ww3_spec_manifest.json`, `Source/WW3/WW3GameMode.cpp:5089`) | match | P1 |
| Strike Center / Superweapon (`uplink`) power use | `20` power (`buildings.json`, `src/01-data.js:165`) | `power_delta: -20` (`ww3_spec_manifest.json`, `Source/WW3/WW3GameMode.cpp:5089`) | match | P1 |
| Low-power offline behavior | Disables `sam`, `coast`, `uplink`, `radio`, `airfield` + radar; production speed unchanged (`economy.json`, `src/03-sim.js:2486-2501`) | Disables `radar`, `sam`, `uplink`, `airfield`, `coast` + negative `PowerDelta` (`Source/WW3/WW3GameMode.cpp:5092-5105`) | match | P1 |

---

## 3. Buildings (15 rows)

| Mechanic | Target (spec value + source file) | UE5 current (value + file:line) | Status | Phase |
|---|---|---|---|---|
| Command HQ (`hq`) | `$2,000`, `3000 HP`, `30s`, footprint `103m` (`90*1.15`) (`buildings.json`, `src/01-data.js:111,145`) | `$2,000`, `3000 HP`, `30s` (`ww3_spec_manifest.json`) | match | P3 |
| Barracks (`barracks`) | `$500`, `900 HP`, `8s`, no req (`buildings.json`, `src/01-data.js:112`) | `$500`, `900 HP`, `8s`, no req (`ww3_spec_manifest.json`) | match | P3 |
| War Factory (`factory`) | `$1,200`, `1400 HP`, `12s`, req `barracks` (`buildings.json`, `src/01-data.js:114`) | `$1,200`, `1400 HP`, `12s`, req `barracks` (`ww3_spec_manifest.json`) | match | P3 |
| Airfield (`airfield`) | `$1,500`, `1500 HP`, `15s`, req `factory`, `10` power; banned for `noAir` (`RS`, `DW`, `RV`, `OB`) (`buildings.json`, `src/01-data.js:115,703`) | `$1,500`, `1500 HP`, `15s`, req `factory`, `-10` power; present in `RS` manifest despite `noAir` (`ww3_spec_manifest.json`) | differs | P3 |
| Shipyard (`shipyard`) | `$1,200`, `1400 HP`, `12s`, req `barracks`, `shore: true` (`buildings.json`, `src/01-data.js:116`) | `$1,200`, `1400 HP`, `12s`, `shore_only: true` (`ww3_spec_manifest.json`) | match | P3 |
| Supply Depot (`depot`) | `$600`, `1000 HP`, `8s`, no req, forward drop-off + `320` ammo radius (`buildings.json`, `src/01-data.js:124`) | `$600`, `1000 HP`, `8s` (`ww3_spec_manifest.json`) | match | P3 |
| Bunker (`bunker`) | `$400`, `1100 HP`, `8s`, req `barracks`, holds `5` inf (+20% range; occupants die if destroyed) (`buildings.json`, `src/01-data.js:131`, `src/03-sim.js:835`) | Missing from `ww3_spec_manifest.json` (`bunker` not in any faction's building list) | missing | P3 |
| Defense Gun (`turret`) | `$600` (`$350` Battle for `SHIA5`), `750 HP` (`1050` RS), `6s`, req `barracks`, rng `290`, dmg `30` (`buildings.json`, `src/01-data.js:117,940,982`) | `$600`, `750 HP` (`1050` RS), no `0.6x` Battle Shia discount (`ww3_spec_manifest.json`) | differs | P3 |
| SAM / Patriot Battery (`sam`) | `$700`, `650 HP`, `7s`, req `barracks`, `8` power, rng `400`, dmg `80` (`buildings.json`, `src/01-data.js:118,944`) | `$700`, `650 HP`, `7s`, `-8` power (`ww3_spec_manifest.json`) | match | P3 |
| Coastal Missile Battery (`coast`) | `$1,000` (`$600` Battle `SHIA5`), `800 HP`, `12s`, `shore`, `8` power, rng `580`, dmg `175`, `navalOnly` (`buildings.json`, `src/01-data.js:119,945`) | Listed in `ww3_spec_manifest.json` (`$1,000`, `800 HP`), partial placement/gameplay integration in C++ | differs | P3 |
| Strike Center / Tomahawk Launch Center (`uplink`) | Encyclopedia `$2,500` / req `factory` / `20s`; **Battle `$5,000` / req `airfield` (or `factory` if `noAir`) / `40s` / `360s` charge**, `1800 HP`, `20` power (`buildings.json`, `src/01-data.js:122,153,984`) | Manifest hardcodes `$2,500`, req `factory`, `20s`, `charge_sec: 150–190` (`ww3_spec_manifest.json`, `Source/WW3/WW3GameMode.cpp:372`) | differs | P3 |
| Tunnel Network (`tunnel`) | `$600` (`$350` Battle `SHIA5`), `900 HP`, req `barracks`, only `IR/RS/DW/KP/OB`; `RV` gets Hidden Firing Post (`$350`/`$200`, `600 HP`) (`buildings.json`, `src/01-data.js:120,643-644,983`) | Present in ALL factions in `ww3_spec_manifest.json` (not faction-gated); no `RV` Hidden Firing Post | differs | P3 |
| Mountain Fortress (`fort`) | `$2,600` (`$1,550` Battle `SHIA5`), `5000 HP`, req `factory`, only `IR/RS/DW/KP`; damaged ONLY by Bunker Buster (`buildings.json`, `src/01-data.js:130,690`, `src/03-sim.js:824`) | Present in ALL factions in `ww3_spec_manifest.json`; no Bunker-Buster-only immunity rule in UE5 | differs | P3 |
| Arms Export Office (`econ`) | `$2,000`, `1100 HP`, `25s`, req `factory`, nation-named (`buildings.json`, `src/01-data.js:129,155`) | In `ww3_spec_manifest.json` (`$2,000`, `1100 HP`), buildable state & diminishing income partial (`Source/WW3/WW3GameMode.cpp:5015`) | differs | P1 |
| Building scale factor (`BSC`) | `BSC = 1.15` applied to all non-garrison footprints (`buildings.json`, `src/01-data.js:145`) | Custom UE5 `EstimateSpawnRadius` (`560/500/220 UU`) (`Source/WW3/WW3GameMode.cpp:4012-4020`) | differs | P3 |

---

## 4. Representative Units — US (10 rows)

| Mechanic | Target (spec value + source file) | UE5 current (value + file:line) | Status | Phase |
|---|---|---|---|---|
| US Roster count & per-building counts | `33` units (HQ 2, Barracks 7, Factory 12, Airfield 4, Shipyard 8) (`units.json`, `src/01-data.js:700`) | `44` unfiltered entries in `ww3_spec_manifest.json` (missing `apc`, `overlord`, `ac130`, `uav`, `carrier`, `ammot`, `cleric`; erroneously includes Iran's `bmt`) | differs | P3 |
| US `inf` — Marine Squad | `$150`, `4s`, `130 HP`, spd `48`, dmg `12`, rof `0.8`, rng `150` (`units.json`, `src/01-data.js:81,199,977`, `src/03k-factionmech.js:6`) | `$150`, `4.2s`, `130 HP`, spd `48`, dmg `11.88`, rof `0.8`, rng `150` (`ww3_spec_manifest.json`) | match | P3 |
| US `at` — Javelin Team | `$300`, `6s`, `119 HP`, spd `44`, dmg `49`, rof `2.0`, rng `190` (`units.json`, `src/01-data.js:82,199`) | `$300`, `6.3s`, `119 HP`, spd `44`, dmg `48.6`, rof `2.0`, rng `190` (`ww3_spec_manifest.json`) | match | P3 |
| US `apc` — M1126 Stryker ICV | `$625`, `8s`, `454 HP`, spd `117`, dmg `14`, rof `0.35`, rng `195`, cap `4` + firing ports (`units.json`, `src/01-data.js:87,970`) | Missing (`apc` absent from `ww3_spec_manifest.json`) | missing | P3 |
| US `tank` — M1 Abrams | `$825`, `11s`, `648 HP`, spd `95` (`86*1.1`), dmg `59`, rof `1.6`, rng `200` (`units.json`, `src/01-data.js:88,199,980`) | Named `"M1A2 Abrams (Laser PD)"`, `$850`, `648 HP`, spd `63.8` (-33% slower!), dmg `62.64` (`ww3_spec_manifest.json`) | differs | P3 |
| US `arty` — M109 Paladin | `$900`, `13s`, `302 HP`, spd `81`, dmg `78`, rof `4.0`, rng `420`, splash `55` (`units.json`, `src/01-data.js:89,199`) | `$900`, `12.6s`, `302 HP`, spd `44` (-46% slower!), dmg `77.76`, rng `420` (`ww3_spec_manifest.json`) | differs | P3 |
| US `heli` — AH-64 Apache | `$1,325`, `15s`, `511 HP`, spd `95`, dmg `62`, rof `1.25`, rng `235` (`units.json`, `src/01-data.js:92,199,932`) | `$1,325`, `14.7s`, `511 HP`, spd `95`, dmg `62.1`, rng `235` (`ww3_spec_manifest.json`) | match | P3 |
| US `jet` — F-35A Lightning | `$1,650`, `17s`, `397 HP`, spd `240`, dmg `311`, rof `0.55`, rng `250`, ammo `2` (`units.json`, `src/01-data.js:93,199,932`) | `$1,650`, `16.8s`, `397 HP`, spd `240`, dmg `310.5`, rng `250` (`ww3_spec_manifest.json`) | match | P3 |
| US `ship` — Arleigh Burke Destroyer | `$2,250`, `23s`, `1512 HP`, spd `48`, dmg `121`, rof `3.5`, rng `620`, splash `72` (`units.json`, `src/01-data.js:107,199`) | `$2,250`, `1512 HP`, dmg `97.2` (vs `121`), rng `540` (vs `620`), splash `62` (`ww3_spec_manifest.json`) | differs | P3 |
| US `overlord` — M1A3 Dreadnought | `$3,475`, `36s`, `2592 HP`, spd `37`, dmg `157`, rof `1.45`, rng `255`, 3 roof add-ons (`units.json`, `src/01g-top10data.js:10-15,49`) | Missing (`overlord`, `ac130`, `c17`, `dcarrier` absent from `ww3_spec_manifest.json`) | missing | P3 |

---

## 5. Representative Units — Shia Factions (`IR` / `RS`) & `RU` (16 rows)

| Mechanic | Target (spec value + source file) | UE5 current (value + file:line) | Status | Phase |
|---|---|---|---|---|
| IR `inf` — Basij Militia | `$150`, `4s`, `110 HP`, spd `48`, dmg `11`, rng `150` (`units.json`, `src/01-data.js:217`) | `$150`, `4s`, `110 HP`, spd `48`, dmg `11`, rng `150` (`ww3_spec_manifest.json`) | match | P3 |
| IR `tank` — Karrar Tank | `$750`, `10s`, `580 HP`, spd `86`, dmg `55`, rng `200` (`units.json`, `src/01-data.js:217`) | Named `"Karrar MBT (ERA)"`, `$700`, `650 HP`, spd `58`, dmg `61` (`ww3_spec_manifest.json`) | differs | P3 |
| IR `arty` — Fateh-110 Launcher | `$900`, `12s`, `280 HP`, spd `74`, dmg `83` (`72*1.15`), rng `526` (`470*1.12`) (`units.json`, `src/01-data.js:217,933`) | `$900`, `280 HP`, spd `40`, dmg `93.15` (wrong), rng `526.4` (`ww3_spec_manifest.json`) | differs | P3 |
| IR `drone` — Shahed-136 | `$250`, `3s` (`2.75`), `80 HP`, spd `138` (`137.5`), dmg `240`, splash `65` (`units.json`, `src/01-data.js:90,217,933`) | `$250`, `2.75s`, `80 HP`, spd `137.5`, dmg `240`, splash `65` (`ww3_spec_manifest.json`) | match | P3 |
| IR `bmt` — Zolfaghar Missile Launcher | `$1,800`, `24s`, `260 HP`, spd `74`, dmg `760`, rof `32`, rng `900`, splash `105` (IR-only) (`units.json`, `src/01f-irbm.js:6-9`) | `$1,800`, `260 HP`, spd `40` (vs `74`), dmg `760`, rng `900`; erroneously cloned into US/RU/RS (`ww3_spec_manifest.json`) | differs | P3 |
| IR `dcarrier` — Shahed-Carrier 8x8 | `$2,750`, `28s`, `1350 HP`, spd `46`, dmg `240`, rng `620`, launches drone swarms (`units.json`, `src/01g-top10data.js:22-27,62`) | Missing (`ww3_spec_manifest.json`) | missing | P3 |
| IR `cleric` — Mojtaba Khamenei | `$1,425`, `24s`, `340 HP`, spd `42`, limit `1` permanent, Sermon Last Stand [E] (`units.json`, `src/01-data.js:41,64`, `src/03i-leaders.js:10-12`) | Named `"Ayatollah"`, `320 HP`, spd `40`; generic `Steadfast`/`Call to Arms` abilities (`ww3_spec_manifest.json`, `WW3MoraleSubsystem.cpp:70-81`) | differs | P3 |
| RS `at` — Kornet Ambush Team | `$375`, `6s`, `161 HP`, spd `44`, dmg `45`, rng `205`, `2x` damage for `5s` leaving tunnel (`units.json`, `src/01d-signatures.js:11,14`) | `$375`, `184 HP` (stale), no tunnel-exit `2x/5s` signature (`ww3_spec_manifest.json`) | differs | P3 |
| RS `tank` — Armed Technical & `noAir`/`noShip` | `$425`, `6s`, `300 HP`, spd `112`, dmg `18`, rof `0.35`, `aa:1`; `RS` has `23` units (no heli/jet/ship) (`units.json`, `src/01-data.js:174,249`) | `348 HP`, spd `88`; RS manifest erroneously includes `heli`, `jet`, `ship`, `airfield` (`ww3_spec_manifest.json`) | differs | P3 |
| RS `cleric` — Sheikh Naim Qassem | `$1,825`, `24s`, `340 HP`, Steadfast Line [E] (`units.json`, `src/01-data.js:41`, `src/03i-leaders.js:13-15`) | Named `"Ayatollah"`, `320 HP` (`ww3_spec_manifest.json`) | differs | P3 |
| RU `inf` — Motor Rifle Squad | `$125`, `4s`, `120 HP`, spd `48`, dmg `11`, rof `0.8`, rng `150` (`units.json`, `src/01-data.js:81,214`) | `$125`, `4s`, `120 HP`, spd `48`, dmg `11`, rng `150` (`ww3_spec_manifest.json`) | match | P3 |
| RU `tank` — T-90M | `$725`, `10s`, `870 HP` (`600*1.45`), spd `86`, dmg `55`, rng `200`, Mass Armor `-10%` dmg w/ 2+ tanks (`units.json`, `src/01-data.js:213-214`, `src/01d-signatures.js:16`) | `$725`, `870 HP`, spd `58` (-33% slower!), no Mass Armor passive (`ww3_spec_manifest.json`) | differs | P3 |
| RU `arty` — TOS-1A | `$1,125`, `12s`, `528 HP`, spd `74`, dmg `76`, rof `2.975`, rng `322`, splash `123.5` (`units.json`, `src/01-data.js:214,933,980`) | Named `"TOS-1A Solntsepek"`, `$1,125`, `528 HP`, spd `40`, dmg `86.25`, rng `289.8`, splash `158.6` (`ww3_spec_manifest.json`) | differs | P3 |
| RU `heli` — Ka-52 & `jet` — Su-34 | Ka-52 `$1,175`, `624 HP`, spd `95`, rng `235`; Su-34 `$1,450`, `464 HP`, spd `240`, rng `250` (`units.json`, `src/01-data.js:214`) | Ka-52 `$1,175`, `624 HP`, spd `95`; Su-34 `$1,450`, `464 HP`, spd `240` (`ww3_spec_manifest.json`) | match | P3 |
| RU `ship` — Admiral Gorshkov Frigate | `$1,975`, `22s`, `2030 HP`, spd `48`, dmg `112`, rng `620`, splash `72` (`units.json`, `src/01-data.js:107,214`) | `$1,975`, `2030 HP`, dmg `90` (vs `112`), rng `540` (vs `620`) (`ww3_spec_manifest.json`) | differs | P3 |
| RU `overlord` — T-14 Armata Command & `cleric` | T-14 Armata Command `$3,075`, `3480 HP`; Gen. Valery Gerasimov `$1,350`, `340 HP` (`units.json`, `src/01g-top10data.js:50`, `src/03i-leaders.js:45`) | Both `overlord` and `cleric` missing for RU (`ww3_spec_manifest.json`) | missing | P3 |

---

## 6. Tech, General Rank, Powers, Momentum & Refits (11 rows)

| Mechanic | Target (spec value + source file) | UE5 current (value + file:line) | Status | Phase |
|---|---|---|---|---|
| Doctrine & Tech T2 Fork | Choose `Heavy Ground` (`$1,200`, 2nd `$1,400`, +10% tank/APC HP) or `Air/Drones/Fire` (`$1,200`, 2nd `$1,400`, +10% arty/air/drone rng) (`powers.json`, `src/01h-asymdata.js:67-70`) | Sequential Tech Tier 2 (`$1,100`) gated by WarFactory OR ≥1 T2 Town (`Source/WW3RTSCore/Public/WW3TechAndPerkSubsystem.h:41,53`) | differs | P2 |
| Tech Tier 3 — Total War | `$2,400`, requires ≥1 T2 fork; auto-equips T1 inf (+15% dmg, -15% taken); unlocks Battle Plans (45s CD) & Strategic Posture (`powers.json`, `src/01h-asymdata.js:65,71-80`) | Sequential Tech Tier 3 (`$2,000`) gated by Airfield OR ≥1 T3 Town; no Battle Plans fork (`Source/WW3RTSCore/Public/WW3TechAndPerkSubsystem.h:42,53`) | differs | P2 |
| Doctrine 3-Rank BP Track | `5` blocs (`RES/WST/EUR/IND/MEC`), BP costs `[100, 220, 380]`, earned on kill (`bld=18, tank=14, air=12, other=5`) (`powers.json`, `src/01h-asymdata.js:83-112`, `src/03o-asym.js:578`) | `T.BattlePoints` trickles passively `+0.85/s` (`Source/WW3/WW3GameMode.cpp:5037`); 4 blocs (0..3) in `WW3TechAndPerkSubsystem.h:21` | differs | P2 |
| General Rank XP thresholds | 9 ranks: `[0, 2500, 7000, 14000, 24000, 38000, 56000, 80000, 110000]` (`powers.json`, `src/01-data.js:882`, `src/03-sim.js:845`) | 6 ranks: `{ 0, 350, 900, 1750, 2900, 4500 }` (`Source/WW3RTSCore/Private/WW3TechAndPerkSubsystem.cpp:13`) | differs | P2 |
| 9 General's Powers & Levels 1–3 | `bounty`, `recon`, `para`, `barrage`, `repair`, `bb`, `nat`, `mil`, `smug`; point cost `1/2/3`, lv2 `cost+1`, lv3 `cost+2`; `180s` opening lull (`powers.json`, `src/01-data.js:694,825,886-898`) | 12 Commander Perks bought with GeneralPoints (`WW3TechAndPerkSubsystem.cpp:42`) + hardcoded C/B/Y/N/J/E power cooldowns (`WW3GameMode.cpp:5044-5050`) | differs | P2 |
| Momentum Surge meter | Max `100`; fills on kills (`min(12, max(2, val/140))`, bld `14`, leader cast `8`); at `100` triggers `20s` Surge (`+12%` dmg, `0.89x` ROF) (`powers.json`, `src/03l-factionflavor.js:6,127-133,192,338`) | Not implemented (`Momentum` absent from `Source/WW3/`) | missing | P2 |
| Bloc Upgrades (Asym + HQ) | 5 blocs × 4 Asym Bloc Upgrades (T2 `$900` / T3 `$1,400`) + 4 blocs × 3 HQ Bloc Upgrades (`$1000/$1600/$2200`) (`powers.json`, `src/01h-asymdata.js:114-145`, `src/01-data.js:741-756`) | Parses per-faction manifest upgrades via string heuristics (`WW3TechAndPerkSubsystem.cpp:96`); no Asym Bloc Upgrades | differs | P2 |
| Nation Signature Kits & Abilities | All 22 nations have unique `whileAlive`, active `signature` (CD `25–95s`), `fairness`, and `lastStand` (`powers.json`, `src/01h-asymdata.js:186-346`) | Partial `BlocSignatureCooldown` stub (`WW3GameMode.cpp:5050`); individual 22-nation signatures missing | missing | P2 |
| Field Refits (`$120` inf / `$250` MBT) & Faction Mods | Inf `$120` (Thermobaric, Jammer Rifle, AT Rockets); MBT `$250` (Blade, Mine Roller, Slat Cage) + 22-nation `FMODS` (`powers.json`, `src/01h-asymdata.js:147-164`, `src/03l-factionflavor.js:46-63`) | Partial/missing in UE5 unit commands | missing | P3 |
| Tactical Stances (Ambush / Shoot & Scoot / Armored Push) | 4 stances (`std`, `ambush` +22% opening, `scoot` smoke+reverse 65m, `push` -14% front dmg) (`powers.json`, `src/01h-asymdata.js:179-184`) | `EWW3TacticalStance::Ambush` exists (`WW3Entity.cpp:3072`), Shoot & Scoot / Armored Push partial | differs | P4 |
| Dozer combat engineer jobs | Clear rubble, fix vehicle crits (`3.5s`), lay mines (`$40`), checkpoints (`$250`), demo (`$200`), repair bridge (`$350`), pontoon (`$300`), revetments (`$320`) (`economy.json`, `src/03c-logistics.js:5`, `src/01h-asymdata.js:166-171`) | Placement and field repair (`24 HP/s`, `WW3GameMode.cpp:4996`) only; bridge/pontoon/mine/revetment jobs missing | differs | P3 |

---

## 7. Combat Modifiers & Tactics (14 rows)

| Mechanic | Target (spec value + source file) | UE5 current (value + file:line) | Status | Phase |
|---|---|---|---|---|
| Directional armor (heavy ground/naval) | Front `0.80×` (-20%), Side `1.20×` (+20%), Rear `1.60×` (+60%) (`rules.json`, `src/03-sim.js:811-812`) | **Two conflicting sets:** Mass `WW3CombatRules.h:25-27` (`0.78 / 1.35 / 2.10`) vs Actor `WW3CombatMechanics.h:103-105` (`1.00 / 1.28 / 1.62`) | differs | P4 |
| Cover damage reduction (standard) | Level 1 (woods/near-bld): `-35%` direct (`0.65×`), `-20%` HE (`0.80×`); Level 2: `0.60/0.50`; Level 3–4 (dug/rubble): `0.45/0.30` (`rules.json`, `src/03-sim.js:814`) | Light `0.75/0.90`, Heavy `0.50/0.75`, Dugout `0.42/0.65`, Garrison `0.35/0.65`, Exposed moving `1.25×` (`WW3CombatRules.h:34-42`, `WW3CombatMechanics.h:64-72`) | differs | P4 |
| Suppression thresholds & decay | Single pinned threshold `> 0.50`: `1.75×` ROF cooldown, `0.72×` dmg taken, decay `0.22/s` (`0.36/s` martyr banner) (`rules.json`, `src/03-sim.js:238,814,829,932`) | Two conflicting sets: `WW3CombatRules.h:45-51` (`0.40/0.75`, decay `0.14/s`, pinned CD `2.25×`) vs `WW3CombatMechanics.h:75-85` (`0.50/0.85`, decay `0.25/s`) | differs | P4 |
| Morale styles & rout thresholds | `zeal` (`rout: 0` never routs, cour `1.6`), `prof` (`rout: 0.15`, cour `1.25`), `home` (`rout: 0.20`/`0.08`, cour `1.0`), `fire` (`rout: 0.25`, cour `0.85`) (`rules.json`, `src/01-data.js:187-195`) | Thresholds match (`WW3MoraleSubsystem.cpp:29-43`), **BUG:** `ResolveDoctrine` checks `"pro"` instead of `"prof"` (`WW3MoraleSubsystem.cpp:24`), misclassifying US/RU/GB/FR/DE/JP/KR/CN/TR/PK as `HomeDefenders`! | differs | P4 |
| Zealous never routs + Martyrdom Banner | `rout === 0` fearless; fallen inf plants `8s` `130m` banner (`+10%` dmg, `-10%` taken, `0.91×` ROF, `0.36/s` supp decay) (`rules.json`, `src/03-sim.js:871-879`) | `ShouldUnitRout` returns `false` for Zealous; fervor `+7%/fallen` cap `+35%` (`WW3MoraleSubsystem.cpp:32,49-53`); no physical `8s` banner aura | differs | P4 |
| Veterancy ranks & bonuses | 3 ranks (`Veteran/Elite/Heroic`) at `[1, 2.5, 5] × max(300, cost)`; dmg `[1.0, 1.20, 1.35, 1.50]`, `+12%` courage/rank, full heal on rank-up, Heroic `+5 HP/s` (`rules.json`, `src/03-sim.js:226,229,844,935`) | Linear `1.0 + 0.12 * rank` (`+12%/+24%/+36%`) (`Source/WW3RTSCore/Public/WW3CombatRules.h:192`) | differs | P4 |
| Vehicle critical hits | `TRACKS OUT` (45%), `TURRET JAMMED` (30%, `1.6×` ROF), `ENGINE FIRE` (25%, `0.6×` spd, `1.2%/s` HP); front `5%`, side `17%`, rear `30%`; crew stun `8s`; dozer fix `3.5s` (`rules.json`, `src/03b-tactics.js:84-102`) | Different set (`EngineDamaged`, `Immobilized`, `MainGunDestroyed`, `DriverKilled`); chances `14% / 24% / 38%`; repair `4.0s` (`WW3CombatMechanics.h:26-33,107-115`) | differs | P4 |
| Crew bail-out, abandonment & re-crew | Bail out `<20%` HP (or `<30%` on morale break; Zealous never bails); friendly re-crew `3s` (25% HP), enemy capture `5s` (`rules.json`, `src/03b-tactics.js:105`, `src/03-sim.js:902-918`) | Not wired into `AWW3Entity` damage/morale flow (`Source/WW3/WW3Entity.cpp`) | missing | P4 |
| Elevation & moving-target modifiers | High ground (`>10` delta) `1.15×`, low `0.90×`; moving target (`<0.35s`) `0.85×` (`rules.json`, `src/03-sim.js:815-816`) | Moving in open penalized `+25%` dmg (`1.25×`, opposite sign!) (`WW3CombatMechanics.h:68`); no high-ground `1.15×` rule in `WW3CombatRules.h` | differs | P4 |
| Small-arms ricochet on tanks | `gun`/`snipe` deal `0` damage (ricochet VFX) vs non-technical heavy tanks (`rules.json`, `src/03-sim.js:823-824`) | `Matrix[Rifle][Heavy] = 0.08` chip dmg (`WW3CombatRules.h:167`) & `DeflectedDamageMult = 0.12` (`WW3CombatMechanics.h:101`) | differs | P4 |
| Splash friendly fire (Battle) | `FF_SPLASH = 0.5` on allied units in Battle explosions; bullets never hit allies (`rules.json`, `src/03-sim.js:846-851`) | Not verified/enabled in `WW3CombatRules.h` or `WW3Entity.cpp` splash damage | missing | P4 |
| Ammo caps & empty-ammo behavior | Class-based (`tank:22`, `arty:16/22`, `heli:18`, `at:12`, `aa:40/16`, `inf:55–240`); at `0`, vehicles stop firing, gun inf `0.55×` dmg & `1.5×` ROF; ammo cook-off >120 (`rules.json`, `src/03-sim.js:238,770,2285-2298`) | Flat category caps (`Inf=18, Veh=14, Air=10`) (`Source/WW3/WW3Entity.cpp:526-529`); no ammo cook-off | differs | P4 |
| Defensive smoke charges (`K`) | `SMK_MAX = 2`, `SMK_CD = 16s`, `SMK_DUR = 14s`, radius `95` (`125` lander), blocks direct fire (`rules.json`, `src/03-sim.js:244-248`) | `TryPopSmoke`: `SmokeCooldown = 22.f`, duration `14s`, radius `760 UU` (`Source/WW3/WW3Entity.cpp:3994-4002`) | differs | P4 |
| Retreat (`R`) & combat text popups | Retreat `+15%` spd, `-30%` dmg taken; floating popups `SIDE HIT`, `REAR HIT`, `ROUTED`, `CREW BAILED OUT`, `TRACKS OUT`, `TURRET JAMMED` (`rules.json`, `src/03-sim.js:236,466,830,905,909`) | `OrderRetreat()` present (`WW3Entity.cpp:4438`); `PushCombatWorldText` / `PushFloatingCombatText` present (`WW3CombatMechanics.h:236`), arc text uses `"FLANK"` not `"SIDE HIT"` (`WW3CombatRules.h:110`) | differs | P4 |

---

## 8. Unit Caps & Scale (4 rows)

| Mechanic | Target (spec value + source file) | UE5 current (value + file:line) | Status | Phase |
|---|---|---|---|---|
| Per-player unit scale cap | UE5 P0 target: **500 units/player** (1v1–4p), **300 units/player** (5–8p) (`rules.json`, Master Plan §5 P0; live JS removed global cap `POP_CAP=Infinity` in `src/03-sim.js:285`) | `DefaultPopCap = 200`, `MaxUnitsPerTeam = 200` (`Config/DefaultGame.ini:45`, `Source/WW3/WW3GameMode.cpp:302-303`) | differs | P3 |
| Per-unit pop weights | `harv/dozer=0`, `inf/drone=1`, `lightVeh/boat/uav=2`, `tank/arty/air/ship=3` (`rules.json`, `src/03-sim.js:286`) | CoH-style heavy weights (`inf=6, at=4, apc=10, arty=12, tank=14, jet=14, carrier=18`) capping armies at ~14–33 units (`Config/DefaultGame.ini:48-110`) | differs | P3 |
| Force Commander (`cleric`) permanent 1-per-match limit | Max `1`; death is permanent (`T.ldDead=1`); zealous mourning `40s` (`+15%` dmg, `-10%` taken) (`units.json`, `src/01-data.js:64`, `src/03-sim.js:302,835`) | `T.bCommanderLost` flag exists (`WW3GameMode.cpp:5022`), full 22-commander `cleric` roster & mourning missing | differs | P3 |
| Hero Squad (`champ`) limit & rank gate | Max `1`, General Rank `3` (`HERO_RANK`), `150s` rebuy wait, `90s` ability CD (`units.json`, `src/01-data.js:264`, `src/03c-heroes.js:5-30`) | Rank gate & 6 `HAB` abilities not wired to spec thresholds (`ww3_spec_manifest.json`) | differs | P3 |

---

## 9. Controls & Hotkeys (8 rows)

| Mechanic | Target (spec value + source file) | UE5 current (value + file:line) | Status | Phase |
|---|---|---|---|---|
| Camera controls (`WASD`, `Q` rotate, `Home` north, `H` HQ, `Space` last alert) | `WASD`/Arrows scroll, `Q` rotate (tap 45°), `Home` north-up, `H` HQ, `Space` last report (`rules.json`, `src/06z-keys.js:13-19`) | `Home`, `H`, `SpaceBar`, scroll zoom bound (`Source/WW3/WW3PlayerController.cpp:178-181,221`) | match | P7 |
| Unit order hotkeys (`F`, `G`, `X`, `R`, `K`, `E`) | `F` Attack-move, `G` Guard, `X` Stop, `R` Retreat, `K` Smoke, `E` Ability/Leader (`rules.json`, `src/06z-keys.js:23-30`) | `F`, `G`, `X`, `R`, `K`, `E` all bound (`Source/WW3/WW3PlayerController.cpp:182-184,222-232`) | match | P7 |
| Building hotkeys (`V` sell, `O` repair, `Backspace`/`Del` cancel) | `V` sell (double-press confirm, 50% refund), `O` repair toggle, `Backspace`/`Del` cancel queue (`rules.json`, `src/06z-keys.js:27-28,31`) | `V`, `O`, `BackSpace`, `Delete` all bound (`Source/WW3/WW3PlayerController.cpp:228-231`) | match | P7 |
| Selection hotkeys (`Ctrl+A`, `T`, `1–9` / `Ctrl+1–9`) | `Ctrl+A` whole army, `T` same type, `1–9` / `Ctrl+1–9` squads (`rules.json`, `src/06z-keys.js:20-22`) | `T` (`SelectAllSameTypeOnScreen`), `A`, `1–9` groups bound (`Source/WW3/WW3PlayerController.cpp:224,227`) | match | P7 |
| General's Power hotkeys (`C`, `B`, `Y`, `N`, `J`) | `C` Paradrop, `B` Barrage, `Y` Repair, `N` Bunker Buster, `J` National Power (`rules.json`, `src/06z-keys.js:32-36`) | `B`, `C`, `Y`, `N`, `J` all bound (`Source/WW3/WW3PlayerController.cpp:185,233-236`) | match | P7 |
| Night vision (`` ` ``) & Auto-build (`U`) & Pause (`P`) | `` ` `` thermal/NVG toggle, `U` auto-build list, `P` pause (`rules.json`, `src/06z-keys.js:37-39`) | Not bound in `WW3PlayerController.cpp` input setup (`Source/WW3/WW3PlayerController.cpp:178-240`) | missing | P7 |
| Rebindable keys modal & mouse-scheme settings | Settings → 4 tabs (Gameplay/Controls/Graphics/Audio), full `KEYTAB` rebinding, colorblind & text size (`src/06z-keys.js:1-84`, Master Plan §5 P7) | Partial settings screen; rebindable key modal & mouse-scheme options missing | missing | P7 |
| Right-drag line formation & rally points | Right-drag spreads units along line in ranks (`src/03-sim.js:1432-1437`), per-building rally (`03-sim.js:322-323`) | Present in `WW3PlayerController.cpp` & `WW3Entity.cpp` (verify rank sorting in P7) | match | P7 |

---

## 10. Modes, Release Gates, AI & Maps (10 rows)

| Mechanic | Target (spec value + source file) | UE5 current (value + file:line) | Status | Phase |
|---|---|---|---|---|
| Build channel & feature gate registry (`WW3FeatureGate`) | Hide unfinished features in Release; compile-time `WW3_CHANNEL` (`0/1/2`); no greyed-out stubs (Master Plan §3) | Implemented! `UWW3FeatureGate` (`Source/WW3RTSCore/Private/WW3FeatureGate.cpp:39-156`) + `DefaultGame.ini:21-42` (`Multiplayer=Hidden`, `Continue/LoadGame/Replays/MapEditor/Missions=Dev`) | match | P1 |
| Play menu modes (Battle · Tutorial · Load) | Battle, Tutorial (guided 10m), Load/Continue (only when real save exists) (`src/14-menu.js`, Master Plan §1) | `Battle` & `Tutorial` Released; `LoadGame`/`Continue`/`Missions` gated to `Dev` (`Config/DefaultGame.ini:22-35`, `WW3CommonMenuWidget.cpp:1175-1178`) | match | P7 |
| Multiplayer (online lockstep, up to 8p) | Play online / open games / join by code; hidden until networked lockstep works (Master Plan §5 P10) | Zero networking code; properly gated `Multiplayer=Hidden` (`Config/DefaultGame.ini:41`, `WW3CommonMenuWidget.cpp:1143`) | missing | P10 |
| Save / Continue full sim snapshot | Full deterministic simulation state save & resume (Master Plan §5 P9) | Saves setup metadata only, not full battle state (`Source/WW3/WW3MainMenuPlayerController.cpp:245-290`); gated `Dev` (`DefaultGame.ini:33-35`) | missing | P9 |
| Replay recording & playback | Record lockstep command stream + seed and play back (Master Plan §5 P9) | Lists files, nothing writes replays; gated `Dev` (`Config/DefaultGame.ini:36`) | missing | P9 |
| 22 playable nations allow-list | `IR, RS, DW, RV, OB, US, GB, FR, DE, IL, UA, RU, CN, KP, IN, JP, KR, PK, SA, AE, TR, EG` (`nations.json`, `src/01-data.js:647`) | 22 matching faction keys in `ww3_spec_manifest.json` (`roster_note` matches exact 22 keys) | match | P3 |
| AI Difficulties (4 levels, fair Hard/Brutal) | Easy (`inc 0.7`), Normal (`1.0`), Hard (`1.0`), Brutal (`1.0`, faster think/flank/raids — no cash cheats) (`rules.json`, `src/03-sim.js:43-51`) | `AIDifficulty` 0..3 (`Source/WW3/WW3GameMode.h:159`), but HUD clamp still `0..2` (`Source/WW3/WW3HUD.cpp:1280`) | differs | P5 |
| AI Styles / Personalities (6 styles) | `Balanced`, `Tank Rush`, `Guerrilla`, `Artillery Turtle`, `Air Power`, `Naval & Coastal` (`rules.json`, `src/03-sim.js:56-61`) | Difficulties only; 6 AI styles not implemented (`Source/WW3RTSCore/Private/WW3AISubsystem.cpp`) | missing | P5 |
| Battle maps count | `40` Battle maps (`rules.json`, `src/02d-battlemaps.js:211-223`) | `1` Released curated map (`DesertStorm`, `Config/DefaultGame.ini:42,46`); legacy maps gated to `Dev` (`DefaultGame.ini:39`) | differs | P8 |
| Test Range maps count | `23` Test Range maps (2-player Battle maps, `rules.json`, `src/14-menu.js:288`) | `1` curated map (`DesertStorm`, `Config/DefaultGame.ini:46`) | differs | P8 |

---

## 11. Test Range Sandbox Rules & Panel (8 rows)

| Mechanic | Target (spec value + source file) | UE5 current (value + file:line) | Status | Phase |
|---|---|---|---|---|
| Test Range release visibility & setup screen | Released player-facing mode; pick Map, Target nation (22), Your nation (22), Start (`src/14-menu.js:284-299`, Master Plan §4.1) | Currently `Maturity=Playtest` (`Config/DefaultGame.ini:30-31`); setup screen exists (`WW3CommonMenuWidget.cpp:1144-1145`) | differs | P6 |
| Test Range unlimited money | `999,999` auto-topped when `<900,000`, HUD shows `"∞ Unlimited"` (`rules.json`, `src/03-sim.js:2473,2482`) | Tops up to `$50,000` when `<$25,000` (`Source/WW3/WW3GameMode.cpp:1515,5032-5035`); no `"∞ Unlimited"` flag | differs | P6 |
| Test Range pre-built player base | `hq` + `2× gen`, `barracks`, `factory`, `airfield`, `shipyard` (if water) + starting power (`rules.json`, `src/03-sim.js:2476`) | Uses standard `SpawnStartingBase` (no pre-built full production suite) (`Source/WW3/WW3GameMode.cpp:1620`) | differs | P6 |
| Test Range build speed & strike recharge | `6×` build speed (`src/03-sim.js:1107`) + `sbGod.fast=1` instant build default ON (`03n-top10.js:588-601,1039`); `30×` superweapon charge + instant fill + `0` power CDs (`03-sim.js:2147,2482`) | `bGodInstBuild = false` by default (`WW3GameMode.cpp:1504`); `15×` superweapon charge only when `bGodInstBuild` (`WW3GameMode.cpp:5040`) | differs | P6 |
| Test Range enemy target pack & respawn | Passive enemy base (`hq/barracks/factory/turret/sam`) + target pack (`6 inf, 2 at, 3 tank/apc, 1 aa, 1 arty, 1 heli, 1 boat`), **respawns `4s` after wipe** (`rules.json`, `src/03-sim.js:2474,2478-2483`) | `TestRangeSpawnEnemyOutpost` spawns static outpost (`WW3GameMode.cpp:1633`); lacks `4s` automatic target-pack respawn loop | differs | P6 |
| Test Range panel UI (CommonUI, 3 tabs) | Top-right widget with 3 tabs: `Spawn` (search + 6 categories + 1×/5×/10× + Click-Map + Send Wave + Clear), `Enemy AI` (Passive/Defend/Easy–Brutal), `God Mode` (Invincible, Inf Ammo, Inst Build, Max Tech, Heal ★3, Delete, Ride Missile, Speed, Save/Rematch, Weather) (`rules.json`, `src/08t-top10ui.js:159-345`) | Debug Canvas `DrawTestRangeConsole()` (`Source/WW3/WW3HUDPagesDev.cpp:913-1085`); lacks CommonUI rebuild, search box, 6-category picker, Save Setup/Rematch | differs | P6 |
| Test Range fog & victory | Full map revealed, no victory end screen (`rules.json`, `src/03-sim.js:2046,2477`) | Present for `EWW3MatchMode::TestRange` (`Source/WW3/WW3GameMode.cpp`) | match | P6 |
| Test Range double-`OpenLevel` map selection | Chosen map in Test Range setup actually loads (`src/14-menu.js:298-299`) | Single `OpenLevel` call (`Source/WW3RTSUI/Private/WW3CommonMenuWidget.cpp:514`); verify map selection propagation in P6 | differs | P6 |

---

## Summary Tally

- **Total rows:** 116
- **Match:** 30
- **Differs:** 67
- **Missing:** 19
