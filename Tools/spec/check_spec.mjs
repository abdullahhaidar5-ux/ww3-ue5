#!/usr/bin/env node
/**
 * WW3 RTS Spec Verification Script (P0)
 *
 * Sanity-checks C:\WW3_Build\Content\Data\Spec\*.json against:
 *  - Required header fields (sourceRepo, commit, extractedAt, sourceFiles)
 *  - Structural integrity across all 22 PLAYABLE nations
 *  - Live-game observations from ww3rts.pages.dev (US units, buildings, economy,
 *    power, directional armor, and Test Range settings)
 *
 * Prints PASS/FAIL per check and exits non-zero if any check fails.
 */

import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const __filename = fileURLToPath(import.meta.url);
const __dirname = path.dirname(__filename);
const PROJECT_ROOT = path.resolve(__dirname, '..', '..');
const SPEC_DIR = path.join(PROJECT_ROOT, 'Content', 'Data', 'Spec');

const REQUIRED_FILES = [
  'nations.json',
  'units.json',
  'buildings.json',
  'economy.json',
  'powers.json',
  'rules.json',
];

let passed = 0;
let failed = 0;

function check(label, condition, detail = '') {
  if (condition) {
    passed++;
    console.log(`PASS  ${label}${detail ? ' — ' + detail : ''}`);
  } else {
    failed++;
    console.error(`FAIL  ${label}${detail ? ' — ' + detail : ''}`);
  }
}

function eq(label, actual, expected) {
  check(label, actual === expected, `actual=${JSON.stringify(actual)}, expected=${JSON.stringify(expected)}`);
}

function loadJson(name) {
  const full = path.join(SPEC_DIR, name);
  if (!fs.existsSync(full)) {
    check(`File exists: ${name}`, false, `missing ${full}`);
    return null;
  }
  try {
    const data = JSON.parse(fs.readFileSync(full, 'utf8'));
    check(`Valid JSON: ${name}`, true, `${fs.statSync(full).size.toLocaleString('en-US')} bytes`);
    return data;
  } catch (err) {
    check(`Valid JSON: ${name}`, false, err.message);
    return null;
  }
}

function main() {
  console.log(`Checking spec files in ${SPEC_DIR}\n`);
  const docs = {};
  for (const f of REQUIRED_FILES) {
    docs[f] = loadJson(f);
  }
  if (Object.values(docs).some((d) => !d)) {
    console.error(`\nSummary: ${passed} passed, ${failed} failed`);
    process.exit(1);
  }

  // 1. Header checks
  for (const f of REQUIRED_FILES) {
    const h = docs[f].header;
    const ok =
      h &&
      typeof h.sourceRepo === 'string' &&
      h.sourceRepo.length > 0 &&
      typeof h.commit === 'string' &&
      /^[0-9a-f]{7,40}$/i.test(h.commit) &&
      typeof h.extractedAt === 'string' &&
      Array.isArray(h.sourceFiles) &&
      h.sourceFiles.length >= 9;
    check(`Header valid: ${f}`, ok, ok ? `${h.sourceRepo}@${h.commit.slice(0, 7)} (${h.sourceFiles.length} files)` : JSON.stringify(h));
  }

  const nations = docs['nations.json'];
  const units = docs['units.json'];
  const buildings = docs['buildings.json'];
  const economy = docs['economy.json'];
  const powers = docs['powers.json'];
  const rules = docs['rules.json'];

  // 2. Nations count & coverage
  eq('22 playable nations (nations.json count)', nations.count, 22);
  eq('22 playable nations (nations array length)', nations.nations.length, 22);
  eq('22 nations in units.json', Object.keys(units.nations).length, 22);
  eq('22 nations in buildings.json', Object.keys(buildings.byNation).length, 22);
  eq('22 nations in powers.json', Object.keys(powers.generalPowersByNation).length, 22);

  // Check every nation has non-empty roster and valid unit numbers
  let badUnits = 0;
  for (const n of nations.nations) {
    const nu = units.nations[n.key];
    if (!nu || nu.unitCount < 15) badUnits++;
    for (const u of Object.values(nu?.units || {})) {
      if (!u.name || !Number.isFinite(u.display.cost) || !Number.isFinite(u.display.hp) || u.display.hp <= 0) {
        badUnits++;
      }
    }
  }
  eq('All 22 nation unit tables have valid finite stats', badUnits, 0);

  // 3. Live-observed US unit checks (Encyclopedia display values)
  const us = units.nations.US?.units || {};
  const checkUnit = (key, exp) => {
    const u = us[key];
    check(`US unit exists: ${key}`, !!u, u ? u.name : 'missing');
    if (!u) return;
    if (exp.name !== undefined) eq(`US.${key}.name`, u.name, exp.name);
    if (exp.cost !== undefined) eq(`US.${key}.cost`, u.display.cost, exp.cost);
    if (exp.time !== undefined) eq(`US.${key}.trainTimeSec`, u.display.trainTimeSec, exp.time);
    if (exp.hp !== undefined) eq(`US.${key}.hp`, u.display.hp, exp.hp);
    if (exp.spd !== undefined) eq(`US.${key}.speed`, u.display.speed, exp.spd);
    if (exp.rng !== undefined) eq(`US.${key}.range`, u.display.range, exp.rng);
  };

  checkUnit('inf', { name: 'Marine Squad', cost: 150, time: 4, hp: 130, spd: 48, rng: 150 });
  checkUnit('at', { name: 'Javelin Team', cost: 300, hp: 119, rng: 190 });
  checkUnit('apc', { name: 'M1126 Stryker ICV', cost: 625, hp: 454 });
  checkUnit('tank', { name: 'M1 Abrams', cost: 825, time: 11, hp: 648, spd: 95, rng: 200 });
  checkUnit('arty', { name: 'M109 Paladin', cost: 900, hp: 302, rng: 420 });
  checkUnit('heli', { name: 'AH-64 Apache', cost: 1325, hp: 511, rng: 235 });
  checkUnit('jet', { name: 'F-35A Lightning', cost: 1650, hp: 397 });
  checkUnit('ship', { name: 'Arleigh Burke Destroyer', cost: 2250, hp: 1512, rng: 620 });
  checkUnit('overlord', { name: 'M1A3 Dreadnought', cost: 3475, hp: 2592 });

  // 4. Directional armor checks
  eq('Directional armor side multiplier (+20%)', rules.combatModifiers.directionalArmor.sideMult, 1.2);
  eq('Directional armor rear multiplier (+60%)', rules.combatModifiers.directionalArmor.rearMult, 1.6);
  eq('Directional armor front multiplier (-20%)', rules.combatModifiers.directionalArmor.frontMult, 0.8);
  eq('Cover standard damage reduction (35% => 0.65x)', rules.combatModifiers.cover.infantryDirectDmgMult['1'], 0.65);

  // 5. Economy & Power checks
  eq('Battle start money ($1,200)', economy.battleStart.startingCredits, 1200);
  eq('Battle HQ stipend (+$120/10s)', economy.battleStart.hqStipend10s, 120);
  eq('Battle starting power used (0)', economy.battleStart.startingPower.used, 0);
  eq('Battle starting power made (40 = HQ 10 + Gen 30)', economy.battleStart.startingPower.made, 40);
  eq('Mobile Power Plant power (+30)', economy.power.table.make.gen, 30);
  eq('US generator name', economy.power.generatorNamesByNation.US, 'Mobile Power Plant');
  eq('Outpost income (+$60/10s)', economy.territorialControl.nodes.outpost.income10s, 60);

  // 6. US Building checks (Encyclopedia + Battle)
  const usB = buildings.byNation.US || {};
  eq('US Command HQ cost ($2000)', usB.hq?.encyclopedia.cost, 2000);
  eq('US Command HQ HP (3000)', usB.hq?.encyclopedia.hp, 3000);
  eq('US Barracks cost ($500)', usB.barracks?.encyclopedia.cost, 500);
  eq('US Barracks HP (900)', usB.barracks?.encyclopedia.hp, 900);
  eq('US War Factory cost ($1200)', usB.factory?.encyclopedia.cost, 1200);
  eq('US War Factory HP (1400)', usB.factory?.encyclopedia.hp, 1400);
  eq('US Airfield cost ($1500)', usB.airfield?.encyclopedia.cost, 1500);
  eq('US Airfield power use (10)', usB.airfield?.powerUse, 10);
  eq('US Supply Depot cost ($600)', usB.depot?.encyclopedia.cost, 600);
  eq('US Patriot Battery name', usB.sam?.encyclopedia.name, 'Patriot Battery');
  eq('US Patriot Battery cost ($700)', usB.sam?.encyclopedia.cost, 700);
  eq('US Patriot Battery power use (8)', usB.sam?.powerUse, 8);
  eq('US Tomahawk Launch Center name', usB.uplink?.encyclopedia.name, 'Tomahawk Launch Center');
  eq('US Tomahawk Launch Center Encyclopedia cost ($2500)', usB.uplink?.encyclopedia.cost, 2500);
  eq('US Tomahawk Launch Center Battle cost ($5000)', usB.uplink?.battle.cost, 5000);
  eq('US Tomahawk Launch Center power use (20)', usB.uplink?.powerUse, 20);

  // 7. Powers, Momentum, Tech & Test Range checks
  eq('US Bounty power name (Combat Bonus)', powers.generalPowersByNation.US?.bounty?.name, 'Combat Bonus');
  eq('US Recon power name (Satellite Pass)', powers.generalPowersByNation.US?.recon?.name, 'Satellite Pass');
  eq('Momentum surge duration (20s)', powers.momentum.surgeDurationSec, 20);
  eq('Momentum surge dmg mult (+12%)', powers.momentum.surgeDamageMult, 1.12);
  eq('Asym Tech T2 Heavy Ground exists', powers.doctrineAndTech.asymTechLadder.forks.heavy.name, 'Heavy Ground');
  eq('Asym Tech T3 Total War exists', powers.doctrineAndTech.asymTechLadder.tiers['3'].name, 'Total War');
  eq('Test Range build speed multiplier (6x)', rules.testRangeSandbox.buildSpeedMultiplier, 6);
  eq('Test Range superweapon charge multiplier (30x)', rules.testRangeSandbox.superweaponChargeMultiplier, 30);
  eq('Test Range enemy respawn delay (4s)', rules.testRangeSandbox.enemyTargetPack.respawnDelaySec, 4);
  eq('Zealous morale never routs (rout=0)', rules.combatModifiers.moraleAndRout.styles.zeal.rout, 0);

  console.log(`\nSummary: ${passed} passed, ${failed} failed`);
  if (failed > 0) process.exit(1);
}

main();
