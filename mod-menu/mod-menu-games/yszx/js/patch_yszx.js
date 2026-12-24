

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
  Object.defineProperty(M, "feature5", { get: function () { return R(7); } });   /* 自动战斗 */
  Object.defineProperty(M, "speed", { get: function () { return V(5); } });      /* 移动速度 1..10 */
  Object.defineProperty(M, "damage", { get: function () { return V(1); } });     /* 伤害倍率 1..50 */
  Object.defineProperty(M, "feature6",  { get: function () { return R(8); } });  /* 解锁金卡 */
  Object.defineProperty(M, "feature7",  { get: function () { return R(10); } }); /* 自动重复挑战 */
  Object.defineProperty(M, "feature8",  { get: function () { return R(11); } }); /* 自动出售 */
  Object.defineProperty(M, "feature9",  { get: function () { return R(12); } }); /* 自动分解 */
  Object.defineProperty(M, "bspeed",    { get: function () { return V(6); } }); /* 战斗加速 */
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
/* ============================================================================
 * 星光「战斗加速层」(speed layer) —— 2026-11-23 从 ac_layer.js 第 7 节原样抽出
 *
 * 为什么单独成文件：战斗加速（菜单第 6 项 Slider_战斗加速:1:5:1）的实现体原本长在
 * 「星空过检测层」ac_layer.js 里（旧 L421-556）。移除过检测层时这一项是功能层必须
 * 保留的，所以把加速实现迁到本文件；本层【不含】任何检测/闸门/出口挂钩/伤害还原/
 * 结算补偿代码，也不写任何上报字段。
 *
 * 落点三条路线，互斥使用（同一个 k 被算两次 = k²，战斗会打成幻灯片）：
 *   主路线  挂引擎 calculateDeltaTime，把每帧 _deltaTime ×k  ⇒ 真·全局变速
 *   兜底①  战斗内 battle world 的 worldTimeScale（明文名做结构发现）
 *   兜底②  战斗外 cc.director.getScheduler().setTimeScale(k)
 *
 * 铁律：不写死 ctrl/world 的混淆短名（hook-rules §24），world 用明文名 worldTimeScale
 * 做 BFS 结构发现，命中路径记进 SPEED.speedPath 便于复现；找不到就不猜、不硬取值。
 *
 * 对外唯一接口：window.__starry_speed
 *   { applySpeed, installDeltaScale, startSpeedLoop,
 *     tickSeen, dtScaled, speedMul, dtHits, speedPath, schedClock }
 *   tickSeen 由 calculateDeltaTime 包装器每帧自增（替代原 AC 层的墙钟 tickSeen，
 *   自动化层的 battleSignal 次通道读它判断"是否在战斗中"）。
 * ========================================================================== */
;(function () {
  /* 版本仲裁：真机加载顺序 = 引擎先跑 files/res/main.js（内嵌旧副本），原生 evalString
   * splice 的新副本随后才到。只有「同版或更新版」才让位，低版本一律接管覆盖。 */
  var SPEED_VER = 1;
  if (typeof window === "undefined") return;
  var _prev = window.__starry_speed;
  if (_prev && (_prev.__v | 0) >= SPEED_VER) return;
  var TAG = "[SPEED] ";
  function log(s) {
    try { if (window.__starry_nlog) window.__starry_nlog(TAG + s); } catch (e) {}
    try { if (window.MOD_LOG) window.MOD_LOG.push(TAG + s); } catch (e) {}
    try { if (window.console && console.log) console.log(TAG + s); } catch (e) {}
  }

  var SPEED = {
    __v: SPEED_VER,
    /* 战斗加速（全局时间缩放）字段账本 */
    speedMul: 1, speedHits: 0, speedPath: "", schedClock: 1, schedHits: 0,
    dtScaled: false, dtHits: 0, speedHolder: null, speedLoopOn: false,
    /* 帧计数：由 calculateDeltaTime 包装器自增 */
    tickSeen: 0
  };
  window.__starry_speed = SPEED;

  /* 战斗加速的施加链：**载入即启动**，不依赖任何 capture 入口（实测：主包 capture
   * 迟迟不来时之前只有 tick 一条路，而 tick 只在战斗里跑 ⇒ 菜单开到 3 也毫无反应）。
   * 幂等：只允许一条自重排链。 */
  SPEED.startSpeedLoop = function () {
    if (SPEED.speedLoopOn) return;
    SPEED.speedLoopOn = true;
    log("battle-speed: apply loop started (load-time)");
    var tick = function () {
      try { SPEED.applySpeed(); } catch (e) {}
      try { setTimeout(tick, 1000); } catch (e) {}
    };
    try { setTimeout(tick, 1500); } catch (e) {}
  };
  try { SPEED.startSpeedLoop(); } catch (e) {}

  /* 有界广度扫描：从 $eZ.battleMgr 起按 BFS 找「自己身上带数值型 worldTimeScale」的对象。
   * 深度上限 3（battleLogic 实测形态：world 挂在 ctrl 下、或再套一层），
   * 命中就缓存（SPEED.speedHolder），每轮只做一次 key 扫描 + 一次属性比对，代价可忽略。
   * 找不到就返回 null —— 调用方**不猜也不写**，绝不拿短名硬取值。 */
  function findSpeedHolder() {
    var g = null;
    try { g = window.$eZ; } catch (e) {}
    if (!g) return null;
    var root = g.battleMgr || g;
    var seen = [];
    var queue = [{ o: root, p: "battleMgr" }];
    var depth = 0;
    while (queue.length && depth <= 3) {
      var next = [];
      for (var i = 0; i < queue.length; i++) {
        var cur = queue[i];
        var o = cur.o;
        if (!o || typeof o !== "object") continue;
        var dup = false;
        for (var s = 0; s < seen.length; s++) { if (seen[s] === o) { dup = true; break; } }
        if (dup) continue;
        seen.push(o);
        try {
          if (typeof o.worldTimeScale === "number") { SPEED.speedPath = cur.p; return o; }
        } catch (e0) {}
        var keys = [];
        try { keys = Object.keys(o); } catch (e1) { keys = []; }
        for (var j = 0; j < keys.length; j++) {
          var v = null;
          try { v = o[keys[j]]; } catch (e2) { continue; }
          if (v && typeof v === "object" && typeof v !== "function") {
            next.push({ o: v, p: cur.p + "." + keys[j] });
          }
        }
      }
      queue = next;
      depth++;
    }
    return null;
  }

  /* ---- 真·全局变速：挂引擎的 calculateDeltaTime，把每帧 _deltaTime ×k ----
   * 引擎 mainLoop（cocos2d-jsb 1.1.8.1 src/cocos2d-jsb.js@6406）：
   *   this.calculateDeltaTime(t); var dt = this._deltaTime;
   *   → compScheduler.updatePhase(dt) / _scheduler.update(dt) / ActionManager / 物理 / 组件 update
   * 一处放大即全局生效：战斗、过场、挂机、动画、UI 动效全部 k 倍。
   * 不动 _lastUpdate（仍按真实墙钟推进），所以每帧只放大「本帧间隔」，不累积漂移。
   * 兜底顺序：dt 放大装不上 → 战斗内 worldTimeScale；再不行 → 调度器 setTimeScale。
   * 三条路线**互斥**，否则同一个 k 会被平方。
   * tickSeen 也在这里自增：它是"这一帧引擎真的跑了"的证据，自动化层拿它做战斗信号。 */
  function installDeltaScale() {
    try {
      if (SPEED.dtScaled) return true;
      var d = (window.cc && cc.director) ? cc.director : null;
      if (!d || typeof d.calculateDeltaTime !== "function") return false;
      if (d.__starryDtWrapped) { SPEED.dtScaled = true; return true; }
      var orig = d.calculateDeltaTime;
      d.calculateDeltaTime = function (t) {
        var r = orig.apply(this, arguments);
        SPEED.tickSeen = (SPEED.tickSeen | 0) + 1;
        try {
          var k = 1;
          try { k = (window.MOD && window.MOD.bspeed) ? (window.MOD.bspeed | 0) : 1; } catch (e0) { k = 1; }
          if (k > 1) {
            var dt = this._deltaTime;
            if (typeof dt === "number" && dt > 0) {
              this._deltaTime = dt * k;
              SPEED.dtHits = (SPEED.dtHits | 0) + 1;
            }
          }
        } catch (e1) {}
        return r;
      };
      d.__starryDtWrapped = true;
      SPEED.dtScaled = true;
      log("battle-speed: engine dt scaling armed (calculateDeltaTime x k)");
      return true;
    } catch (e) { return false; }
  }
  SPEED.installDeltaScale = installDeltaScale;

  SPEED.applySpeed = function () {
    var k = 1;
    try { k = (window.MOD && window.MOD.bspeed) ? (window.MOD.bspeed | 0) : 1; } catch (e) { k = 1; }
    if (!(k > 1)) k = 1;
    if (SPEED.speedMul !== k) {
      SPEED.speedMul = k;
      log("battle-speed = " + k + "x");
    }
    /* 主路线：引擎 dt 放大（真·全局变速）。装上后调度器/worldTimeScale 一律保持 1，防叠乘。 */
    try { installDeltaScale(); } catch (e) {}
    var holder = null;
    try {
      /* 缓存优先：战斗换局时 world 会换对象，取不到数值就重扫一次 */
      if (SPEED.speedHolder && typeof SPEED.speedHolder.worldTimeScale === "number") holder = SPEED.speedHolder;
      else { holder = findSpeedHolder(); if (holder) SPEED.speedHolder = holder; }
    } catch (e) { holder = null; }
    if (holder) {
      /* 战斗内兜底：只有在「引擎 dt 放大」没装上的时候才用 worldTimeScale，
       * 否则 dt 已经 ×k，再乘一次就是 k²（2026-10-24 用户实测"没效果"的教训：
       * 光改 worldTimeScale 不影响 UI/过场/挂机，且 battle world 常常找不到）。 */
      try {
        if (!SPEED.dtScaled && holder.worldTimeScale !== k) {
          if (typeof holder.setWorldTimeScale === "function") holder.setWorldTimeScale(k);
          else holder.worldTimeScale = k;
          SPEED.speedHits = (SPEED.speedHits | 0) + 1;
          if (SPEED.speedHits <= 3) log("battle-speed world=" + k + "x @ " + (SPEED.speedPath || "battleMgr"));
        }
      } catch (e) {}
      return;
    }
    /* 战斗外兜底：调度器（dt 放大可用时保持 1，避免叠乘） */
    try {
      if (window.cc && cc.director && typeof cc.director.getScheduler === "function") {
        var sch = cc.director.getScheduler();
        var want = SPEED.dtScaled ? 1 : k;
        if (sch && typeof sch.setTimeScale === "function" && SPEED.schedClock !== want) {
          sch.setTimeScale(want);
          SPEED.schedClock = want;
          if (!SPEED.dtScaled) {
            SPEED.schedHits = (SPEED.schedHits | 0) + 1;
            if (SPEED.schedHits <= 3) log("battle-speed scheduler=" + k + "x (fallback, out of battle)");
          }
        }
      }
    } catch (e) {}
  };

  log("speed layer v1 loaded (global dt scaling; no anti-cheat / no damage code)");
})();
/* ============================================================================
 * 星空自动化层 v1  —— 对照卡密包(勇士之心 v66)同名功能复刻
 * 复刻来源：03_decompiled/勇士之心_cardkey_20261007/提取_补丁_v66_原始.js
 *   GoldCardFeature        L2975-2996  -> (1)  解锁金卡        $eZ.monCard.fDn.prototype.fDc
 *   syncEmbeddedAutoConfig L6813-6838  -> (2a) 游戏内自动挑战位(lm.cms.autoBattleFlag bit1)
 *   autoRepeatFinishTick   L6840-6888  -> (2b) 自动重复挑战(结算面板 efi 按钮，token 三重去重)
 *   autoSellDecomposeNow   L4729-4780  -> (3)(4) 自动出售 / 自动分解 (bag.bYK / bag.bYJ)
 *   _sdQualitiesOf         L4658-4687  -> 出售/分解品质来源
 *   （2026-11-23 用户要求：卡密包的 autoWearBestEquip(5) 不复刻，本层已整段删除）
 *   autoPostCleanupTick    L6800-6820  -> 驱动与错峰节流
 *
 * ------------------------------------------------------------------ 主动偏离 --
 * 1. 不引入他的远程菜单框架（__REMOTE_COMMANDS__ / RemoteUI / __WX_CARD_PERMANENT__）。
 *    我们只搬【功能逻辑】，开关一律读【我们自己的原生菜单】：globalThis.MOD.feature6..9
 *    -> Java com.starry.magic.cocos.YsxzHooks.getRet(8..12)。
 * 2. 金卡与自动战斗【拆成两个开关】。他那边是同一个 CFG.autoFight（菜单项叫
 *    「解锁金卡与自动战斗」）；我们分开，避免"只想解锁金卡却被顺手开了自动战斗"。
 * 3. 出售/分解品质【只读游戏内自己的勾选】(localMgr.cnp / localMgr.cnq)，
 *    不学他那套 localStorage 勾选框；游戏内一个都没勾时兜底 [1,2,3]
 *    （兜底照抄他，否则"开关开着却空转"——他为此写过 v33N 修）。
 * 4. 【只写游戏内自动挑战那一位】，不碰 autoBattleFlag 的其它位，也不调 lm.cnr 反写
 *    出售/分解品质（把游戏内的选择权留给玩家）。
 *
 * ---------------------------------------------------------------- 时序铁律 --
 * 卡密包作者原注释 L6228-6232 逐字：
 *   「这些都是【联网协议】，必须等【已回城】且错峰执行，否则会撞车产生网络异常：
 *     0.8s 出售/分解 → 2.0s 穿戴 → 3.2s 技能」
 * 本层照做：战斗中绝不发协议；只在该局【战斗→城镇】的那一次触发，
 * 一次触发内错峰 900ms / 2100ms，两次触发之间至少间隔 5 秒。
 *
 * ---------------------------------------------------------------- 静默失效 --
 * 上一轮过检测层踩过"钩子没挂上却什么都不打印"的坑（那个 bug 靠"一行日志都没有"
 * 才被抓出来）。本层同样给每一步留【有界证据日志】：金卡让一次打一条(≤3)、
 * 重复挑战点一次打一条(≤3)、回城清理每次打一行(≤3)。
 * 另外每 tick 计数，第 15 / 60 tick 各打一张状态快照；`window.__AUTO_STATE__()` 随时可读。
 * ========================================================================== */
;(function () {
  var AUTO_VER = 6;   /* 5 = 2026-10-26：res 1.1.10.0 短名换语义 ⇒ 全部改明文锚点/结构指纹发现，
                       *     面板时机改吃 baseline 的 window.__starry_fin 事件；出售/分解改用
                       *     游戏自己的「按品质批量」口（bag）。
                       * 6 = 2026-11-24：res 1.1.22.0 上 ① 出售口换成协议锚点发现（旧的 ".pg(" 字面量
                       *     在新版落空 = 自动出售静默不卖）；② 面板钩子缺失告警改为「先读 baseline
                       *     导出的 __starry_panel_hooked」，不再在「还没进过结算」时误报；
                       *     ③ 金卡加首次调用轨迹（证明调用点真的走到我们的包装器）；
                       *     ④ 冷启就做一次 bag 口发现（只发现、不发协议），让"发现命中"可单独验收。 */
  if (typeof window === "undefined") return;
  var _prev = window.__starry_auto;
  if (_prev && (_prev.__v | 0) >= AUTO_VER) return;
  var TAG = "[AUTO] ";
  function log(s) {
    try { if (window.__starry_nlog) window.__starry_nlog(TAG + s); } catch (e) {}
    try { if (window.MOD_LOG) window.MOD_LOG.push(TAG + s); } catch (e) {}
    try { if (window.console && console.log) console.log(TAG + s); } catch (e) {}
  }
  function msgOf(e) { try { return e && e.message ? e.message : String(e); } catch (x) { return "?"; } }
  /* 【一次性诊断】开关开着、但目标 API 在本版本不存在时，必须留下一条日志。
   * 理由：本层依赖的 fDc / autoBattleFlag / bYK / bYJ / efi 全是
   * 【逐版本重混淆的短名】。官方热更改名后，钩子挂不上、协议发不出去，
   * 而菜单开关照样显示"开"——这正是上一轮过检测层栽过的静默失效。
   * 每个点位只打一次，热路径保持冷。 */
  var MISS = {};
  function miss(key, s) {
    if (MISS[key]) return;
    MISS[key] = 1;
    A.warnN++;
    log("warn: " + s);
  }

  var A = {
    __v: AUTO_VER,
    /* (1) 解锁金卡 */
    goldHooked: false, goldKey: "", goldHow: "", goldAllowN: 0, goldCallN: 0, panelHookOk: 0,
    /* (2) 自动重复挑战 */
    repeatFlagSync: 0, repeatClickN: 0,
    repeatToken: 0, repeatScheduled: null, repeatHandled: null,
    /* (3)(4) 出售 / 分解 */
    sellN: 0, decoN: 0, sellDef: 0, decoDef: 0, lastSellQ: "", lastDecoQ: "",
    sdDump: "", sdLast: null, sdTotal: 0, sdLocked: 0, sdDecoable: 0,
    sdFinal: 0, sdEmptyLogged: 0,
    protoSent: 0, protoCode: "", pkHooked: false, evProto: 0,
    /* 驱动 / 节流 */
    tickN: 0, inBattleLatch: false, busy: false, lastCleanup: 0, battleN: 0,
    acTickSeen: 0, evGold: 0, evRepeat: 0, evClean: 0, sdProbe: 0,
    errN: 0, lastErr: "", note: "", loopStarted: false, warnN: 0
  };
  /* 发现缓存（1.1.10.0）：三个 API 表都是“第一次用的时候在真实对象上按指纹找”，不写死短名 */
  A.lmApi = null; A.bagApi = null; A.finSeen = 0;

  /* ------------------------------------------------------------------ 基础 -- */
  function MOD() { try { return window.MOD || null; } catch (e) { return null; } }
  /* 菜单开关：feature6=解锁金卡 feature7=自动重复挑战 feature8=自动出售
   *           feature9=自动分解  （序号见 YsxzEntry.cpp；feature10 已随功能删除） */
  function FEAT(n) {
    try { var m = MOD(); return !!(m && m["feature" + n]); } catch (e) { return false; }
  }
  function F() {
    try { var z = window.$eZ; return z && z.battleMgr ? z : null; } catch (e) { return null; }
  }
  function err(tag, e) {
    A.errN++;
    var s = tag + ": " + msgOf(e);
    A.lastErr = s;
    if (A.errN <= 6) log("ERR " + s);
  }

  /* ---------------------------------------------- 1.1.10.0 发现层（不写死短名）--
   * res 1.1.10.0 把本层依赖的短名整体**换了语义**（不是改名）：
   *   bag.bZw / bag.bZv      -> 变成无参的“背包/红点检查”（不发协议）
   *   localMgr.coe / cof     -> 变成音效/音乐音量；localMgr.cod -> 城镇显示人数
   *   fguiMgr.cUU.bdG        -> 整条“按名取面板实例”链消失
   * 所以本层不再写死任何短名，一律用【明文锚点 + 结构指纹】在真实对象上找：
   *   存档字段名 autoBattleFlag / autoSellEquipFlag / autoDecomposeEquipFlag（混淆器不动）；
   *   协议负载明文 num: / gridList / items:；UI 子节点名 btn_again / btn_toNext。
   * 找不到就 miss() 一条日志，绝不静默。 */
  function srcOf(f) { try { return Function.prototype.toString.call(f); } catch (e) { return ""; } }
  function findFnOn(obj, arity, test) {
    if (!obj) return null;
    for (var k in obj) {
      var v;
      try { v = obj[k]; } catch (e) { continue; }
      if (typeof v !== "function") continue;
      if (arity !== null && (v.length | 0) !== arity) continue;
      var s = srcOf(v);
      if (test(s)) return k;
    }
    return null;
  }
  /* localMgr 的自动开关口（1.1.10.0 实测语义，均按存档字段名柄指纹）：
   *   1 参 + autoBattleFlag           = 读重复挑战位
   *   2 参 + autoBattleFlag           = 写重复挑战位(idx,on)
   *   1 参 + autoSellEquipFlag        = 读自动出售品质位(q)
   *   1 参 + autoDecomposeEquipFlag   = 读自动分解品质位(q)
   *   2 参 + 两个 flag 同时出现         = 整体写两套品质位( sellArr, decoArr ) */
  function LM() {
    var z = F(), lm = z && z.localMgr;
    if (!lm) return null;
    if (!A.lmApi) {
      var d = {};
      d.repRead = findFnOn(lm, 1, function (s) { return s.indexOf("autoBattleFlag") >= 0; });
      d.repWrite = findFnOn(lm, 2, function (s) { return s.indexOf("autoBattleFlag") >= 0; });
      d.sellRead = findFnOn(lm, 1, function (s) { return s.indexOf("autoSellEquipFlag") >= 0; });
      d.decoRead = findFnOn(lm, 1, function (s) { return s.indexOf("autoDecomposeEquipFlag") >= 0; });
      d.qualWrite = findFnOn(lm, 2, function (s) {
        return s.indexOf("autoSellEquipFlag") >= 0 && s.indexOf("autoDecomposeEquipFlag") >= 0;
      });
      A.lmApi = d;
      log("localMgr api: repeatRead=" + d.repRead + " repeatWrite=" + d.repWrite +
          " sellRead=" + d.sellRead + " decoRead=" + d.decoRead + " qualWrite=" + d.qualWrite);
    }
    return A.lmApi;
  }

  /* 战斗信号。两条独立通道取【或】：
   *  ① 游戏自己的战斗管理器 $eZ.battleMgr.bEu.no()  —— 照抄他 hasBattleActive L3669
   *  ② 加速层的引擎帧计数在涨 —— speed_layer.js 的 calculateDeltaTime 包装器每帧自增 tickSeen
   *     （2026-11-23：过检测层已移除，本通道改读 window.__starry_speed，真机链路不变；
   *      字段 A.acTickSeen 沿用旧名，只为不牵动 __AUTO_STATE__ 诊断键）
   * 只用①有风险：若 bEu.no 在本版本不存在，信号恒 false => 回城清理永远不触发（静默失效）。 */
  function battleSignal() {
    try {
      var JE = F() && F().battleMgr && F().battleMgr.bEu;
      if (JE && typeof JE.no === "function") { if (JE.no()) return true; }
    } catch (e) {}
    try {
      var sp = window.__starry_speed;
      if (sp) {
        var t = sp.tickSeen | 0;
        var grow = t > (A.acTickSeen | 0);
        A.acTickSeen = t;
        if (grow) return true;
      }
    } catch (e) {}
    return false;
  }

  /* ======================================================== (1) 解锁金卡 ====
   * 他的实现 GoldCardFeature L2975-2996：取 $eZ.monCard.fDn 的【原型】上的 fDc(卡类型)，
   * 判 gold 时直接改返 true。我们用独立开关 feature6（他是 CFG.autoFight）。
   *
   * 【2026-10-19 / res 1.1.6.0 修复：该类短名整体漂移】
   *   实测对照（1.1.4.0 -> 1.1.6.0，同一 bundle 只差 721 字节，其它功能锚点一个没变）：
   *     $eZ.monCard.fDn (持有数据对象)      -> fDq
   *     原型 fDc (是否持有, 返回 boolean)   -> fDf
   *     原型 fDf (剩余秒数, 返回 number)    -> fDi
   *     原型 fDe/fDb/fDj (可购/是否永久/任务) -> fDh/fDj/fDk
   *   ⇒ 旧写法 data.fDn / proto.fDc 全部落空：开关开着、钩子挂不上、无任何提示（静默失效）。
   *   按 hook-rules §24 不写死短标识符，改两级发现：
   *     tier1 结构锚点：monCard 下「原型方法体含明文 "silver" + Premium + buffId + $eZ.buff」的对象
   *                     （明文属性 Basic/Premium/buffId 与 $eZ.buff 这类公共管理器不参与混淆）
   *     tier2 行为甄别：候选里唯一【拿 "gold" 调用返回 boolean】的才是"持有判定"
   *                      （同族的"剩余秒数"返回 number；"商品配置是否存在"含 findByKey 已排除）
   *   都落空时退回历史短名列表（fDf/fDc…）并做同样的 boolean 行为校验。
   *   命中哪一级都写进 goldKey + 一行日志 ⇒ 下一版热更直接看日志就知道走没走对。 */
  var GOLD_LEGACY = ["gcZ", "fDf", "fDc", "fDe", "fDn"];
  function goldCandidates(v) {
    var out = [];
    var p;
    try { p = Object.getPrototypeOf(v); } catch (e) { return out; }
    if (!p || p === Object.prototype) return out;
    var pn;
    try { pn = Object.getOwnPropertyNames(p); } catch (e) { return out; }
    for (var j = 0; j < pn.length; j++) {
      var f;
      try { f = p[pn[j]]; } catch (e1) { continue; }
      if (typeof f !== "function") continue;
      var src = "";
      try { src = Function.prototype.toString.call(f); } catch (e2) { continue; }
      if (src.indexOf('"silver"') < 0 || src.indexOf("Premium") < 0) continue;
      /* 持有判定的函数体 = 三元取 buffId 后查 buff；"$eZ.buff" 是公共管理器名，
       * 若哪天改成先赋给局部变量（var m = $eZ.buff; m.ccl.cce(…)），只认 "$eZ.buff"
       * 会整条落空 ⇒ 用 ".cce(" 一起兜（cc? 是 buff 查询族的短名，行为甄别在下一级把闸）。 */
      if (src.indexOf("buffId") < 0) continue;
      if (src.indexOf("$eZ.buff") < 0 && src.indexOf(".cce(") < 0) continue;
      if (src.indexOf("findByKey") >= 0) continue;     /* 同族里"商品/子buff配置是否存在"那条 */
      out.push({ name: pn[j], fn: f });
    }
    return out;
  }
  function goldAcceptBool(o, v) {
    var r;
    try { r = o.fn.call(v, "gold"); } catch (e) { return false; }
    return typeof r === "boolean";                      /* 剩余秒数那条返回 number, 这里被刷掉 */
  }
  function goldScan(z) {
    var mc = z && z.monCard;
    if (!mc) return null;
    var names;
    try { names = Object.getOwnPropertyNames(mc); } catch (e) { return null; }
    /* 第一趟：结构锚点 + 行为甄别 */
    for (var i = 0; i < names.length; i++) {
      var v;
      try { v = mc[names[i]]; } catch (e1) { continue; }
      if (!v || typeof v !== "object" || v === mc) continue;
      var cands = goldCandidates(v);
      for (var k = 0; k < cands.length; k++) {
        if (goldAcceptBool(cands[k], v)) {
          return { data: v, dataKey: names[i], name: cands[k].name, how: "struct+behaviour" };
        }
      }
    }
    /* 第二趟：历史短名 + 同样的行为校验（只认 boolean，防挂到"剩余秒数"上） */
    for (var i2 = 0; i2 < names.length; i2++) {
      var v2;
      try { v2 = mc[names[i2]]; } catch (e3) { continue; }
      if (!v2 || typeof v2 !== "object") continue;
      var p2;
      try { p2 = Object.getPrototypeOf(v2); } catch (e4) { continue; }
      if (!p2) continue;
      for (var n2 = 0; n2 < GOLD_LEGACY.length; n2++) {
        var f2 = p2[GOLD_LEGACY[n2]];
        if (typeof f2 !== "function") continue;
        if (!goldAcceptBool({ fn: f2 }, v2)) continue;
        return { data: v2, dataKey: names[i2], name: GOLD_LEGACY[n2], how: "legacy-name" };
      }
    }
    return null;
  }
  function tryGoldCard() {
    if (A.goldHooked) return true;
    if (!FEAT(6)) return false;
    try {
      var z = window.$eZ;
      if (!z) return false;                          /* 还没加载到 $eZ：不算缺失, 别误报 */
      if (!z.monCard) { miss("gold.data", "解锁金卡: 开关开着但 $eZ.monCard 不存在 —— 本版本改名了？该功能不会生效"); return false; }
      var hit = goldScan(z);
      if (!hit) {
        miss("gold.fn", "解锁金卡: monCard 下找不到「持有判定」方法（结构+行为两级全落空）—— 本版本改了结构？该功能不会生效");
        return false;
      }
      var data = hit.data, proto = Object.getPrototypeOf(data), cur = proto[hit.name];
      var key = "monCard." + hit.dataKey + "." + hit.name;
      if (typeof cur === "function" && cur.__starryGold && (cur.__starryGoldVer | 0) >= AUTO_VER) {
        A.goldHooked = true; A.goldKey = key;
        return true;
      }
      var orig = (typeof cur === "function" && cur.__starryGoldOrig) || cur;
      if (typeof orig !== "function") { miss("gold.orig", "解锁金卡: 定位到 " + key + " 但不是函数"); return false; }
      var w = function (cardType) {
        var owned = orig.apply(this, arguments);
        try {
          /* 调用点轨迹（≤5 条）：证明"被包装的方法真的被游戏调到了"。
           * 2026-11-24 加它的理由：res 1.1.22.0 上钩子已确认挂上
           * （日志 gold-card hooked: $eZ.monCard.gdk.gcZ），但 goldN 一直是 0 ——
           * 只有分清"没人调"与"调了但没放行"，才不会把效果问题误判成发现层问题。 */
          A.goldCallN = (A.goldCallN | 0) + 1;
          if (A.goldCallN <= 5) {
            log("gold: 调用 " + hit.dataKey + "." + hit.name + "(" + String(cardType) + ") 原值=" + String(owned));
          }
        } catch (e0) {}
        try {
          if (cardType === "gold" && FEAT(6)) {
            A.goldAllowN++;
            if (A.evGold < 3) { A.evGold++; log("gold: 放行 gold 卡判定 (第 " + A.goldAllowN + " 次调用)"); }
            return true;
          }
        } catch (e) {}
        return owned;
      };
      w.__starryGold = true;
      w.__starryGoldVer = AUTO_VER;
      w.__starryGoldOrig = orig;
      /* 挂上去必须能【读回验证】：游戏 bundle 里存在 sealMethods（部分原型被冻结/被包装），
       * 直接赋值可能静默失败 —— 那样 goldHooked=true 就是假成功，正是要根治的形态。 */
      var placed = false;
      try { proto[hit.name] = w; placed = (proto[hit.name] === w); } catch (e1) {}
      if (!placed) {
        try {
          Object.defineProperty(proto, hit.name, { value: w, writable: true, configurable: true, enumerable: false });
          placed = (proto[hit.name] === w);
        } catch (e2) {}
      }
      if (!placed) {
        miss("gold.pin", "解锁金卡: 定位到 " + key + " 但原型被冻结/写不进去 —— 该功能不会生效（本版本给原型上了 seal）");
        return false;
      }
      A.goldHooked = true;
      A.goldKey = key;
      A.goldHow = hit.how;
      log("gold-card hooked: $eZ." + key + " [发现方式=" + hit.how + "] (cardType===gold -> true, 受 feature6 控制)");
      return true;
    } catch (e) { err("gold", e); return false; }
  }

  /* ============================================ (1b) 结算「特权翻卡」放行 ====
   * 2026-10-19 用户反馈：「解锁金卡后，结算翻卡额外获得装备怎么没有？」
   * 代码事实（assets/game/index.js 1.1.6.0）：
   *   · 翻卡面板 AdventureTurnCardPanel 把卡分三组：$DD.c=1 免费 / $DD.d=2 特权 / $DD.e=3 道具
   *   · 特权组每张卡能否翻，只看【服务端下发的那张卡对象上的 hasPrivilege】
   *     （L51761 `this.egP.hasPrivilege || (n = !1)`；L51822 无该字段则显示「购买月卡后获得」）
   *   · 该字段全包只有 3 处【读】、0 处【写】⇒ 不是客户端按 monCard.fDf("gold") 现算的
   *     ⇒ 本地伪造金卡 buff 改不动它，这是「怎么没有」的直接原因。
   *   · 特权翻卡【不消耗道具】：L51893 `if (egR == a.d) e = a.c` —— 特权卡按「免费」发请求，
   *     服务端才是最终裁决方（协议 FightInstance.selectCard）。
   * 因此这里做两件事（都只在金卡开关开着时）：
   *   ① 把面板里 type=2 的卡对象 hasPrivilege 置 true，让客户端愿意发请求；
   *   ② 包一层 battleMgr.bFh(selectCard)，把服务端返回的 code 打出来 ⇒ 能不能拿到由证据说话。
   * 拿不到也只是回一个错误码，不会扣道具/脏数据（特权组本身无 cost）。 */
  var TC = { seen: null, patched: 0, dumpN: 0, flipN: 0, flipCode: "", hooked: false };
  function tcPanel() {
    try {
      var fgm = F() && F().fguiMgr;
      if (!fgm) return null;
      var cfg = getPanelCfg("AdventureTurnCardPanel");
      if (cfg && typeof fgm.cTO === "function") { try { var p = fgm.cTO(cfg); if (p) return p; } catch (e) {} }
      if (cfg && typeof fgm.cTK === "function" && fgm.cTK(cfg) && typeof fgm.cTU === "function") return fgm.cTU();
      var top = typeof fgm.cTU === "function" ? fgm.cTU() : null;
      var tk = top ? String((top.vJ && top.vJ.cUV) || "") : "";
      if (tk && tk.indexOf("TurnCard") >= 0) return top;
    } catch (e) {}
    return null;
  }
  function tcHookFlip() {
    if (TC.hooked) return;
    try {
      var bm = F() && F().battleMgr;
      if (!bm || typeof bm.bFh !== "function") return;
      var of = bm.bFh;
      bm.bFh = function (t) {
        var pr;
        TC.flipN++;
        try { pr = of.apply(this, arguments); } catch (e) { throw e; }
        try {
          if (pr && pr.then) {
            pr.then(function (r) {
              var code = r && r.code;
              TC.flipCode = "code=" + code;
              if (TC.flipN <= 6) log("[tc] 翻卡协议(selectCard type=" + (t && t.type) + ") 返回 code=" + code);
            }, function (e2) {
              TC.flipCode = "reject";
              if (TC.flipN <= 6) log("[tc] 翻卡协议 rejected: " + msgOf(e2));
            });
          }
        } catch (e3) {}
        return pr;
      };
      TC.hooked = true;
      log("[tc] 翻卡协议已挂钩：能拿到服务端 code（0=成功，其它=被拒）");
    } catch (e) { err("tc/hook", e); }
  }
  function tcSweep() {
    if (!FEAT(6)) return;
    tcHookFlip();
    var p = tcPanel();
    if (!p) return;
    var found = { 1: 0, 2: 0, 3: 0 }, patched = 0, nodes = 0;
    var seen = new Map(), q = [p];
    while (q.length && nodes < 4000) {
      var o = q.shift(); nodes++;
      if (!o || typeof o !== "object" || seen.has(o)) continue;
      seen.set(o, 1);
      if (typeof o.type === "number" && o.rewards) {
        found[o.type] = (found[o.type] || 0) + 1;
        if (o.type === 2 && o.hasPrivilege !== true) { o.hasPrivilege = true; patched++; }
        continue;
      }
      /* Map / Array 必须显式展开：for-in 在 Map 上拿不到任何元素，
       * 少这一步的表现是"面板找到了但 0 张卡"（离线验收台当场抓到的）。 */
      try {
        if (o instanceof Map) {
          o.forEach(function (v) { if (v && typeof v === "object") q.push(v); });
          continue;
        }
        if (Array.isArray(o)) {
          for (var ai = 0; ai < o.length && ai < 500; ai++) {
            var av = o[ai]; if (av && typeof av === "object") q.push(av);
          }
          continue;
        }
      } catch (e0) {}
      for (var k in o) {
        try { var v = o[k]; if (v && typeof v === "object") q.push(v); } catch (e) {}
      }
    }
    if (!TC.dumpN) {
      TC.dumpN = 1;
      log("[tc] 翻卡面板卡组: 免费=" + found[1] + " 特权=" + found[2] + " 道具=" + found[3]
          + (found[2] ? " -> 已把 " + patched + " 张特权卡的 hasPrivilege 置真(等点一次看服务端 code)" : " -> 本副本没有特权卡组(配置里就没有)"));
    } else if (patched) {
      log("[tc] 又放行 " + patched + " 张特权卡");
    }
    if (patched) TC.patched += patched;
  }

  /* ============================================== (2) 自动重复挑战 =========
   * 两路并用，照抄他：
   *  (2a) 写游戏自己的自动挑战位 lm.cms.autoBattleFlag bit1（幂等，只在变化时写）
   *  (2b) 结算面板 AdventureFinishPanel 上的「再次挑战」按钮 efi()，
   *       用 token 三重去重（scheduled / handled / token 自增）防止重复点击。
   * 面板相关辅助函数照抄他 L6780-6808（getPanelCfg / isPanelOpen / getPanelCandidates）。 */
  var _JX = null, _PANEL_CFG = null;
  function getJX() {
    try {
      if (_JX) return _JX;
      var r = (window.__require && window.__require("$JX")) || null;
      if (r && r.$fb) _JX = r;
    } catch (e) {}
    return _JX;
  }
  function getGamePanelCfg() {
    try {
      if (_PANEL_CFG) return _PANEL_CFG;
      var mod = window.__require && window.__require("$RJ");
      _PANEL_CFG = mod && (mod.default || mod);
      return _PANEL_CFG;
    } catch (e) {}
    return null;
  }
  function getPanelCfg(name) {
    try {
      var jx = getJX();
      var p = jx && jx.$fb && jx.$fb.cvConfig && jx.$fb.cvConfig.panels;
      if (p && p[name]) return p[name];
      var gp = getGamePanelCfg();
      if (gp && gp[name]) return gp[name];
      var fc = F();
      if (fc && fc.cvConfig && fc.cvConfig.panels && fc.cvConfig.panels[name]) return fc.cvConfig.panels[name];
    } catch (e) {}
    return null;
  }
  function panelOpen(name) {
    try {
      var fgm = F() && F().fguiMgr;
      if (!fgm || !name) return false;
      var cfg = getPanelCfg(name);
      if (cfg && typeof fgm.cTK === "function") return !!fgm.cTK(cfg);
      var top = fgm.cTU ? fgm.cTU() : null;
      var tk = top ? String((top.vJ && top.vJ.cUV) || "") : "";
      return tk === name;
    } catch (e) { return false; }
  }
  function panelCandidates(fgm, prefix) {
    var out = [];
    try {
      if (!fgm) return out;
      var push = function (o) { if (o && typeof o === "object" && out.indexOf(o) < 0) out.push(o); };
      if (prefix) {
        var cfg0 = getPanelCfg(prefix);
        if (cfg0 && typeof fgm.cTO === "function") { try { push(fgm.cTO(cfg0)); } catch (e) {} }
      }
      var top = fgm.cTU ? fgm.cTU() : null;
      if (top) {
        var tk = String((top.vJ && top.vJ.cUV) || "");
        if (!prefix || (tk && tk.indexOf(prefix) >= 0)) push(top);
      }
    } catch (e) {}
    return out;
  }
  /* ============================================== (6) 自动战斗（buff 查询口）======
   * 2026-10-25（1.1.9.1 实测 auto=NO）：AUTO_BATTLE 判定函数所在类不在模块导出面上，
   * 类扫描永远看不到它。改挂**游戏自己的查询口**：官方实现就是
   *   $eZ.buff.bZL.bZF(tblEnum.BuffTableEnum.AUTO_BATTLE)
   * 我们只在该入参 === AUTO_BATTLE 时返回 true（feature5），其它 buff 原样透传。
   * 枚举值在运行时从 $eZ 里按 BuffTableEnum 反查（不写死数字）。 */
  var autoHooked = false;
  /* 2026-10-25（用户口径纠正 + 官方源码取证）：本功能是**解锁游戏内自动战斗按钮**，
     不是替玩家点按钮/代打。按钮可点判定（1.1.9.1 game@bBl）：
         this.btnAutoBattle.active && !KC.nn &&
         $eZ.monCard.fNc.fMY() &&                                   // AUTO_BATTLE(800) 权益
         $eZ.funcOpen.chW(FunctionUnlockTableEnum.MONTH_CARD_OPEN,false) &&
         !$eZ.localMgr.col()
     所以我们只放行这两处判定：monCard.fNc.fMY() 与 funcOpen.chW(MONTH_CARD_OPEN)。
     菜单开关（FEAT(5)）关掉时全部条件原样透传，游戏行为不变。 */
  var unlockHooked = false;
  /* 2026-11-04（热更 res 1.1.14.1 实测断链）：短名又整体漂移 ——
       monCard.fNc.fMY → monCard.fSE.fSA（baseline 的 buff 钩子已覆盖这一半）；
       funcOpen.chW    → funcOpen.cii（**本轮自动战斗失效的真因**：没人放行 ⇒ 按钮不可点）。
     从此不写死任何短名，按「结构 + 明文」在真实对象上发现（hook-rules §24）：
       ① monCard 及其子对象里，源码含明文 AUTO_BATTLE 且够短的判定函数 ⇒ 放行；
       ② funcOpen 上带 FunctionUnlockTableEnum 语义的方法 ⇒ 入参 === MONTH_CARD_OPEN 时放行
          （枚举数字由 baseline 从源码反查后挂在 window.__starry_N.monthCardEnum）。 */
  function srcOfFn(f) { try { return Function.prototype.toString.call(f); } catch (e) { return ""; } }
  function ownFnNames(o) {
    var out = [];
    try { for (var k in o) { try { if (typeof o[k] === "function") out.push(k); } catch (e) {} } } catch (e0) {}
    return out;
  }
  function unlockAutoBattle() {
    if (unlockHooked) return;
    try {
      var z = F();
      if (!z) return;
      var mc = null;
      try {
        if (typeof window.__starry_monthCardEnum === "number") mc = window.__starry_monthCardEnum;
        else { var NN = window.__starry_N; if (NN && typeof NN.monthCardEnum === "number") mc = NN.monthCardEnum; }
      } catch (eN) {}
      var okCount = 0;

      /* ① monCard.*.<fn>() 带明文 AUTO_BATTLE 的判定 */
      try {
        var hosts = [];
        var mcard = z.monCard;
        if (mcard) {
          hosts.push(mcard);
          for (var k1 in mcard) {
            try { var sub = mcard[k1]; if (sub && (typeof sub === "object" || typeof sub === "function")) hosts.push(sub); } catch (e) {}
          }
        }
        for (var hi = 0; hi < hosts.length && okCount === 0; hi++) {
          var h = hosts[hi], proto = null;
          try { proto = Object.getPrototypeOf(h); } catch (e) {}
          var owner = proto || h;
          var names = ownFnNames(owner);
          for (var ni = 0; ni < names.length; ni++) {
            var nm = names[ni], fn = owner[nm];
            var sf = srcOfFn(fn);
            if (!sf || sf.indexOf("AUTO_BATTLE") < 0 || sf.length > 900) continue;
            (function (own2, nm2, orig) {
              own2[nm2] = function () {
                try { if (FEAT(5)) { if (!A.evUnlock1) { A.evUnlock1 = 1; log("auto-battle unlock: monCard." + nm2 + "() 放行 (AUTO_BATTLE, 结构发现)"); } return true; } } catch (e) {}
                return orig.apply(this, arguments);
              };
            })(owner, nm, fn);
            okCount++;
            break;
          }
        }
      } catch (e1) { err("unlock/auto-battle", e1); }

      /* ② funcOpen.<任意>(MONTH_CARD_OPEN)（方法名每版都换 ⇒ 只认入参） */
      try {
        var fo = z.funcOpen;
        if (fo && mc !== null) {
          var foNames = ownFnNames(fo);
          var wrapped = 0;
          for (var fi = 0; fi < foNames.length; fi++) {
            var fname = foNames[fi], ofn = fo[fname];
            /* 不再按函数体里出现 "FunctionUnlockTableEnum" 过滤 ——
               1.1.14.1 的 funcOpen.cii 本体只有一句 `return this.cic.chV(t, e)`，
               枚举名在调用方那一侧，按体过滤必然落空。
               改为「包 funcOpen 上的判定方法，只在入参 === MONTH_CARD_OPEN 时放行」：
               其它 id 一律原样透传，即使包装到别的方法也不会改变游戏行为。 */
            var sf2 = srcOfFn(ofn);
            if (!sf2 || sf2.length > 1200) continue;
            (function (fo2, nm2, orig) {
              fo2[nm2] = function (id) {
                try {
                  if (FEAT(5) && id === mc) {
                    if (!A.evUnlock2) { A.evUnlock2 = 1; log("auto-battle unlock: funcOpen." + nm2 + "(MONTH_CARD_OPEN=" + mc + ") 放行"); }
                    return true;
                  }
                } catch (e) {}
                return orig.apply(this, arguments);
              };
            })(fo, fname, ofn);
            wrapped++;
          }
          if (wrapped > 0) { okCount++; log("auto-battle unlock: funcOpen 包装 " + wrapped + " 个枚举判定"); }
          else if (!A.evNoChw) { A.evNoChw = 1; log("auto-battle unlock: funcOpen 上没找到枚举判定方法（结构变了）"); }
        }
      } catch (e2) { err("unlock/funcOpen", e2); }

      if (okCount > 0) { unlockHooked = true; log("auto-battle unlock: hooked " + okCount + " 类判定（菜单开关控制）"); }
      else if (!A.evUnlockMiss) { A.evUnlockMiss = 1; log("auto-battle unlock: 两处判定都没找到（monCard/funcOpen 结构变了？）"); }
    } catch (e) { err("unlock", e); }
  }

  function autoBattleTick() {
    try { unlockAutoBattle(); } catch (e) {}
    if (autoHooked) return;
    try {
      var z = F();
      if (!z || !z.buff) return;
      var b = z.buff.bZL;
      if (!b || typeof b.bZF !== "function") return;
      var enumVal = null;
      /* 2026-10-25（1.1.9.1 官方源码）：AUTO_BATTLE=800 / PREMIUM_AUTO_BATTLE_1=801，定义在
         assets/main/index.js 枚举表（e[e.AUTO_BATTLE = 800]）。运行时 $eZ 上遍历不到，源码
         正则也可能只覆盖部分模块 ⇒ 本版加字面兜底；换版本时以日志 "bZF ids=[...]" 实测为准。 */
      var AUTO_IDS = [800, 801];
      var seen = {};
      function findEnum(o, depth) {
        if (!o || typeof o !== "object" || depth < 0 || seen[o]) return null;
        seen[o] = 1;
        try {
          if (o.BuffTableEnum && typeof o.BuffTableEnum.AUTO_BATTLE === "number") return o.BuffTableEnum.AUTO_BATTLE;
          if (o.AUTO_BATTLE !== undefined && typeof o.AUTO_BATTLE === "number") return o.AUTO_BATTLE;
        } catch (e0) {}
        var ks = [];
        try { for (var k in o) ks.push(k); } catch (e1) {}
        for (var i = 0; i < ks.length && i < 200; i++) {
          var v = null;
          try { v = o[ks[i]]; } catch (e2) { continue; }
          var r = findEnum(v, depth - 1);
          if (r !== null) return r;
        }
        return null;
      }
      try {
        var NN = window.__starry_N;
        if (NN && typeof NN.autoBattleEnum === "number") enumVal = NN.autoBattleEnum;
      } catch (eN) {}
      if (enumVal === null) enumVal = findEnum(z, 3);
      if (enumVal === null) {
        enumVal = AUTO_IDS[0];
        if (!A.evAutoMiss) { A.evAutoMiss = 1; log("auto-battle: 枚举未反查到，用本版字面兜底 " + JSON.stringify(AUTO_IDS)); }
      }
      var AUTO_SET = {};
      for (var ai = 0; ai < AUTO_IDS.length; ai++) AUTO_SET[AUTO_IDS[ai]] = 1;
      AUTO_SET[enumVal] = 1;
      var orig = b.bZF;
      b.bZF = function (id) {
        try {
          A.evBzf = (A.evBzf || 0) + 1;
          if (A.evBzf < 40) {
            if (!A.bzfIds) A.bzfIds = [];
            if (A.bzfIds.indexOf(id) < 0) { A.bzfIds.push(id); log("bZF ids=[" + A.bzfIds.join(",") + "]"); }
          }
        } catch (eLog) {}
        try {
          if (AUTO_SET[id] && FEAT(5)) {
            if (!A.evAutoGrant) { A.evAutoGrant = 1; log("auto-battle: 放行 AUTO_BATTLE 查询 (feature5)"); }
            return true;
          }
        } catch (e) {}
        return orig.apply(this, arguments);
      };
      autoHooked = true;
      log("auto-battle: hooked $eZ.buff.bZL.bZF ids=" + JSON.stringify(Object.keys(AUTO_SET)) + " (feature5 控制)");
    } catch (e) { err("auto/buff", e); }
  }

  /* ================================================ (2) 自动重复挑战 =======
   * 2026-10-25（res 1.1.9.1 官方源码取证；取代 1.1.6 时代「点结算面板 efi」那一路）：
   * 游戏里它本身就是**金卡特权里的一档设置位**，不是外部代点按钮：
   *   localMgr.cnh.autoBattleFlag 的 bit(1<<t)，t = $OY.b = 1
   *   写：localMgr.cod(1, true/false)（内部还会 cno 保存设置）
   *   读：localMgr.coc(1)
   *   消费：AdventureFinishPanel.wA（game@52119）
   *         `coc($OY.b) && (btn_again.visible || btn_toNext.visible) && (...)`
   *         => 起 3 秒倒计时后由游戏自己再战。
   * 所以我们只点亮这一位、行为全交给游戏；另留一路兜底：面板开了 6.5 秒还没走
   * （说明游戏自己那一路被前置条件挡住），才替它点一次「再次挑战」
   * （面板方法 ekx = btn_again 的 onClick 绑定，1.1.9.1 已核 game@52255）。
   */
  var REPEAT_IDX = 1;          /* 结算面板 wA 读的同一位（$OY.b = 1） */
  function repeatRead(lm) {
    var api = LM();
    try { if (api && api.repRead) return !!lm[api.repRead](REPEAT_IDX); } catch (e) {}
    return null;
  }
  function repeatFlagSync() {
    var on = FEAT(7);
    try {
      var z = F(), lm = z && z.localMgr;
      if (!lm) return;                                  /* $eZ 还没加载：不算缺失，别误报 */
      var api = LM();
      if (!api || !api.repWrite) {
        if (on) miss("rflag", "自动重复挑战: localMgr 上找不到 autoBattleFlag 写入口 —— 该功能不会生效");
        return;
      }
      /* 写入口会触发存档，只在读取值与开关不一致时写一次 */
      var cur = repeatRead(lm);
      if (cur === on) { A.repeatLast = on; return; }
      lm[api.repWrite](REPEAT_IDX, on);
      var now = repeatRead(lm);
      A.repeatLast = now;
      A.repeatFlagSync++;
      if (A.repeatFlagSync <= 3) {
        log("repeat: autoBattleFlag 位 " + REPEAT_IDX + " 置" + (on ? 1 : 0) + " -> 读回=" + now);
      }
    } catch (e) { err("repeat/flag", e); }
  }

  /* ============================================ (3)(4) 自动出售 / 自动分解 ===
   * 2026-10-26（res 1.1.10.0 反查）：游戏自己在 AdventureFinishPanel.wA 里就是这么做的——
   *   x=[COMMON,SENIOR,RARE]; N=x.filter(q=>localMgr.<读 autoSellEquipFlag 位>(q));
   *   N.length && $eZ.bag.<按品质批量出售>(N);
   *   L=x.filter(q=>localMgr.<读 autoDecomposeEquipFlag 位>(q)); L.length && $eZ.bag.<按品质批量分解>(L);
   * 所以只需（a）按存档字段名找到那两个「按品质批量口」，（b）品质位从 autoSellEquipFlag /
   * autoDecomposeEquipFlag 读，游戏内一个都没勾时用默认 [1,2,3]（同卡密包 v33N）。
   * 1.1.9.1 时代的 bZw/bZv 在 1.1.10.0 已经变成无参的背包检查函数，直接调等于空转。 */
  var QUAL_DEF = [1, 2, 3];        /* COMMON / SENIOR / RARE */
  /* ---- 协议发送器定位（2026-11-24 / res 1.1.22.0 新增）-----------------------------
   * 明文依据（06_dumped/勇士之心/hotupdate_20261123/assets/game/index.js）：
   *   发送器在 bag 的基类 $ZZ 上：ph -> SprotocolMap.Bag.sellItem
   *                              pm -> SprotocolMap.Bag.decompose
   *                              pg -> SprotocolMap.Bag.useItem
   *   批量口在 bag 模块 $RW 上：cbW(t) 组 {bagType, list:[{gridId, num: amount}]} -> this.ph(o,…)
   *                             cbV(t) 组 {bagType, gridList:[…]}              -> this.cak(o) -> this.pm(o,…)
   * ⇒ "发协议"只认 SprotoMap 明文（Bag.sellItem / Bag.decompose 不参与混淆）。
   *   旧指纹 s.indexOf(".pg(") 是**发送器短名**：1.1.22.0 出售口从 useItem(pg) 换成了
   *   sellItem(ph) ⇒ 旧指纹永远落空、自动出售静默不卖（本轮实测根因）。 */
  var PROTO_RE = /SprotocolMap\.(\w+)\.(\w+)/;
  function bagSenders(bag) {
    var out = {};
    for (var k in bag) {
      var f;
      try { f = bag[k]; } catch (e) { continue; }
      if (typeof f !== "function") continue;
      var s = srcOf(f);
      if (!s || s.length > 900) continue;        /* 发送器是薄包装；体积闸防命中大业务方法 */
      var m = PROTO_RE.exec(s);
      if (m && !out[k]) out[k] = m[1] + "." + m[2];
    }
    return out;
  }
  /* 从「发 want 协议的发送器」向上 1~2 跳找批量口，要求方法体带全部 payload 字面量 */
  function bagBulk(one, senders, want, payload) {
    var sender = null;
    for (var k in senders) { if (senders[k] === "Bag." + want) { sender = k; break; } }
    if (!sender) return null;
    var frontier = [sender], seen = {}, found = null, hop, i, j, n, q, p2;
    for (hop = 0; hop < 3 && !found; hop++) {
      var next = [];
      for (i = 0; i < one.length; i++) {
        if (seen[one[i].name]) continue;
        for (j = 0; j < frontier.length; j++) {
          if (one[i].src.indexOf("this." + frontier[j] + "(") >= 0) { seen[one[i].name] = 1; next.push(one[i].name); break; }
        }
      }
      for (n = 0; n < next.length && !found; n++) {
        for (q = 0; q < one.length; q++) {
          if (one[q].name !== next[n]) continue;
          var ok = true;
          for (p2 = 0; p2 < payload.length; p2++) {
            if (one[q].src.indexOf(payload[p2]) < 0) { ok = false; break; }
          }
          if (ok) found = { name: one[q].name, proto: "Bag." + want, viaSender: sender, hop: hop + 1 };
          break;
        }
      }
      frontier = next;
    }
    return found;
  }
  function BAGAPIS() {
    var z = F(), bag = z && z.bag;
    if (!bag) return null;
    if (!A.bagApi) {
      var d = {}, one = [], senders = {}, k, f, s;
      for (k in bag) {
        try { f = bag[k]; } catch (e) { continue; }
        if (typeof f !== "function" || (f.length | 0) !== 1) continue;
        s = srcOf(f);
        if (s) one.push({ name: k, src: s });
      }
      try { senders = bagSenders(bag); } catch (e0) { senders = {}; }
      /* tier1 行为锚点：1 参 + 调用链能走到 Bag.sellItem / Bag.decompose */
      var hbS = bagBulk(one, senders, "sellItem", ["num:", "isLock"]);
      var hbD = bagBulk(one, senders, "decompose", ["gridList", "isLock"]);
      d.sell = hbS ? hbS.name : null;
      d.deco = hbD ? hbD.name : null;
      d.sellProto = hbS ? hbS.proto : "";
      d.decoProto = hbD ? hbD.proto : "";
      d.how = (hbS || hbD) ? "protocol" : "";
      /* tier2 结构指纹兜底（发送器或协议名取不到时） */
      if (!d.sell) {
        d.sell = findFnOn(bag, 1, function (t) {
          return t.indexOf("num:") >= 0 && t.indexOf("isLock") >= 0 && t.indexOf("quality") >= 0;
        });
        if (d.sell) d.how = "struct";
      }
      if (!d.deco) {
        d.deco = findFnOn(bag, 1, function (t) {
          return t.indexOf("gridList") >= 0 && t.indexOf("quality") >= 0 && t.indexOf("isLock") >= 0;
        });
        if (d.deco) d.how = d.how || "struct";
      }
      /* tier3 历史短名（1.1.10.0~1.1.22.0 实测名），逐条校验"是函数 + 1 参" */
      if (!d.sell) { var l1 = bag["cbW"]; if (typeof l1 === "function" && (l1.length | 0) === 1) { d.sell = "cbW"; d.how = "legacy-name"; } }
      if (!d.deco) { var l2 = bag["cbV"]; if (typeof l2 === "function" && (l2.length | 0) === 1) { d.deco = "cbV"; d.how = "legacy-name"; } }
      A.bagApi = d;
      log("bag api: 出售=" + d.sell + (d.sellProto ? "(" + d.sellProto + ")" : "") +
          " 分解=" + d.deco + (d.decoProto ? "(" + d.decoProto + ")" : "") +
          " [发现=" + (d.how || "miss") + " 发送器=" +
          (hbS ? hbS.viaSender : "-") + "/" + (hbD ? hbD.viaSender : "-") + "]");
    }
    return A.bagApi;
  }
  function qualitiesOf(lm, api, which) {
    var out = [];
    var fn = api ? (which === "sell" ? api.sellRead : api.decoRead) : null;
    if (!fn) return out;
    for (var q = 1; q <= 6; q++) { try { if (lm[fn](q)) out.push(q); } catch (e) {} }
    return out;
  }
  function cleanupSellDeco() {
    var wantSell = FEAT(8), wantDeco = FEAT(9);
    if (!wantSell && !wantDeco) return false;
    try {
      var z = F(), bag = z && z.bag, lm = z && z.localMgr;
      if (!bag) { miss("sd.bag", "出售/分解: $eZ.bag 不存在 —— 该功能不会生效"); return false; }
      var api = BAGAPIS(), lma = LM();
      var did = "", sellQ = [], decoQ = [];
      if (wantSell) {
        if (!api || !api.sell) miss("sell.api", "自动出售: bag 上找不到「按品质批量出售」口 —— 该功能不会生效");
        else {
          sellQ = lma ? qualitiesOf(lm, lma, "sell") : [];
          if (!sellQ.length) {
            sellQ = QUAL_DEF.slice();
            if (!A.sellDef) { A.sellDef = 1; log("[sd] 游戏内未勾选出售品质 -> 用默认 [1,2,3]"); }
          }
          try {
            bag[api.sell](sellQ);
            A.sellN++; A.lastSellQ = sellQ.join(","); did += "出售[" + A.lastSellQ + "] ";
            if (A.sellN <= 3) log("[sd] 发协议 " + (api.sellProto || "Bag.sellItem") + " via bag." + api.sell + " 品质[" + A.lastSellQ + "]");
          } catch (e) { err("sell", e); }
        }
      }
      if (wantDeco) {
        if (!api || !api.deco) miss("deco.api", "自动分解: bag 上找不到「按品质批量分解」口 —— 该功能不会生效");
        else {
          decoQ = lma ? qualitiesOf(lm, lma, "deco") : [];
          if (!decoQ.length) {
            decoQ = QUAL_DEF.slice();
            if (!A.decoDef) { A.decoDef = 1; log("[sd] 游戏内未勾选分解品质 -> 用默认 [1,2,3]"); }
          }
          try {
            bag[api.deco](decoQ);
            A.decoN++; A.lastDecoQ = decoQ.join(","); did += "分解[" + A.lastDecoQ + "]";
            if (A.decoN <= 3) log("[sd] 发协议 " + (api.decoProto || "Bag.decompose") + " via bag." + api.deco + " 品质[" + A.lastDecoQ + "]");
          } catch (e) { err("deco", e); }
        }
      }
      if (A.evClean < 3) {
        A.evClean++;
        log("[sd] 清理 #" + A.evClean + " | 开关 出售=" + (wantSell ? "开" : "关") + " 分解=" + (wantDeco ? "开" : "关")
            + " | 品质 出售[" + sellQ.join(",") + "] 分解[" + decoQ.join(",") + "] | 结果:" + (did || "无动作"));
      }
      return !!did;
    } catch (e) { err("sell/deco", e); return false; }
  }

  /* =============================================== 驱动 / 结算面板时机 =====
   * 2026-10-26（res 1.1.10.0）：旧的 fguiMgr.cUU.bdG(name) 查询链整条消失（cUU 已改作他用），
   * 实测表现 = panels 恒 0、自动出售/分解永不触发。改吃 baseline 的事件：
   *   baseline 钩住面板自己的打开方法（指纹 btnList/btn_again/btn_toNext），
   *   命中后写 window.__starry_fin = {n, t, inst, again}；本层每秒读一次序号变化。
   * 时序照卡密包：面板打开 +0.4s 出售/分解 → +6.5s 重复挑战兜底（+1.6s 穿戴已随功能删除）。
   */
  function panelTick() {
    var fin = null;
    try { fin = window.__starry_fin; } catch (e) {}
    if (!fin || !fin.inst) {
      /* 【误报修正 2026-11-24】旧文案在"还没进过结算"时就喊"baseline 没钩到"，
       * 上一轮冷启日志里因此出现一条与事实相反的告警（baseline 其实已打印
       * result panel open hook = .prototype.wA，panelHook=yes）。
       * 现在先读 baseline 导出的 __starry_panel_hooked：已装 ⇒ 只说明"还没触发"，
       * 保持安静（状态快照里有 panels 计数）；明确没装 ⇒ 才 warn。 */
      var hooked = 0;
      try { hooked = window.__starry_panel_hooked | 0; } catch (e1) {}
      if (hooked) { A.panelHookOk = 1; return; }
      if (FEAT(7) || FEAT(8) || FEAT(9)) {
        miss("panel.hook", "结算面板时机: baseline 没钩到面板打开方法（btnList/btn_again/btn_toNext）—— 自动化三项都不会触发");
      }
      return;
    }
    if (A.finSeen === fin.n) return;
    A.finSeen = fin.n;
    A.finInst = fin.inst;
    onResultPanel(fin.inst, fin.again || "", fin.start || "");
  }
  /* 结算面板是否还在（游戏自带再战成功后 node 会失活/销毁） */
  function panelAlive(inst) {
    try {
      if (!inst) return false;
      var nd = inst.node;
      if (nd && nd.activeInHierarchy === false) return false;
      if (nd && nd.isValid === false) return false;
      return true;
    } catch (e) { return false; }
  }
  function onResultPanel(inst, againKey, startKey) {
    var token = A.finToken = (A.finToken | 0) + 1;
    A.finN = (A.finN | 0) + 1;
    if ((A.evFin | 0) < 4) {
      A.evFin = (A.evFin | 0) + 1;
      var c1 = null, ba = null, bn = null;
      try { c1 = repeatRead(F().localMgr); } catch (e) {}
      try { ba = inst && inst.btn_again ? !!inst.btn_again.visible : "无"; } catch (e) {}
      try { bn = inst && inst.btn_toNext ? !!inst.btn_toNext.visible : "无"; } catch (e) {}
      log("[fin] #" + A.finN + " 结算面板打开 | 自动挑战位=" + c1 + " btn_again=" + ba
          + " btn_toNext=" + bn + " againApi=" + (startKey || "无") + "/" + (againKey || "无")
          + " | 自动化 重复=" + FEAT(7) + " 出售=" + FEAT(8) + " 分解=" + FEAT(9));
    }
    setTimeout(function () {
      if (token !== A.finToken) return;
      if (!FEAT(8) && !FEAT(9)) return;
      try { cleanupSellDeco(); } catch (e) { err("clean", e); }
    }, 400);
    setTimeout(function () {
      if (token !== A.finToken) return;
      if (!FEAT(7)) return;
      /* 2026-11-10：先判「面板还在不在」。游戏自带的自动重复是面板自己起 3 秒倒计时
       * （AdventureFinishPanel 内部），到点后面板关闭并进入下一场；此时若还去点一次
       * 就等于把已经关掉的结算面板重新打开。旧实现 6.5s 无条件点、且点到的是打开方法 wz
       * ⇒ 实测 [fin] #1→#4 每 6.5 秒重开一次的死循环（用户报「自动重复挑战没做对」）。 */
      if (!panelAlive(inst)) {
        if ((A.evRepeat | 0) < 3) {
          A.evRepeat = (A.evRepeat | 0) + 1;
          log("repeat: 6.5s 结算面板已关闭 -> 游戏自带重复生效（不兜底）");
        }
        return;
      }
      if (!startKey) {
        /* 2026-11-10（小米机实测：againApi=无/epY）：启动方法没发现时退化为
         * 「驱动游戏自己的倒计时刷新方法」×3（等价 1s×3），仍不点按钮、不接管战斗。
         * 日志里顺带打出倒计时剩余秒（**仅诊断**，判据不依赖这个短名）。 */
        if (!againKey) {
          miss("repeat.api", "自动重复挑战: 面板 6.5s 仍在且既无启动方法也无刷新方法 —— 兜底不可用");
          return;
        }
        var cd0 = "?";
        try { cd0 = String(inst.epU); } catch (e9) {}
        for (var _k = 1; _k <= 3; _k++) {
          (function (kk) {
            setTimeout(function () {
              if (token !== A.finToken) return;
              if (!panelAlive(inst)) return;
              try { inst[againKey](true); } catch (e8) { err("repeat/tick", e8); }
            }, kk * 1000);
          })(_k);
        }
        A.repeatClickN++;
        if ((A.evRepeat | 0) < 3) {
          A.evRepeat = (A.evRepeat | 0) + 1;
          log("repeat: 面板 6.5s 仍在且无启动方法 -> 驱动 " + againKey + "(true) x3 | 倒计时字段=" + cd0);
        }
        return;
      }
      /* 兜底 = 让游戏自己跑它那套 3 秒倒计时（不代点按钮、不接管战斗） */
      try {
        inst[startKey]();
        A.repeatClickN++;
        if ((A.evRepeat | 0) < 3) {
          A.evRepeat = (A.evRepeat | 0) + 1;
          log("repeat: 面板 6.5s 仍在 -> 调游戏自带倒计时 " + startKey + "() 第 " + A.repeatClickN + " 次");
        }
      } catch (e) { err("repeat/start", e); }
    }, 6500);
  }

  function tick() {
    A.tickN++;
    try { tryGoldCard(); } catch (e) { err("gold/tick", e); }
    /* 【冷启即可验的发现探针 2026-11-24】出售/分解的 bag 口原来只在结算面板事件里找，
     * 于是"钩子发现命中"这件事要等真打一局才出现在日志里（机器侧无法单独验收）。
     * 这里在开关开着时先做一次【纯发现】（只 toString 扫描，不发任何协议），
     * 让冷启日志里直接有 bag api 一行；失败也只 throw 到 err()，不改任何游戏状态。 */
    if (!A.bagApi && (FEAT(8) || FEAT(9))) { try { BAGAPIS(); } catch (e1) { err("bag/pre", e1); } }
    /* 自动战斗（解锁游戏内按钮）：挂在 $eZ.buff.bZL.bZF(AUTO_BATTLE) 与
       monCard.fNc.fMY()/funcOpen.chW(MONTH_CARD_OPEN) 上。
       【事故复盘 2026-10-25】这个调用点原来藏在旧的 repeatTick() 里，我把 repeat 段
       整段换成官方设置位后它跟着消失 —— 菜单开关照样显示开、但钩子一次都没挂上。
       驱动里必须显式调用，别再依赖别的功能顺带。 */
    try { autoBattleTick(); } catch (e) { err("auto/tick", e); }
    try { repeatFlagSync(); } catch (e) {}
    try { panelTick(); } catch (e) { err("panel/tick", e); }
    try { tcSweep(); } catch (e) { err("tc", e); }
    /* 两张一次性快照，便于真机上区分「没进战斗」和「进了但没触发」 */
    if (A.tickN === 15 || A.tickN === 60) {
      try { log("state@" + A.tickN + "s " + JSON.stringify(window.__AUTO_STATE__())); } catch (e) {}
    }
  }

  /* 可观测口（对齐卡密包的 __WX_AUTO_STATE__，字段换成我们自己的） */
  window.__AUTO_STATE__ = function () {
    return {
      v: A.__v,
      gold: A.goldHooked, goldKey: A.goldKey, goldN: A.goldAllowN,
      repeatFlag: A.repeatFlagSync, repeatClicks: A.repeatClickN, repeatOn: A.repeatLast,
      panels: A.finN | 0,
      sell: A.sellN, deco: A.decoN, sellQ: A.lastSellQ, decoQ: A.lastDecoQ,
      api: { lm: A.lmApi || 0, bag: A.bagApi || 0 },
      /* 2026-11-24：把「菜单开关真值」和「baseline 面板钩子是否装上」一起写进快照。
       * 上一轮只能靠人肉推断 feature6..9 的状态，分不清「开关关着」与「发现层没找到」。 */
      feat: { f6: FEAT(6) ? 1 : 0, f7: FEAT(7) ? 1 : 0, f8: FEAT(8) ? 1 : 0, f9: FEAT(9) ? 1 : 0 },
      panelHook: A.panelHookOk | 0, goldCalls: A.goldCallN | 0,
      tcPatched: TC.patched, tcFlips: TC.flipN, tcCode: TC.flipCode,
      ticks: A.tickN, errs: A.errN, lastErr: A.lastErr, warns: A.warnN
    };
  };

  /* 自重排 setTimeout（不用 setInterval：主补丁也只信 setTimeout，见 speed_layer.js 同理由）。
   * 本层需要【常驻】驱动，不像过检测层挂完钩子就能停。 */
  if (!A.loopStarted) {
    A.loopStarted = true;
    var loop = function () {
      try { tick(); } catch (e) { err("tick", e); }
      try { setTimeout(loop, 1000); } catch (e) {}
    };
    try { setTimeout(loop, 1000); } catch (e) {}
  }

  window.__starry_auto = A;
  log("auto layer v" + AUTO_VER + " loaded (gold / repeat(autoBattleFlag 位) / sell+decompose(bag 按品质批量口) / 面板时机=window.__starry_fin; 开关读 MOD.feature6..9)");
})();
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
