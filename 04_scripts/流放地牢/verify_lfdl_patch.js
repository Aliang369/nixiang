#!/usr/bin/env node
// LfdlMod.cpp `kPatchJsFmt` —— 游戏 JS 锚点与行为断言（正式包出包前/官方热更后必跑）
//
// 用法：
//   node 04_scripts/流放地牢/verify_lfdl_patch.js
//   node 04_scripts/流放地牢/verify_lfdl_patch.js --apk <apk>
//   node 04_scripts/流放地牢/verify_lfdl_patch.js --hot <设备拉取的 index.js>
//
// 默认 bundle 来源：正式包内 assets/assets/main/index.js；官方热更后用 --hot 指向
// 从设备热更目录拉取的新 index.js。新菜单版补丁 JS 位于私有 native/LfdlMod.cpp。
// 判据：输出 VERIFY_OK，退出码 0。
const assert = require('assert');
const fs = require('fs');
const path = require('path');
const vm = require('vm');
const zlib = require('zlib');

const root = path.resolve(__dirname, '..', '..');
const cppPath = path.join(
  root,
  'mod-menu',
  'mod-menu-games',
  'lfdl',
  'native',
  'LfdlMod.cpp',
);

function readOption(name) {
  const index = process.argv.indexOf(name);
  return index >= 0 ? process.argv[index + 1] : null;
}

const apkPath =
  readOption('--apk') ||
  path.join(root, '08_output', '流放地牢', '流放地牢_1.0_xgyx-releaseSigned.apk');
const hotPath = readOption('--hot');

// 最小 ZIP 读取：不依赖外部 unzip（Windows 下 Node 看不见 Git Bash 的 /usr/bin）
function readZipEntry(zipPath, entryName) {
  const fd = fs.openSync(zipPath, 'r');
  try {
    const size = fs.fstatSync(fd).size;
    const tailLen = Math.min(size, 65557);
    const tail = Buffer.alloc(tailLen);
    fs.readSync(fd, tail, 0, tailLen, size - tailLen);
    const eocdPos = tail.lastIndexOf(Buffer.from([0x50, 0x4b, 0x05, 0x06]));
    assert(eocdPos >= 0, `EOCD not found: ${zipPath}`);
    const cdSize = tail.readUInt32LE(eocdPos + 12);
    const cdOffset = tail.readUInt32LE(eocdPos + 16);
    const cd = Buffer.alloc(cdSize);
    fs.readSync(fd, cd, 0, cdSize, cdOffset);
    let p = 0;
    while (p + 46 <= cd.length) {
      assert.strictEqual(cd.readUInt32LE(p), 0x02014b50, 'bad central directory header');
      const method = cd.readUInt16LE(p + 10);
      const compSize = cd.readUInt32LE(p + 20);
      const nameLen = cd.readUInt16LE(p + 28);
      const extraLen = cd.readUInt16LE(p + 30);
      const commentLen = cd.readUInt16LE(p + 32);
      const localOffset = cd.readUInt32LE(p + 42);
      const name = cd.toString('utf8', p + 46, p + 46 + nameLen);
      if (name === entryName) {
        const lh = Buffer.alloc(30);
        fs.readSync(fd, lh, 0, 30, localOffset);
        const dataStart = localOffset + 30 + lh.readUInt16LE(26) + lh.readUInt16LE(28);
        const comp = Buffer.alloc(compSize);
        fs.readSync(fd, comp, 0, compSize, dataStart);
        return method === 0 ? comp : zlib.inflateRawSync(comp);
      }
      p += 46 + nameLen + extraLen + commentLen;
    }
    assert.fail(`zip entry not found: ${entryName}`);
  } finally {
    fs.closeSync(fd);
  }
}

function readBundle() {
  if (hotPath) return fs.readFileSync(hotPath, 'utf8');
  return readZipEntry(apkPath, 'assets/assets/main/index.js').toString('utf8');
}

const cpp = fs.readFileSync(cppPath, 'utf8');
const hot = readBundle();

const match = cpp.match(/static const char\* kPatchJsFmt = R"JS\(([\s\S]*?)\)JS";/);
assert(match, 'kPatchJsFmt raw string not found');

function moduleText(moduleName) {
  const marker = `System.register("chunks:///_virtual/${moduleName}.ts"`;
  const start = hot.indexOf(marker);
  assert(start >= 0, `${moduleName} module missing`);
  const next = hot.indexOf('System.register(', start + marker.length);
  return hot.slice(start, next >= 0 ? next : hot.length);
}

const systems = moduleText('SideScrollBattleSystems');
const clock = moduleText('FixedStepClock');
const ad = moduleText('SdkRewardAdGuard');
const world = moduleText('SideScrollBattleWorld');
const components = moduleText('CombatComponents');

assert(systems.includes('t("DamageApplicationSystem",class{update(t)'));
assert(/applyResolution\(t,e,[a-z],[a-z],[a-z]\)/.test(systems));
assert(systems.includes('t("DeathSystem",class{update(t)'));
assert(clock.includes('advance(t,e)'));
assert(clock.includes('maxFrameDeltaSeconds'));
assert(ad.includes('static async show(t,e,c,d)'));
assert(world.includes('fixedUpdate(t)'));
assert(world.includes('this.playerEntityId=u.id'));
assert(world.includes('this.damageSystem.update(m)'));
assert(components.includes('t("BattleActorComponent"'));
assert(components.includes('t("BattleHealthComponent"'));

class BattleActorComponent {
  constructor(team) {
    this.team = team;
  }
}

class BattleHealthComponent {
  constructor(currentHealth, maxHealth, currentShield = 0) {
    this.currentHealth = currentHealth;
    this.maxHealth = maxHealth;
    this.currentShield = currentShield;
    this.maxShield = currentShield;
    this.dead = false;
  }
}

class DamageApplicationSystem {
  applyResolution(_world, _hit, attacker, defender, resolution) {
    resolution.originalCalled = true;
    if (resolution.outcome === 'applied') {
      if (attacker) attacker.currentHealth = resolution.attackerHealthAfter;
      defender.currentHealth = resolution.defenderHealthAfter;
      defender.currentShield = resolution.defenderShieldAfter;
    }
  }
}

class DeathSystem {
  update() {}
}

class FixedStepClock {
  advance(dt, cb) {
    const clamped = Math.max(0, Math.min(dt, 0.25));
    if (cb) cb({ tick: 1, deltaSeconds: clamped });
    return { clamped, steps: clamped > 0 ? 1 : 0 };
  }
}

class SdkRewardAdGuard {
  static async show() {
    return false;
  }
}

class SideScrollBattleWorld {
  fixedUpdate() {}
}

const modules = new Map([
  ['chunks:///_virtual/CombatComponents.ts', { BattleActorComponent, BattleHealthComponent }],
  [
    'chunks:///_virtual/SideScrollBattleSystems.ts',
    { DamageApplicationSystem, DeathSystem },
  ],
  ['chunks:///_virtual/FixedStepClock.ts', { FixedStepClock }],
  ['chunks:///_virtual/SdkRewardAdGuard.ts', { SdkRewardAdGuard }],
  ['chunks:///_virtual/SideScrollBattleWorld.ts', { SideScrollBattleWorld }],
]);

const windowObject = {
  MOD: {
    feature1: false,
    feature2: false,
    feature3: false,
    feature4: false,
    feature5: false,
    ik: false,
    dmg: 1,
    spd: 1,
  },
};
const context = {
  window: windowObject,
  globalThis: windowObject,
  System: { entries: () => modules },
  setInterval: () => 1,
  clearInterval: () => {},
  Date,
  Math,
  Number,
  JSON,
  isFinite,
  console,
};

vm.createContext(context);
vm.runInContext(match[1], context, { filename: 'LfdlMod.patch.js' });

const playerActor = new BattleActorComponent('player');
const enemyActor = new BattleActorComponent('enemy');
const playerHealth = new BattleHealthComponent(100, 100, 20);
const enemyHealth = new BattleHealthComponent(80, 80, 15);
const entities = new Map([
  [
    1,
    {
      getComponent(component) {
        if (component === BattleActorComponent) return playerActor;
        if (component === BattleHealthComponent) return playerHealth;
        return null;
      },
    },
  ],
  [
    2,
    {
      getComponent(component) {
        if (component === BattleActorComponent) return enemyActor;
        if (component === BattleHealthComponent) return enemyHealth;
        return null;
      },
    },
  ],
]);
const battleWorld = new SideScrollBattleWorld();
battleWorld.playerEntityId = 1;
battleWorld.scene = {
  findEntityById(id) {
    return entities.get(id);
  },
};
battleWorld.fixedUpdate({});

function resolution(overrides = {}) {
  return {
    outcome: 'applied',
    finalDamage: 10,
    healthDamage: 10,
    appliedDamage: 10,
    overkillDamage: 0,
    shieldDamage: 0,
    universalShieldDamage: 0,
    elementShieldDamage: 0,
    elementShieldConsumptions: [],
    executionDamage: 0,
    executed: false,
    lifeStealHealing: 2,
    lifeStealBaseDamage: 4,
    revivalHealth: 0,
    attackerHealthAfter: 90,
    defenderHealthAfter: 70,
    defenderShieldAfter: 15,
    ...overrides,
  };
}

windowObject.MOD.feature1 = true;
const inv = resolution();
new DamageApplicationSystem().applyResolution(
  battleWorld,
  { sourceEntityId: 2, targetEntityId: 1 },
  enemyHealth,
  playerHealth,
  inv,
);
assert.strictEqual(inv.finalDamage, 0);
assert.strictEqual(inv.healthDamage, 0);
assert.strictEqual(inv.appliedDamage, 0);
assert.strictEqual(inv.shieldDamage, 0);
assert.strictEqual(inv.elementShieldDamage, 0);
assert.strictEqual(inv.lifeStealHealing, 0);
assert.strictEqual(inv.defenderHealthAfter, playerHealth.currentHealth);
assert.strictEqual(inv.defenderShieldAfter, playerHealth.currentShield);

windowObject.MOD.feature1 = false;
windowObject.MOD.dmg = 3;
const multiplied = resolution();
const enemyHealthBeforeMultiplier = enemyHealth.currentHealth;
new DamageApplicationSystem().applyResolution(
  battleWorld,
  { sourceEntityId: 1, targetEntityId: 2 },
  playerHealth,
  enemyHealth,
  multiplied,
);
assert.strictEqual(multiplied.finalDamage, 30);
assert.strictEqual(multiplied.healthDamage, 30);
assert.strictEqual(multiplied.appliedDamage, 30);
assert.strictEqual(multiplied.defenderHealthAfter, enemyHealthBeforeMultiplier - 30);

// 上限从 100 放宽到 1000：101 和 1000 必须真实进入倍率计算，超过 1000 仍回落。
function applyPlayerHit(multiplier, overrides = {}) {
  windowObject.MOD.dmg = multiplier;
  enemyHealth.currentHealth = enemyHealth.maxHealth;
  const hit = resolution(overrides);
  new DamageApplicationSystem().applyResolution(
    battleWorld,
    { sourceEntityId: 1, targetEntityId: 2 },
    playerHealth,
    enemyHealth,
    hit,
  );
  return hit;
}

const atOldMax = applyPlayerHit(100);
assert.strictEqual(atOldMax.finalDamage, 1000);
assert.strictEqual(atOldMax.healthDamage, 80);

const justAboveOldMax = applyPlayerHit(101);
assert.strictEqual(justAboveOldMax.finalDamage, 1010);
assert.strictEqual(justAboveOldMax.healthDamage, 80);
assert.strictEqual(justAboveOldMax.appliedDamage, 80);
assert.strictEqual(justAboveOldMax.overkillDamage, 930);
assert.strictEqual(justAboveOldMax.defenderHealthAfter, 0);

const atNewMax = applyPlayerHit(1000);
assert.strictEqual(atNewMax.finalDamage, 10000);
assert.strictEqual(atNewMax.healthDamage, 80);
assert.strictEqual(atNewMax.appliedDamage, 80);
assert.strictEqual(atNewMax.overkillDamage, 9920);
assert.strictEqual(atNewMax.defenderHealthAfter, 0);

const aboveNewMax = applyPlayerHit(1001);
assert.strictEqual(aboveNewMax.finalDamage, 10000);
assert.strictEqual(aboveNewMax.overkillDamage, 9920);

const belowMin = applyPlayerHit(0);
assert.strictEqual(belowMin.finalDamage, 10);
assert.strictEqual(belowMin.healthDamage, 10);

// 秒杀：玩家命中时把目标生命与护盾清零，且开启时不叠加伤害倍率
function applyKillHit(multiplier, overrides = {}) {
  windowObject.MOD.dmg = multiplier;
  enemyHealth.currentHealth = enemyHealth.maxHealth;
  enemyHealth.currentShield = 15;
  const hit = resolution(overrides);
  new DamageApplicationSystem().applyResolution(
    battleWorld,
    { sourceEntityId: 1, targetEntityId: 2 },
    playerHealth,
    enemyHealth,
    hit,
  );
  return hit;
}

windowObject.MOD.ik = true;
const killed = applyKillHit(1);
assert.strictEqual(killed.healthDamage, enemyHealth.maxHealth);
assert.strictEqual(killed.shieldDamage, enemyHealth.maxShield);
assert.strictEqual(killed.appliedDamage, enemyHealth.maxHealth + enemyHealth.maxShield);
assert.strictEqual(killed.defenderHealthAfter, 0);
assert.strictEqual(killed.defenderShieldAfter, 0);
assert.strictEqual(killed.overkillDamage, 0);

// 秒杀开启 + 倍率 1000：结果必须是秒杀数值，证明两条路径不叠乘
const killNoStack = applyKillHit(1000);
assert.strictEqual(killNoStack.finalDamage, enemyHealth.maxHealth + enemyHealth.maxShield);
assert.strictEqual(killNoStack.healthDamage, enemyHealth.maxHealth);
assert.strictEqual(killNoStack.defenderHealthAfter, 0);

// 秒杀开启时敌方打玩家不受影响（技能只对玩家来源生效）
const enemyHitOnKill = resolution();
new DamageApplicationSystem().applyResolution(
  battleWorld,
  { sourceEntityId: 2, targetEntityId: 1 },
  enemyHealth,
  playerHealth,
  enemyHitOnKill,
);
assert.strictEqual(enemyHitOnKill.healthDamage, 10);
assert.strictEqual(enemyHitOnKill.appliedDamage, 10);
assert.strictEqual(enemyHitOnKill.defenderHealthAfter, 70);

// 关闭秒杀后回到倍率路径
windowObject.MOD.ik = false;
const afterKillOff = applyKillHit(3);
assert.strictEqual(afterKillOff.healthDamage, 30);
assert.strictEqual(afterKillOff.defenderHealthAfter, enemyHealth.maxHealth - 30);

windowObject.MOD.spd = 3;
const speed = new FixedStepClock().advance(0.05, () => {});
assert(Math.abs(speed.clamped - 0.15) < 1e-9);

windowObject.MOD.feature4 = true;
Promise.resolve(SdkRewardAdGuard.show()).then((result) => {
  assert.strictEqual(result, true);

  windowObject.MOD.feature1 = true;
  playerHealth.currentHealth = 0;
  playerHealth.dead = true;
  new DeathSystem().update({});
  assert.strictEqual(playerHealth.currentHealth, playerHealth.maxHealth);
  assert.strictEqual(playerHealth.dead, false);

  console.log('VERIFY_OK');
}).catch((error) => {
  console.error(error);
  process.exitCode = 1;
});
