#pragma once

static const char* kSc33PatchMarker = "starry_sc33_v2";

static const char* kSc33PrefixFmt = R"SC33JS(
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
)SC33JS";

static const char* kSc33AtkRead =
    "var _sc33Mul=1;try{var _g=typeof globalThis!=='undefined'?globalThis:window;"
    "var _f=_g.__starrySc33GetAtk;if(typeof _f==='function')_sc33Mul=_f()|0;"
    "}catch(_e){}";

static const char* kSc33AtkApply =
    "if(_sc33Mul>1&&t&&!t.CheckEntityHaveStatus("
    "l.EnumEntityStatus.bossFakeControl))e*=_sc33Mul;";

static const char* kSc33SpeedReplace = R"SC33JS(Object.defineProperty(t, "FightScaleBonus", {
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
t.__sc33BaseFightScale = 1;)SC33JS";
