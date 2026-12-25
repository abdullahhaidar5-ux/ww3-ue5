// WW3 spec extractor: loads the browser build's simulation (_BrowserSource/ww3sim.js, the generated bundle of the
// 22 sim modules) inside a Node VM sandbox and dumps the real game tables into _Staging/ww3_spec_manifest.json.
// Read-only against _BrowserSource.
import fs from 'node:fs';
import vm from 'node:vm';
import path from 'node:path';

const SRC = 'C:/WW3_Build/_BrowserSource';
const OUT = 'C:/WW3_Build/_Staging/ww3_spec_manifest.json';
const simSrc = fs.readFileSync(path.join(SRC, 'ww3sim.js'), 'utf8');
const sb = { console: { log() {}, warn() {}, error() {} }, performance, setTimeout, clearTimeout };
sb.globalThis = sb;
vm.createContext(sb);
vm.runInContext(simSrc, sb, { filename: 'ww3sim.js' });
const W = sb.WW3;
const ev = expr => {
  const r = W.ev(`(()=>{try{return JSON.stringify(${expr})}catch(x){return null}})()`);
  return r == null ? null : JSON.parse(r);
};
const tables = JSON.parse(W.tables());

// ---------------------------------------------------------------- faction roster (21)
// Browser build: 22 playable nations (PLAYABLE). The Unreal edition ships 21: the 20 shared nations plus the
// NATO Coalition (the sim's hidden "EU" base row, which owns the NATO upgrades). Hamas/OB (the source's own rules
// forbid a real-group name for it) and South Korea are not part of the 21-nation Unreal roster.
const ROSTER = [
  { key: 'IR', id: 'iran', display: 'Iran / Karbala Vanguard', hero: { name: 'Ayatollah Mojtaba Khamenei', title: 'Supreme Leader', unit_key: 'cleric' } },
  { key: 'RS', id: 'hezbollah', display: 'Hezbollah', hero: { name: 'Sheikh Naim Qassem', title: 'Secretary-General', unit_key: 'cleric' } },
  { key: 'DW', id: 'houthis', display: 'Houthis (Ansarallah)', hero: { name: 'Abdel Malik Al-Houthi', title: 'Leader of the Revolution', unit_key: 'cleric' } },
  { key: 'KP', id: 'north_korea', display: 'North Korea', hero: { name: 'Kim Jong Un', title: 'Dear Leader', unit_key: 'cleric' } },
  { key: 'EU', id: 'nato', display: 'NATO Coalition', hero: null },
  { key: 'RV', id: 'kataib_hezbollah', display: 'Kataib Hezbollah', hero: null },
  { key: 'US', id: 'usa', display: 'United States', hero: null },
  { key: 'GB', id: 'uk', display: 'United Kingdom', hero: null },
  { key: 'FR', id: 'france', display: 'France', hero: null },
  { key: 'DE', id: 'germany', display: 'Germany', hero: null },
  { key: 'IL', id: 'israel', display: 'Israel', hero: null },
  { key: 'UA', id: 'ukraine', display: 'Ukraine', hero: null },
  { key: 'RU', id: 'russia', display: 'Russia', hero: null },
  { key: 'CN', id: 'china', display: 'China', hero: null },
  { key: 'IN', id: 'india', display: 'India', hero: null },
  { key: 'JP', id: 'japan', display: 'Japan', hero: null },
  { key: 'PK', id: 'pakistan', display: 'Pakistan', hero: null },
  { key: 'SA', id: 'saudi_arabia', display: 'Saudi Arabia', hero: null },
  { key: 'AE', id: 'uae', display: 'United Arab Emirates', hero: null },
  { key: 'TR', id: 'turkey', display: 'Turkey', hero: null },
  { key: 'EG', id: 'egypt', display: 'Egypt', hero: null },
];

const HEROES = ev('HEROES') || {};
const UPLINK = ev('UPLINK') || {};
const SW_NAME = ev('SW_NAME') || {};
const SW_CHARGE = ev('SW_CHARGE'), SW_COST = ev('SW_COST'), SW_REQ = ev('SW_REQ');
const POWER = ev('POWER');
const ECON = ev('ECON') || {};
const ECON_RATE = ev('ECON_RATE');
const MSTYLES = ev('MSTYLES');
const MORALE_STYLE = ev('MORALE_STYLE');
const WEATHER = ev('WEATHER');
const DIFF = ev('DIFF');
const PERS = ev('PERS');
const VS = ev('VS');
const TOD = { day_len_units: ev('TOD_DAY'), hour_anchors: ev('TOD_HA'), tint_anchors: ev('TOD_TA') };
const portraits = fs.readdirSync(path.join(SRC, 'art/portraits')).filter(f => f.endsWith('.webp')).map(f => f.replace('.webp', ''));
const audioStems = new Set();
(function walk(d) { if (!fs.existsSync(d)) return; for (const e of fs.readdirSync(d, { withFileTypes: true })) { const p = path.join(d, e.name); if (e.isDirectory()) walk(p); else if (e.name.endsWith('.uasset')) audioStems.add(e.name.replace('.uasset', '')); } })('C:/WW3_Build/Content/Audio');

// ---------------------------------------------------------------- unit/building mapping helpers
const SPEED_SCALE = 1; // sim units are px/s on a 3200x2200 field; UE converts in C++ (WorldScale)
const ROF_FIELD = 'rof';
function category(u) {
  if (u.dom === 'air') return 'aircraft';
  if (u.dom === 'naval') return 'naval';
  if (u.cls === 'inf' || u.cls === 'hero' || u.cls === 'hacker') return 'infantry';
  return 'vehicle';
}
const MESH_BY_KIND = { harv: 'truck', ammot: 'm_ural', dozer: 'm_jd550', tank: 'tank', dtank: 'tank', arty: 'm_msta', darty: 'm_msta', krb: 'm_msta', bmt: 'm_msta',
  aa: 'sam', dsam: 'sam', idome: 'sam', jeep: 'm_humvee', raidlead: 'technical', atgm: 'm_humvee', ew: 'm_m35', cbr: 'm_m35', atk: 'technical', fpvt: 'technical',
  drone: 'drone', tb2: 'drone', heli: 'heli', airlift: 'm_uh60', jet: 'jet', boat: 'boat', fast: 'boat', lander: 'boat', minel: 'boat', sweep: 'boat',
  sub: 'm_subw', ship: 'ship', hero: 'hero', champ: 'hero', cleric: 'hero' };
const FALLBACK_SHAPE = { infantry: 'Cylinder', vehicle: 'Cube', aircraft: 'Cone', naval: 'Cube', building: 'Cube' };
const MESH_BLD = { hq: 'b_hq', barracks: 'b_barr', factory: 'b_fact', airfield: 'b_pad', shipyard: 'b_dock', turret: 'b_turret', sam: 'sam', radio: 'b_radar',
  uplink: 'b_radar', gen: 'b_crane', depot: 'container', econ: 'tent', tunnel: 'sandbag', fort: 'sandbag', coast: 'sam', garrison: 'b_barr' };
function audioCue(fac, u, cat) {
  if (cat === 'infantry') return audioStems.has(fac) ? `/Game/Audio/Music/${fac}` : `/Game/Audio/Music/US`;
  if (cat === 'aircraft') return u.cls === 'heli' || u.cls === 'drone' ? '/Game/Audio/Music/heli' : '/Game/Audio/Music/jet';
  if (cat === 'naval') return '/Game/Audio/Music/rumble';
  if (u.cls === 'harv' || u.cls === 'dozer' || u.cls === 'ammot') return '/Game/Audio/Music/truck';
  return '/Game/Audio/Music/tank';
}
const portraitFor = fac => {
  const p = portraits.find(x => x === `${fac}_leader0`) || portraits.find(x => x.startsWith(fac + '_')) || null;
  return p ? `/Game/ImportedFromBrowser/Textures/art/portraits/${p}` : `/Game/ImportedFromBrowser/Textures/menu-world`;
};
function weaponOf(u) {
  const armed = !u.noAttack && (u.dmg || 0) > 0;
  return { type: u.wpn || (armed ? 'gun' : 'none'), damage: armed ? u.dmg : 0, range: armed ? (u.rng || 0) : 0, cooldown_sec: armed ? Number(u[ROF_FIELD] || 1) : 0,
    splash: u.splash || 0, anti_air: u.aa || 0, min_range: u.minr || 0 };
}
function techTier(req, blds) {
  let t = 1, cur = req, guard = 0;
  while (cur && guard++ < 8) { t++; cur = blds[cur] ? blds[cur].req : null; }
  return t;
}

const errors = [];
const factions = [];
for (const R of ROSTER) {
  const F = ev(`(()=>{const f=FACTIONS['${R.key}'];return f?{code:f.code,name:f.name,color:f.color,lang:f.lang,music:f.music,doctrine:f.doctrine,doctrineName:f.doctrineName,docShort:f.docShort,mods:f.mods,special:f.special,sup:f.sup,moraleStyle:f.moraleStyle}:null})()`);
  if (!F) { errors.push(`faction ${R.key} missing in FACTIONS`); continue; }
  const rules = JSON.parse(W.rules(R.key));
  const blds = rules.blds || {};
  const units = Object.entries(rules.units).map(([k, u]) => {
    const cat = category(u);
    const tierReq = u.req || (u.from && u.from !== 'hq' ? u.from : null);
    return {
      key: k, name: u.name, category: cat, cls: u.cls, domain: u.dom, produced_at: u.from || null, requires: u.req || null,
      tech_tier: Math.min(4, techTier(tierReq, blds)),
      cost_funds: u.cost, build_time_sec: u.time, power_delta: 0, pop: u.pop ?? 1, limit: u.limit || 0,
      hp: u.hp, armor: u.armor, speed: u.spd, vision: u.vis || 0, radius: u.r || 0,
      weapon: weaponOf(u),
      aura: u.aura || null, flags: { no_attack: !!u.noAttack, leader: !!u.lead, camo: !!u.camo, decoy: !!u.fake },
      mesh_key: `/Game/ImportedFromBrowser/Models/${MESH_BY_KIND[k] || MESH_BY_KIND[u.cls] || (cat === 'infantry' ? 'soldier' : cat === 'aircraft' ? 'jet' : cat === 'naval' ? 'boat' : 'tank')}`,
      mesh_fallback: FALLBACK_SHAPE[cat],
      texture_key: portraitFor(R.key),
      audio_cue_key: audioCue(R.key, u, cat),
    };
  });
  const buildings = Object.entries(blds).filter(([k]) => k !== 'garrison').map(([k, b]) => ({
    key: k, name: b.name, category: 'building', requires: b.req || null, tech_tier: Math.min(4, techTier(b.req, blds)),
    cost_funds: b.cost, build_time_sec: b.time,
    power_delta: ((POWER.make || {})[k] || 0) - ((POWER.use || {})[k] || 0),
    hp: b.hp, armor: b.armor || 'bld', speed: 0, footprint: b.size, shore_only: !!b.shore,
    weapon: { type: b.wpn || 'none', damage: b.dmg || 0, range: b.rng || 0, cooldown_sec: b.dmg ? Number(b.rof || 1) : 0, splash: 0, anti_air: b.aa || 0, min_range: 0 },
    produces: rules.units ? Object.entries(rules.units).filter(([, u]) => u.from === k).map(([uk]) => uk) : [],
    desc: b.desc || '',
    mesh_key: `/Game/ImportedFromBrowser/Models/${MESH_BLD[k] || 'crate'}`, mesh_fallback: 'Cube',
    texture_key: portraitFor(R.key), audio_cue_key: '/Game/Audio/Music/rumble',
  }));
  const heroDefault = HEROES[R.key] ? { name: HEROES[R.key][0], title: 'Special Forces', unit_key: 'hero', ability: HEROES[R.key][1] } : { name: `${F.name} Commander`, title: 'Commander', unit_key: 'hero', ability: 'rally' };
  const hero = R.hero ? Object.assign({ ability: 'leader', fearless_aura: true, special_forces: heroDefault.name }, R.hero) : heroDefault;
  const sup = F.sup || {};
  factions.push({
    key: R.key, id: R.id, name: R.display, sim_name: F.name, color: F.color, language: F.lang, music_theme: F.music,
    flag_id: `Flag_${R.key}`, flag_texture_key: `/Game/ImportedFromBrowser/Flags/T_Flag_${R.key}`, portrait_texture_key: portraitFor(R.key),
    hero,
    passive_bonus: { doctrine: F.doctrineName || '', summary: F.docShort || '', description: F.doctrine || '', modifiers: F.mods || {} },
    morale_style: { key: MORALE_STYLE[R.key] || 'home', ...(MSTYLES[MORALE_STYLE[R.key] || 'home'] || {}) },
    superweapon: { name: SW_NAME[R.key] || sup.name || 'Strike Salvo', legacy_name: sup.name || '', building_key: 'uplink', building_name: (UPLINK[R.key] || [blds.uplink?.name || 'Strike Center'])[0],
      charge_sec: sup.charge || SW_CHARGE, cost_funds: SW_COST, requires: SW_REQ, salvo_count: sup.n || 1, damage: sup.dmg || 0, radius: sup.r || 0, spread: sup.spread || 0, style: sup.style || 'salvo' },
    economy_building: ECON[R.key] || blds.econ?.name || null,
    upgrades: Object.entries(rules.upg || {}).map(([k, u]) => ({ key: k, name: u.name, cost_funds: u.cost, research_time_sec: u.time, requires: u.req, desc: u.desc })),
    general_powers: (rules.powers || []).map(p => ({ key: p.k, name: p.name, desc: p.desc })),
    ai_build_order: rules.build_order || [],
    units, buildings,
  });
}

// suppression thresholds pulled from the sim source text
const suppNums = [...simSrc.matchAll(/u\.supp\s*(?:>|>=)\s*([0-9.]+)/g)].map(m => +m[1]);
const manifest = {
  schema: 'ww3_spec_manifest/1',
  generated_at: new Date().toISOString(),
  source: { dir: SRC, sim_bundle: 'ww3sim.js', sim_header: simSrc.split('\n')[0], browser_playable_nations: tables.nations.map(n => n.key) },
  roster_note: '21 Unreal factions = 20 nations shared with the browser PLAYABLE list + NATO Coalition (sim base row EU). Browser-only OB and KR are excluded.',
  world: { map_w: 3200, map_h: 2200, cell: 40, ue_units_per_sim_px: 10 },
  factions,
  systems: {
    economy: { start_funds: 3000, currency: 'Funds', supply_truck: 'harv', econ_building_income_rate: ECON_RATE, power: { make: POWER.make, use: POWER.use, captured_plant: POWER.plant, low_power_disables: Object.keys(POWER.use) },
      income_tick_sec: 1, hq_trickle_per_sec: 4, supply_truck_load: 150, supply_trip_sec: 22 },
    tech_tiers: [
      { tier: 1, unlocks: ['hq', 'barracks', 'gen', 'depot'] },
      { tier: 2, requires: 'barracks', unlocks: ['factory', 'shipyard', 'turret', 'sam', 'coast', 'tunnel', 'radio'] },
      { tier: 3, requires: 'factory', unlocks: ['airfield', 'econ', 'fort', 'uplink'] },
      { tier: 4, requires: 'airfield', unlocks: ['superweapon_charge'] },
    ],
    morale: { styles: MSTYLES, nation_style: MORALE_STYLE, max_morale: 100,
      suppression: { suppressed_at: 0.4, pinned_at: suppNums.length ? Math.max(...suppNums.filter(n => n <= 1)) : 0.75, last_stand_supp: 0.75, recover_per_sec: 0.12, observed_thresholds: [...new Set(suppNums)] },
      rout_rule: 'side routs below morale_style.rout share of enemy strength (0 = never)' },
    weather: { kinds: WEATHER, cycle_sec: 420, change_chance: 0.35 },
    day_night: { ...TOD, cycle_sec: 1440, start_hour: 7, sun_pitch_noon_deg: -70, sun_pitch_night_deg: 12 },
    damage_matrix: VS,
    skirmish_ai: { difficulties: DIFF, personalities: PERS, default_build_order: ev('BUILD_ORDER'),
      wave_priority: ['tank', 'inf', 'at', 'arty', 'aa', 'heli', 'jet'], first_wave_sec: DIFF ? DIFF[1].first : 270 },
  },
};

// ---------------------------------------------------------------- GATE 2A validation
const REQ_UNIT = ['cost_funds', 'build_time_sec', 'power_delta', 'hp', 'armor', 'speed', 'weapon', 'mesh_key', 'texture_key', 'audio_cue_key'];
const REQ_WPN = ['damage', 'range', 'cooldown_sec'];
const REQ_FAC = ['key', 'name', 'hero', 'passive_bonus', 'flag_id', 'superweapon', 'units', 'buildings'];
for (const f of factions) {
  for (const k of REQ_FAC) if (f[k] == null || f[k] === '') errors.push(`${f.key}.${k} missing`);
  if (!f.hero?.name) errors.push(`${f.key}.hero.name missing`);
  if (!f.superweapon?.name) errors.push(`${f.key}.superweapon.name missing`);
  for (const e of [...f.units, ...f.buildings]) {
    for (const k of REQ_UNIT) if (e[k] == null || e[k] === '' || (typeof e[k] === 'number' && Number.isNaN(e[k]))) errors.push(`${f.key}.${e.key}.${k} missing`);
    for (const k of REQ_WPN) if (typeof e.weapon?.[k] !== 'number' || Number.isNaN(e.weapon[k])) errors.push(`${f.key}.${e.key}.weapon.${k} missing`);
  }
  const cats = new Set(f.units.map(u => u.category));
  for (const c of ['infantry', 'vehicle', 'aircraft', 'naval']) if (!cats.has(c)) errors.push(`${f.key} has no ${c} units`);
}
const must = ['IR', 'RS', 'DW', 'KP', 'EU'];
for (const m of must) if (!factions.find(f => f.key === m)) errors.push(`required faction ${m} missing`);
fs.writeFileSync(OUT, JSON.stringify(manifest, null, 1));
const reparsed = JSON.parse(fs.readFileSync(OUT, 'utf8'));
const summary = { out: OUT, bytes: fs.statSync(OUT).size, factions: reparsed.factions.length, units: reparsed.factions.reduce((a, f) => a + f.units.length, 0),
  buildings: reparsed.factions.reduce((a, f) => a + f.buildings.length, 0), missing_fields: errors.length, errors: errors.slice(0, 30),
  gate_2a: reparsed.factions.length === 21 && errors.length === 0 ? 'PASS' : 'FAIL' };
console.log(JSON.stringify(summary, null, 1));
process.exit(summary.gate_2a === 'PASS' ? 0 : 1);
