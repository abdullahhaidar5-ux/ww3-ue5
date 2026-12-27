#!/usr/bin/env node
/**
 * WW3 RTS Spec Extractor (P0)
 *
 * Executes the live JavaScript reference game's data and simulation modules
 * (C:\WW3_Build\_Spec\ww3\src\01*.js plus strictly required 02*, 03*, 06z-keys.js
 * modules) inside an isolated Node `vm` context with minimal browser stubs so all
 * runtime patches (NEWNAT, JP, modern, signatures, OB, IRBM, Top10, asym, econdata,
 * FMECH, leaders, flavor, etc.) resolve identically to the live game.
 *
 * Outputs 6 fully resolved JSON files under C:\WW3_Build\Content\Data\Spec\:
 *   - nations.json
 *   - units.json
 *   - buildings.json
 *   - economy.json
 *   - powers.json
 *   - rules.json
 */

import fs from 'node:fs';
import path from 'node:path';
import vm from 'node:vm';
import { execFileSync } from 'node:child_process';
import { fileURLToPath } from 'node:url';

const __filename = fileURLToPath(import.meta.url);
const __dirname = path.dirname(__filename);
const PROJECT_ROOT = path.resolve(__dirname, '..', '..');
const SPEC_REPO_DIR = path.join(PROJECT_ROOT, '_Spec', 'ww3');
const SRC_DIR = path.join(SPEC_REPO_DIR, 'src');
const OUT_DIR = path.join(PROJECT_ROOT, 'Content', 'Data', 'Spec');
const SOURCE_REPO = 'abdullahhaidar5-ux/ww3';

function getCommitHash() {
  try {
    return execFileSync('git', ['-C', SPEC_REPO_DIR, 'rev-parse', 'HEAD'], {
      encoding: 'utf8',
    }).trim();
  } catch (err) {
    console.warn('[extract_spec] Warning: could not read git HEAD:', err.message);
    return 'unknown';
  }
}

function createBrowserStubs() {
  const noop = () => {};
  const makeEl = () => ({
    style: { setProperty: noop },
    dataset: {},
    classList: { add: noop, remove: noop, toggle: noop, contains: () => false },
    setAttribute: noop,
    getAttribute: () => null,
    append: noop,
    prepend: noop,
    after: noop,
    before: noop,
    remove: noop,
    insertBefore: noop,
    addEventListener: noop,
    removeEventListener: noop,
    querySelector: () => null,
    querySelectorAll: () => [],
    getContext: () => null,
    children: [],
  });
  const stubs = {
    console,
    Math,
    Date,
    JSON,
    Object,
    Array,
    Number,
    String,
    Boolean,
    RegExp,
    Error,
    TypeError,
    RangeError,
    Map,
    Set,
    WeakMap,
    WeakSet,
    Promise,
    Symbol,
    Proxy,
    Reflect,
    Int8Array,
    Uint8Array,
    Uint16Array,
    Int32Array,
    Uint32Array,
    Float32Array,
    Float64Array,
    ArrayBuffer,
    DataView,
    parseInt,
    parseFloat,
    isNaN,
    isFinite,
    encodeURIComponent,
    decodeURIComponent,
    setTimeout: () => 0,
    clearTimeout: noop,
    setInterval: () => 0,
    clearInterval: noop,
    requestAnimationFrame: () => 0,
    cancelAnimationFrame: noop,
    addEventListener: noop,
    removeEventListener: noop,
    localStorage: { getItem: () => null, setItem: noop, removeItem: noop },
    sessionStorage: { getItem: () => null, setItem: noop, removeItem: noop },
    navigator: { userAgent: 'node-vm-spec-extractor', language: 'en-US' },
    performance: { now: () => 0 },
    location: { href: 'https://ww3rts.pages.dev/', origin: 'https://ww3rts.pages.dev', search: '', hash: '' },
    document: {
      getElementById: () => null,
      querySelector: () => null,
      querySelectorAll: () => [],
      createElement: makeEl,
      head: makeEl(),
      body: makeEl(),
      addEventListener: noop,
      removeEventListener: noop,
    },
  };
  stubs.window = stubs;
  stubs.self = stubs;
  stubs.globalThis = stubs;
  return stubs;
}

function collectModulesToLoad() {
  const allJs = fs.readdirSync(SRC_DIR).filter((f) => f.endsWith('.js')).sort();
  const dataMods = allJs.filter((f) => /^01.*\.js$/.test(f));
  const mapMods = allJs.filter((f) => /^02.*\.js$/.test(f));
  const simMods = [
    '03-sim.js',
    '03b-tactics.js',
    '03c-heroes.js',
    '03c-logistics.js',
    '03d-command.js',
    '03d-navy2.js',
    '03e-politics.js',
    '03f-battlefield.js',
    '03g-battlefeel.js',
    '03g-modern.js',
    '03i-leaders.js',
    '03k-factionmech.js',
    '03l-factionflavor.js',
    '03m-towncap.js',
    '03n-top10.js',
    '03o-asym.js',
    '03p-tectraits.js',
  ].filter((f) => allJs.includes(f));
  const keyMods = ['06z-keys.js'].filter((f) => allJs.includes(f));
  return [...dataMods, ...mapMods, ...simMods, ...keyMods];
}

function loadSpecContext(modules) {
  const ctx = vm.createContext(createBrowserStubs());
  const loadedFiles = [];
  const failedFiles = [];

  for (const file of modules) {
    const fullPath = path.join(SRC_DIR, file);
    const code = fs.readFileSync(fullPath, 'utf8');
    try {
      vm.runInContext(code, ctx, { filename: file });
      loadedFiles.push(`src/${file}`);
    } catch (err) {
      failedFiles.push({ file: `src/${file}`, error: err.message });
    }
  }
  return { ctx, loadedFiles, failedFiles };
}

function main() {
  const commit = getCommitHash();
  const extractedAt = new Date().toISOString();
  const modules = collectModulesToLoad();
  const { ctx, loadedFiles, failedFiles } = loadSpecContext(modules);

  if (failedFiles.length > 0) {
    console.error('[extract_spec] Module load failures:', failedFiles);
    process.exit(1);
  }

  const header = {
    sourceRepo: SOURCE_REPO,
    commit,
    extractedAt,
    sourceFiles: loadedFiles,
  };

  // Run extraction inside the VM so all top-level const/let/function bindings are directly reachable.
  const extracted = vm.runInContext(
    `(() => {
      // Clear cached stats/rosters so post-01 patches (notably FMECH in 03k-factionmech.js) apply cleanly.
      if (typeof SC2 === 'object' && SC2) for (const k in SC2) delete SC2[k];
      if (typeof sc === 'object' && sc) for (const k in sc) delete sc[k];
      if (typeof _ROSTER_C === 'object' && _ROSTER_C) for (const k in _ROSTER_C) delete _ROSTER_C[k];
      if (typeof _ALLU_C === 'object' && _ALLU_C) for (const k in _ALLU_C) delete _ALLU_C[k];
      if (typeof matchC === 'object' && matchC) for (const k in matchC) delete matchC[k];

      const clone = (v) => (v === undefined ? null : JSON.parse(JSON.stringify(v)));
      const round2 = (n) => (typeof n === 'number' && Number.isFinite(n) ? Math.round(n * 100) / 100 : n);
      const encArmorLabel = {
        light: 'Light (soldiers)',
        medium: 'Medium',
        heavy: 'Heavy (vehicle)',
        bld: 'Structure',
        air: 'Aircraft',
        ship: 'Ship',
      };
      const encCategory = (s) => {
        const c = s.cls;
        if (['inf', 'at', 'hacker', 'hero', 'champ', 'cleric'].includes(c)) return 'inf';
        if (['heli', 'jet', 'drone', 'airlift'].includes(c) || s.dom === 'air') return 'air';
        if (['boat', 'sub', 'ship', 'lander'].includes(c) || (s.dom && s.dom !== 'ground')) return 'sea';
        return 'veh';
      };

      const playable = Array.from(PLAYABLE);

      // -------------------- 1. NATIONS --------------------
      const nationsList = playable.map((k) => {
        const F = FACTIONS[k];
        const msKey = MORALE_STYLE[k] || 'home';
        const ms = MSTYLES[msKey];
        const doct = DOCT[k] || {};
        const doctTraits = Object.keys(DOCT_TXT).filter((q) => doct[q]).map((q) => ({ key: q, desc: DOCT_TXT[q] }));
        const sigUpgKey = (UPGL[k] || []).find((id) => UPG[id] && UPG[id].sp) || null;
        const specialKind = F.special || null;
        const specialStats = specialKind && BASE[specialKind] ? stats(k, specialKind) : null;
        const heroPair = HEROES[k] || null;
        const uplinkPair = UPLINK[k] || [STRUCT.uplink.name, 'vls'];
        const swKind = swKindOf(k);

        G = { battle: true };
        for (const sk in sc) delete sc[sk];
        const factionOnlyBuildings = [];
        if (F.tunnels) factionOnlyBuildings.push({ key: 'tunnel', name: 'Tunnel Network', battleStats: clone(bstats(k, 'tunnel')) });
        if (F.post) factionOnlyBuildings.push({ key: 'tunnel', name: 'Hidden Firing Post', battleStats: clone(bstats(k, 'tunnel')) });
        if (FORT_NAT[k]) factionOnlyBuildings.push({ key: 'fort', name: 'Mountain Fortress', battleStats: clone(bstats(k, 'fort')) });
        const restrictedBuildings = [];
        if (F.noAir) restrictedBuildings.push('airfield');
        G = null;
        for (const sk in sc) delete sc[sk];

        return {
          key: k,
          name: F.name,
          color: F.color,
          lang: F.lang,
          music: F.music,
          bloc: blocOf(k),
          asymBloc: typeof asymBlocOf === 'function' ? asymBlocOf(k) : null,
          flavorBloc: typeof FFL_BLOC === 'object' ? (FFL_BLOC[k] || null) : null,
          territorialBloc: typeof teBlocOf === 'function' ? teBlocOf(k) : null,
          moraleStyleKey: msKey,
          moraleStyle: clone(ms),
          doctrine: {
            name: doct.name || F.doctrineName || null,
            short: F.docShort || null,
            flags: Object.keys(DOCT_TXT).filter((q) => doct[q]),
            traits: doctTraits,
            fullText: F.doctrine || null,
          },
          commander: {
            unitKey: 'cleric',
            name: LDR_NAME[k] || 'Force Commander',
            role: LDR_ROLE[k] || 'Force Commander',
            leaderData: typeof LDS === 'object' ? clone(LDS[k] || null) : null,
            tips: typeof LD_TIPS === 'object' ? clone(LD_TIPS[k] || null) : null,
          },
          signature: {
            asymKit: typeof ASYM_FACTIONS === 'object' ? clone(ASYM_FACTIONS[k] || null) : null,
            signatureUpgradeKey: sigUpgKey,
            signatureUpgradeName: sigUpgKey && UPG[sigUpgKey] ? UPG[sigUpgKey].name : null,
            nationalPower: clone(natPow(k)),
          },
          specialUnit: specialKind
            ? {
                kind: specialKind,
                name: specialStats ? specialStats.name : specialKind,
                specDef: clone(SPEC[k] || null),
                unlockRank: SPEC_RANK,
              }
            : null,
          heroUnit: heroPair
            ? {
                kind: 'champ',
                name: heroPair[0],
                abilityKey: heroPair[1],
                ability: clone(HAB[heroPair[1]] || null),
                unlockRank: HERO_RANK,
                rebuySec: HERO_REBUY,
                abilityCdSec: HERO_CD,
              }
            : null,
          superweapon: {
            uplinkBuildingName: uplinkPair[0],
            uplinkStyle: uplinkPair[1],
            strikeName: SW_NAME[k] || (F.sup && F.sup.name) || null,
            strikeKind: swKind,
            strikeDesc: SW_DESC[swKind] || null,
            rawSup: clone(F.sup || null),
            battleChargeSec: SW_CHARGE,
            battleCost: SW_COST,
            battleReq: F.noAir ? 'factory' : SW_REQ,
          },
          econBuildingName: ECON[k] || STRUCT.econ.name,
          generatorName: GENN[k] || STRUCT.gen.name,
          samBuildingName: MDN[k] || STRUCT.sam.name,
          coastBuildingName: COASTN[k] || STRUCT.coast.name,
          transportNames: clone(TRN[k] || null),
          mods: clone(F.mods || {}),
          balanceFactors: clone(BAL[k] || {}),
          unitMultipliersXL: clone(XL[k] || {}),
          buildingMultipliersXLB: clone(XLB[k] || {}),
          fmech: typeof FMECH === 'object' && FMECH[k] ? clone(FMECH[k]) : null,
          econLightBattle: typeof ECON_LIGHT === 'object' && ECON_LIGHT[k] ? { trainTimeMul: ECON_LIGHT[k][0], legacyIncomeMul: ECON_LIGHT[k][1] } : null,
          flags: {
            noAir: !!F.noAir,
            noShip: !!F.noShip,
            noHeavyLift: !!F.noHeavyLift,
            light: !!F.light,
            militia: !!F.militia,
            tunnels: !!F.tunnels,
            hiddenPost: !!F.post,
            mountainFortress: !!FORT_NAT[k],
            bunkerBuster: !!BB_NAT[k],
            carrierCapable: !!CARRIER_NAT[k],
            shiaCheapForts: !!SHIA5[k],
            iads: typeof IADS_NAT === 'object' ? !!IADS_NAT[k] : false,
          },
          factionOnlyBuildings,
          restrictedBuildings,
          hqStances: typeof FSTANCES === 'object' ? clone(FSTANCES[k] || _FST_DEF) : null,
          artillerySpecialRound: typeof FARTY === 'object' ? clone(ffArtyInfo(k)) : null,
          productionSurge: typeof FSURGE === 'object' ? clone(ffSurgeInfo(k)) : null,
          vehicleRetrofits: typeof FMODS === 'object' ? clone(FMODS[k] || _FMOD_DEF) : null,
          territorialTrait: typeof ECON_TERR === 'object' && ECON_TERR.factions ? clone(ECON_TERR.factions[k] || null) : null,
        };
      });

      const nations = {
        count: nationsList.length,
        playableOrder: playable,
        blocs: clone(BLOCS),
        asymBlocs: clone(ASYM_BLOCS),
        moraleStyles: clone(MSTYLES),
        nations: nationsList,
        notes: {
          playableAllowList: 'PLAYABLE in src/01-data.js:647 (22 nations; EU and legacy nations kept only for save fallback/base cloning).',
          shiaCheapForts: 'SHIA5 (IR, RS, DW, RV, OB) get 0.6x fortification cost in Battle for turret, tunnel, coast, fort (src/01-data.js:688,982).',
          fmech: 'US and IL receive FMECH multipliers inside stats() from src/03k-factionmech.js:6 (US cost 1.04, hp 1.08, time 1.05; IL cost 1.08, hp 1.08, time 1.10).',
          econLight: 'ECON_LIGHT in src/01-data.js:845 scales non-HQ unit train time in Battle via prodTime() (src/03-sim.js:310); econUp() returns 1 (no income penalty).',
        },
      };

      // -------------------- 2. UNITS --------------------
      G = null;
      for (const sk in SC2) delete SC2[sk];
      for (const sk in sc) delete sc[sk];

      const buildReqChain = (fromBld) => {
        const chain = [];
        let cur = fromBld;
        const guard = new Set();
        while (cur && STRUCT[cur] && !guard.has(cur)) {
          guard.add(cur);
          chain.unshift(cur);
          cur = STRUCT[cur].req || null;
        }
        return chain;
      };

      const unitsByNation = {};
      let totalNationUnitEntries = 0;

      for (const fac of playable) {
        const F = FACTIONS[fac];
        const r = roster(fac);
        const unitKeys = allUnits(fac);
        const nationUnits = {};
        const btMul = (ECON_LIGHT[fac] && ECON_LIGHT[fac][0]) || 1;

        for (const k of unitKeys) {
          if (!BASE[k]) continue;
          const rawMerged = Object.assign({}, BASE[k], (F.units || {})[k] || {});
          const s = stats(fac, k);
          const displayName = (s.fake && !/^Decoy\\b/i.test(s.name || '')) ? 'Decoy ' + (s.name || k) : (s.name || k);
          const rawDps = s.dmg > 0 ? s.dmg / Math.max(0.05, s.rof || 1) : 0;
          const targets = [];
          if (s.dmg > 0 && !s.noAttack) {
            if (s.aa) targets.push('aircraft');
            if (s.ground !== false) targets.push('ground');
          }
          const battleTrainTime = s.from === 'hq' ? s.time : s.time * btMul;
          const usesAmmo = hasAmmo({ isB: false, kind: k, s, popFree: false });
          const magCap = usesAmmo ? ammoCap(s, fac) : (k === 'ammot' ? ammoCap(s, fac) : null);
          const smokeCapable = hasSmoke({ isB: false, kind: k, s });
          const mu = matchUp(fac, k, fac);

          let generalRankGate = 0;
          if (k === 'champ') generalRankGate = HERO_RANK;
          else if (k === F.special || k === 'ew' || (typeof SIGU === 'object' && SIGU[k])) generalRankGate = SPEC_RANK;

          nationUnits[k] = {
            key: k,
            name: s.name || k,
            displayName,
            category: encCategory(s),
            class: s.cls,
            domain: s.dom || 'ground',
            altitude: s.alt || null,
            productionBuilding: s.from || '',
            raw: {
              cost: rawMerged.cost ?? 0,
              time: rawMerged.time ?? 0,
              hp: rawMerged.hp ?? 0,
              armor: rawMerged.armor || null,
              spd: rawMerged.spd ?? 0,
              dmg: rawMerged.dmg ?? 0,
              rof: rawMerged.rof ?? 1,
              rng: rawMerged.rng ?? 0,
              minr: rawMerged.minr ?? 0,
              splash: rawMerged.splash ?? 0,
              wpn: rawMerged.wpn || null,
              aa: rawMerged.aa ?? 0,
              ground: rawMerged.ground !== false,
              ammo: rawMerged.ammo ?? null,
            },
            resolved: {
              cost: s.cost,
              time: round2(s.time),
              battleTrainTime: round2(battleTrainTime),
              hp: s.hp,
              armor: s.armor,
              spd: round2(s.spd || 0),
              dmg: round2(s.dmg || 0),
              rof: s.rof ?? 1,
              dps: round2(rawDps),
              rng: round2(s.rng || 0),
              minr: s.minr || 0,
              splash: round2(s.splash || 0),
              aggro: round2(s.aggro || 0),
              radius: s.r || 0,
              sight: s.vis || (s.dom === 'air' ? 340 : s.dom === 'naval' ? 380 : 280),
            },
            display: {
              cost: s.cost || 0,
              trainTimeSec: s.time ? Math.round(s.time) : 0,
              hp: s.hp,
              armorLabel: encArmorLabel[s.armor] || String(s.armor || ''),
              speed: s.spd ? Math.round(s.spd) : 0,
              dmgPerShot: s.dmg > 0 ? Math.round(s.dmg) : 0,
              dps: s.dmg > 0 ? Math.round(rawDps) : 0,
              range: s.dmg > 0 ? Math.round(s.rng || 0) : 0,
              blastRadius: s.splash ? Math.round(s.splash) : 0,
              targets: s.dmg > 0 ? (targets.length ? targets : ['ground']) : [],
            },
            weapon: {
              type: s.wpn || null,
              dmgPerShot: round2(s.dmg || 0),
              dmgPerShotDisplay: s.dmg > 0 ? Math.round(s.dmg) : 0,
              cooldownSec: s.rof ?? 1,
              dpsDisplay: s.dmg > 0 ? Math.round(rawDps) : 0,
              range: round2(s.rng || 0),
              rangeDisplay: s.dmg > 0 ? Math.round(s.rng || 0) : 0,
              minRange: s.minr || 0,
              blastRadius: round2(s.splash || 0),
              targetsAirLevel: s.aa || 0,
              targetsAir: (s.aa || 0) > 0,
              targetsHighAir: (s.aa || 0) >= 2,
              targetsGround: s.dmg > 0 && !s.noAttack && s.ground !== false,
              navalOnly: !!s.navalOnly,
              vehOnly: !!s.vehOnly,
              rocket: !!s.rocket,
              missile: !!s.missile,
              ripple: s.ripple || 0,
              secondaryWeapon: s.door ? clone(s.door) : null,
            },
            ammo: {
              usesAmmoSystem: usesAmmo,
              magazineCap: magCap,
              jetSortieAmmo: s.ammo ?? null,
              ammoWeight: usesAmmo ? ammoWeight({ s }) : null,
              explicitAmCap: s.amCap ?? null,
            },
            prerequisites: {
              productionBuilding: s.from || '',
              buildingReqChain: buildReqChain(s.from),
              generalRankGate,
              limit: s.limit || (k === 'champ' ? 1 : null),
              onePerMatchPermanent: k === 'cleric',
              disabledInTerritorialBattle: k === 'harv' && !ECON_TERR.startingFob.harvestersEnabled,
              isBossUnit: !!s.boss,
            },
            specialTraits: {
              noAttack: !!s.noAttack,
              stealth: !!s.stealth,
              camo: !!s.camo,
              spy: !!s.spy,
              fakeOf: s.fake || null,
              demo: !!s.demo,
              mark: !!s.mark,
              markAura: s.markAura || 0,
              clearGar: !!s.clearGar,
              sonar: s.sonar || 0,
              dipSonar: !!s.dip,
              sub: !!s.sub,
              carrier: !!s.carrier,
              swarm: !!s.swarm,
              minelay: !!s.minelay,
              sweep: !!s.sweep,
              mineDetectRange: s.mdet || 0,
              transportCap: s.cap || 0,
              carryVeh: !!s.carryVeh,
              firePorts: !!s.firePorts,
              heavylift: !!s.heavylift,
              airdrop: !!s.airdrop,
              boss: !!s.boss,
              bossKind: s.bossKind || null,
              orbit: !!s.orbit,
              apsCdSec: s.aps || 0,
              massArmor: !!s.mass,
              tunnelAmbushEnhanced: !!s.tunAmb,
              recon: !!s.recon,
              airSpot: !!s.airSpot,
              uav: !!s.uav,
              aura: s.aura ? clone(s.aura) : null,
              interceptRange: s.intercept || 0,
              jamRange: s.jam || 0,
              mwRng: s.mwRng || 0,
              cbr: !!s.cbr,
              mines: !!s.mines,
              heroAbility: s.hab || null,
              hasSmoke: smokeCapable,
              popCost: popOf(s),
            },
            counters: {
              beats: mu.beats.slice(0, 4).map((x) => ({ key: x.k, name: x.n, ratio: round2(x.r) })),
              weakTo: mu.weak.slice(0, 4).map((x) => ({ key: x.k, name: x.n, ratio: round2(x.r) })),
            },
            description: s.desc || null,
          };
          totalNationUnitEntries++;
        }

        unitsByNation[fac] = {
          nation: fac,
          nationName: F.name,
          unitCount: Object.keys(nationUnits).length,
          rosterByBuilding: clone(r),
          units: nationUnits,
        };
      }

      const units = {
        nationCount: playable.length,
        totalNationUnitEntries,
        baseUnitCount: Object.keys(BASE).length,
        weaponVsArmor: clone(VS),
        movementTable: clone(MOVE),
        baseUnits: clone(BASE),
        landmarkSpecialUnits: {
          btrain: clone(BASE.btrain),
        },
        nations: unitsByNation,
        notes: {
          statsFormula: 'stats(fac, kind) in src/01-data.js:977-980: merge BASE[kind] + FACTIONS[fac].units[kind]; multiply by XL[fac][kind]; cost = round25(cost * mods.cost * (inf ? mods.infCost : 1) * BAL._ * BAL[kind]); if FMECH[fac] (src/03k-factionmech.js:6) apply FMECH.time and round25(cost * FMECH.cost) (champ cost fixed at 1800); hp = max(1, round(hp * mods.hp * (veh ? mods.vehHp : 1) * FMECH.hp)); spd *= mods.spd (non-air) and * 1.1 for heavy ground if DOCT.shock; barrage doctrine scales arty rng*1.15, splash*1.3, rof*0.85, cost=round25(cost*0.85); dmg *= mods.dmg.',
          encyclopediaDisplayRounding: 'src/08f-encyclopedia.js:106-112 displays cost exact, trainTime = Math.round(s.time), hp = s.hp, speed = Math.round(s.spd), dmg = Math.round(s.dmg), dps = Math.round(s.dmg / Math.max(0.05, s.rof || 1)), range = Math.round(s.rng || 0), blastRadius = Math.round(s.splash || 0).',
          battleTrainTime: 'prodTime(T, s) in src/03-sim.js:310 applies ECON_LIGHT[fac][0] (src/01-data.js:845) to non-HQ units in Battle mode.',
          rankGates: 'specLock(T, k) in src/08-ui.js:309: champ requires General Rank 3 (HERO_RANK); F.special, ew, and SIGU (krb, tb2) require General Rank 2 (SPEC_RANK).',
          btrain: 'Armored Battle Train (btrain) has from="" and noBuild=1 (src/01g-top10data.js:34-39); dispatched automatically by captured Rail Station landmark.',
        },
      };

      // -------------------- 3. BUILDINGS --------------------
      const bldProduces = {};
      for (const c of CATS) {
        const s = new Set();
        for (const fac of playable) for (const u of roster(fac)[c] || []) s.add(u);
        bldProduces[c] = Array.from(s);
      }

      const structures = {};
      for (const k of Object.keys(STRUCT)) {
        const st = STRUCT[k];
        const preBsc = k === 'garrison' ? st.size : Math.round(st.size / BSC);
        structures[k] = {
          key: k,
          name: st.name,
          hp: st.hp,
          size: st.size,
          preBscSize: preBsc,
          height: BH[k] ?? null,
          cost: st.cost,
          buildTimeSec: st.time,
          req: st.req || null,
          shore: !!st.shore,
          powerMake: POWER.make[k] || 0,
          powerUse: POWER.use[k] || 0,
          powerNet: pwNeed(k),
          weapon: st.dmg
            ? {
                dmg: st.dmg,
                rof: st.rof,
                dps: round2(st.dmg / Math.max(0.05, st.rof || 1)),
                rng: st.rng || 0,
                wpn: st.wpn || null,
                aa: st.aa || 0,
                ground: st.ground !== false,
                navalOnly: !!st.navalOnly,
                sonar: st.sonar || 0,
              }
            : null,
          capacity: st.cap || 0,
          incomePerSec: st.inc || 0,
          produces: bldProduces[k] || [],
          desc: st.desc || null,
        };
      }

      const buildingsByNation = {};
      for (const fac of playable) {
        const bmap = {};
        const r = roster(fac);
        for (const k of BUILD_ORDER) {
          if (!STRUCT[k]) continue;
          G = null;
          for (const sk in sc) delete sc[sk];
          const encAllowed = !(k === 'garrison' || k === 'econ' || k === 'fort' || k === 'radio' || (k === 'tunnel' && !FACTIONS[fac].tunnels && !FACTIONS[fac].post) || (k === 'airfield' && FACTIONS[fac].noAir));
          const encS = clone(bstats(fac, k));

          G = { battle: true };
          for (const sk in sc) delete sc[sk];
          const batAllowed = bldAllowed(fac, k);
          const batS = clone(bstats(fac, k));
          G = null;
          for (const sk in sc) delete sc[sk];

          bmap[k] = {
            key: k,
            allowedInBattle: batAllowed,
            allowedInEncyclopedia: encAllowed,
            powerMake: POWER.make[k] || 0,
            powerUse: POWER.use[k] || 0,
            powerNet: pwNeed(k),
            produces: r[k] ? Array.from(r[k]) : [],
            encyclopedia: {
              name: encS.name,
              cost: encS.cost,
              hp: encS.hp,
              size: encS.size,
              time: encS.time,
              req: encS.req || null,
              dmg: encS.dmg ? round2(encS.dmg) : 0,
              rng: encS.rng ? round2(encS.rng) : 0,
              rof: encS.rof || 0,
            },
            battle: {
              name: batS.name,
              cost: batS.cost,
              hp: batS.hp,
              size: batS.size,
              time: batS.time,
              req: batS.req || null,
              dmg: batS.dmg ? round2(batS.dmg) : 0,
              rng: batS.rng ? round2(batS.rng) : 0,
              rof: batS.rof || 0,
            },
          };
        }
        buildingsByNation[fac] = bmap;
      }

      const buildings = {
        structureCount: Object.keys(structures).length,
        buildOrder: Array.from(BUILD_ORDER),
        bscScale: BSC,
        buildingHeights: clone(BH),
        powerTable: clone(POWER),
        structures,
        byNation: buildingsByNation,
        notes: {
          bscScale: 'STRUCT[k].size (except garrison) is multiplied by BSC = 1.15 at load time in src/01-data.js:145.',
          uplinkBattleVsEncyclopedia: 'In Encyclopedia/menu (G=null), uplink uses STRUCT.uplink (cost $2500, req factory, time 20s). In Battle (G.battle=true), bstats() overrides to cost SW_COST ($5000), req airfield (or factory if noAir), time 40s (src/01-data.js:153,981-984).',
          shiaFortifications: 'SHIA5 factions (IR, RS, DW, RV, OB) get 0.6x cost in Battle for turret, tunnel, coast, fort via shiaFortX() (src/01-data.js:688,982).',
          rvHiddenPost: 'RV replaces tunnel with Hidden Firing Post (HP 600, size 34, cost 350 base / 200 in Battle with 0.6x, time 5s, rng 260, dmg 22) in src/01-data.js:983.',
          powerSemantics: 'pwNeed(k) returns +use for powered buildings (sam:8, coast:8, uplink:20, radio:5, airfield:10), -30 for gen, and 0 for hq/unpowered (hq still provides +10 make via POWER.make.hq in pwrOf).',
        },
      };

      // -------------------- 4. ECONOMY --------------------
      const swByNation = {};
      for (const fac of playable) {
        const F = FACTIONS[fac];
        swByNation[fac] = {
          uplinkName: (UPLINK[fac] && UPLINK[fac][0]) || STRUCT.uplink.name,
          uplinkStyle: (UPLINK[fac] && UPLINK[fac][1]) || 'vls',
          strikeName: SW_NAME[fac] || (F.sup && F.sup.name) || null,
          strikeKind: swKindOf(fac),
          encyclopediaCost: STRUCT.uplink.cost,
          battleCost: SW_COST,
          battleReq: F.noAir ? 'factory' : SW_REQ,
          battleChargeSec: SW_CHARGE,
          rawChargeSec: F.sup ? F.sup.charge : null,
          salvo: clone(F.sup || null),
        };
      }

      const economy = {
        battleStart: {
          startingCredits: ECON_TERR.startingFob.startingCredits,
          classicNonTerritorialStartingCredits: 3000,
          hqStipend10s: ECON_TERR.hqStipend10s,
          tickIntervalMs: ECON_TERR.tickIntervalMs,
          startingFob: clone(ECON_TERR.startingFob),
          startingPower: {
            used: 0,
            made: (POWER.make.hq || 0) + (POWER.make.gen || 0),
            breakdown: 'Starting FOB spawns hq (+10) and gen (+30) => 0/40 power (src/01i-econdata.js:8-13; src/01-data.js:165).',
          },
        },
        supplyTrucks: {
          harvestersEnabledInBattle: ECON_TERR.startingFob.harvestersEnabled,
          unitCost: BASE.harv.cost,
          trainTimeSec: BASE.harv.time,
          gatherDurationSec: 3,
          baseHaulAmount: 160,
          cutDepotMultiplier: 0.6,
          asymHarvLoadFormula: 'asymHarvLoad(T, 160) returns Math.round(ASYM_ECON[bloc].carrier.load * 0.5) * theater.logiMul, then * upgT(T, "harv") * (F.mods.harv || 1) (src/03-sim.js:1073; src/03o-asym.js:203-209).',
          asymBlocCarriers: Object.fromEntries(
            Object.entries(ASYM_ECON).map(([bk, v]) => [bk, Object.assign({ effectiveSimHaul: Math.round(v.carrier.load * 0.5) }, v.carrier)])
          ),
        },
        territorialControl: {
          nodes: clone(ECON_TERR.nodes),
          townDevelopment: clone(ECON_TERR.townDevelopment),
          capture: clone(ECON_TERR.capture),
          upkeep: clone(ECON_TERR.upkeep),
          blocStrongholds: clone(ECON_TERR.blocs),
          factionTraits: clone(ECON_TERR.factions),
        },
        mapResources: {
          oilDerrick: {
            hp: OIL_HP,
            captureSec: 6,
            repairSec: 12,
            incomePer2sBase: 14,
            incomePer10sBase: 70,
            cutSupplyMultiplier: 0.6,
            nationOilMods: Object.fromEntries(playable.filter((f) => FACTIONS[f].mods && FACTIONS[f].mods.oil).map((f) => [f, FACTIONS[f].mods.oil])),
            source: 'src/03-sim.js:2205,2441,2451,2461',
          },
          tacticalBuildings: clone(TB),
          tacticalBuildingHp: TB_HP,
          tacticalBuildingCaptureSec: 6,
          tacticalBuildingRepairSec: PW_FIX,
          tacticalBuildingIncomeNotes: 'Quarry pays 14 per 2s ($70/10s); Mine pays 18 per 2s ($90/10s); Power Plant adds POWER.plant (+20) power; Field Hospital heals inf 1.5%/s in 260m and grants rank 1 to newly trained inf (src/03-sim.js:198,2215-2232,2461).',
        },
        econBuildings: {
          key: 'econ',
          cost: STRUCT.econ.cost,
          hp: STRUCT.econ.hp,
          buildTimeSec: STRUCT.econ.time,
          req: STRUCT.econ.req,
          incomePerSecFirst: STRUCT.econ.inc,
          incomePerMinFirst: Math.round(STRUCT.econ.inc * 60),
          payIntervalSec: 2,
          diminishingRates: Array.from(ECON_RATE),
          namesByNation: Object.fromEntries(playable.map((f) => [f, ECON[f] || STRUCT.econ.name])),
          source: 'src/01-data.js:129,155-158; src/03-sim.js:2467-2469',
        },
        hackerPassiveIncome: {
          delayStillSec: 2,
          payout: 6,
          intervalSec: 1.5,
          incomePerSec: 4,
          source: 'src/03-sim.js:1079',
        },
        power: {
          table: clone(POWER),
          generatorCost: STRUCT.gen.cost,
          generatorHp: STRUCT.gen.hp,
          generatorBuildTimeSec: STRUCT.gen.time,
          generatorNamesByNation: Object.fromEntries(playable.map((f) => [f, GENN[f] || STRUCT.gen.name])),
          lowPowerRule: 'When used > made, ALL buildings in POWER.use (sam, coast, uplink, radio, airfield) are disabled (b.dis) and minimap radar turns off; production speed is NOT slowed (src/01-data.js:161-165; src/03-sim.js:2486-2501).',
        },
        superweapon: {
          encyclopediaCost: STRUCT.uplink.cost,
          battleCost: SW_COST,
          battleChargeSec: SW_CHARGE,
          battleReq: SW_REQ,
          noAirBattleReq: 'factory',
          battleBuildTimeSec: 40,
          encyclopediaBuildTimeSec: STRUCT.uplink.time,
          byNation: swByNation,
        },
        asymEconomy: {
          blocs: clone(ASYM_ECON),
          econLight: clone(ECON_LIGHT),
          alliedAid: { fee: CF.AID_FEE, delaySec: CF.AID_DELAY, cdSec: CF.AID_CD, step: 50, source: 'src/03d-command.js:7,48-51' },
          sanctions: { incomeMult: 0.8, withSmugglingMult: 0.92, smugglingTricklePerSec: 3, source: 'src/03-sim.js:2465-2467' },
          sellRefundRatio: 0.5,
        },
        dozerAndEngineerJobs: {
          logisticsCosts: clone(LGC),
          logisticsTimesSec: clone(LGT),
          caps: { mines: LG_MINE_CAP, checkpoints: LG_CK_MAX, pontoons: LG_PONT_MAX, source: 'src/03c-logistics.js:5-6' },
          revetments: clone(ASYM_REVETMENTS),
        },
        notes: {
          dualLayerWarning: 'In HEAD ac5c08d Battle mode, ECON_TERR (src/01i-econdata.js + src/03m-towncap.js) is active: startingCredits=$1200, HQ stipend +$120/10s, FOB spawns HQ+Gen+Barracks+Factory (0/40 power), harvestersEnabled=false. Classic Supply Truck harvesting (updHarv, src/03-sim.js:1067-1073) remains in code for Tutorial/Campaign/noTe modes (160 base haul / 3s).',
          asymPassiveOverride: 'When ECON_TERR is defined in Battle, asymPassiveRate() zeroes E.passive (src/03o-asym.js:178), keeping only living-leader income (CN +$3/s, SA +$4/s, RS tunnels up to +$10/s, RV buildings) and optional ASYM_ECON cashBlds.',
        },
      };

      // -------------------- 5. POWERS --------------------
      const resolvedPowersByNation = {};
      for (const fac of playable) {
        const pMap = {};
        for (const pk of POW_KEEP) {
          if (sigBan(fac, pk)) continue;
          const info = powInfo(pk, fac);
          pMap[pk] = {
            key: pk,
            name: info.name,
            desc: info.desc,
            passive: !!info.passive,
            cd: info.cd || 0,
            radius: info.r || 0,
            cashCost: info.cash || 0,
            selfTarget: !!info.self,
            unlockPoints: powCostBase(pk),
            level2Points: powLvCost(pk, 1),
            level3Points: powLvCost(pk, 2),
            levels: clone(POWLV[pk] || null),
            nationOverrides: clone((GPOW[fac] || {})[pk] || null),
            nationalType: pk === 'nat' ? info.type || null : null,
          };
        }
        resolvedPowersByNation[fac] = pMap;
      }

      const upgradesByNation = {};
      for (const fac of playable) {
        upgradesByNation[fac] = upgList(fac).map((id) => ({
          id,
          ...clone(UPG[id]),
        }));
      }

      const leaderAbilitiesByNation = {};
      for (const fac of playable) {
        leaderAbilitiesByNation[fac] = {
          nation: fac,
          commanderName: LDR_NAME[fac],
          role: LDR_ROLE[fac],
          leaderStats: clone(LDS[fac] || null),
          tips: clone(LD_TIPS[fac] || null),
          asymFactionKit: clone(ASYM_FACTIONS[fac] || null),
          heroSquad: HEROES[fac] ? { name: HEROES[fac][0], abilityKey: HEROES[fac][1], ability: clone(HAB[HEROES[fac][1]] || null) } : null,
        };
      }

      const powers = {
        generalRanks: {
          xpThresholds: Array.from(RANKS),
          maxRank: RANKS.length,
          xpEarnFormula: 'Kill grants val = isB ? (hq ? 2000 : max(400, cost)) : cost; T.gxp += Math.round(val * teGxpMul(team)) (src/03-sim.js:838,845).',
          specUnlockRank: SPEC_RANK,
          specMultByRank: { rank1to3: 1.0, rank4to5: 1.2, rank6plus: 1.4, source: 'src/01-data.js:902' },
          heroUnlockRank: HERO_RANK,
          openingLullSec: POW_OPEN,
          activePowerKeys: Array.from(POW_KEEP),
          unlockPointCosts: clone(POWCOST),
          levelCostFormula: 'unlock = POWCOST[k]; lv2 = unlock + 1; lv3 = unlock + 2 (src/01-data.js:886,897-898).',
          levelEffectMultipliers: Array.from(PLV),
          levelCooldownMultipliers: Array.from(PCD),
          bountyPctByLevel: Array.from(_BNT_K),
          powerLevels: clone(POWLV),
        },
        basePowers: clone(POWERS),
        modernWarConstants: clone(MW),
        nationalPowers: Object.fromEntries(playable.map((f) => [f, clone(natPow(f))])),
        generalPowersByNation: resolvedPowersByNation,
        momentum: {
          max: MOM_MAX,
          surgeDurationSec: MOM_DUR,
          surgeDamageMult: 1.12,
          surgeRofMult: 0.89,
          fillOnUnitKillFormula: 'Math.min(12, Math.max(2, val / 140))',
          fillOnBuildingKill: 14,
          fillOnLeaderAbilityCast: 8,
          fillOnMedevac: 5,
          fillOnIlHeroicTankKill: 6,
          source: 'src/03l-factionflavor.js:6,127-133,192,319,338,352,394',
        },
        doctrineAndTech: {
          asymTechLadder: clone(ASYM_TECH),
          asymDoctrineTracks: clone(ASYM_DOCTRINES),
          bpPerKill: { building: 18, tank: 14, air: 12, other: 5, source: 'src/03o-asym.js:578-585' },
          legacyGeneralDoctrines: {
            disabledInLiveBuild: true,
            note: 'gdPick() returns false immediately at src/03-sim.js:1270; kept for legacy data/AI reference.',
            pickWindowSec: GDOC_LATE,
            trees: clone(GDOC),
            aiDefaults: clone(GDOC_AI),
          },
        },
        upgrades: {
          asymBlocUpgrades: clone(ASYM_BLOC_UPG),
          hqBlocUpgrades: Object.fromEntries(
            Object.entries(BLOC_UPG).map(([b, ids]) => [b, ids.map((id) => ({ id, ...clone(UPG[id]) }))])
          ),
          sharedUpgrades: ['smug', 'gpr', 'pierce', 'nbc', 'tow', 'lgm', 'navfc', 'fw'].map((id) => ({ id, ...clone(UPG[id]) })),
          byNation: upgradesByNation,
        },
        fieldUpgradesAndStances: {
          asymFieldRefits: clone(ASYM_REFITS),
          factionVehicleRetrofits: {
            cost: TMOD_COST,
            byNation: Object.fromEntries(playable.map((f) => [f, clone(FMODS[f] || _FMOD_DEF)])),
            source: 'src/03-sim.js:1472; src/03l-factionflavor.js:46-65,279-285',
          },
          asymCommandOrders: clone(ASYM_ORDERS),
          asymTacticalStances: clone(ASYM_STANCES),
          hqCommandDirectives: {
            cooldownSec: FST_CD,
            byNation: Object.fromEntries(playable.map((f) => [f, clone(FSTANCES[f] || _FST_DEF)])),
            source: 'src/03l-factionflavor.js:6,10-43',
          },
        },
        leaderAbilities: leaderAbilitiesByNation,
        notes: {
          generalPowerHotkeys: 'C=Paradrop, B=Barrage, Y=Repair, N=Bunker Buster, J=National Power, E=Leader/Unit ability/Recon (src/06z-keys.js:29-36).',
          modernPowersExcludedInBattle: 'POW_KEEP (src/01-data.js:694) keeps 9 powers (bounty, recon, para, barrage, repair, bb, nat, mil, smug); flare, reinf, sanc, hack, emp are excluded by powBan() in Battle.',
        },
      };

      // -------------------- 6. RULES --------------------
      const testRangeMaps = (typeof BM_KEYS !== 'undefined' ? BM_KEYS : []).filter((k) => MAPS[k] && MAPS[k].min <= 2 && MAPS[k].max >= 2);
      const rules = {
        combatModifiers: {
          directionalArmor: {
            frontMult: 0.8,
            sideMult: 1.2,
            rearMult: 1.6,
            sideBonusPct: 20,
            rearBonusPct: 60,
            rearAngleRad: 0.95,
            sideAngleRad: 2.1,
            hullDownFrontMult: 0.5,
            hullDownSideMult: 0.6,
            appliesTo: 'non-air heavy ground vehicles and naval units; non-splash, non-bomb direct hits',
            source: 'src/03-sim.js:811-813',
          },
          cover: {
            levels: {
              0: 'open',
              1: 'woods (2+ trees in 3x3 cells) or near building (within size/2+34)',
              2: 'crater or sandbags',
              3: 'dug-in deep / trench',
              4: 'rubble / hulk',
            },
            infantryDirectDmgMult: { 1: 0.65, 2: 0.6, 3: 0.45, 4: 0.45 },
            infantryHeavyOrSplashDmgMult: { 1: 0.8, 2: 0.5, 3: 0.3, 4: 0.3 },
            coverReductionPctStandard: 35,
            suppressedDmgTakenMult: 0.72,
            woodsVehicleSlowMult: 0.7,
            rubbleInfSlowMult: 0.7,
            rubbleLightVehSlowMult: 0.5,
            source: 'src/03-sim.js:789-807,814',
          },
          elevation: {
            highGroundDelta: 10,
            highGroundDmgMult: 1.15,
            lowGroundDmgMult: 0.9,
            source: 'src/03-sim.js:815',
          },
          movingTargetPenalty: {
            recentMoveWindowSec: 0.35,
            dmgMult: 0.85,
            weapons: Object.keys(_MOV_WPN),
            source: 'src/03-sim.js:226,816',
          },
          smallArmsBounce: {
            description: 'gun and snipe weapons deal 0 damage (ricochet) against non-technical heavy tanks',
            source: 'src/03-sim.js:823-824',
          },
          splashFriendlyFire: {
            mult: FF_SPLASH,
            battleOnly: true,
            unitsOnly: true,
            source: 'src/03-sim.js:846-851',
          },
          garrisonAndBunkers: {
            garrisonRangeMult: 1.2,
            roofRangeMult: 1.28,
            bunkerCapacity: STRUCT.bunker.cap,
            cityBuildingCapFormula: 'Math.min(10, 4 + Math.floor(h / 18))',
            cityBuildingHpFormula: 'Math.round(600 + h * 16)',
            clearGarrisonDmgMult: 2.1,
            clearGarrisonOccupantSplashRatio: 0.18,
            flushHpThresholdRatio: 0.45,
            source: 'src/03-sim.js:825-832,2239,2266',
          },
          ambushSmokeMark: {
            tunnelAmbushDmgMult: 1.5,
            tunnelAmbushSec: 3,
            rsKornetTunnelDmgMult: 2.0,
            rsKornetTunnelSec: 5,
            covertFirstShotDmgMult: 1.5,
            guerrillaAmbushDmgMult: 2.0,
            laserMarkDmgTakenMult: 1.25,
            ironDomeAuraDmgMult: 0.45,
            ewJamAirMissileDmgMult: 0.5,
            smokeChargesMax: SMK_MAX,
            smokeCooldownSec: SMK_CD,
            smokeDurationSec: SMK_DUR,
            smokeRadiusStd: 95,
            smokeRadiusLander: 125,
            smokeBlocksDirectWeapons: Object.keys(SMOKE_DIRECT),
            source: 'src/01d-signatures.js:11; src/03-sim.js:244-248,772,818-822',
          },
          vehicleCriticalsAndBailout: {
            types: clone(CRIT_TXT),
            chanceByFacing: { front: 0.05, side: 0.17, rear: 0.3, defaultSplashOrOther: 0.1 },
            weights: { tracksOrWheels: 45, turretJammed: 30, engineFire: 25 },
            minDmgRatio: 0.012,
            cooldownSec: 2.5,
            crewStunSec: 8,
            turretJammedRofMult: 1.6,
            engineFireSpdMult: 0.6,
            engineFireDpsRatio: 0.012,
            dozerFixSec: 3.5,
            factoryOrHqAutoFixSec: 7,
            lowHpBailoutRatio: 0.2,
            moraleBreakBailoutRatio: 0.3,
            zealousNeverBailsOut: true,
            reCrewFriendlySec: 3,
            reCrewRestoredHpRatio: 0.25,
            captureEnemySec: 5,
            source: 'src/03b-tactics.js:84-105; src/03-sim.js:902-918',
          },
          suppression: {
            pinnedThreshold: 0.5,
            pinnedRofMult: 1.75,
            pinnedDmgTakenMult: 0.72,
            decayPerSec: 0.22,
            martyrBannerDecayPerSec: 0.36,
            gainFormula: '(dd / e.max * 1.4 + (gun|tower ? 0.06 : 0.12)) * barrageMul(1.5) * rubbleMul(0.6) * ms.art',
            source: 'src/03-sim.js:238,814,829,932',
          },
          moraleAndRout: {
            styles: clone(MSTYLES),
            courageFormula: 'ms.cour * (1 + 0.12 * rank) * upgK(courage) * (ms.home && nearHQ ? ms.home : 1) / (ms.lone && noSupport ? ms.lone : 1)',
            routTrigger: 'fear > courageOf(u) (skipped for rout === 0 Zealous factions)',
            routDurationFormula: 'Math.max(4, 9 - 3 * (C - 0.9))',
            routingDmgTakenMult: 1.25,
            lastStandCondition: 'surrounded (4+ enemies in 3+ quadrants within 300m) or no friendly building >140m away',
            lastStandDurationSec: 10,
            lastStandDmgOutMult: 1.25,
            lastStandMinSupp: 0.75,
            retreatDmgTakenMult: 0.7,
            retreatSpdMult: 1.15,
            martyrBannerRadius: MBAN_R,
            martyrBannerDurationSec: MBAN_T,
            martyrBannerEffects: { dmgOutMult: 1.1, dmgInMult: 0.9, rofMult: 0.91, suppDecayPerSec: 0.36 },
            leaderMourningSec: MOURN_T,
            leaderMourningEffects: { dmgOutMult: 1.15, dmgInMult: 0.9, fearless: true },
            source: 'src/01-data.js:187-195; src/03-sim.js:229-238,466,828,834-835,865-907',
          },
          veterancy: {
            rankNames: Array.from(VET),
            xpCostMultipliers: Array.from(_VET_NEED),
            minCostBase: 300,
            dmgMultipliers: Array.from(_RANK_M),
            courageBonusPerRank: 0.12,
            heroicRegenHpPerSec: 5,
            fullHealOnPromotion: true,
            source: 'src/01-data.js:195,903; src/03-sim.js:226,229,844,935',
          },
          weaponVsArmor: clone(VS),
        },
        unitCaps: {
          liveJsGlobalPopCap: Number.isFinite(POP_CAP) ? POP_CAP : null,
          liveJsGlobalPopCapIsInfinity: POP_CAP === Infinity,
          liveJsNote: 'POP_CAP = Infinity, POP_CAP_SMALL = Infinity in src/03-sim.js:285-287 ("Abdullah 2026-12-20: remove all building/unit caps except leaders").',
          ue5TargetUnitScale: {
            perPlayer1v1To4p: 500,
            perPlayer5To8p: 300,
            source: 'WW3_Gameplay_Parity_Master_Plan.md Section 5 P0 & Decision #2',
          },
          popWeights: {
            harv: 0,
            dozer: 0,
            infantry: 1,
            drone: 1,
            uav: 2,
            lightVehicle: 2,
            boat: 2,
            tankOrArtyOrCost800Plus: 3,
            aircraft: 3,
            ship: 3,
            source: 'src/03-sim.js:286',
          },
          territorialUpkeepSoftCap: clone(ECON_TERR.upkeep),
          specialLimits: {
            clericLeader: 1,
            champHero: 1,
          },
        },
        ammoAndSupplyLines: {
          ammoTruck: {
            serveRadius: AMMOT_R,
            capacity: AMMOT_CAP,
            capacityEUR: 1350,
            depotFillRatePerSec: AMMOT_FILL,
            serveShareOfMagPerSec: AMMOT_RATE,
            maxSimultaneousUnits: AMMOT_N,
            maxCaches: AM_CACHE_MAX,
            airDropCost: AM_DROP_COST,
            airDropCostWST: 100,
            airDropCooldownSec: AM_DROP_CD,
            airDropCooldownWST: 20,
            source: 'src/03-sim.js:946-952,2279,2285',
          },
          supplyRadii: clone(SUP_R),
          logisticsRoadReach: LG_REACH,
          logisticsRoadWidth: LG_ROADW,
          craterDurationSec: LG_CRATER_T,
          craterHp: LG_CRATER_HP,
          refillRatePerSecInSupply: 0.07,
          depotCutEfficiency: 0.5,
          emptyAmmoBehavior: {
            vehiclesAndHeavy: 'cannot fire',
            infantryGunSnipeDmgMult: 0.55,
            infantryGunRofMult: 1.5,
            infantryNonGunDmgMult: 0.2,
            source: 'src/03-sim.js:238,770',
          },
          ammoCapsByClass: {
            tank: 22,
            arty: 16,
            artyEUR: 22,
            heli: 18,
            at: 12,
            aaGun: 40,
            aaMissile: 16,
            mortarInf: 16,
            gunInfFormula: 'Math.max(55, Math.min(240, Math.round(130 / Math.max(0.25, rof || 0.5))))',
            source: 'src/03-sim.js:2285',
          },
          ammoCookOff: {
            minAmmoThreshold: 120,
            radiusFormula: 'Math.round(70 + 115 * Math.min(1, am / 1000))',
            dmgFormula: 'Math.round(180 + 520 * Math.min(1, am / 1000))',
            source: 'src/03-sim.js:2289-2298',
          },
        },
        weatherAndWorld: {
          baseMapWidth: MAPW,
          baseMapHeight: MAPH,
          cellSize: CELL,
          worldScaleByPlayers: { 2: 3.6, 3: 3.85, 4: 4.1, 5: 4.3, 6: 4.5, 7: 4.65, 8: 4.8 },
          weather: clone(WEATHER),
          conditions: clone(CONDS),
          seasons: Array.from(SEASONS),
          liveDayLengthSec: TOD_DAY,
          todKeyframes: clone(TOD_KF),
          flareChargesMax: FL_MAX,
          carrierMaxSorties: CARR_MAX,
          carrierRearmSec: CARR_REARM,
        },
        ai: {
          difficulties: clone(DIFF),
          difficultyNames: ['Easy', 'Normal', 'Hard', 'Brutal'],
          personalities: clone(PERS),
          fairnessNote: 'Hard and Brutal have inc=1 (same economy as Normal); only Easy has inc=0.7 (src/03-sim.js:43-51).',
        },
        maps: {
          totalDefinedInCode: Object.keys(MAPS).length,
          battleMapCount: BM_KEYS.length,
          battleMaps: Array.from(BM_KEYS),
          testRangeMapCount: testRangeMaps.length,
          testRangeMaps,
          source: 'src/02d-battlemaps.js:211-223; src/14-menu.js:288',
        },
        controls: {
          keyTable: clone(KEYTAB),
          fixedCameraKeys: KB_FIXED,
          source: 'src/06z-keys.js:12-45',
        },
        testRangeSandbox: {
          creditsStart: 999999,
          creditsTopUpThreshold: 900000,
          creditsTopUpValue: 999999,
          generalRank: 'max (RANKS[RANKS.length-1] = 110000)',
          startingEnemyMode: 'passive (dummy=true, fight=false, ai=null)',
          preBuiltPlayerBase: ['hq', 'gen', 'gen', 'barracks', 'factory', 'airfield', 'shipyard (if map.hasWater)'],
          preBuiltEnemyBase: ['hq', 'barracks', 'factory', 'turret', 'sam'],
          buildSpeedMultiplier: 6,
          godModeDefaultFlags: { inv: 0, ammo: 0, fast: 1 },
          godModeInstantBuildBehavior: 'When sbGod.fast=1, buildings, unit queues, and research finish instantly (src/03n-top10.js:588-601).',
          superweaponChargeMultiplier: 30,
          superweaponInstantFillInTick: true,
          powerCooldownResetEveryTick: true,
          fullMapReveal: true,
          victoryScreenDisabled: true,
          enemyTargetPack: {
            inf: 6,
            at: 2,
            tankOrApc: 3,
            aa: 1,
            arty: 1,
            heli: 1,
            boatIfWater: 1,
            respawnDelaySec: 4,
            source: 'src/03-sim.js:2478-2483',
          },
          uiPanel: {
            tabs: ['Spawn', 'Enemy AI', 'God Mode'],
            spawnCategories: [
              'Super-Heavy & Bosses',
              'Infantry & Leaders',
              'Armor & Vehicles',
              'Air & Drones',
              'Naval',
              'Buildings (Instant)',
            ],
            batchSizes: [1, 5, 10],
            enemyModes: ['passive', 'defend', 'ai:0 (Easy)', 'ai:1 (Normal)', 'ai:2 (Hard)', 'ai:3 (Brutal)'],
            godToggles: ['Invincible', 'Inf Ammo', 'Inst Build'],
            godActions: ['Max Tech & Pow', 'Heal & Elite ★3', 'Delete Selected', 'Ride Missile', 'Save Setup', 'Rematch', 'Change nations…'],
            speedControls: ['Pause', 0.25, 1, 2, 4],
            weatherAndTimeControls: 'All CONDS except Random (filtered by map theme via condFits)',
            source: 'src/08-ui.js:2095-2105; src/08t-top10ui.js:150-345; src/03n-top10.js:991-1160',
          },
          source: 'src/03-sim.js:1107,2046,2147,2471-2483; src/03n-top10.js:585-609,991-1160',
        },
        notes: {
          extractionMethod: 'Extracted live from VM execution of src/01* + src/02* + src/03* + src/06z-keys.js; runtime formulas documented with exact file:line citations where not stored in static tables.',
        },
      };

      return { nations, units, buildings, economy, powers, rules };
    })()`,
    ctx
  );

  fs.mkdirSync(OUT_DIR, { recursive: true });

  const outputs = [
    ['nations.json', extracted.nations],
    ['units.json', extracted.units],
    ['buildings.json', extracted.buildings],
    ['economy.json', extracted.economy],
    ['powers.json', extracted.powers],
    ['rules.json', extracted.rules],
  ];

  console.log(`[extract_spec] Source: ${SOURCE_REPO} @ ${commit}`);
  console.log(`[extract_spec] Loaded ${loadedFiles.length} modules cleanly (0 fallbacks).`);

  for (const [filename, payload] of outputs) {
    const outPath = path.join(OUT_DIR, filename);
    const wrapped = { header, ...payload };
    const text = JSON.stringify(wrapped, null, 2) + '\n';
    fs.writeFileSync(outPath, text, 'utf8');
    console.log(`  wrote ${outPath} (${text.length.toLocaleString('en-US')} bytes)`);
  }
}

main();
