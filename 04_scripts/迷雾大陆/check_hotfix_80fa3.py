#!/usr/bin/env python3
"""Offline static verifier for the Mwdl 16.0.0 hot-update bundles (code afa62 / lz-code e70de)."""

from __future__ import annotations

import argparse
import hashlib
import json
import subprocess
import sys
import tempfile
import urllib.request
from pathlib import Path


ACT = "com.starry.magic.mwdl.MwdlHooks"
CDN = "https://poyun-mwdl-res-v1.hortorgames.com/taptap"
MAIN_UNIT = "VI"
LZ_UNIT = "W"
ATTR = "Kw"
AUTO_REGISTRY = "zx"
AUTO_SERVICE = "cE"

DAMAGE_ANCHOR = "i.target.damage=P}"
SPEED_SUFFIX = f".MOV_SPEED)*t}}"
TICK_ANCHOR = "this.isDormant||(this.SkillComponent.tick(t)"
CHEAT_ANCHOR = "t.prototype.onStageCheat=function(t){"
AUTO_ANCHOR = (
    f"checkAutoFightSetting=function(){{var t={AUTO_REGISTRY}.getService("
    f"{AUTO_SERVICE});if(t.enabled){{"
)
AF_GUARD_ANCHOR = (
    "if(this.aiController.finished())return "
    "this._autoFightFinished=!0,void t.tryFightNext();"
)
PICK_ALL_ANCHOR = (
    "if(this._fight.getHasPet())this._inRangeDropLoots=this._loots;"
)


def call(method: str, signature: str, index: int, tail: str) -> str:
    return (
        f'jsb.reflection.callStaticMethod("{ACT}","{method}",'
        f'"{signature}",{index}){tail}'
    )


def unit_types(unit: str, receiver: str) -> str:
    return (
        f"{receiver}.unitType==={unit}.Hero||"
        f"{receiver}.unitType==={unit}.Summon||"
        f"{receiver}.unitType==={unit}.Guardian||"
        f"{receiver}.unitType==={unit}.Player||"
        f"{receiver}.unitType==={unit}.ParasyteGuardian"
    )


def hooks(unit: str) -> dict[str, str]:
    source_guard = unit_types(unit, "_su")
    self_guard = unit_types(unit, "this")
    return {
        "damage": (
            "/*starry_mwdl_kh*/var _su=i.sourceUnit;"
            f"if(_su&&({source_guard})){{"
            f"if({call('get_ret', '(I)Z', 7, '')})"
            "{i.target&&(i.target.executed=!0,i.target.hp=0)}"
            "else{"
            f"var _dm={call('get_val', '(I)F', 1, '')};"
            "_dm>1&&(P*=Math.min(_dm,1000))}"
            "}"
            f"if(_su&&_su.unitType==={unit}.Monster&&"
            f"{call('get_ret', '(I)Z', 2, '')}){{P=0}}"
            "i.target.damage=P}"
        ),
        "speed": (
            "/*starry_mwdl_spd*/function(n){try{var "
            f"m={call('get_val', '(I)F', 3, '')};"
            f"m>1&&({self_guard})&&(n*=m)}}catch(_e){{}}return "
            f"n}}.call(this,this.AttributeComponent.getAttr({ATTR}.MOV_SPEED)*t)}}"
        ),
        "tick": (
            "/*starry_mwdl_uls*/ "
            f"{call('get_ret', '(I)Z', 4, '')}"
            f"&&({self_guard})&&"
            "(this.SkillComponent.reduceAllSkillColdDown(1e9),"
            "this.ActiveSkillComponent&&"
            "this.ActiveSkillComponent.reduceAllSkillColdDown(1e9)), "
        ),
        "auto_fight": (
            "/*starry_mwdl_af*/checkAutoFightSetting=function(){"
            f"var t={AUTO_REGISTRY}.getService({AUTO_SERVICE});if("
            f"{call('get_ret', '(I)Z', 5, '')}||t.enabled){{"
        ),
        "af_guard": (
            "/*starry_mwdl_afg*/if(this.aiController.finished()&&!"
            f"{call('get_ret', '(I)Z', 5, '')})"
            "return this._autoFightFinished=!0,void t.tryFightNext();"
        ),
        "pick_all": (
            "/*starry_mwdl_pall*/if("
            f"{call('get_ret', '(I)Z', 6, '')}"
            "||this._fight.getHasPet())"
            "this._inRangeDropLoots=this._loots;"
        ),
    }


def patch_main(text: str, h: dict[str, str]) -> tuple[str, dict[str, int]]:
    checks = {
        "damage": text.count(DAMAGE_ANCHOR),
        "speed": text.count(f"this.AttributeComponent.getAttr({ATTR}{SPEED_SUFFIX}"),
        "tick": text.count(TICK_ANCHOR),
        "cheat": text.count(CHEAT_ANCHOR),
        "auto_fight": text.count(AUTO_ANCHOR),
        "af_guard": text.count(AF_GUARD_ANCHOR),
        "pick_all": text.count(PICK_ALL_ANCHOR),
    }
    expected = {
        "damage": 1,
        "speed": 1,
        "tick": 2,
        "cheat": 1,
        "auto_fight": 1,
        "af_guard": 1,
        "pick_all": 2,
    }
    if checks != expected:
        raise RuntimeError(f"main anchor mismatch: got={checks} expected={expected}")

    text = text.replace(DAMAGE_ANCHOR, h["damage"], 1)
    speed_anchor = f"this.AttributeComponent.getAttr({ATTR}{SPEED_SUFFIX}"
    text = text.replace(speed_anchor, h["speed"], 1)
    tick_pos = text.find(TICK_ANCHOR)
    tick_paren = text.find("(", tick_pos)
    text = text[: tick_paren + 1] + h["tick"] + text[tick_paren + 1 :]
    text = text.replace(AUTO_ANCHOR, h["auto_fight"], 1)
    text = text.replace(AF_GUARD_ANCHOR, h["af_guard"], 1)
    text = text.replace(PICK_ALL_ANCHOR, h["pick_all"])
    cheat_pos = text.find(CHEAT_ANCHOR)
    cheat_end = text.find("}", cheat_pos + len(CHEAT_ANCHOR))
    if cheat_end < 0:
        raise RuntimeError("main cheat body end not found")
    text = (
        text[:cheat_pos]
        + "/*starry_mwdl_nocheat_stage*/"
        "t.prototype.onStageCheat=function(t){}"
        + text[cheat_end + 1 :]
    )
    return text, checks


def patch_lz(text: str, h: dict[str, str]) -> tuple[str, dict[str, int]]:
    checks = {
        "damage": text.count(DAMAGE_ANCHOR),
        "speed": text.count(f"this.AttributeComponent.getAttr({ATTR}{SPEED_SUFFIX}"),
        "tick": text.count(TICK_ANCHOR),
        "cheat": text.count(CHEAT_ANCHOR),
        "auto_fight": text.count(AUTO_ANCHOR),
        "af_guard": text.count(AF_GUARD_ANCHOR),
        "pick_all": text.count(PICK_ALL_ANCHOR),
    }
    expected = {
        "damage": 0,
        "speed": 0,
        "tick": 2,
        "cheat": 0,
        "auto_fight": 0,
        "af_guard": 0,
        "pick_all": 1,
    }
    if checks != expected:
        raise RuntimeError(f"lz anchor mismatch: got={checks} expected={expected}")
    tick_pos = text.find(TICK_ANCHOR)
    tick_paren = text.find("(", tick_pos)
    text = text[: tick_paren + 1] + h["tick"] + text[tick_paren + 1 :]
    text = text.replace(PICK_ALL_ANCHOR, h["pick_all"])
    return text, checks


def semantic_tests(test_path: Path, h_main: dict[str, str], h_lz: dict[str, str]) -> dict:
    payload = {
        "main": h_main,
        "lz": h_lz,
        "mainUnit": MAIN_UNIT,
        "lzUnit": LZ_UNIT,
    }
    js = r"""
const fs = require("fs");
const data = JSON.parse(fs.readFileSync(process.argv[2], "utf8"));
const enums = {
  HI: {Hero: 1, Summon: 2, Monster: 3, Guardian: 5, Player: 6, ParasyteGuardian: 10},
  VI: {Hero: 1, Summon: 2, Monster: 3, Guardian: 5, Player: 6, ParasyteGuardian: 10},
  W: {Hero: 1, Summon: 2, Monster: 3, Guardian: 5, Player: 6},
  Vw: {MOV_SPEED: 310},
  Kw: {MOV_SPEED: 310}
};
let passed = 0;
const failures = [];
function check(name, cond, detail) {
  if (cond) passed++;
  else failures.push(name + ": " + detail);
}
function reflection(values, calls) {
  return {
    reflection: {
      callStaticMethod(_cls, method, _sig, index) {
        calls.push(method + ":" + index);
        return values[method + ":" + index];
      }
    }
  };
}
function runDamage(hook, unit, sourceType, p0, ret, vals) {
  const calls = [];
  const env = reflection({...vals, ...ret}, calls);
  const i = {sourceUnit: {unitType: sourceType}, target: {hp: 12345, executed: false}};
  const P = p0;
  const body = hook.slice(0, -1);
  const fn = new Function("_jsb", "i", "P", "calls", "HI", "W", "VI", `
    const jsb = _jsb;
    ${body}
    return {P, i, calls};
  `);
  const out = fn(env, i, P, calls, enums.HI, enums.W, enums.VI);
  return {P: out.P, i: out.i, calls};
}
function unit(which, name) { return enums[data[which + "Unit"]][name]; }

let out = runDamage(data.main.damage, "main", unit("main", "Hero"), 10, {}, {"get_ret:7": false, "get_ret:2": false, "get_val:1": 100});
check("damage scale", out.i.target.damage === 1000, JSON.stringify(out));
out = runDamage(data.main.damage, "main", unit("main", "Hero"), 10, {}, {"get_ret:7": false, "get_ret:2": false, "get_val:1": 5000});
check("damage cap 1000", out.i.target.damage === 10000, JSON.stringify(out));
out = runDamage(data.main.damage, "main", unit("main", "Monster"), 10, {}, {"get_ret:7": false, "get_ret:2": false, "get_val:1": 10});
check("non-hero no scale", out.i.target.damage === 10, JSON.stringify(out));
out = runDamage(data.main.damage, "main", unit("main", "Monster"), 10, {}, {"get_ret:7": false, "get_ret:2": true, "get_val:1": 1});
check("invincible", out.i.target.damage === 0, JSON.stringify(out));
out = runDamage(data.main.damage, "main", unit("main", "Hero"), 10, {}, {"get_ret:7": true, "get_ret:2": false, "get_val:1": 1});
check("kill marker", out.i.target.executed === true && out.i.target.hp === 0, JSON.stringify(out));
out = runDamage(data.main.damage, "main", unit("main", "Hero"), 10, {}, {"get_ret:7": false, "get_ret:2": false, "get_val:1": 10});
check("kill off scales", out.i.target.executed === false && out.i.target.damage === 100, JSON.stringify(out));

function runSpeed(hook, unit, receiverType, mul) {
  const calls = [];
  const env = reflection({"get_val:3": mul}, calls);
  const expression = hook.slice(0, -1);
  const self = {
    unitType: receiverType,
    AttributeComponent: {getAttr(_id) { return 7; }}
  };
  const fn = new Function("_jsb", "self", "HI", "W", "Vw", "VI", "Kw", `
    const jsb = _jsb;
    return function(t) {
      return ${expression};
    }.call(self, 1);
  `);
  return {value: fn(env, self, enums.HI, enums.W, enums.Vw, enums.VI, enums.Kw), calls};
}
let sv = runSpeed(data.main.speed, "main", unit("main", "Hero"), 2);
check("speed hero", sv.value === 14, JSON.stringify(sv));
sv = runSpeed(data.main.speed, "main", unit("main", "Monster"), 2);
check("speed non-hero", sv.value === 7, JSON.stringify(sv));

function runTick(hook, unit, receiverType, on) {
  const calls = [];
  const env = reflection({"get_ret:4": on}, calls);
  const reductions = [];
  const self = {
    unitType: receiverType,
    SkillComponent: {
      reduceAllSkillColdDown(v) { reductions.push(v); },
      tick(_t) { reductions.push("tick"); }
    },
    ActiveSkillComponent: {reduceAllSkillColdDown(v) { reductions.push("active:" + v); }}
  };
  const fn = new Function("_jsb", "self", "HI", "W", "VI", `
    const jsb = _jsb;
    return function(t) {
      ${hook} this.SkillComponent.tick(t);
    }.call(self, 1);
  `);
  fn(env, self, enums.HI, enums.W, enums.VI);
  return {reductions, calls};
}
let tv = runTick(data.main.tick, "main", unit("main", "Hero"), true);
check("tick hero", JSON.stringify(tv.reductions) === JSON.stringify([1e9, "active:1000000000", "tick"]), JSON.stringify(tv));
tv = runTick(data.main.tick, "main", unit("main", "Monster"), true);
check("tick non-hero", JSON.stringify(tv.reductions) === JSON.stringify(["tick"]), JSON.stringify(tv));
tv = runTick(data.lz.tick, "lz", unit("lz", "Hero"), true);
check("tick lz namespace", JSON.stringify(tv.reductions) === JSON.stringify([1e9, "active:1000000000", "tick"]), JSON.stringify(tv));

function runPick(hook, on) {
  const calls = [];
  const env = reflection({"get_ret:6": on}, calls);
  const self = {_loots: [1, 2], _inRangeDropLoots: [], _fight: {getHasPet() { return false; }}};
  const fn = new Function("_jsb", "self", `
    const jsb = _jsb;
    return function() { ${hook} return this._inRangeDropLoots; }.call(self);
  `);
  return {value: fn(env, self), calls};
}
let pv = runPick(data.main.pick_all, true);
check("pick all", JSON.stringify(pv.value) === JSON.stringify([1, 2]), JSON.stringify(pv));

function runAuto(hook, on) {
  const calls = [];
  const env = reflection({"get_ret:5": on}, calls);
  const registry = {getService(_svc) { return {enabled: false}; }};
  const fn = new Function("_jsb", "jx", "rE", "zx", "cE", `
    const jsb = _jsb;
    let checkAutoFightSetting = function(){var t=jx.getService(rE);if(t.enabled){return false;}};
    ${hook}
    return false;
    }
    }
    return checkAutoFightSetting();
  `);
  return {calls, value: fn(env, registry, {}, registry, {})};
}
let av = runAuto(data.main.auto_fight, true);
check("auto fight bypass", av.value === false, JSON.stringify(av));

function runGuard(hook, on) {
  const calls = [];
  const env = reflection({"get_ret:5": on}, calls);
  let next = 0;
  const self = {
    _autoFightFinished: false,
    aiController: {finished() { return true; }},
    _t: {tryFightNext() { next++; }}
  };
  const fn = new Function("_jsb", "self", "t", `
    const jsb = _jsb;
    return function() { ${hook} }.call(self);
  `);
  fn(env, self, self._t);
  return {calls, next, finished: self._autoFightFinished};
}
let gv = runGuard(data.main.af_guard, false);
check("guard next", gv.next === 1 && gv.finished === true, JSON.stringify(gv));
gv = runGuard(data.main.af_guard, true);
check("guard bypass", gv.next === 0 && gv.finished === false, JSON.stringify(gv));

function runExecuted(executed) {
  const target = {hp: 10, recover: 0, damage: 5, realDamage: 0, executed};
  let dead = 0, deducted = 0;
  if (!target.executed) {
    const n = target.damage;
    target.hp = target.recover - Math.floor(n);
    deducted++;
  }
  if (target.executed) dead++;
  return {hp: target.hp, dead, deducted};
}
let ev = runExecuted(false);
check("executed off damage path", ev.hp === -5 && ev.dead === 0 && ev.deducted === 1, JSON.stringify(ev));
ev = runExecuted(true);
check("executed on death path", ev.hp === 10 && ev.dead === 1 && ev.deducted === 0, JSON.stringify(ev));

if (failures.length) {
  console.error(JSON.stringify({passed, failures}, null, 2));
  process.exit(1);
}
console.log(JSON.stringify({passed, total: passed, failures: []}));
"""
    test_path.write_text(js, encoding="utf-8")
    payload_path = test_path.with_suffix(".json")
    payload_path.write_text(json.dumps(payload, ensure_ascii=False), encoding="utf-8")
    proc = subprocess.run(
        ["node", str(test_path), str(payload_path)],
        capture_output=True,
        text=True,
        encoding="utf-8",
    )
    if proc.returncode != 0:
        raise RuntimeError(f"semantic tests failed:\n{proc.stdout}\n{proc.stderr}")
    return json.loads(proc.stdout)


def digest(path: Path) -> dict[str, str]:
    raw = path.read_bytes()
    return {
        "path": str(path),
        "size": str(len(raw)),
        "md5": hashlib.md5(raw).hexdigest(),
        "sha256": hashlib.sha256(raw).hexdigest(),
    }


def fetch(url: str) -> bytes:
    req = urllib.request.Request(
        url, headers={"User-Agent": "nixiang-mwdl-static-check/1"}
    )
    with urllib.request.urlopen(req, timeout=30) as response:
        return response.read()


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--main")
    parser.add_argument("--lz")
    parser.add_argument("--manifest")
    parser.add_argument("--version", default="16.0.0")
    parser.add_argument("--out-dir")
    args = parser.parse_args()

    with tempfile.TemporaryDirectory(prefix="mwdl_static_") as temp_name:
        temp_dir = Path(temp_name)
        manifest_bytes = (
            Path(args.manifest).read_bytes()
            if args.manifest
            else fetch(f"{CDN}/remote/native_manifest/{args.version}.json")
        )
        manifest = json.loads(manifest_bytes)
        code_version = manifest["bundleVers"]["code"]
        lz_code_version = manifest["bundleVers"]["lz-code"]
        main_path = (
            Path(args.main)
            if args.main
            else temp_dir / f"code.{code_version}.js"
        )
        lz_path = (
            Path(args.lz)
            if args.lz
            else temp_dir / f"lz-code.{lz_code_version}.js"
        )
        if not args.main:
            main_path.write_bytes(fetch(f"{CDN}/remote/code/index.{code_version}.js"))
        if not args.lz:
            lz_path.write_bytes(
                fetch(f"{CDN}/remote/lz-code/index.{lz_code_version}.js")
            )
        out_dir = Path(args.out_dir) if args.out_dir else temp_dir / "patched"
        out_dir.mkdir(parents=True, exist_ok=True)
        main_text = main_path.read_text(encoding="utf-8")
        lz_text = lz_path.read_text(encoding="utf-8")
        h_main = hooks(MAIN_UNIT)
        h_lz = hooks(LZ_UNIT)
        patched_main, checks_main = patch_main(main_text, h_main)
        patched_lz, checks_lz = patch_lz(lz_text, h_lz)
        out_main = out_dir / "main.patched.js"
        out_lz = out_dir / "lz.patched.js"
        out_main.write_text(patched_main, encoding="utf-8")
        out_lz.write_text(patched_lz, encoding="utf-8")
        subprocess.run(["node", "--check", str(out_main)], check=True)
        subprocess.run(["node", "--check", str(out_lz)], check=True)
        semantic = semantic_tests(out_dir / "semantic_afa62.js", h_main, h_lz)
        result = {
            "ok": True,
            "version": args.version,
            "bundle_versions": {
                "code": code_version,
                "lz-code": lz_code_version,
            },
            "main": {
                "source": digest(main_path),
                "checks": checks_main,
                "patched_size": len(patched_main.encode("utf-8")),
                "delta": len(patched_main.encode("utf-8"))
                - len(main_text.encode("utf-8")),
                "node_check": True,
            },
            "lz": {
                "source": digest(lz_path),
                "checks": checks_lz,
                "patched_size": len(patched_lz.encode("utf-8")),
                "delta": len(patched_lz.encode("utf-8"))
                - len(lz_text.encode("utf-8")),
                "node_check": True,
            },
            "semantic": semantic,
        }
        print(json.dumps(result, ensure_ascii=False, indent=2))
        return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except Exception as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        raise SystemExit(1)
