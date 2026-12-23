#!/usr/bin/env python3
"""生存33天 v222+ 热更明文 JS 的离线补丁预览器（与 Sc33Mod.cpp 判据同步）。

用法:
    python sc33_offline_verify.py <hot_plain.js> <preview.js>

输出对应设备日志的 [Sc33] 行，供 node --check 与静态对照。
"""
import hashlib
import sys

IDCHARS = frozenset("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_$")
WS_BACK = " \t\n"


def is_ident_char(c):
    return c in IDCHARS


def is_ident(t):
    return 1 <= len(t) <= 3 and all(c in IDCHARS for c in t)


def parse_params(s, open_paren):
    if open_paren >= len(s) or s[open_paren] != "(":
        return None
    close = s.find(")", open_paren)
    if close < 0 or close - open_paren > 160:
        return None
    body = s[open_paren + 1:close]
    out = []
    start = 0
    while True:
        c = body.find(",", start)
        t = body[start:] if c < 0 else body[start:c]
        tn = t.strip(" \t\r\n")
        if not tn:
            return None
        out.append(tn)
        if c < 0:
            break
        start = c + 1
    return out


PREFIX_FMT = r"""
/*starry_sc33_v2*/
;(function(){
  var g = (typeof globalThis !== 'undefined') ? globalThis : window;
  var s = g.__starrySc33State = g.__starrySc33State || {};
  s.ret = s.ret || {};
  g.__starrySc33Set = function(a,b,c,d,atk,spd){
    s.ret[1]=a?1:0; s.ret[2]=b?1:0; s.ret[3]=c?1:0; s.ret[4]=d?1:0;
    s.atk=Math.max(1,Math.min(10,atk|0));
    s.speed=Math.max(1,Math.min(5,spd|0));
    g.__starrySc33AtkMul=s.atk;
    g.__starrySc33Speed=s.speed;
  };
  g.__starrySc33Set(%d,%d,%d,%d,%d,%d);
  g.__starrySc33On = function(n){
    try { if (s.ret && typeof s.ret[n] !== 'undefined') return !!s.ret[n]; } catch (e) {}
    try {
      if (typeof jsb !== 'undefined' && jsb.reflection)
        return !!jsb.reflection.callStaticMethod("com.starry.magic.sc33.Sc33Hooks", "getRet", "(I)Z", n);
    } catch (e2) {}
    return false;
  };
  g.__starrySc33GetAtk = function(){
    var v = s.atk | 0;
    if (v >= 1 && v <= 10) return v;
    try {
      if (typeof jsb !== 'undefined' && jsb.reflection)
        v = jsb.reflection.callStaticMethod("com.starry.magic.sc33.Sc33Hooks", "getAtkMul", "()I") | 0;
    } catch (e) {}
    return (v >= 1 && v <= 10) ? v : 1;
  };
  g.__starrySc33GetSpeed = function(){
    var v = s.speed | 0;
    if (v >= 1 && v <= 5) return v;
    try {
      if (typeof jsb !== 'undefined' && jsb.reflection)
        v = jsb.reflection.callStaticMethod("com.starry.magic.sc33.Sc33Hooks", "getBattleSpeed", "()I") | 0;
    } catch (e) {}
    return (v >= 1 && v <= 5) ? v : 1;
  };
})();
"""

ATK_READ = (
    "var _sc33Mul=1;try{var _g=typeof globalThis!=='undefined'?globalThis:window;"
    "var _f=_g.__starrySc33GetAtk;if(typeof _f==='function')_sc33Mul=_f()|0;"
    "}catch(_e){}"
)
ATK_APPLY = (
    "if(_sc33Mul>1&&t&&!t.CheckEntityHaveStatus("
    "l.EnumEntityStatus.bossFakeControl))e*=_sc33Mul;"
)
ATK_ANCHOR = "e = Math.min(e, i);\nreturn Math.max(e, .01);"
SPEED_ANCHOR = "\nt.FightScaleBonus = 1;"
SPEED_REPLACE = r'''Object.defineProperty(t, "FightScaleBonus", {
  configurable: true,
  enumerable: true,
  get: function() {
    var m = 1;
    try {
      var g = (typeof globalThis !== "undefined") ? globalThis : window;
      if (typeof g.__starrySc33GetSpeed === "function") m = g.__starrySc33GetSpeed() | 0;
    } catch (e) {}
    if (m < 1) m = 1; else if (m > 5) m = 5;
    var base = this.__sc33BaseFightScale;
    if (typeof base !== "number" || !isFinite(base) || base <= 0) base = 1;
    return base * m;
  },
  set: function(v) {
    var n = Number(v);
    this.__sc33BaseFightScale = (isFinite(n) && n > 0) ? n : 1;
  }
});
t.__sc33BaseFightScale = 1;'''


def derive_fight(js):
    head = "prototype.FightChangeEntityHp = function("
    h = js.find(head)
    if h < 0:
        return None
    ps = parse_params(js, h + len(head) - 1)
    if not ps or len(ps) != 5 or any(not is_ident(p) for p in ps):
        return None
    extra, dmg = ps[4], ps[2]
    win = js[h:min(len(js), h + 16384)]
    vp, opts = -1, ""
    fp = win.find("&& ")
    while fp >= 0:
        b = fp + 3
        e2 = b
        while e2 < len(win) and is_ident_char(win[e2]):
            e2 += 1
        cand = win[b:e2]
        nxt = win.find("&& ", fp + 1)
        if not cand or not is_ident(cand):
            fp = nxt
            continue
        self_pat = cand + ".force, "
        if win[fp + 3:fp + 3 + len(self_pat)] != self_pat:
            fp = nxt
            continue
        after = fp + 3 + len(self_pat)
        id_end = after
        while id_end < len(win) and is_ident_char(win[id_end]):
            id_end += 1
        if id_end == after or win[id_end:id_end + len(" = " + cand + " && " + cand + ".trueDmg")] != " = " + cand + " && " + cand + ".trueDmg":
            fp = nxt
            continue
        vp, opts = fp, cand
        break
    if vp < 0:
        return None
    np_ = win.find("= " + dmg + " < 0,", vp)
    if np_ < 0:
        return None
    e3 = np_
    while e3 > 0 and win[e3 - 1] in WS_BACK:
        e3 -= 1
    b2 = e3
    while b2 > 0 and is_ident_char(win[b2 - 1]):
        b2 -= 1
    neg = win[b2:e3]
    if not is_ident(neg):
        return None
    semi = win.find(";", np_)
    if semi < 0:
        return None
    e = win.find(".EntityManager.Ins")
    if e < 0:
        return None
    b3 = e
    while b3 > 0 and is_ident_char(win[b3 - 1]):
        b3 -= 1
    em = win[b3:e]
    if not is_ident(em):
        return None
    return h + semi + 1, em, neg, opts, extra


def build_fight(em, neg, opts, extra):
    return (
        "var isChecked_RET_aoeAll=window.__starrySc33On(3);"
        "if(isChecked_RET_aoeAll&&!this._aoeAllEnemiesRunning&&" + neg + "&&t&&t.monsterCfg){"
        "var aoeCaster=" + em + ".EntityManager.Inst().GetEntity(e);"
        "if(aoeCaster&&aoeCaster.heroCfg){this._aoeAllEnemiesRunning=!0;try{"
        "var aoeMap=" + em + ".EntityManager.Inst().entityMap;"
        "aoeMap&&aoeMap.forEach(function(aoeEnt){"
        "if(aoeEnt&&aoeEnt!==t&&!aoeEnt.IsDead&&aoeEnt.monsterCfg)"
        "this.FightChangeEntityHp(aoeEnt,e,i," + opts + "," + extra + ");},this);"
        "}finally{this._aoeAllEnemiesRunning=!1;}}}"
        "var isChecked_RET_dmg100=window.__starrySc33On(1);"
        "var isChecked_RET_dmg0=window.__starrySc33On(2);"
        "var _sc33Fc=" + em + ".EntityManager.Inst().GetEntity(e);"
        "if(isChecked_RET_dmg100&&_sc33Fc&&_sc33Fc.heroCfg&&" + neg + "&&t&&t.monsterCfg)i*=100;"
        "if(isChecked_RET_dmg0&&t&&t.heroCfg&&" + neg + ")i=0;"
    )


def derive_basedmg(js):
    a = js.find("t = u.baseDmg;")
    if a < 0:
        return None
    head = "DamageCommonCalcFinal = function("
    h = js.rfind(head, 0, a)
    if h < 0 or a - h > 20000:
        return None
    ps = parse_params(js, h + len(head) - 1)
    if not ps or len(ps) != 9 or any(not is_ident(p) for p in ps):
        return None
    caster, tgt = ps[4], ps[5]
    if tgt == caster:
        return None
    return a + len("t = u.baseDmg;"), tgt, caster


def build_basedmg(tgt, caster):
    return (
        "var isChecked_RET_dmg100=window.__starrySc33On(1);"
        "if(isChecked_RET_dmg100&&" + caster + "&&" + caster + ".heroCfg&&" + tgt + "&&" + tgt + ".monsterCfg)t*=100;"
        "var isChecked_RET_dmg0=window.__starrySc33On(2);"
        "if(isChecked_RET_dmg0&&" + tgt + "&&" + tgt + ".heroCfg)t=0;"
    )


def splice(js, state):
    s = js
    f = b = a = sp = False
    d = derive_fight(s)
    if d:
        pos, em, neg, opts, extra = d
        hook = build_fight(em, neg, opts, extra)
        s = s[:pos] + hook + s[pos:]
        f = True
        print("[Sc33] fight hook auto em=%s neg=%s opts=%s extra=%s @%d (hook %d B)" % (em, neg, opts, extra, pos, len(hook)))
    else:
        print("[Sc33] fight hook MISS")
    d = derive_basedmg(s)
    if d:
        pos, tgt, caster = d
        hook = build_basedmg(tgt, caster)
        s = s[:pos] + hook + s[pos:]
        b = True
        print("[Sc33] baseDmg hook auto tgt=%s caster=%s @%d (hook %d B)" % (tgt, caster, pos, len(hook)))
    else:
        print("[Sc33] baseDmg hook MISS")
    if "__starrySc33GetAtk" in s:
        a = True
    else:
        pos = s.find(ATK_ANCHOR)
        if pos >= 0 and pos - s.rfind("CalcFinalAtkSpeedValue", 0, pos) <= 900:
            s = s[:pos] + ATK_READ + ATK_APPLY + "return Math.max(e, .01);" + s[pos + len(ATK_ANCHOR):]
            a = True
            print("[Sc33] atk hook in CalcFinalAtkSpeedValue @%d" % pos)
        else:
            print("[Sc33] atk hook MISS")
    if "__sc33BaseFightScale" in s:
        sp = True
    else:
        pos = s.find(SPEED_ANCHOR)
        if pos >= 0 and s.find(SPEED_ANCHOR, pos + len(SPEED_ANCHOR)) < 0:
            s = s[:pos] + "\n" + SPEED_REPLACE + s[pos + len(SPEED_ANCHOR):]
            sp = True
            print("[Sc33] battle speed hook in FightConst @%d" % pos)
        else:
            print("[Sc33] battle speed hook MISS")
    if not (f or b or a or sp):
        return js, f, b, a, sp
    prefix = PREFIX_FMT % tuple(state)
    s = prefix + s
    return s, f, b, a, sp


def main():
    if len(sys.argv) < 3:
        raise SystemExit("usage: sc33_offline_verify.py <hot_plain.js> <preview.js>")
    src = open(sys.argv[1], "rb").read()
    js = src.decode("utf-8")
    out, f, b, a, sp = splice(js, (0, 0, 0, 0, 1, 1))
    data = out.encode("utf-8")
    open(sys.argv[2], "wb").write(data)
    print("delta_bytes=%d" % (len(data) - len(src)))
    print("preview_sha256=%s" % hashlib.sha256(data).hexdigest())
    print("hooks fight=%d baseDmg=%d atk=%d speed=%d" % (f, b, a, sp))


if __name__ == "__main__":
    main()
