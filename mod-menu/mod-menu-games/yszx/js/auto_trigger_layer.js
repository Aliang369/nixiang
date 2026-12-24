/* auto_trigger_layer.js — 2026-12-24 勇士之心新口径：菜单开关开启后自动调用游戏内自动战斗按钮的处理代码 bER()。
 * 不改写游戏战斗逻辑，不伪造本地回执；仅当游戏按钮 active 且当前未开启自动时调用一次，由游戏自己走本地/在线分支。
 * 在线局仍由服务端裁决（旧版实测 code=7）。 */
;(function () {
  var g = (typeof globalThis !== 'undefined') ? globalThis : window;
  var S = g.__starry_autoTrigger = g.__starry_autoTrigger || { hits: 0, triggered: false, lastCall: 0 };
  function log(s) {
    try { if (g.__starry_nlog) g.__starry_nlog('[MODMOD] ' + s); } catch (e) {}
    try { if (typeof cc !== 'undefined' && cc.log) cc.log('[MODMOD] ' + s); } catch (e2) {}
  }
  function walk(node, fn, depth) {
    if (!node || depth > 9) return;
    try { fn(node); } catch (e) {}
    var ch = null; try { ch = node.children; } catch (e2) {}
    if (!ch) return;
    for (var i = 0; i < ch.length; i++) walk(ch[i], fn, depth + 1);
  }
  function findComp() {
    try {
      if (typeof cc === 'undefined' || !cc.director || !cc.director.getScene) return null;
      var scene = cc.director.getScene(); if (!scene) return null;
      var found = null;
      walk(scene, function (n) {
        if (found) return;
        var comps = null; try { comps = n.getComponents ? n.getComponents(cc.Component) : null; } catch (e) {}
        if (!comps) return;
        for (var i = 0; i < comps.length; i++) {
          var c = comps[i];
          if (c && c.btnAutoBattle && typeof c.bER === 'function') { found = c; return; }
        }
      }, 0);
      return found;
    } catch (e) { return null; }
  }
  function isAutoOn(comp) { try { var ch = comp.btnAutoBattle.children; return !!(ch && ch[1] && ch[1].active); } catch (e) { return false; } }
  function tick() {
    try {
      var on = false; try { on = !!(g.MOD && g.MOD.feature5); } catch (e) {}
      if (!on) {
        if (S.triggered) {
          var c0 = findComp();
          if (c0 && c0.btnAutoBattle.active && isAutoOn(c0)) { try { c0.bER(); log('auto-trigger: menu off -> cancel via game bER'); } catch (eC) {} }
          S.triggered = false;
        }
        return;
      }
      var comp = findComp(); if (!comp) return;
      if (!comp.btnAutoBattle.active) return;
      if (isAutoOn(comp)) { S.triggered = true; return; }
      var now = Date.now(); if (S.lastCall && now - S.lastCall < 800) return;
      S.lastCall = now;
      comp.bER();
      S.triggered = true; S.hits++;
      if (S.hits <= 3 || S.hits % 50 === 0) log('auto-trigger: called game button handler bER #' + S.hits);
    } catch (e) { try { if (g.__starry_nlog) g.__starry_nlog('[MODMOD] auto-trigger err ' + e); } catch (e2) {} }
  }
  if (g.__starry_autoTriggerTimer) clearInterval(g.__starry_autoTriggerTimer);
  g.__starry_autoTriggerTimer = setInterval(tick, 300);
  log('auto-trigger layer installed');
})();
