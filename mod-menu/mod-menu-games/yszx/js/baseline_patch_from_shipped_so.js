

/*starry_ysxz_v1*/
;(function () {
  var H = "com.starry.magic.yszx.YszxHooks";
  function R(n) {
    try {
      if (typeof jsb === "undefined" || !jsb.reflection) return false;
      return !!jsb.reflection.callStaticMethod(H, "getRet", "(I)Z", n);
    } catch (e) { return false; }
  }
  function V(n) {
    try {
      if (typeof jsb === "undefined" || !jsb.reflection) return 1;
      var v = jsb.reflection.callStaticMethod(H, "getVal", "(I)I", n) | 0;
      return v > 0 ? v : 1;
    } catch (e) { return 1; }
  }
  function J(s) {
    try {
      if (typeof jsb === "undefined" || !jsb.reflection) return false;
      jsb.reflection.callStaticMethod(H, "logStatus", "(Ljava/lang/String;)V", s);
      return true;
    } catch (e) { return false; }
  }
  var M = {};
  /* 序号 = 菜单里的位置（0=分类标题），必须与 Games/YsxzEntry.cpp::kYsxz_Features 严格一致。
     2026-10-04 移植：把 1.0.4 的菜单序号搬到 1.0.3 包 —— 1 号位新增伤害倍率滑块，
     秒杀/无敌/无限技能/自动战斗 顺延为 2/3/4/6，移动速度滑块在 5 号位、上限 1..10。 */
  Object.defineProperty(M, "feature1", { get: function () { return R(2); } });   /* 秒杀 */
  Object.defineProperty(M, "feature2", { get: function () { return R(3); } });   /* 无敌 */
  Object.defineProperty(M, "feature3", { get: function () { return R(4); } });   /* 无限技能 */
  Object.defineProperty(M, "feature4", { get: function () { return R(0); } });   /* 占位：移动速度是滑块，仅状态日志用 */
  Object.defineProperty(M, "feature5", { get: function () { return R(6); } });   /* 自动战斗 */
  Object.defineProperty(M, "speed", { get: function () { return V(5); } });      /* 移动速度 1..10 */
  Object.defineProperty(M, "damage", { get: function () { return V(1); } });     /* 伤害倍率 1..50 */
  globalThis.__starry_nlog = J;
  globalThis.MOD = M;
})();

/* ================== MOD 自愈安装器 (勇士之心) ==================
 * 挂载点 = Cocos 自己生成的 window.__require(永不混淆),由它拿到模块注册表。
 * 全部混淆名在运行时发现,不写死任何一个:
 *   1) 用【明文锚点】正则从模块源码里把混淆名捕获出来
 *      —— 字符串字面量("isPlayer")和明文字段名(lockMinHP / maxCdTime /
 *         maxApDefRate / worldTimeScale ...)混淆器不会动
 *   2) 用 Function.prototype.toString() 按指纹认出目标函数,再包装
 *
 * ★ 本 bundle 的入口列表包含【全部模块】,即所有模块在 bundle 加载瞬间就执行完了,
 *   那时菜单还没注入 MOD。所以:
 *     发现 + 挂钩 一律无条件执行;
 *     if (MOD.featureN) 一律放在钩子【内部】(调用时才读),这样菜单随时开关都生效。
 *
 * 日志: 统一 [MODMOD] 前缀, 走 cc.log(原生)→console.log(WebView) 双通道,
 *       同时存一份到 window.MOD_LOG。抓法: adb logcat | grep MODMOD
 * ============================================================== */
function MOD_boot(REG) {
    var N = {};        /* 发现到的混淆名 */
    var CTX = null;    /* 战斗上下文(从系统 update 里捎带缓存) */

    function log(s) {
        var msg = "[MODMOD] " + s;
        try { if (!window.MOD_LOG) window.MOD_LOG = []; window.MOD_LOG.push(msg); } catch (e) {}
        try { if (window.__starry_nlog) window.__starry_nlog(msg); } catch (e) {}
        try { if (typeof cc !== "undefined" && cc && typeof cc.log === "function") { cc.log(msg); return; } } catch (e) {}
        try { if (typeof console !== "undefined" && console && console.log) console.log(msg); } catch (e) {}
    }
    function srcOf(f) { try { return Function.prototype.toString.call(f); } catch (e) { return ""; } }

    /* ============ 结算/伤害上报合理化（2026-12-24） ============
     * 只在上报口径上还原，不动战斗判定：
     *  ① 伤害累加器：battleLogic 扣血口 hZ 里 `t.hx.finalDamage += e; o.finalHurtValue += e;`
     *     的 e 是公式放大后的值。公式钩子把「放大前原值」记在 hit 上，hZ 包装器返回后把
     *     这两条累加改成 before + 原值 ⇒ 伤害统计面板与 reportDamage(battleMgr.bJB) 都回正常值；
     *     实际 HP 扣减仍按放大值（公式返回值不改）⇒ 秒杀/伤害倍率照旧生效。
     *  ② 结算时长：completeResult.useTime = floor(1e3*battleTime)，战斗加速把 battleTime 按 k 倍
     *     累计。包 battleMgr.bJr：发出去前把 useTime 折回 floor(cur/k)（bspeed==1 时不动）。
     *     不碰 signCode/signData/randomSeed/totalFrames 等字段。
     * 诊断：window.__starry_report
     */
    var REPORT = window.__starry_report;
    if (!REPORT) {
        REPORT = window.__starry_report = {
            __v: 1,
            dmgN: 0, dmgOrigSum: 0, dmgBoostSum: 0,
            dmgFixedN: 0, dmgFixSum: 0,
            settleN: 0, settleCompN: 0, settleWrapped: 0,
            useTimeRaw: 0, useTimeReported: 0, logN: 0
        };
    }
    function rlog(s) { try { log("[REPORT] " + s); } catch (e) {} }

    /* ---------- 1. 明文锚点 → 捕获混淆名 ---------- */
    function harvestA(s) {
        var m;
        if (!N.hx) {
            m = /case\s*["']isPlayer["']\s*:\s*return\s+\w+\.(\w+)\.(\w+)\s*[;,}]/.exec(s);
            if (m) { N.hx = m[1]; N.isPlayer = m[2]; }
        }
        if (!N.hD) {
            m = /\w+\.(\w+)\.(\w+)\s*===\s*\w+\s*!==\s*\w+\.isPlayerCamp/.exec(s);
            if (m) { N.hD = m[1]; N.camp = m[2]; }
        }
        if (!N.ctxKey) {
            m = /this\.context\.(\w+)\.(\w+)\[0\]\.(\w+)/.exec(s);
            if (m) { N.ctxKey = m[1]; N.teams = m[2]; N.teamCamp = m[3]; }
        }
        if (!N.hp) {
            m = /(\w+)\.(\w+)\s*=\s*Math\.max\(\1\.\2\s*-\s*\w+,\s*\1\.lockMinHP\)/.exec(s);
            if (m) { N.hp = m[2]; }
        }
    }
    /* 需要先有 ctxKey, 故第二遍再扫: 实体 → 世界 的属性名 */
    function harvestB(s) {
        if (N.world || !N.ctxKey) return;
        /* 2026-10-26（res 1.1.10.0 静态取证）：旧版要求本模块含 lockMinHP 才扫，而实体模块
         * 不一定带这个明文（世界引用出现在别的模块）⇒ N.world 恒 undefined ⇒ myCamp 只能降级。
         * 现在只认结构「<变量>.<世界名>.bou.」且前缀不限定 this.（实体侧写法是 e.hj.bou.）。 */
        /* 必须遍历所有匹配: 同一模块里可能先出现 this.context.<ctx>(系统的写法) */
        var re = new RegExp("this\\.([A-Za-z_$][\\w$]*)\\." + N.ctxKey + "\\.", "g"), m;
        while ((m = re.exec(s)) !== null) {
            if (m[1] !== "context") { N.world = m[1]; return; }
        }
        var re2 = new RegExp("[\\w$)\\]]\\.([A-Za-z_$][\\w$]*)\\." + N.ctxKey + "\\.", "g");
        while ((m = re2.exec(s)) !== null) {
            if (m[1] !== "context") { N.world = m[1]; return; }
        }
    }

    /* ---------- 2. 敌我判定(全部基于发现到的名字, 带降级) ---------- */
    function ctxOf(ent) {
        if (!ent) return CTX;
        var w = N.world ? ent[N.world] : null;
        var c = w ? w[N.ctxKey] : null;
        if (c) return c;
        /* 结构兜底（不写死短名）：实体上任意组件只要带 <ctxKey> 且里面有 teams 数组，
           那就是世界/上下文对象。每个实体最多试 3 次，命中即缓存槽名。 */
        if (N.ctxKey && N.teams && (!N.wTries || N.wTries < 3)) {
            N.wTries = (N.wTries || 0) + 1;
            for (var k in ent) {
                var v;
                try { v = ent[k]; } catch (e5) { continue; }
                if (!v || typeof v !== "object") continue;
                var cc = null;
                try { cc = v[N.ctxKey]; } catch (e4) { continue; }
                if (cc && cc[N.teams]) { N.world = k; log("world comp resolved by structure = ent." + k); return cc; }
            }
        }
        return CTX;
    }
    function myCamp(ent) {
        var c = ctxOf(ent);
        var t0 = c && N.teams && c[N.teams] ? c[N.teams][0] : null;
        var v = t0 && N.teamCamp ? t0[N.teamCamp] : null;
        if (typeof v === "number" && v >= 0) return v;
        return 1;                 /* 降级: 本作阵营 1 = 我方(gF() 取 camp!=1 当敌人) */
    }
    /* 2026-10-26（res 1.1.10.0 静态取证）：阵营字段从 bundle 源码唯一命中 hE.bma
     * （锚点 x.<hD>.<camp> === y !== z.isPlayerCamp，y 来自 this.context.bou.fF[0].dga）。
     * 旧版写死的 blW/blX/blY 是 1.1.9.x 遗留候选，在 1.1.10.0 完全不存在（hook-rules §24
     * 禁止写死混淆短名），换成“类型校验 + 用世界里的队伍阵营值做结构对拍”的兜底。 */
    function campOf(ent) {
        if (!ent || !N.hD) return null;
        var h = ent[N.hD];
        if (!h) return null;
        var v = N.camp ? h[N.camp] : null;
        if (typeof v === "number") return v;
        /* 结构兜底：世界上各队伍的阵营值是“真值集合”，在 h 上找值落在集合里的数字字段 */
        var set = [];
        try {
            var c = ctxOf(ent);
            var ts = c && N.teams ? c[N.teams] : null;
            if (ts) for (var i = 0; i < ts.length; i++) {
                var cv = ts[i] && N.teamCamp ? ts[i][N.teamCamp] : null;
                if (typeof cv === "number") set.push(cv);
            }
        } catch (e1) {}
        if (set.length) {
            for (var k in h) {
                var w2;
                try { w2 = h[k]; } catch (e2) { continue; }
                if (typeof w2 !== "number") continue;
                for (var j = 0; j < set.length; j++) {
                    if (w2 === set[j]) { N.camp = k; log("camp field resolved by structure = " + N.hD + "." + k + "=" + w2); return w2; }
                }
            }
        }
        if (!N.dbgCamp) {
            N.dbgCamp = 1;
            var ks = [];
            try { for (var kk in h) ks.push(kk + ":" + (typeof h[kk])); } catch (e3) {}
            log("!! camp probe fail: ent." + N.hD + " keys=[" + ks.slice(0, 40).join(",") + "] world=" + N.world + " teams=" + N.teams);
        }
        return null;
    }
    function campProbe(ent) {
        var out = ["hD=" + N.hD, "camp=" + N.camp, "world=" + N.world];
        try {
            var h = ent && N.hD ? ent[N.hD] : null;
            if (h && N.camp) out.push("val=" + (typeof h[N.camp]) + ":" + h[N.camp]);
            out.push("my=" + (ent ? myCamp(ent) : "?"));
        } catch (e) {}
        return out.join(" ");
    }
    function isMine(ent) {
        var c = campOf(ent);
        if (c === null || c < 0) return false;
        return c === myCamp(ent);
    }
    function isMyHero(ent) {
        if (!isMine(ent) || !N.hx) return false;
        var x = ent[N.hx];
        if (!x) return false;
        /* 2026-10-26（res 1.1.10.0）：只信 bundle 源码采集到的 isPlayer 字段名
         * （唯一命中 `case "isPlayer": return t.hy.bnq` ⇒ N.hx=hy / N.isPlayer=bnq）；
         * 1.1.9.x 的写死候选 bmN/bnm 已不存于本版（hook-rules §24）。
         * 仍保留**严格真值**校验：只认 true/1，避免把别的布尔当命中。 */
        var cands = [N.isPlayer];
        for (var i = 0; i < cands.length; i++) {
            var k = cands[i];
            if (!k) continue;
            var v = x[k];
            if (v === true || v === 1) return true;
        }
        if (!N.dbgHero) {
            N.dbgHero = 1;
            var hk = [];
            try { for (var kk in x) hk.push(kk + ":" + (typeof x[kk])); } catch (e0) {}
            log("hero probe: sideKeys=[" + hk.join(",") + "] tried=" + cands.join("/"));
        }
        return false;
    }
    /* 时间缩放组件: 靠明文字段 hTimeScale 认, 认到后缓存槽名 */
    function tsComp(ent) {
        if (N.hy) return ent[N.hy];
        for (var k in ent) {
            var v;
            try { v = ent[k]; } catch (e) { continue; }
            if (v && typeof v === "object" && typeof v.hTimeScale === "number") {
                N.hy = k; log("timeScale comp = ent." + k); return v;
            }
        }
        return null;
    }

    /* ---------- 3. 按指纹找函数 ---------- */
    function findFn(obj, test) {
        if (!obj) return null;
        for (var k in obj) {
            var v;
            try { v = obj[k]; } catch (e) { continue; }
            if (typeof v !== "function") continue;
            if (test(srcOf(v))) return k;
        }
        return null;
    }

    /* ---------- 4. 战斗静态逻辑类: 伤害公式 / 技能门 / 技能消耗 / 死亡 ---------- */
    function tryLogic(K) {
        if (N.logicDone) return;
        /* 指纹必须同时含 maxApDefRate + baseCritDamage + atkEntity:
           atkEntity/target 是本作明文字段(钩子本身已依赖)。游戏包里属性初始化方法
           .bJV 也含前两个明文(AttributeParamTable 初始化)，只按前两个会被它抢占，
           真伤害公式(battleLogic .GD)再也挂不上 -> 秒杀/伤害倍率同时失效
           (2026-10-06 MuMu 自举 exports 线实测 formula=.bJV)。 */
        var fv = findFn(K, function (s) {
            return s.indexOf("maxApDefRate") >= 0 && s.indexOf("baseCritDamage") >= 0 &&
                   s.indexOf("atkEntity") >= 0;
        });
        if (!fv) {
            var dec = findFn(K, function (s) {
                return s.indexOf("maxApDefRate") >= 0 && s.indexOf("baseCritDamage") >= 0;
            });
            if (dec) log("!! damage-formula candidate ." + dec + " rejected by fingerprint (no atkEntity)");
            return;
        }
        N.logicDone = 1;
        N.FV = fv;
        log("battle-logic class hit: damage formula = ." + fv);

        /* ---- 挂钩(无条件安装, 开关在钩子内部读) ---- */
        var oFV = K[fv];
        K[fv] = function (ctx, hit, ratio, canCrit) {
            var d = oFV.apply(this, arguments);
            try {
                if (N.dbgFv === undefined) N.dbgFv = 0;
                if (N.dbgFv < 3 && hit) {
                    N.dbgFv++;
                    var _ak = [], _sk = [];
                    try { for (var _k in hit.atkEntity) _ak.push(_k); } catch (e1) {}
                    try { var _h = hit.atkEntity && hit.atkEntity[N.hD]; for (var _k2 in _h) _sk.push(_k2); } catch (e2) {}
                    log("formula call #" + N.dbgFv + " d=" + d +
                        " mineAtk=" + isMine(hit.atkEntity) + " mineTgt=" + isMine(hit.target) +
                        " hD=" + N.hD + " camp=" + N.camp + " ctx=" + N.teams + "/" + N.teamCamp +
                        " atkKeys=[" + _ak.join(",") + "]" +
                        " sideKeys=[" + _sk.join(",") + "]" +
                        " campVals[" + campProbe(hit.atkEntity) + "]");
                }
                if (hit && d > 0 && isMine(hit.atkEntity) && !isMine(hit.target)) {
                // 咽喉 = 唯一伤害数值公式(指纹: 明文 maxApDefRate + baseCritDamage)。
                // 在公式里放大而不是在扣血口放大, 飘字/结算数值才会同步。
                // 命中上下文的 atkEntity / target 本身是明文字段, 不需要发现。
                // 伤害倍率(滑块 1..50, 1=原倍率) 与 秒杀(x100) 共用这一个咽喉。
                var _f1 = false, _dm = 1;
                try { _f1 = !!MOD.feature1; _dm = MOD.damage; } catch (readErr) {}
                var _origD = d;                       /* 放大前原值（上报合理化用） */
                if (_dm > 1) d = d * _dm;            /* 1 伤害倍率滑块 1..50, 1=原倍率 */
                if (_f1) d = Math.ceil(d * 100);     /* 2 秒杀: 玩家 x100 伤害 */
                if (d > 1e9) d = 1e9;                /* 上限, 防数值溢出 */
                if (d !== _origD) {
                    try {
                        hit.__starryOrigD = _origD; hit.__starryBoostD = d;
                        REPORT.dmgN++; REPORT.dmgOrigSum += _origD; REPORT.dmgBoostSum += d;
                    } catch (eRec) {}
                }
                }
            } catch (e) {}
            return d;
        };
        log("feature1 hooked");

        /* 技能消耗函数(指纹: 明文 maxCdTime + "充能 -= 1" 结构) */
        var fg = findFn(K, function (s) {
            return s.indexOf("maxCdTime") >= 0 && /\w+\.\w+\s*>\s*0\s*\)\s*\w+\.\w+\s*-=\s*1/.test(s);
        });
        if (fg) {
            N.Fg = fg;
            var fgs = srcOf(K[fg]), m;
            m = /\w+\.(\w+)\s*>\s*0\s*\)\s*\w+\.(\w+)\s*-=\s*1/.exec(fgs);
            if (m) { N.CZ = m[1]; N.CY = m[2]; }
            m = /\w+\.(\w+)\s*=\s*\w+\.maxCdTime/.exec(fgs);
            if (m) { N.cd = m[1]; }
            m = /if\s*\(\s*\w+\.(\w+)\s*\)\s*\{\s*\w+\.\w+\s*=\s*Math\.max\(0,/.exec(fgs);
            if (m) { N.Da = m[1]; }
            if (N.hp) {
                m = new RegExp("if\\s*\\(\\s*\\w+\\.(\\w+)\\s*\\)\\s*\\{\\s*var\\s+\\w+\\s*=\\s*\\w+\\." + N.hp + "\\s*,").exec(fgs);
                if (m) { N.Db = m[1]; }
            }
            log("skill cost = ." + fg + "  fields: maxCharge=" + N.CZ + " charge=" + N.CY +
                " cd=" + N.cd + " mpCost=" + N.Da + " hpCost=" + N.Db);
        } else log("!! skill cost fn NOT FOUND");

        /* 技能门(指纹: 用上面拿到的 CZ/CY/cd 拼出它特有的三元式) */
        var ff = null;
        if (N.CZ && N.CY && N.cd) {
            var re = new RegExp("\\w+\\." + N.CZ + "\\s*>\\s*0\\s*\\?\\s*\\w+\\." + N.CY + "\\s*<=\\s*0\\s*:\\s*\\w+\\." + N.cd);
            ff = findFn(K, function (s) { return re.test(s); });
            if (ff) {
                N.Ff = ff;
                var m2 = /null\s*==\s*\w+\s*\|\|\s*!\w+\.(\w+)/.exec(srcOf(K[ff]));
                if (m2) { N.Dc = m2[1]; }
                log("skill gate = ." + ff + "  unlockedField=" + N.Dc);
            } else log("!! skill gate NOT FOUND");
        }

        //// 无限技能
        // 咽喉1 = 技能门(战斗逻辑与 UI 技能按钮共用同一个函数, 改这里按钮同步亮起)
        // 咽喉2 = 释放消耗: 临时清零蓝耗/血耗, 事后把 cd 归零、充能补满
        if (ff) {
            var oFf = K[ff];
            K[ff] = function (ent, sk) {
                try {
                    if (MOD.feature3) {
                    if (sk && (!N.Dc || sk[N.Dc]) && isMine(ent)) return true;
                    }
                } catch (e) {}
                return oFf.apply(this, arguments);
            };
        }
        if (fg && N.cd) {
            var oFg = K[fg];
            K[fg] = function (ent, sk) {
                var on = false;
                try { on = !!(MOD.feature3 && sk && isMine(ent)); } catch (e) {}
                if (!on) return oFg.apply(this, arguments);
                var da = 0, db = 0, cz = 0, hasDa = false, hasDb = false, called = false, r;
                function restoreCosts() {
                    try { if (hasDa) sk[N.Da] = da; } catch (restoreDaErr) {}
                    try { if (hasDb) sk[N.Db] = db; } catch (restoreDbErr) {}
                }
                try {
                    if (N.Da) { da = sk[N.Da]; sk[N.Da] = 0; hasDa = true; }
                    if (N.Db) { db = sk[N.Db]; sk[N.Db] = 0; hasDb = true; }
                    if (N.CZ) cz = sk[N.CZ];
                    called = true;
                    r = oFg.apply(this, arguments);
                } catch (costErr) {
                    restoreCosts();
                    if (!called) {
                        try { return oFg.apply(this, arguments); } catch (fallbackErr) { return; }
                    }
                    return r;
                }
                restoreCosts();
                try { sk[N.cd] = 0; } catch (cdErr) {}
                try { if (N.CY && cz > 0) sk[N.CY] = cz; } catch (chargeErr) {}
                return r;
            };
        }
        log("feature3 hooked (gate=" + !!ff + " cost=" + !!fg + ")");

        //// 敌人0伤害的代码逻辑(第二处: 死亡例程)
        // 死亡例程内部直接把当前HP写 0, 绕过扣血口。
        // 指纹 = 明文 hitDirType + "把HP字段置0"
        var gj = null;
        /* 2026-10-25（1.1.9.1 实测）：名字发现会串类 —— 本轮 N.hp 落到 bhd，而死亡例程里真正
         * 被清 0 的字段是同一实体的 e.hw.bhC，于是旧「单名匹配」直接落空（无敌少一条挂点）。
         * 改成结构判据：函数体同时含明文 hitDirType 且把某个短字段置 0（实测唯一命中 HQ：
         *   e.hw.bhC = 0; e.hF.blj = 1; ... hitDirType: 0 ...），旧名匹配保留作兜底。 */
        gj = findFn(K, function (s) {
            if (s.indexOf("hitDirType") < 0) return false;
            /* 必须打在**属性组件**上：死亡例程实测形态 e.hw.bhC = 0。
             * 只写 /\.\w+ = 0;/ 会先命中击退例程 FX（1.1.9.1 实测误挂 FX）。 */
            return /\.hw\.[A-Za-z_$][\w$]{1,4}\s*=\s*0\s*;/.test(s);
        });
        if (!gj && N.hp) {
            var reHp = new RegExp("\\.\\s*" + N.hp + "\\s*=\\s*0\\s*;");
            gj = findFn(K, function (s) { return s.indexOf("hitDirType") >= 0 && reHp.test(s); });
        }
        if (gj) {
            N.GJ = gj;
            var oGJ = K[gj];
            K[gj] = function (ent) {
                try {
                    if (MOD.feature2) {
                    if (isMine(ent)) return;
                    }
                } catch (e) {}
                return oGJ.apply(this, arguments);
            };
            log("feature2 death-route hooked = ." + gj);
        } else log("!! death route NOT FOUND (hp=" + N.hp + ")");
    }

    /* ---------- 5. 实体类: 唯一扣血口 ---------- */
    /* ☠ 只用 lockMinHP + finalHurtValue 会撞车: 属性组件有个"清零"方法
       (this.finalDamage = 0; this.finalHurtValue = 0; this.lockMinHP = 0;)
       三个词全含, 而且它所在模块【比实体模块先加载】→ 会把 entDone 占掉,
       真正的扣血口就再也挂不上(实机表现: 只有无敌不生效)。
       判据必须是【当前HP 减 伤害 再 clamp 到 lockMinHP】这个减法。 */
    var RE_APPLY = /(\w+)\.(\w+)\s*=\s*Math\.max\(\1\.\2\s*-\s*\w+,\s*\1\.lockMinHP\)/;
    function tryEntity(Cls) {
        if (N.entDone || !Cls.prototype) return;
        var hx = findFn(Cls.prototype, function (s) {
            return s.indexOf("finalHurtValue") >= 0 && RE_APPLY.test(s);
        });
        if (!hx) {
            /* 撞车时留一条线索, 便于以后排查 */
            var decoy = findFn(Cls.prototype, function (s) {
                return s.indexOf("lockMinHP") >= 0 && s.indexOf("finalHurtValue") >= 0;
            });
            if (decoy) log("skip decoy .prototype." + decoy + " (no hp-subtraction)");
            return;
        }
        N.entDone = 1;
        N.hX = hx;
        log("entity class hit: damage-apply = .prototype." + hx);

        var oHX = Cls.prototype[hx];
        Cls.prototype[hx] = function (atk, dmg, hit) {
            /* 上报合理化：先取 before 并消费 hit 上的「放大前原值」标记 */
            var _sod = null, _ab = null, _vb = null;
            try {
                if (hit && typeof hit.__starryOrigD === 'number' && hit.__starryBoostD === dmg) {
                    _sod = hit.__starryOrigD;
                    if (atk && atk.hx) _ab = atk.hx.finalDamage;
                    if (this && this.hx) _vb = this.hx.finalHurtValue;
                }
                if (hit) { delete hit.__starryOrigD; delete hit.__starryBoostD; }
            } catch (eCap) { _sod = null; }
            try {
                if (MOD.feature2) {
                //// 敌人0伤害的代码逻辑
                // 咽喉 = 全局唯一扣血口(指纹: 明文 lockMinHP + finalHurtValue)。
                //        普攻 / DOT / 反伤 / 技能自扣血 / GM 全部走这里。
                if (isMine(this)) {
                    if (hit) hit.finalDamage = 0;      /* 飘字显示 0(明文字段) */
                    return;
                }
                }
            } catch (e) {}
            var _rr = oHX.apply(this, arguments);
            try {
                if (_sod !== null) {
                    var _fa = false, _fv = false;
                    if (_ab !== null && atk && atk.hx && atk.hx.finalDamage !== _ab) { atk.hx.finalDamage = _ab + _sod; _fa = true; }
                    if (_vb !== null && this && this.hx && this.hx.finalHurtValue !== _vb) { this.hx.finalHurtValue = _vb + _sod; _fv = true; }
                    REPORT.dmgFixedN++; REPORT.dmgFixSum += _sod;
                    if (REPORT.logN < 8) {
                        REPORT.logN++;
                        rlog("dmg restore #" + REPORT.dmgFixedN + " orig=" + _sod + " boosted=" + dmg +
                             " atkFixed=" + _fa + " vicFixed=" + _fv +
                             " finalDamage=" + (atk && atk.hx ? atk.hx.finalDamage : "?") +
                             " finalHurtValue=" + (this && this.hx ? this.hx.finalHurtValue : "?"));
                    }
                }
            } catch (eFix) {}
            return _rr;
        };
        log("feature2 hooked");
    }

    /* ---------- 6. 移动系统: 移速 ---------- */
    function trySystem(Cls) {
        if (N.sysDone || !Cls.prototype) return;
        var up = Cls.prototype.update;                 /* update 是明文 ECS API 名 */
        if (typeof up !== "function") return;
        var s = srcOf(up);
        if (s.indexOf("worldTimeScale") < 0 || s.indexOf("hitPauseTimeScale") < 0 || s.indexOf("hTimeScale") < 0) return;
        N.sysDone = 1;
        log("movement system hit");

        var oUp = up;
        Cls.prototype.update = function (list) {
            try {
                if (this.context && N.ctxKey && this.context[N.ctxKey]) CTX = this.context[N.ctxKey];
            } catch (e) {}
            var touched = null;
            try {
                if (MOD.speed > 1) {
                //// 移速
                // 水平位移 = 速度 * (dt * worldTimeScale * hitPauseTimeScale * hTimeScale)。
                // 进 update 前把我方英雄的 hTimeScale 乘 3、出来还原, 等价于把水平
                // 步长放大 3 倍;垂直/跳跃走 vTimeScale 分支, 不受影响。
                if (list && list.length) for (var i = 0; i < list.length; i++) {
                    var ent = list[i];
                    if (!isMyHero(ent)) continue;
                    var hy = tsComp(ent);
                    if (!hy) continue;
                    var _sp = (MOD.speed > 0 ? MOD.speed : 1); hy.hTimeScale = hy.hTimeScale * _sp;
                    if (!touched) touched = [];
                    touched.push([ hy, _sp ]);
                }
                }
            } catch (e) {}
            try {
                return oUp.apply(this, arguments);
            } finally {
                if (touched) for (var j = 0; j < touched.length; j++) {
                    try { touched[j][0].hTimeScale = touched[j][0].hTimeScale / (touched[j][1] || 1); } catch (e) {}
                }
            }
        };
        log("feature4 hooked");
    }


    /* ---------- 6b. 自动战斗特权: 仅在开关开启时放行 AUTO_BATTLE 判定 ---------- */
    /* 指纹只依赖混淆器不动的明文: 枚举成员 AUTO_BATTLE / BuffTableEnum。
     * 2026-09-21 热更(res 1.0.98.10)把 buff 管理器方法改名为 bXP, 旧指纹写死 "bVs(" 后全部落空;
     * 2026-10-05 本覆盖文件漏同步该修法 -> 1.0.3 正式包在热更 res 1.1.4.0 上再次失效($CBN)。
     * 现在两级指纹: 主指纹 BuffTableEnum.AUTO_BATTLE 结构, 兜底指纹 = 短函数里
     * 直接 return 一次 buff 查询调用; 并对"含 AUTO_BATTLE 但被拒"的函数留日志。 */
    function tryAuto(Cls) {
        if (N.autoDone || !Cls || !Cls.prototype) return;
        var f = findFn(Cls.prototype, function (s) {
            return s.indexOf("AUTO_BATTLE") >= 0 && s.indexOf("BuffTableEnum") >= 0 &&
                   s.indexOf("return") >= 0 && s.length < 600;
        });
        if (!f) {
            f = findFn(Cls.prototype, function (s) {
                return s.indexOf("AUTO_BATTLE") >= 0 && s.length < 400 &&
                       /return\s+[\w$.]+\.[\w$]+\s*\(/.test(s);
            });
        }
        if (!f) {
            var cand = findFn(Cls.prototype, function (s) { return s.indexOf("AUTO_BATTLE") >= 0; });
            if (cand) {
                var clen = -1;
                try { clen = srcOf(Cls.prototype[cand]).length; } catch (e) {}
                log("!! auto-battle candidate .prototype." + cand + " rejected by fingerprint len=" + clen);
            }
            return;
        }
        if (!Object.prototype.hasOwnProperty.call(Cls.prototype, f)) return;
        var orig = Cls.prototype[f];
        if (typeof orig !== "function") return;
        N.autoDone = 1;
        N.autoFn = f;
        Cls.prototype[f] = function () {
            try {
                if (MOD.feature5) {
                    if (!N.autoGranted) { N.autoGranted = 1; log("auto-battle privilege granted"); }
                    return true;
                }
            } catch (e) {}
            return orig.apply(this, arguments);
        };
        log("auto-battle privilege hooked = .prototype." + f);
    }


    /* ---------- 7. 启动: 先扫全部模块源码取名, 再懒包装目标模块 ---------- */

    /* ---------- 6c. 结算面板打开时机（自动出售/分解/穿戴/兵底重复的触发器） ----------
     * 2026-10-26（res 1.1.10.0）：fguiMgr 的「按名取面板实例」链已完全消失
     * （main 包里 cUU.bdG 那个短名已改作它用）⇒ 旧轮询方式只能永远拿到 null
     * （实机表现：panels=0，自动出售/分解/穿戴永不触发，自动重复仅靠游戏自带设置位）。
     * 改成钩【面板自己的打开方法】：指纹只用 fgui 子节点名 btnList/btn_again/btn_toNext
     * （这些名字写在 UI 资产里，混淆器不动）。命中后往 window.__starry_fin 写一个事件，
     * 自动化层（auto_layer.js）只读这个事件，不再自己去翻 UI 管理器。 */
    var PANEL_N = 0;
    var PANEL_HOOKED = 0;
    /* 2026-11-10（res 1.1.18.0 实测）：**自污染修正**。
     * 旧实现把 "auto_btn_again" 字面量写进了包装函数体，而被包装的正是面板打开方法 wz；
     * 之后 findFn(this, …) 遍历原型时先命中「已被包装的 wz 自己」（它的源码里带着这个字面量）
     * ⇒ againKey=wz ⇒ 自动化层的兜底调用 = 重新打开结算面板
     * ⇒ 实测 [fin] #1→#4 每 6.5 秒一次、永远进不了下一关（用户报「自动重复挑战没做对」）。
     * 修法：① 指纹字面量改成运行时拼接的 AGAIN_TAG，包装器源码里不再出现完整串；
     *       ② 一律排除含 btnList 的方法（打开方法带 btnList，倒计时/再战方法不带）；
     *       ③ 分开发现「启动 3 秒倒计时」与「每秒刷新按钮文字」两个方法，
     *          自动化层兜底只调「启动」那一个 —— 与游戏自身同一机制，不代打。 */
    var AGAIN_TAG = ["auto", "btn", "again"].join("_");
    /* 【自污染防线 2.0 · 2026-11-10 小米机实测】
     * Function.prototype.toString 会把**注释一起**返回：上一版把指纹字面量留在注释里，
     * 于是包装器源码自己带着那个字面量 ⇒ findFn 命中"我们刚换上去的打开方法"⇒ againApi=wz
     * ⇒ 兜底把结算面板重新打开（[fin] #1→#4 死循环）。
     * 现在三道防线：① 测试里排除含我们标记（__starry_fin / __starryPnlWrap）的源码；
     *              ② 发现动作放在【包装之前】对原型做，那时原型上还没有包装器；
     *              ③ 注释里不出现完整指纹字面量。 */
    function panelSkipOwn(s) {
        return s.indexOf("__starry_fin") >= 0 || s.indexOf("__starryPnlWrap") >= 0;
    }
    /* 倒计时刷新方法（epY）：体内做 UI 文字更新（bBP）+ 倒计时自减，唯一引用那个 UI 名的函数 */
    function findPanelAgain(obj) {
        return findFn(obj, function (s) {
            if (panelSkipOwn(s)) return false;
            if (s.indexOf(AGAIN_TAG) < 0) return false;
            if (s.indexOf("btnList") >= 0) return false;
            return s.indexOf("bBP") >= 0;
        });
    }
    /* 启动 3 秒倒计时的方法（epW）：体内不引用那个 UI 名（只调刷新方法），
     * 所以 2026-11-10 小米机实测 againApi=无/epY —— 按 UI 名永远找不到它。
     * 改用不随混淆漂移的字面量：定时器周期 1e3 + 重复次数 -1 + 调用刷新方法。 */
    function findPanelStart(obj, tickKey) {
        return findFn(obj, function (s) {
            if (panelSkipOwn(s)) return false;
            if (s.indexOf("btnList") >= 0) return false;
            if (tickKey && s.indexOf(tickKey) < 0) return false;
            return s.indexOf("1e3") >= 0 && s.indexOf(", -1") >= 0;
        });
    }
    function tryPanel(Cls) {
        if (!Cls || !Cls.prototype || Cls.__starryPanelHooked) return;
        var op = findFn(Cls.prototype, function (s) {
            /* battleMgr 是明文管理器名：同模块的 onUILoad 也带三个 btn 名，只有打开方法带它 */
            return s.indexOf("battleMgr") >= 0 && s.indexOf("btn_toNext") >= 0 &&
                   s.indexOf("btn_again") >= 0 && s.indexOf("btnList") >= 0;
        });
        if (!op) return;
        var orig = Cls.prototype[op];
        if (typeof orig !== "function") return;
        /* 包装**之前**先在原型上把两个方法定死（此时原型上还没有我们的包装器，天然不会自我命中） */
        var pTick = null, pStart = null;
        try { pTick = findPanelAgain(Cls.prototype); } catch (e1a) {}
        try { pStart = findPanelStart(Cls.prototype, pTick); } catch (e1b) {}
        try { Cls.__starryPanelHooked = 1; } catch (e0) {}
        PANEL_HOOKED = 1;
        /* 2026-11-24：把"钩子已装"这个事实导出给 auto_layer。
         * 之前 auto 层只能用 window.__starry_fin 判，而它在首次结算前必然为空
         * ⇒ 冷启日志里出现与事实相反的告警（baseline 明明已挂 wA）。 */
        try { window.__starry_panel_hooked = 1; } catch (e0c) {}
        var wrapper = function () {
            var r = orig.apply(this, arguments);
            try {
                PANEL_N++;
                var tk = pTick, st = pStart;
                if (!tk) { try { tk = findPanelAgain(this); } catch (e2) {} }
                if (!st && tk) { try { st = findPanelStart(this, tk); } catch (e3) {} }
                window.__starry_fin = { n: PANEL_N, t: Date.now(), inst: this, again: tk || "", start: st || "" };
            } catch (e) {}
            return r;
        };
        try { wrapper.__starryPnlWrap = 1; } catch (e0b) {}
        Cls.prototype[op] = wrapper;
        log("result panel open hook = .prototype." + op + " (btnList/btn_again/btn_toNext)");
    }
    var srcs = {}, id, nmod = 0;
    for (id in REG) {
        if (!REG[id] || typeof REG[id][0] !== "function") continue;
        var s0 = srcOf(REG[id][0]);
        if (s0) { srcs[id] = s0; nmod++; }
    }
    log("boot: " + nmod + " modules, toString " + (nmod > 0 ? "OK" : "UNAVAILABLE — 自愈无法工作"));
    /* 2026-10-25（1.1.9.1 实测）：短名必须**在战斗包里采**。全局采集会被 game/main 包里
     * 同名形态抢走（本轮实测采到 hx=hy.bmN / camp=hE.blx / ctx=bnR.../hp=bhd，而战斗包真名是
     * hy.bnm / hE.blW / boq.../bhC）⇒ isMine() 判反 ⇒ 伤害倍率/秒杀/无敌/无限技能全部静默失效
     * （dmg hit pending=none 就是这个）。这里只从含「伤害公式三指纹」的模块采集，采不到再回退全局。 */
    /* 2026-10-26（res 1.1.10.0 静态取证 + 实机 ld8 日志）：上面那条「只看三指纹模块」的规则
     * 在 1.1.10.0 上适得其反 —— 伤害公式模块只剩 atkEntity，实体/阵营/血量/世界引用全在
     * **别的模块**里（实测 harvest scope=$KC 单个模块 ⇒ names: camp/hp/ctx/world 全 undefined
     * ⇒ isMine 恒 false，四项静默全灭）。
     * 现在改成：本 bundle 内**全量模块**两轮采集，含战斗明文的模块排前面（防串类）。
     * N 是 per-bundle 的（MOD_boot 每次被某个包调用就新建一份），所以全量扫也不会把
     * game/main 包里的同名形态采进战斗包这一份（跨包串名才是 2026-10-25 那次真因）。 */
    var harvestIds = [], _restIds = [];
    for (id in srcs) {
        var _hs = srcs[id];
        if (_hs.indexOf("maxApDefRate") >= 0 || _hs.indexOf("baseCritDamage") >= 0 ||
            _hs.indexOf("atkEntity") >= 0 || _hs.indexOf("lockMinHP") >= 0 ||
            _hs.indexOf("hitPauseTimeScale") >= 0 || _hs.indexOf("isPlayerCamp") >= 0) harvestIds.push(id);
        else _restIds.push(id);
    }
    harvestIds = harvestIds.concat(_restIds);
    for (var _hi = 0; _hi < harvestIds.length; _hi++) harvestA(srcs[harvestIds[_hi]]);
    for (var _hj = 0; _hj < harvestIds.length; _hj++) harvestB(srcs[harvestIds[_hj]]);
    log("harvest scope: " + harvestIds.join(","));
    MOD_boot.names = N;                /* 排查用: 控制台看 MOD_boot.names */
    /* 2026-10-25（1.1.9.1）：自动战斗的解锁判定是 buff 查询 bZF(BuffTableEnum.AUTO_BATTLE)，
     * 枚举值运行时不一定能遍历到（实测 findEnum 失败）。这里直接从**模块源码文本**抠数字：
     * 打包产物里枚举表是字面量 AUTO_BATTLE: <n>，一次 regex 即可，不写死数字。 */
    if (N.autoBattleEnum === undefined) {
        for (id in srcs) {
            var _mm = /AUTO_BATTLE\s*[:=]\s*(\d+)/.exec(srcs[id]);
            if (_mm) { N.autoBattleEnum = Number(_mm[1]); break; }
        }
        for (id in srcs) {
            var _mf = /MONTH_CARD_OPEN\s*[:=]\s*(\d+)/.exec(srcs[id]);
            if (_mf) { N.monthCardEnum = Number(_mf[1]); break; }
        }
        log("auto-battle enum from src: " + (N.autoBattleEnum === undefined ? "NOT FOUND" : N.autoBattleEnum) +
            " monthCardOpen=" + (N.monthCardEnum === undefined ? "NOT FOUND" : N.monthCardEnum));

    /* 2026-11-04：**导出给自动化层**。此前只打日志、没挂 window —— auto 层的
       「MONTH_CARD_OPEN 放行」一路读到 undefined ⇒ 自动战斗按钮永远解不开。
       每个 bundle 都会各跑一次 MOD_boot（main 能反查到 800/26，game 反查不到），
       所以只写「本次确实取到值」的字段，禁止用 undefined 覆盖前一次成果。 */
    try {
        if (N.autoBattleEnum !== undefined) window.__starry_autoEnum = N.autoBattleEnum;
        if (N.monthCardEnum !== undefined) window.__starry_monthCardEnum = N.monthCardEnum;
    } catch (eExp) {}
    }
    log("names: hx=" + N.hx + "." + N.isPlayer + "  camp=" + N.hD + "." + N.camp +
        "  ctx=" + N.ctxKey + "/" + N.teams + "/" + N.teamCamp + "  hp=" + N.hp + "  world=" + N.world);

    function scan(exp) {
        if (!exp) return;
        for (var k in exp) {
            var V;
            try { V = exp[k]; } catch (e) { continue; }
            /* 2026-10-25：cocos bundle 常见 exports.default = 类 / 命名空间对象，旧扫描只认
             * typeof === "function"，整包被静默跳过（1.1.9.1 自动战斗所在导出就是这种形态
             * ⇒ auto=NO）。这里拆一层 default 再判函数。 */
            if (typeof V !== "function") {
                try { if (V && typeof V["default"] === "function") V = V["default"]; } catch (e2) {}
            }
            if (typeof V !== "function") continue;
            try { tryLogic(V); } catch (e) { log("tryLogic ERR: " + e); }
            try { tryEntity(V); } catch (e) { log("tryEntity ERR: " + e); }
            try { trySystem(V); } catch (e) { log("trySystem ERR: " + e); }
            try { tryAuto(V); } catch (e) { log("tryAuto ERR: " + e); }
            try { tryPanel(V); } catch (e) { log("tryPanel ERR: " + e); }
        }
    }
    var targets = [];
    for (id in srcs) {
        var s = srcs[id];
        /* 2026-10-26：结算面板模块（自动出售/分解/穿戴/兵底重复的触发时机）只带 fgui 子节点名
         * btn_toNext，四个战斗明文一个都没有 ⇒ 过滤里必须加上它，否则面板永远进不了扫描列表。 */
        if (s.indexOf("maxApDefRate") < 0 && s.indexOf("lockMinHP") < 0 &&
            s.indexOf("hitPauseTimeScale") < 0 && s.indexOf("AUTO_BATTLE") < 0 &&
            s.indexOf("btn_toNext") < 0) continue;
        targets.push(id);
        (function (mid, entry) {
            var orig = entry[0];
            entry[0] = function (req, mod, exp) {
                orig.apply(this, arguments);
                try { scan(mod && mod.exports ? mod.exports : exp); } catch (e) { log("scan ERR: " + e); }
            };
        })(id, REG[id]);
    }
    log("wrapped " + targets.length + " target modules: " + targets.join(","));

    /* 全部模块跑完后报一次总账(入口列表会立刻同步执行完所有模块) */
    try {
        setTimeout(function () {
            log("REPORT  formula=" + N.FV + " apply=" + N.hX + " gate=" + N.Ff +
                " cost=" + N.Fg + " death=" + N.GJ + " movesys=" + (N.sysDone ? "yes" : "NO") +
                " auto=" + (N.autoDone ? "yes" : "NO") + " panelHook=" + (PANEL_HOOKED ? "yes" : "NO"));
            log("REPORT  MOD=" + (typeof MOD === "undefined" ? "undefined" :
                ("f1=" + MOD.feature1 + " f2=" + MOD.feature2 + " f3=" + MOD.feature3 + " f4=" + MOD.feature4 + " f5=" + MOD.feature5 + " dmg=" + MOD.damage)));
        }, 3000);
    } catch (e) {}

    /* ---------- 7. 结算 useTime 合理化：包 battleMgr.bJr ---------- */
    function onSettlePayload(payload) {
        try {
            if (!payload || typeof payload !== 'object') return;
            var cr = payload.completeResult;
            if (!cr || typeof cr.useTime !== 'number') return;
            REPORT.settleN++;
            var k = 1;
            try { k = (window.__starry_speed && window.__starry_speed.speedMul > 1) ? window.__starry_speed.speedMul : 1; } catch (eK) {}
            var cur = cr.useTime;
            REPORT.useTimeRaw = cur;
            if (k > 1) {
                var want = Math.floor(cur / k);
                if (want < 1000) want = 1000;
                cr.useTime = want;
                REPORT.settleCompN++;
                REPORT.useTimeReported = want;
                if (REPORT.logN < 12) { REPORT.logN++; rlog("settle useTime " + cur + " -> " + want + " (k=" + k + ") compN=" + REPORT.settleCompN); }
            } else {
                REPORT.useTimeReported = cur;
                if (REPORT.logN < 12) { REPORT.logN++; rlog("settle useTime " + cur + " (k=1 untouched) n=" + REPORT.settleN); }
            }
        } catch (e) {}
    }
    function tryInstallSettleReport() {
        try {
            var g = window.$eZ;
            if (!g || !g.battleMgr) return false;
            var bm = g.battleMgr;
            if (typeof bm.bJr !== 'function') return false;
            if (bm.bJr.__starrySettleWrap) { REPORT.settleWrapped = 1; return true; }
            var oBr = bm.bJr;
            var w = function (payload) {
                try { onSettlePayload(payload); } catch (e0) {}
                return oBr.apply(this, arguments);
            };
            w.__starrySettleWrap = 1;
            bm.bJr = w;
            REPORT.settleWrapped = 1;
            rlog("settle hook installed on battleMgr.bJr");
            return true;
        } catch (e) { return false; }
    }
    try {
        if (!REPORT.settleTimer && !REPORT.settleWrapped) {
            if (!tryInstallSettleReport()) {
                var _rTries = 0;
                var _rTimer = setInterval(function () {
                    _rTries++;
                    if (tryInstallSettleReport() || _rTries > 3600) { clearInterval(_rTimer); REPORT.settleTimer = 0; }
                }, 500);
                REPORT.settleTimer = 1;
            }
        }
    } catch (eInst) {}
}

window.__starry_capture = function (reg) {
  try { MOD_boot(reg); } catch (e) {
    try { if (window.__starry_nlog) window.__starry_nlog("[MODMOD] boot ERR: " + e); } catch (ignored) {}
  }
  return reg;
};

try {
  if (window.__starry_nlog) window.__starry_nlog("[MODMOD] capture installed");
} catch (e) {}
