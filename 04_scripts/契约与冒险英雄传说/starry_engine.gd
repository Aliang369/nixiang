extends Node
## 契约与冒险：英雄传说 (com.xmgame.qiyueandmofa 4.24 TapTap) —— 星光引擎侧适配 v2
##
## 与 v1（04_scripts/契约与冒险英雄传说/starry_engine.gd）的唯一结构差异：货币从
## 「每 2s 反射加钱」改为「存档一次性写入」。
##   v1：开关开着就周期性 GameServe.添加金币/添加晶石/回写广告积分 ⇒ 每 2s 一次 setter
##       + hash 重算 + 数值一分一分涨，落地慢、写盘噪声大。
##   v2：只在「首次读到 4/5/6 为 1 / 开关 0→1 / 检测到数值被消费」时执行一次
##       取游戏存档数据() → 改 金币·晶石 → 置角色游戏数据() → 保存存档(false,false)。
##       ⇒ 一次 store_var 落地，之后只读不写盘；两次写盘间隔 >= MIN_WRITE_GAP(5s)。
##
## 依据：13_scratch/qy424_phase1/phase1_report.md（AOT 元数据实测的签名与落盘字段路径）
##   * 存档字段：["游戏数据"]["金币"] / ["游戏数据"]["晶石"]（float）；
##     ["广告商店数据"]["广告积分"] 整字典序列化；["每日数据"]["今日广告积分"]（日上限 60）。
##     （货币不在 公共数据.dat，也不在 单位存档摘要.dat）
##   * 读档链路 读取存档() → 置角色游戏数据(d)，内部 @金币_setter/@晶石_setter ⇒ hash 由
##     setter 重算；*_hash 本身不落盘 ⇒ 改存档数值不会与 hash 失配（这就是天然绕过 hash 的机制）。
##   * 绝接口径：只走 setter/官方方法，**绝不直写 金币_hash / 晶石_hash**（乘数 3.75/6.96 只是
##     静态推断，写错即封禁；真值由 setter 维护）。
##
## 状态文件（与 v1 完全一致，菜单 StateMirror 写）：user://starry_state.txt，8 个整数空格分隔，
## 下标 1 免广告 / 2 无敌 / 3 秒杀 / 4 金币 / 5 晶石 / 6 积分，轮询 0.5s。
## 本脚本只读该文件，**从不回写**（回写会与菜单内存态失配）。
##
## 防御纪律：每个反射入口 = 判空(resolve) + has_method + get_method_list 对齐 argcv + 失败降级
## call() + 失败必 print（前缀 [StarryEngine] + 方法名 + 错误原因），不做静默失败。

const STATE_NAME: String = "starry_state.txt"
const START_DELAY: float = 6.0          # 等游戏 读取存档 跑完再动手
const POLL: float = 0.5
const SCAN_INTERVAL: float = 2.0        # 单位列表重扫间隔（无敌/秒杀用）
const MAX_SCAN_NODES: int = 6000
const MAX_KILL_PER_TICK: int = 200
const SECKILL_RANGE: float = 700.0      # 秒杀距离闸（像素）：只杀与玩家 <=700 的已参战怪

# ---- 货币目标值（受游戏上限约束，见每条注释） --------------------------------------
# 金币：游戏两档上限——单次投放 1,000,000、累计上限 500,000,000。
#   取 999,999：落在单次档内（比上限少 1，避免"恰好等于上限"被钳制/走上限分支），
#   且离累计上限还有三个数量级，UI 与算术都不会溢出。
#   不取 500,000,000：顶到累计档，等于把"是否已满"这个分支交给游戏判定，风险未知。
const GOLD_TARGET: int = 999999
# 晶石：上限 150,000，且 GameServe.添加晶石 的官方单次步长就是 150,000 ⇒ 150,000 是
#   游戏自认的合法值，直接取它。不取 999,999：超上限 6.6 倍，可能被上限钳制或触发校验。
const GEM_TARGET: int = 150000
# 广告积分：phase1 结论是整字典回写、无 60 日上限（那是 添加广告积分 的限流）。
const POINT_TARGET: int = 99999
# 今日广告积分（每日数据）：日上限 60，取上限值本身；默认关闭，理由见 DAILY_ENABLE。
const DAILY_POINT_TARGET: int = 60
const CONSUME_RATIO: float = 0.9        # 低于目标的 90% 视为"被消费"⇒ 补写
const CONSUME_POLL: float = 20.0        # 消费探测（读值）间隔：读 getter 有封禁面，放慢
const MIN_WRITE_GAP: float = 5.0        # 两次 store_var 最小间隔（写盘节流）
# 存档就绪探测（test4 实测 bug 的修法）：游戏未进存档时调 保存存档 会连带触发
# 「取角色存档信息 in base 'Nil'」每 15s 一条。写盘前先问 Main.取角色存档信息 是否非空，
# 拿不到就跳过本次写盘并按 5s→10s→20s→40s→60s 指数退避，绝不在未进存档时落盘。
const SAVE_GATE_MIN: float = 5.0
const SAVE_GATE_MAX: float = 60.0
# 每日数据 的 getter 在 names 里带 封禁("修改每日数据")（phase1 §3 陷阱），默认不碰；
# 运行期确认 getter 无封禁后再置 true。
const DAILY_ENABLE: bool = false

var _elapsed: float = 0.0
var _poll_acc: float = 0.0
var _scan_acc: float = 0.0

var _sw: PackedInt32Array = PackedInt32Array()
var _state_path: String = ""

var _main: Node = null                  # /root/Main
var _gs: Node = null                    # /root/GameServe
var _players: Array[Node] = []          # 战斗单位/角色.gd 实例
var _monsters: Array[Node] = []         # 战斗单位/怪物.gd 实例
var _hp_base: Dictionary = {}           # instance_id -> 锁血基准
var _noad_on: bool = false

var _cur_mask: int = 0                  # 上一轮 4/5/6 的位集合，用来判 0→1 沿
var _cur_read_at: float = 0.0
var _cur_write_at: float = 0.0
var _warned: Dictionary = {}
var _save_gate_at: float = 0.0          # 下次允许探测/写盘的时间点（退避用）
var _save_gate_wait: float = 0.0        # 当前退避时长（0=未处于退避）
var _save_ready_how: String = ""        # 就绪判据命中的是哪一条（写盘日志用）
var _gate_log_at: float = 0.0           # 未就绪提示的节流（>=60s 一条）

func _ready() -> void:
	print("[StarryEngine] ready v2 (契约与冒险 4.24) delay=%.1fs poll=%.1fs gold=%d gem=%d point=%d" % [START_DELAY, POLL, GOLD_TARGET, GEM_TARGET, POINT_TARGET])

func _process(delta: float) -> void:
	_elapsed += delta
	if _elapsed < START_DELAY:
		return
	# 无敌：每帧拉血（战斗里一帧掉血上千，0.5s 轮询必然被死亡判定抢先）
	if _sw.size() >= 7 and _on(2):
		_do_invincible()
	_poll_acc += delta
	if _poll_acc < POLL:
		return
	var dt: float = _poll_acc
	_poll_acc = 0.0

	_resolve_singletons()
	if _main == null and _gs == null:
		return
	_read_state()
	if _sw.size() < 7:
		return

	_scan_acc += dt
	if _scan_acc >= SCAN_INTERVAL:
		_scan_acc = 0.0
		_scan_units()

	if _on(1):
		_do_noad()
	elif _noad_on:
		_do_noad_off()

	_currency_tick()

	if _on(3):
		_do_seckill()

# ---------------------------------------------------------------- 开关 / 状态文件

func _on(idx: int) -> bool:
	if idx < 0 or idx >= _sw.size():
		return false
	return _sw[idx] != 0

func _read_state() -> void:
	if _state_path == "" or not FileAccess.file_exists(_state_path):
		_state_path = _find_state_path()
	if _state_path == "":
		_warn_once("nofile", "starry_state.txt 未找到（菜单尚未写过开关）")
		return
	var txt: String = FileAccess.get_file_as_string(_state_path)
	if txt == "":
		return
	txt = txt.replace("\t", " ").replace("\r", " ").replace("\n", " ")
	var parts: PackedStringArray = txt.strip_edges().split(" ", false)
	var next: PackedInt32Array = PackedInt32Array()
	for p in parts:
		next.append(int(p))
	if next.size() >= _sw.size():
		_sw = next

func _find_state_path() -> String:
	var cands: Array = ["user://" + STATE_NAME]
	var ud: String = OS.get_user_data_dir()
	if ud != "":
		cands.append(ud.path_join(STATE_NAME))
		var base: String = ud.get_base_dir()
		if base.get_file() == "files":
			var pkg: String = base.get_base_dir().get_file()
			if pkg != "":
				cands.append("/storage/emulated/0/Android/media/%s/%s" % [pkg, STATE_NAME])
				cands.append("/storage/emulated/0/Android/data/%s/files/%s" % [pkg, STATE_NAME])
	for c in cands:
		if FileAccess.file_exists(c):
			return String(c)
	return ""

# ---------------------------------------------------------------- autoload 解析

func _resolve_singletons() -> void:
	if _main == null or not is_instance_valid(_main):
		_main = get_node_or_null("/root/Main")
	if _gs == null or not is_instance_valid(_gs):
		_gs = get_node_or_null("/root/GameServe")

# ---------------------------------------------------------------- 反射调用基座

func _fail(method_name: String, why: String) -> void:
	print("[StarryEngine] FAIL %s：%s" % [method_name, why])

func _argc(obj: Object, method_name: String) -> int:
	var list: Array = obj.get_method_list()
	for m in list:
		var md: Dictionary = m
		var nm: Variant = md.get("name")
		if typeof(nm) != TYPE_STRING or String(nm) != method_name:
			continue
		var a: Variant = md.get("args")
		if typeof(a) == TYPE_ARRAY:
			var aa: Array = a
			return aa.size()
		return 0
	return -1

func _type_ok(v: Variant, want: int) -> bool:
	if want == TYPE_NIL:
		return true
	return typeof(v) == want

## 统一调用入口。want=TYPE_NIL 表示"无返回值/不校验"（此类方法不做重试，避免二次副作用）。
## 降级链：callv(按元数据裁剪实参) → 返回类型不符时 call() 具名重试 → 仍不符打 FAIL。
func _invoke(obj: Object, method_name: String, args: Array, want: int) -> Dictionary:
	var out: Dictionary = {"ok": false, "val": null, "how": ""}
	if obj == null or not is_instance_valid(obj):
		_fail(method_name, "目标对象为空或已释放（autoload 未就绪）")
		return out
	if not obj.has_method(method_name):
		_fail(method_name, "对象没有该方法（has_method=false，版本/命名不符）")
		return out
	var n: int = _argc(obj, method_name)
	var use: Array = args.duplicate()
	if n >= 0 and n < use.size():
		use = use.slice(0, n)
	out["how"] = "callv/%d" % use.size()
	var r: Variant = obj.callv(method_name, use)
	if _type_ok(r, want):
		out["ok"] = true
		out["val"] = r
		return out
	if want == TYPE_NIL:
		out["ok"] = true
		return out
	var r2: Variant = null
	match use.size():
		0:
			r2 = obj.call(method_name)
		1:
			r2 = obj.call(method_name, use[0])
		2:
			r2 = obj.call(method_name, use[0], use[1])
		3:
			r2 = obj.call(method_name, use[0], use[1], use[2])
		_:
			r2 = obj.callv(method_name, use)
	out["how"] = "call/%d" % use.size()
	if _type_ok(r2, want):
		out["ok"] = true
		out["val"] = r2
		return out
	_fail(method_name, "callv 与 call() 均返回 %s，期望 %d" % [type_string(typeof(r2)), want])
	return out

func _warn_once(tag: String, msg: String) -> void:
	if _warned.has(tag):
		return
	_warned[tag] = true
	print("[StarryEngine] WARN " + msg)

# ---------------------------------------------------------------- 1 免广告

func _do_noad() -> void:
	if _main == null:
		_warn_once("nomain", "免广告：/root/Main 未就绪")
		return
	_main.set("_本机免广告", true)          # member 5，无 setter/getter，可直写
	if _noad_on:
		return
	_noad_on = true
	# member 6「免广告」只有 @免广告_getter、无 setter（赋值会报 Cannot set property，不做）。
	# 只能靠本机权益位 + 内购权益表兜住游戏自带的免广告旁路。
	var r1: Dictionary = _invoke(_main, "添加已购买权益", ["com.xmgame.good1"], TYPE_NIL)
	var r2: Dictionary = _invoke(_main, "刷新本机免广告权限", [], TYPE_NIL)
	print("[StarryEngine] 免广告 on：_本机免广告=true 添加已购买权益=%s 刷新=%s" % [r1.get("ok"), r2.get("ok")])

func _do_noad_off() -> void:
	_noad_on = false
	if _main != null and is_instance_valid(_main):
		_main.set("_本机免广告", false)
	print("[StarryEngine] 免广告 off")

# ---------------------------------------------------------------- 2 无敌（锁血）

func _do_invincible() -> void:
	# 每帧调用（不受 0.5s 轮询门限）；无玩家单位时直接返回，不打日志。
	if _players.is_empty():
		return
	for u in _players:
		if not is_instance_valid(u):
			continue
		var hp: Variant = u.get("生命值")   # 经 @生命值_getter，hash 由游戏自维护
		if typeof(hp) != TYPE_FLOAT and typeof(hp) != TYPE_INT:
			continue
		var id: int = u.get_instance_id()
		var base: float = float(_hp_base.get(id, 0.0))
		if base <= 0.0:
			_hp_base[id] = max(float(hp), 1.0)   # 首轮取当前血量为锁血基准
			continue
		if float(hp) < base:
			u.set("生命值", base)               # 走 @生命值_setter → 生命值_hash 同步（2.75）
		var dead: Variant = u.get("死亡")
		if dead == true:
			u.set("死亡", false)                # 复位死亡位（单位死亡() 已执行过，仅作兜底）
			if u.has_method("复活"):
				_invoke(u, "复活", [], TYPE_NIL)
			elif u.has_method("重置生命"):
				_invoke(u, "重置生命", [], TYPE_NIL)
			else:
				_warn_once("noresurrect", "无敌：死亡复位既无 复活 也无 重置生命 方法（只置了 死亡=false）")

# ---------------------------------------------------------------- 3 秒杀

func _do_seckill() -> void:
	if _monsters.is_empty():
		_warn_once("nomonster", "秒杀：场景里没扫到 怪物.gd 单位")
		return
	# 距离闸：以第一个有效的玩家单位为圆心（拿不到坐标就跳过距离判据）
	var center: Node = null
	for pc in _players:
		if is_instance_valid(pc) and pc is Node2D:
			center = pc
			break
	if center == null:
		_warn_once("nodist", "秒杀：拿不到玩家坐标 ⇒ 本轮跳过距离判据（只按参战判定）")
	var engaged: int = 0
	var killed: int = 0
	for u in _monsters:
		if killed >= MAX_KILL_PER_TICK:
			break
		if not is_instance_valid(u):
			continue
		# 判据 1：已锁定攻击目标 = 已参战（怪物.gd member 50 攻击目标，@攻击目标_setter）
		if u.get("攻击目标") == null:
			continue
		# 判据 2：未死亡
		var dead: Variant = u.get("死亡")
		if typeof(dead) == TYPE_BOOL and dead == true:
			continue
		# 判据 3：与玩家距离 <= SECKILL_RANGE（怪物与角色都是 CharacterBody2D，有 global_position）
		if center != null and u is Node2D:
			var dist: float = (u as Node2D).global_position.distance_to((center as Node2D).global_position)
			if dist > SECKILL_RANGE:
				continue
		engaged += 1
		if u.has_method("单位死亡"):
			u.call("单位死亡")
			killed += 1
	if killed > 0:
		print("[StarryEngine] 秒杀：处死 %d 只" % killed)


# ---------------------------------------------------------------- 4/5/6 货币（一次性写入）

## 每 tick 判断：4/5/6 是否出现「0→1 沿」（含首次读到为 1）；有则强制同步一次，
## 否则按 CONSUME_POLL 读一次值，判断是否被消费。全关时不动存档。
func _currency_tick() -> void:
	if _elapsed < _save_gate_at:
		return                          # 存档未就绪的退避窗口内不探测、不写盘
	var mask: int = 0
	if _on(4):
		mask |= 4
	if _on(5):
		mask |= 8
	if _on(6):
		mask |= 16
	if mask == 0:
		_cur_mask = 0
		return
	# 任一位由 0 变 1（首次读到即 1 也算沿）⇒ mask 里出现了 _cur_mask 没记住的位
	var edge: bool = (mask & _cur_mask) != mask
	_cur_mask = mask
	_currency_sync(edge)

## 一次完整写入链：取数据 → 改值 → 置角色游戏数据 → （积分整表回写）→ 保存存档。
## 任一环失败即停在该环、打 FAIL、不落盘（避免写出半套数据）。
## 只有积分开关(6)时**不读 游戏数据**：@金币_getter 带 封禁("修改金币") 面，能少碰一次就少碰一次。
func _currency_sync(force: bool) -> void:
	if _gs == null:
		_fail("货币", "/root/GameServe 未就绪（autoload 名不符？）")
		return
	if not force and _elapsed - _cur_read_at < CONSUME_POLL:
		return
	_cur_read_at = _elapsed

	var gold_on: bool = _on(4)
	var gem_on: bool = _on(5)
	var point_on: bool = _on(6)
	var need: bool = force
	var data: Dictionary = {}

	# [1] 取当前数据 + [2] 判是否被消费（开关沿已 force）
	if gold_on or gem_on:
		data = _fetch_game_data()
		if data.is_empty():
			_fail("取游戏存档数据", "返回空/非字典（存档未加载完）⇒ 本轮放弃且不写盘，避免覆盖")
			_cur_read_at = _elapsed - (CONSUME_POLL - 3.0)   # 3s 后再试，不等满 20s
			return
		if gold_on:
			if data.has("金币"):
				if _num(data.get("金币")) < float(GOLD_TARGET) * CONSUME_RATIO:
					need = true
			else:
				_fail("金币", "游戏数据 里没有 金币 键 ⇒ 跳过金币（不塞脏键）")
		if gem_on:
			if data.has("晶石"):
				if _num(data.get("晶石")) < float(GEM_TARGET) * CONSUME_RATIO:
					need = true
			else:
				_fail("晶石", "游戏数据 里没有 晶石 键 ⇒ 跳过晶石（不塞脏键）")
	if point_on:
		need = need or _points_below_target()
	if not need:
		return

	# [3] 写盘节流：>= MIN_WRITE_GAP 才允许再 store_var
	if _cur_write_at > 0.0 and _elapsed - _cur_write_at < MIN_WRITE_GAP:
		return

	# [4] 改值（存档里 金币/晶石 是 float，按 float 写）
	if gold_on and data.has("金币"):
		data["金币"] = float(GOLD_TARGET)
	if gem_on and data.has("晶石"):
		data["晶石"] = float(GEM_TARGET)

	# [5] 回写角色游戏数据（内部 @金币_setter/@晶石_setter，hash 由 setter 重算）
	if gold_on or gem_on:
		var r1: Dictionary = _invoke(_gs, "置角色游戏数据", [data], TYPE_NIL)
		if not bool(r1.get("ok", false)):
			_fail("置角色游戏数据", "调用失败 ⇒ 本轮不落盘（不改内存、不写盘，杜绝半写）")
			return

	# [6] 广告积分：整表回写（必须 duplicate 后 set，就地改会让 hash 59 失配）
	if point_on:
		_apply_points()
		if DAILY_ENABLE:
			_apply_daily_points()

	# [7] 落盘（先过存档就绪门，避免未进存档时把 取角色存档信息 打成 Nil 错误）
	if not _save_ready():
		var wait: float = SAVE_GATE_MIN if _save_gate_wait <= 0.0 else min(_save_gate_wait * 2.0, SAVE_GATE_MAX)
		_save_gate_wait = wait
		_save_gate_at = _elapsed + wait
		if _elapsed - _gate_log_at >= 60.0:
			_gate_log_at = _elapsed
			print("[StarryEngine] 货币：存档未就绪 ⇒ 跳过写盘（%.0fs 后重试，60s 内不再提示）" % wait)
		return
	_save_gate_at = 0.0
	_save_gate_wait = 0.0
	var r2: Dictionary = _invoke(_gs, "保存存档", [false, false], TYPE_NIL)
	if not bool(r2.get("ok", false)):
		_fail("保存存档", "调用失败 ⇒ 数值只在内存，重启会丢（等下次开关沿/消费再补）")
		return
	_cur_write_at = _elapsed
	print("[StarryEngine] 货币已落盘 gold=%s gem=%s point=%s（how=%s gate=%s）" % [
		str(data.get("金币", "未改")), str(data.get("晶石", "未改")), str(POINT_TARGET), str(r2.get("how")), _save_ready_how])

## 取当前游戏数据。主路：GameServe.取游戏存档数据() -> Dictionary（phase1 #2042，argc=0）。
## 降级：读取存档() 后取成员 游戏数据（注意：读取存档 会把磁盘版灌回内存，
##       内存里未保存的进度会被回滚 —— 只有主路不可用时才走）。
func _fetch_game_data() -> Dictionary:
	var r: Dictionary = _invoke(_gs, "取游戏存档数据", [], TYPE_DICTIONARY)
	if bool(r.get("ok", false)):
		var v: Variant = r.get("val")
		if typeof(v) == TYPE_DICTIONARY:
			var d: Dictionary = v
			if not d.is_empty():
				return d
			_fail("取游戏存档数据", "返回空字典（存档尚未加载完成）⇒ 走降级")
	var r2: Dictionary = _invoke(_gs, "读取存档", [], TYPE_NIL)
	if not bool(r2.get("ok", false)):
		_fail("读取存档", "调用失败 ⇒ 货币路线整体不可用")
		return {}
	var gd: Variant = _gs.get("游戏数据")
	if typeof(gd) != TYPE_DICTIONARY:
		_fail("游戏数据", "成员 游戏数据 不是字典（getter 未就绪或字段改名）")
		return {}
	var live: Dictionary = gd
	return live.duplicate(true)

## 广告积分：读 广告商店数据（member，走 getter）→ duplicate(true) → 改键 → set 整表。
## 不就地改原字典：Dictionary 是引用类型，就地改会绕过 setter ⇒ hash 59 失配 ⇒ 下次 getter 撞封禁。
func _apply_points() -> void:
	var cur: Variant = _gs.get("广告商店数据")
	if typeof(cur) != TYPE_DICTIONARY:
		_fail("广告商店数据", "成员不是字典（返回 %s）⇒ 积分跳过，金币/晶石不受影响" % type_string(typeof(cur)))
		return
	var d: Dictionary = cur
	if not d.has("广告积分"):
		_fail("广告积分", "广告商店数据 里没有该键 ⇒ 跳过（不往存档塞脏键）")
		return
	var nd: Dictionary = d.duplicate(true)
	nd["广告积分"] = int(POINT_TARGET)
	_gs.set("广告商店数据", nd)

## 积分是否被消费（< 目标 90%）。读 广告商店数据 走 getter（names 含 封禁 分支），
## 因此只在 CONSUME_POLL 节流点上调用；任何异常都按"不需要写"处理，不抛。
func _points_below_target() -> bool:
	var cur: Variant = _gs.get("广告商店数据")
	if typeof(cur) != TYPE_DICTIONARY:
		return false
	var d: Dictionary = cur
	if not d.has("广告积分"):
		return false
	return _num(d.get("广告积分")) < float(POINT_TARGET) * CONSUME_RATIO

## 今日广告积分（每日数据，日上限 60）。默认关闭：getter 带 封禁("修改每日数据") 面。
func _apply_daily_points() -> void:
	var cur: Variant = _gs.get("每日数据")
	if typeof(cur) != TYPE_DICTIONARY:
		_fail("每日数据", "成员不是字典（返回 %s）⇒ 跳过" % type_string(typeof(cur)))
		return
	var d: Dictionary = cur
	if not d.has("今日广告积分"):
		_fail("今日广告积分", "每日数据 里没有该键 ⇒ 跳过")
		return
	var nd: Dictionary = d.duplicate(true)
	nd["今日广告积分"] = int(DAILY_POINT_TARGET)
	_gs.set("每日数据", nd)

## 存档是否可写：Main.取角色存档信息() 必须存在且返回非空。
## 返回 null / 空字典 ⇒ 游戏还没进存档（登录/建角/读档未完成），此时写盘只会制造错误日志。
func _save_ready() -> bool:
	# 就绪判据按优先级 a→b→c，命中即记 _save_ready_how（写盘日志里会带上）。
	# 旧实现探的是 Main.取角色存档信息 —— 实测 Main 上没这个方法（has_method=false），
	# 货币因此永远过不了门 ⇒ 改成以 GameServe 的可读数据为准。
	if _gs == null or not is_instance_valid(_gs):
		return false
	# a. 取游戏存档数据() 返回非空字典 = 已进存档（未进存档时它内部会报 当前场景名称 并返回 Nil）
	var r: Dictionary = _invoke(_gs, "取游戏存档数据", [], TYPE_DICTIONARY)
	if bool(r.get("ok", false)):
		var v: Variant = r.get("val")
		if typeof(v) == TYPE_DICTIONARY and not (v as Dictionary).is_empty():
			_save_ready_how = "取游戏存档数据"
			return true
	# b. 成员 游戏数据 非空
	var gd: Variant = _gs.get("游戏数据")
	if typeof(gd) == TYPE_DICTIONARY and not (gd as Dictionary).is_empty():
		_save_ready_how = "游戏数据"
		return true
	# c. 兜底：在 GameServe 上探 取角色存档信息（部分版本挂在处理类上，not found 即返回 false）
	var r3: Dictionary = _invoke(_gs, "取角色存档信息", [], TYPE_NIL)
	if bool(r3.get("ok", false)) and r3.get("val") != null:
		_save_ready_how = "取角色存档信息"
		return true
	return false

func _num(v: Variant) -> float:
	if typeof(v) == TYPE_INT or typeof(v) == TYPE_FLOAT:
		return float(v)
	return -1.0

# ---------------------------------------------------------------- 场景扫描

func _scan_units() -> void:
	_players.clear()
	_monsters.clear()
	var tree: SceneTree = get_tree()
	if tree == null or tree.root == null:
		return
	var stack: Array[Node] = [tree.root]
	var seen: int = 0
	while not stack.is_empty() and seen < MAX_SCAN_NODES:
		var n: Node = stack.pop_back()
		seen += 1
		var key: String = _script_key(n)
		if key != "":
			if key.ends_with("角色.gd"):
				_players.append(n)
			elif key.ends_with("怪物.gd"):
				_monsters.append(n)
		for c in n.get_children():
			stack.append(c)
	if not _hp_base.is_empty():
		var alive: Dictionary = {}
		for u in _players:
			if is_instance_valid(u):
				alive[u.get_instance_id()] = true
		for id in _hp_base.keys():
			if not alive.has(id):
				_hp_base.erase(id)

func _script_key(n: Node) -> String:
	var s: Variant = n.get_script()
	if s == null:
		return ""
	if not (s is Script):
		return ""
	var scr: Script = s
	var p: String = scr.resource_path
	if p.ends_with(".remap"):            # 导出重映射：角色.gd.remap -> 角色.gd
		p = p.substr(0, p.length() - 6)
	if p.ends_with(".gda"):              # AOT 桩：角色.gda -> 角色.gd
		p = p.substr(0, p.length() - 1)
	return p

