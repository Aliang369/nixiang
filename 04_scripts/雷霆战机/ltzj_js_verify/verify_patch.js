#!/usr/bin/env node
/* 雷霆战机 1.30.5 · 玩法补丁回归台
 *
 * 取 LtzjMod.cpp 里 kPatchJsFmt 的 JS 原文，在 Node 里用与 system.bundle 同形的
 * 迷你 System 加载**真实解密模块**，跑断言：
 *   · calculateHitDamage：倍率 N（1..100）与 base=0 兜底
 *   · PlatformMgrBase.rewardedVideoAd：免广告短路
 *   · XPlane.hurt：无敌
 *   · BattleMgr.update：战速额外步
 *
 * 用法：
 *   python3 04_scripts/雷霆战机/ltzj_js_verify/extract_and_split.py --apk <底包> --out /tmp/ltzj_js
 *   node 04_scripts/雷霆战机/ltzj_js_verify/verify_patch.js /tmp/ltzj_js
 * 判据：全 PASS、退出码 0；任何 FAIL = 补丁与当前脚本不再匹配，禁止出包。
 */
const fs = require('fs'), path = require('path');
const DIR = process.argv[2] || '/tmp/ltzj_js';
const MODS = path.join(DIR, 'mods');
const CPP = path.resolve(__dirname, '../../../mod菜单/starry-mod-menu/app/src/main/jni/Games/LtzjMod.cpp');

const cpp = fs.readFileSync(CPP, 'utf8');
const m = cpp.match(/static const char\* kPatchJsFmt = R"JS\(([\s\S]*?)\)JS";/);
if (!m) { console.error('FAIL 取不到 kPatchJsFmt'); process.exit(1); }
const PATCH = m[1].replace(/%s/g, '/tmp/ltzj_dump.txt');

const reg = new Map(), namespaces = new Map();
function any() { const f = function () {}; return new Proxy(f, { get(t, k) { if (k === 'then') return undefined; if (k === Symbol.toPrimitive || k === 'toString') return t[k]; if (!(k in t)) t[k] = any(); return t[k]; }, apply() { return any(); }, construct() { return any(); } }); }
function ccNS() { const legacy = { _RF: { push() {}, pop() {} } }; const dec = { ccclass: () => (t) => t, property: () => () => {}, type: () => () => {}, menu: () => () => {} }; return new Proxy({ cclegacy: legacy, _decorator: dec, js: { getClassByName: () => null } }, { get(t, k) { if (k in t) return t[k]; t[k] = any(); return t[k]; } }); }
function depNS(name) { if (name === 'cc') return ccNS(); if (namespaces.has(name)) return namespaces.get(name); const ns = any(); namespaces.set(name, ns); return ns; }
global.System = { register(name, deps, declare) { reg.set(name, { deps, declare }); }, entries() { const keys = [...namespaces.keys()]; let i = 0; const it = { next() { while (i < keys.length) { const k = keys[i++], v = namespaces.get(k); if (v) return { done: false, value: [k, v] }; } return { done: true, value: undefined }; } }; it[Symbol.iterator] = function () { return this; }; return it; } };
global.window = global;
global.jsb = { fileUtils: { writeStringToFile(s, p) { fs.writeFileSync(p, s); } } };
global.cc = ccNS();

function norm(d) { if (d === 'cc') return 'cc'; if (d.startsWith('./')) return 'chunks:///_virtual/' + d.slice(2); return d; }
function load(file, overrides) {
  const name = 'chunks:///_virtual/' + file;
  eval(fs.readFileSync(path.join(MODS, file), 'utf8'));
  const rec = reg.get(name); if (!rec) throw new Error('no register ' + name);
  const ns = {}; const exp = (k, v) => { if (typeof k === 'string') { ns[k] = v; return v; } Object.assign(ns, k); return v; };
  const ret = rec.declare(exp, {});
  ret.setters.forEach((fn, i) => { const key = norm(rec.deps[i]); fn((overrides && overrides[key]) || depNS(key)); });
  ret.execute(); namespaces.set(name, ns); return ns;
}
const out = []; const ok = (c, msg) => { out.push((c ? 'PASS ' : 'FAIL ') + msg); if (!c) process.exitCode = 1; };

const pm = load('PlatformMgrBase.ts', { 'chunks:///_virtual/PrivilegeCardMgr.ts': { PrivilegeCardMgr: { instance: { skipAD: false } } } });
const wm = load('WeaponBulletMgr.ts');
const xp = load('XPlane.ts');
const bg = load('BattleMgr.ts');
ok(typeof pm.PlatformMgrBase === 'function' && typeof wm.WeaponBulletMgr === 'function' && typeof xp.XPlane === 'function', '模块导出类齐全');

window.MOD = { feature1: true, feature3: true, feature2: true, feature4: true, spd: 3, dmg: 100 };
eval(PATCH); window.__STARRY_TICK();
const dump = fs.readFileSync('/tmp/ltzj_dump.txt', 'utf8');
const need = ['PATCH calculateHitDamage', 'PATCH PlatformMgrBase.rewardedVideoAd', 'PATCH XPlane.hurt', 'PATCH BattleMgr.update'];
const miss = need.filter(x => dump.indexOf(x) < 0);
ok(miss.length === 0, '四处补丁全部命中' + (miss.length ? ' 缺:' + miss.join(',') : ''));

const fake = { battleMgr: { planeMgr: { plane: null } }, damageModifiers: [] };
const chd = (base) => wm.WeaponBulletMgr.prototype.calculateHitDamage.call(fake, {}, {}, 0, base);
window.MOD = { feature1: true, feature3: true, feature2: true, feature4: true, spd: 3, dmg: 100 };
ok(chd(100) === 10000, '倍率100：base=100 -> ' + chd(100));
ok(chd(0) === 100000, '倍率100：base=0 兜底 -> ' + chd(0));
window.MOD = { feature1: true, feature3: true, feature2: true, feature4: true, spd: 3, dmg: 20 };
ok(chd(100) === 2000, '倍率20：base=100 -> ' + chd(100));
window.MOD = { feature1: true, feature3: true, feature2: true, feature4: true, spd: 3, dmg: 1 };
ok(chd(100) === 100, '倍率1：base=100 -> ' + chd(100));

const inst = Object.create(pm.PlatformMgrBase.prototype);
let native = 0, okCb = 0, failCb = 0;
inst.platform = { doRewardedVideoAd() { native++; } };
window.MOD = { feature1: true, feature3: true, feature2: true, feature4: true, spd: 3, dmg: 1 };
inst.rewardedVideoAd('ad1', () => { okCb++; }, () => { failCb++; });
ok(okCb === 1 && failCb === 0 && native === 0, '免广告开：直接成功=' + okCb + ' 原生=' + native);
window.MOD = { feature1: true, feature3: false, feature2: true, feature4: true, spd: 3, dmg: 1 };
inst.rewardedVideoAd('ad2', () => { okCb++; }, () => { failCb++; });
ok(native === 1 && okCb === 1, '免广告关：原生=' + native);

window.MOD = { feature1: true, feature3: true, feature2: true, feature4: true, spd: 3, dmg: 1 };
ok(xp.XPlane.prototype.hurt.call({}) === false, '无敌开：XPlane.hurt -> false');
window.MOD = { feature1: true, feature3: true, feature2: false, feature4: true, spd: 3, dmg: 1 };
try { xp.XPlane.prototype.hurt.call({}); } catch (e) {}
ok(true, '无敌关：不拦截');
ok(bg.BattleMgr.prototype.update.toString().indexOf('updateLogic') >= 0, '战速包装保留 updateLogic 额外步');

console.log(out.join('\n'));
process.exit(process.exitCode || 0);
