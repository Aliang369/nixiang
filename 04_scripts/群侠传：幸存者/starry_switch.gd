extends Node

# 星光开关桥：读取 user://starry_state.txt（单行、空格分隔整数，下标=featNum）。
# [1] 伤害倍率 1..100（1=原样） / [2] 无敌 / [3] 无限银钱
# 读不到或解析失败一律回落默认值，绝不抛错、不阻塞战斗帧。

const STATE_PATH: String = "user://starry_state.txt"
const REFRESH_MS: int = 300

static var _values: PackedInt32Array = PackedInt32Array()
static var _last_line: String = ""
static var _last_ms: int = -1000000
static var _loaded: bool = false


static func _refresh() -> void:
	var now: int = Time.get_ticks_msec()
	if _loaded and now - _last_ms < REFRESH_MS:
		return
	_last_ms = now
	_loaded = true
	var f: FileAccess = FileAccess.open(STATE_PATH, FileAccess.READ)
	if f == null:
		return
	var line: String = f.get_line()
	f.close()
	if line == _last_line:
		return
	_last_line = line
	var vals: PackedInt32Array = PackedInt32Array()
	for part in line.split(" ", false):
		if part.is_valid_int():
			vals.append(int(part))
	_values = vals
	print("[StarrySwitch] ", line)


static func num(idx: int, dflt: float) -> float:
	_refresh()
	if idx < 0 or idx >= _values.size():
		return dflt
	return float(_values[idx])


static func on(idx: int, dflt: int) -> bool:
	return num(idx, float(dflt)) != 0.0
