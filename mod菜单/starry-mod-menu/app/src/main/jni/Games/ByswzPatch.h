/* ================================================================
 *  ByswzPatch.h — 冰原守卫者 1.5.2 星光 Lua 补丁
 *
 *  运行环境：tolua / LuaJIT 2.1（libtolua.so 导出 lua_*）。
 *  载入方式：ByswzMod.cpp 在 Lua 线程、Game 全局就绪后
 *            luaL_loadstring + lua_pcall 执行；__byswz_v 幂等。
 *
 *  静态分析依据（详见 10_docs/冰原守卫者/分析_1.5.2.md）：
 *    - Logic/Game.lua proto 48 建 Game 表并挂 Game.Update（proto 11）；
 *      proto 11 每帧调用 UIManager.update / ActorManager.update /
 *      StateManager.update。
 *    - Game.ExeGMCMD("god")（proto 17 @241）=
 *      PlayerDataManager.isGod = not PlayerDataManager.isGod。
 *    - AIActorController proto 4/13 在 isGod=true 时进入 AI_ESCAPE；
 *      ActorManager proto 19 @216 在怪物进入视野时发 C2SSetAI。
 *    - 玩家受击：S2CEffect -> SkillBase.processItemSkill(proto 22)
 *      -> target:onHit；IsDead 时 target:enterDeath。
 *    - HP/Status 通过 ActorBase.updateAttribute(proto 51) ->
 *      Player.changeAttribute(proto 54) 写入。
 *    - 移速：RoAttr.MovSpd=51；Player.changeAttribute 对 MovSpd
 *      除以 100 后 controller:initSpeedInfo/changeSpeed；
 *      MyPlayerController proto 29 发 C2SBegMove 时
 *      DirSpeed = TimeSize*10000 + ownerActor:getAttribute(MovSpd)。
 *    - 秒杀：rpgmsg.C2SAddBuff {Add=true,Buffids={25910973},Target=instId}；
 *      25910973 = “元素试炼-恐惧即死”，parameters=HP:5,-10000000。
 *
 *  边界：C2SAddBuff 是否被服务端接受取决于服务端校验；本地
 *        Monster.enterDeath 作为可见兜底，不伪造服务端掉落/结算。
 * ================================================================ */
#ifndef STARRY_BYSWZ_PATCH_H
#define STARRY_BYSWZ_PATCH_H

static const char* kByswzLuaPatch = R"LUA(
-- 冰原守卫者 1.5.2 星光补丁 v3
if __byswz_v then return end

local ok, err = pcall(function()
  local BASE = "/data/data/com.yunshi.leitingwinter/files/"
  local STATE_PATH = BASE .. "byswz_menu.txt"
  local LOG_PATH = BASE .. "byswz_patch.log"

  local S = { inv = false, kill = false, spd = 1 }
  local P = { player = false, monster = false, recv = false }
  local lastRead = -1
  local lastTick = -1
  local lastBaseSpd = nil
  local appliedSpd = 1
  local applyingSpeed = false
  local killAt = {}
  local errLogged = false

  local function log(s)
    local ok, f = pcall(io.open, LOG_PATH, "a")
    if ok and f then f:write(tostring(s), "\n"); f:close() end
  end

  local function nowSec()
    local ok, v = pcall(function() return UnityEngine.Time.realtimeSinceStartup end)
    if ok and type(v) == "number" then return v end
    return os.clock()
  end

  local function readState()
    local ok, f = pcall(io.open, STATE_PATH, "r")
    if not ok or not f then return end
    local s = f:read("*a") or ""
    f:close()
    local a, b, c = string.match(s, "(%d+),(%d+),(%d+)")
    if a then
      S.inv = (tonumber(a) or 0) ~= 0
      S.kill = (tonumber(b) or 0) ~= 0
      S.spd = tonumber(c) or 1
      if S.spd < 1 then S.spd = 1 end
      if S.spd > 5 then S.spd = 5 end
    end
  end

  -- ActorManager.getMyPlayer = proto 41（0 参数，UGET 取模块 self）
  local function getMyActor()
    if type(ActorManager) ~= "table" then return nil end
    local f = ActorManager.getMyPlayer
    if type(f) ~= "function" then return nil end
    local ok, a = pcall(f)
    if ok and a then return a end
    return nil
  end

  -- ActorManager.getActor = proto 42（1 参数，直接 actorList[id]）
  local function getActor(id)
    if type(ActorManager) ~= "table" then return nil end
    local f = ActorManager.getActor
    if type(f) ~= "function" then return nil end
    local ok, a = pcall(f, id)
    if ok and a then return a end
    return nil
  end

  local function maxHp(a)
    if a and a.attributes then
      local mx = a.attributes[RoAttr.MaxHP]
      if type(mx) == "number" and mx > 0 then return mx end
    end
    local pd = PlayerDataManager and PlayerDataManager.playerData
    local mx = pd and pd.attrs and pd.attrs[RoAttr.MaxHP]
    if type(mx) == "number" and mx > 0 then return mx end
    return nil
  end

  local function isEnemy(a)
    if not a or not a.actorType then return false end
    return a.actorType == ACTOR_TYPE.AC_MONSTER
        or a.actorType == ACTOR_TYPE.AC_MECHA
  end

  local function patchPlayer()
    if P.player then return end
    local ok, Player = pcall(require, "Actor/Player")
    if not ok or type(Player) ~= "table" then return end
    if type(Player.changeAttribute) ~= "function"
       or type(Player.enterDeath) ~= "function" then
      return
    end
    local origChange = Player.changeAttribute
    local origDeath = Player.enterDeath

    Player.changeAttribute = function(self, attr, value, ...)
      if S.inv and self then
        if attr == RoAttr.HP then
          local mx = maxHp(self)
          if mx then value = mx end
        elseif attr == RoAttr.Status then
          value = 1
        end
      end
      if attr == RoAttr.MovSpd and type(value) == "number" and value > 0 then
        if not applyingSpeed then
          -- 服务端下发的是基础值；记录基础值并按倍率缩放。
          lastBaseSpd = value
          if S.spd > 1 then value = value * S.spd end
          appliedSpd = S.spd
        end
      end
      return origChange(self, attr, value, ...)
    end

    Player.enterDeath = function(self, ...)
      if S.inv and self then
        self.bDie = false
        local mx = maxHp(self)
        if self.attributes then
          if mx then self.attributes[RoAttr.HP] = mx end
          self.attributes[RoAttr.Status] = 1
        end
        return
      end
      return origDeath(self, ...)
    end
    P.player = true
    log("player patched")
  end

  local function patchMonster()
    if P.monster then return end
    local ok, Monster = pcall(require, "Actor/Monster")
    if not ok or type(Monster) ~= "table" then return end
    if type(Monster.onHit) ~= "function" then return end
    local origHit = Monster.onHit
    Monster.onHit = function(self, ...)
      local r1, r2 = origHit(self, ...)
      if S.kill and self and not self.bDie and isEnemy(self) then
        pcall(function() self:enterDeath() end)
      end
      return r1, r2
    end
    P.monster = true
    log("monster patched")
  end

  local function patchRecvEffect()
    if P.recv then return end
    if type(ActorManager) ~= "table"
       or type(ActorManager.onRecvS2CEffect) ~= "function" then
      return
    end
    local orig = ActorManager.onRecvS2CEffect
    ActorManager.onRecvS2CEffect = function(...)
      local n = select("#", ...)
      local msg = select(n, ...)
      if S.kill and type(msg) == "table" and type(msg.Effects) == "table" then
        for _, e in ipairs(msg.Effects) do
          local tgt = getActor(e.InstId)
          if tgt and isEnemy(tgt) and not tgt.bDie then
            e.IsDead = true
          end
        end
      end
      return orig(...)
    end
    P.recv = true
    log("recv effect patched")
  end

  local function lockHp(a)
    if not a or not a.attributes then return end
    local mx = maxHp(a)
    if mx then
      local cur = a.attributes[RoAttr.HP]
      if type(cur) ~= "number" or cur < mx then
        pcall(function() a:changeAttribute(RoAttr.HP, mx) end)
      end
    end
    local st = a.attributes[RoAttr.Status]
    if type(st) == "number" and st > 1 then
      pcall(function() a:changeAttribute(RoAttr.Status, 1) end)
    end
    a.bDie = false
  end

  local function applySpeed(a)
    if not a or not a.attributes then return end
    local cur = a.attributes[RoAttr.MovSpd]
    if type(cur) ~= "number" or cur <= 0 then return end

    if lastBaseSpd == nil then
      if appliedSpd > 1 then lastBaseSpd = cur / appliedSpd else lastBaseSpd = cur end
    end
    if lastBaseSpd == nil or lastBaseSpd <= 0 then return end

    if appliedSpd ~= S.spd then
      local target = lastBaseSpd * S.spd
      applyingSpeed = true
      local ok, e = pcall(function() a:changeAttribute(RoAttr.MovSpd, target) end)
      applyingSpeed = false
      if not ok then log("speed apply err " .. tostring(e)) end
      appliedSpd = S.spd
    elseif S.spd > 1 then
      local target = lastBaseSpd * S.spd
      if math.abs(cur - target) > 0.5 then
        applyingSpeed = true
        pcall(function() a:changeAttribute(RoAttr.MovSpd, target) end)
        applyingSpeed = false
      end
    end
  end

  local function currentTarget()
    local pd = PlayerDataManager and PlayerDataManager.playerData
    if not pd then return nil end
    local id = tonumber(pd.curAtkInstId)
    if type(id) ~= "number" or id <= 0 then return nil end
    local a = getActor(id)
    if not a or a.bDie then return nil end
    if not isEnemy(a) then return nil end
    return id, a
  end

  local function sendKill(id, a)
    local now = nowSec()
    if killAt[id] and now - killAt[id] < 3 then return end
    killAt[id] = now
    if Network and type(Network.SendMessage) == "function" then
      local ok, e = pcall(Network.SendMessage, "rpgmsg.C2SAddBuff", {
        Add = true,
        Buffids = { 25910973 },   -- 元素试炼-恐惧即死：HP:5,-10000000
        Target = id,
      })
      if not ok then log("kill send err " .. tostring(e)) end
    end
    if a and not a.bDie then
      pcall(function() a:enterDeath() end)
    end
  end

  local function tickImpl()
    local now = nowSec()
    if lastTick >= 0 and now - lastTick < 0.10 then return end
    if lastRead < 0 or now - lastRead > 0.5 then
      lastRead = now
      readState()
    end
    lastTick = now

    patchPlayer()
    patchMonster()
    patchRecvEffect()

    if PlayerDataManager then PlayerDataManager.isGod = S.inv end
    local a = getMyActor()
    if S.inv then pcall(lockHp, a) end
    pcall(applySpeed, a)
    if S.kill then
      local id, t = currentTarget()
      if id then sendKill(id, t) end
    end
  end

  function __byswz_tick()
    local ok, e = pcall(tickImpl)
    if not ok and not errLogged then
      errLogged = true
      log("tick error: " .. tostring(e))
    end
  end

  local function wrapUpdate(tbl, name)
    if type(tbl) ~= "table" or type(tbl[name]) ~= "function" then return end
    local orig = tbl[name]
    tbl[name] = function(...)
      __byswz_tick()
      return orig(...)
    end
  end

  -- Game.Update 由 C# 每帧调用；ActorManager.update 又被 Game.Update
  -- 每帧调用。两处都包，任一缓存失效时仍能 tick（0.1s 去重）。
  if type(Game) ~= "table" or type(Game.Update) ~= "function" then
    error("Game.Update not ready")
  end
  wrapUpdate(Game, "Update")
  wrapUpdate(ActorManager, "update")
  wrapUpdate(UIManager, "update")

  pcall(tickImpl)
  log("patch v3 loaded")
end)

if ok then
  __byswz_v = 3
else
  local ok2, f = pcall(io.open, "/data/data/com.yunshi.leitingwinter/files/byswz_patch_err.txt", "w")
  if ok2 and f then f:write(tostring(err)); f:close() end
end
)LUA";

#endif  // STARRY_BYSWZ_PATCH_H
