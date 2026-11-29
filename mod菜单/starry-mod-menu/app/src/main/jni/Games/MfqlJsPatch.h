/* 由 04_scripts/魔法奇录/mfql_gen_js_patch_header.py 自动生成，勿手改 */
#ifndef MFQL_JS_PATCH_H
#define MFQL_JS_PATCH_H

static const char* kMfqlJsPrefix = R"MFQLJS(window.__mfqlBridgeLog=window.__mfqlBridgeLog||[];
window.__starryMfqlOn=function(i){
try{if(window.__starryMfqlCache&&typeof window.__starryMfqlCache[i]!=="undefined"){window.__mfqlBridgeLog.push("cache["+i+"]="+window.__starryMfqlCache[i]);return !!window.__starryMfqlCache[i];}}catch(e){}
var L=window.__mfqlBridgeLog,r=false,J=(typeof jsb!=="undefined")?jsb:null;
if(!J||!J.reflection||typeof J.reflection.callStaticMethod!=="function"){L.push("no-jsb-reflection");if(L.length>60)L.splice(0,L.length-60);return false;}
var f=J.reflection.callStaticMethod,self=J.reflection;
var A=[["com/starry/magic/cocos/MfqlHooks","getRet","(I)Z",[i]],["com.starry.magic.cocos.MfqlHooks","getRet","(I)Z",[i]],["com/starry/magic/cocos/MfqlHooks","getFreeAd","()Z",[]],["com.starry.magic.cocos.MfqlHooks","getFreeAd","()Z",[]]];
for(var k=0;k<A.length;k++){var v;try{v=f.apply(self,[A[k][0],A[k][1],A[k][2]].concat(A[k][3]));}catch(e2){L.push(A[k][1]+"@"+k+"EX:"+e2);continue;}L.push(A[k][1]+"@"+k+"="+v);if(v===true){r=true;break;}}
if(L.length>60)L.splice(0,L.length-60);
return r;
};
try{console.log("[mfql] patch loaded v4");}catch(e){}
try{setTimeout(function(){try{var __p=window.__starryMfqlOn(1);console.log("[mfql] boot gate="+__p+" jsb="+(typeof jsb)+" log="+window.__mfqlBridgeLog.slice(-6).join(" ; "));}catch(e){console.log("[mfql] boot probe EX:"+e);}},2500);}catch(e){}
/*starry_mfql_freead_v1*/
)MFQLJS";

struct MfqlJsPatch { const char* name; const char* anchor; const char* insert; bool optional; };
static const MfqlJsPatch kMfqlJsPatches[] = {
    { R"MFQLA(free_ad)MFQLA", R"MFQLB(this._playAD.show(t, n, o, i);)MFQLB", R"MFQLC(try{var __mfqlOn=window.__starryMfqlOn?window.__starryMfqlOn(1):false;console.log("[mfql] playAD gate="+__mfqlOn);if(__mfqlOn){var __mfqlPd=this._playAD;setTimeout(function(){try{__mfqlPd.SDKADRewardCanGet();__mfqlPd.SDKADClosed();}catch(__mfqlE1){}},150);return;}}catch(__mfqlE0){})MFQLC", false },
    { R"MFQLA(outer_sdk)MFQLA", R"MFQLB(e.prototype.showAd = function(t, e, n, o, i) {
void 0 === i && (i = !1);
)MFQLB", R"MFQLC(try{var __g=window.__starryMfqlOn?window.__starryMfqlOn(1):false;console.log("[mfql] outer gate="+__g+" log="+(window.__mfqlBridgeLog||[]).slice(-4).join(" ; "));if(__g&&e&&n){e.call(n);return;}}catch(__mfqlO){console.log("[mfql] outer EX:"+__mfqlO);})MFQLC", false },
    { R"MFQLA(builtin_ad)MFQLA", R"MFQLB(t.prototype.showAd = function(t, e, n) {
var i = c.default.getTime();)MFQLB", R"MFQLC(try{var __gb=window.__starryMfqlOn?window.__starryMfqlOn(1):false;console.log("[mfql] builtin gate="+__gb);if(__gb&&t&&n){t.call(n);return;}}catch(__mfqlB){})MFQLC", true },
};
static const int kMfqlJsPatchCount = 3;

#endif  // MFQL_JS_PATCH_H
