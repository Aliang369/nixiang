#pragma once

static const char* kGyzwPatchMarker = "starry_gyzw_v1";
static const char* kGyzwSign1 = "var u = t.isDie();";
static const char* kGyzwSign2 = "this.setCurHp(this.curHp + e, t);";
static const char* kGyzwSign3 = "return r && r[o] || this._oneSpeed;";

static const char* kGyzwPatchPrefixFmt = R"GYZWJS(
/*starry_gyzw_v1*/
;(function () {
  var H = "com.starry.magic.gyzw.GyzwHooks";
  var g = (typeof globalThis !== "undefined") ? globalThis : window;
  var s = g.__starryGyzwState = g.__starryGyzwState || {};
  s.ret = s.ret || {};
  s.val = s.val || {};
  s.ret[0]=%d; s.ret[1]=%d; s.ret[2]=%d; s.ret[3]=%d; s.val[2]=%d;
  function R(n) {
    try { if (s.ret && typeof s.ret[n] !== "undefined") return !!s.ret[n]; } catch (e) {}
    try {
      if (typeof jsb === "undefined" || !jsb.reflection) return false;
      return !!jsb.reflection.callStaticMethod(H, "getRet", "(I)Z", n);
    } catch (e2) { return false; }
  }
  function V(n) {
    try {
      if (s.val && typeof s.val[n] !== "undefined") {
        var v0 = s.val[n] | 0;
        return v0 > 0 ? v0 : 1;
      }
    } catch (e) {}
    try {
      if (typeof jsb === "undefined" || !jsb.reflection) return 1;
      var v = jsb.reflection.callStaticMethod(H, "getVal", "(I)I", n) | 0;
      return v > 0 ? v : 1;
    } catch (e2) { return 1; }
  }
  g.__starryGyzwOn = R;
  g.__starryGyzwVal = V;
  g.__starryGyzwBV = "%s";
  try {
    if (!s.logged && typeof jsb !== "undefined" && jsb.reflection) {
      s.logged = 1;
      jsb.reflection.callStaticMethod(H, "logStatus", "(Ljava/lang/String;)V",
        "gyzw js patched bv=" + g.__starryGyzwBV);
    }
  } catch (e) {}
})();
)GYZWJS";

static const char* kGyzwAnchor1 = "var u = t.isDie();";
static const char* kGyzwRepl1Fmt =
    "var u = t.isDie();"
    "try{if(window.__starryGyzwOn(0)&&e<0&&o&&t){"
    "var _g1t=%s.BtConst.EUnitType;"
    "if((o.type===_g1t.Hero||o.type===_g1t.Lord)&&t.type===_g1t.Monster){"
    "e=Math.floor(100*e);}}}catch(_g1e){}\n";

static const char* kGyzwAnchor2 = "this.setCurHp(this.curHp + e, t);";
static const char* kGyzwRepl2Fmt =
    "try{if(window.__starryGyzwOn(1)&&e<0&&this.type===%s.BtConst.EUnitType.Hero){"
    "if(typeof this.__mfl!=='number'){"
    "this.__mfl=Math.floor(this.maxHp*(0.91+0.04*Math.random()));}"
    "e=Math.max(e,Math.min(0,this.__mfl-this.curHp));}}catch(_g2e){}\n"
    "this.setCurHp(this.curHp + e, t);";

static const char* kGyzwAnchor3 = "return r && r[o] || this._oneSpeed;";
static const char* kGyzwRepl3 =
    "var _g3v=(r&&r[o]||this._oneSpeed);"
    "try{if(window.__starryGyzwOn(2)){var _g3m=window.__starryGyzwVal(2);"
    "if(_g3m>1&&_g3v&&typeof _g3v==='object'){"
    "return{trueSpeed:Math.max(_g3v.trueSpeed*_g3m,_g3m),"
    "displaySpeed:_g3v.displaySpeed,openId:_g3v.openId};}}}catch(_g3e){}\n"
    "return _g3v;";

static const char* kGyzwAnchor4 =
    "for (var e = Math.min(3, Math.floor(this._logicAccumulator / this._logicFrameRate)), t = 0; t < e; t++) {";

static const char* kGyzwRepl4 =
    "for (var _g4s=(window.__starryGyzwOn(2)?Math.max(window.__starryGyzwVal(2),3):3), "
    "e = Math.min(_g4s, Math.floor(this._logicAccumulator / this._logicFrameRate)), t = 0; t < e; t++) {";
