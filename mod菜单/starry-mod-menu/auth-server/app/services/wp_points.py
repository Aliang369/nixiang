"""社区积分变动入口 —— 2026-12-18 经用户确认开放（唯一允许改社区积分的模块）。

原生菜单「积分解锁」扣分/补偿走 WordPress CLI（wp_account_cli.php → Zibll
zibpay_update_user_points）：同时更新 wp_usermeta.points 与 points_record，
不会绕过主题的积分记录与缓存。其余社区表仍然只读。
"""
from __future__ import annotations

from . import wp_auth


class PointsError(RuntimeError):
    """积分写操作失败。"""


class InsufficientPoints(PointsError):
    def __init__(self, balance: int):
        super().__init__("积分不足")
        self.balance = int(balance)


def deduct_points(user_id: int, cost: int) -> dict:
    """扣减社区积分（原子由 Zibll 完成）：余额不足抛 InsufficientPoints，社区不可用抛 WpLookupError。"""
    uid = int(user_id or 0)
    cost = int(cost or 0)
    if uid <= 0 or cost <= 0:
        raise PointsError("扣除积分参数无效")
    res = wp_auth._call_wp_account("deduct_points", user_id=uid, cost=cost)
    if res.get("ok"):
        return {"before": int(res.get("before") or 0), "after": int(res.get("after") or 0)}
    code = str(res.get("code") or "")
    if code == "insufficient_points":
        raise InsufficientPoints(int(res.get("balance") or 0))
    raise wp_auth.WpLookupError(str(res.get("message") or "社区积分扣减失败"))


def refund_points(user_id: int, amount: int) -> dict:
    """补偿回滚：扣减成功但本地落库失败时把积分加回去。"""
    uid = int(user_id or 0)
    amount = int(amount or 0)
    if uid <= 0 or amount <= 0:
        raise PointsError("补偿积分参数无效")
    res = wp_auth._call_wp_account("refund_points", user_id=uid, cost=amount)
    if res.get("ok"):
        return {"before": int(res.get("before") or 0), "after": int(res.get("after") or 0)}
    raise wp_auth.WpLookupError(str(res.get("message") or "社区积分补偿失败"))
