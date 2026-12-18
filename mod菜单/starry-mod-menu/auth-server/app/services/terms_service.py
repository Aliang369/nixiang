"""客户端「使用条款」弹窗内容配置（后台设置页可改；默认值保持旧硬编码文案）。"""
from __future__ import annotations

import re
from datetime import timezone

from sqlalchemy.orm import Session

from ..models import TermsConfig
from ..security import utcnow

_EMAIL_RE = re.compile(r"^[^@\s]+@[^@\s]+\.[^@\s]+$")
MAX_LINES = 8
MAX_LINE_LEN = 160

DEFAULTS: dict = {
    "title": "星光游戏社区-条款",
    "subtitle": "请勿破坏游戏平衡-仅供内部测试-违规后果自负",
    "highlight": "此程序仅供交流学习",
    "lines": [
        "请不要拿此程序做一些违法的事情",
        "包括但不限于，如贩卖，非法传播等",
        "否则与作者和星光游戏社区无关，后果自行负责",
        "如游戏官方想要游戏BUG",
        "免费拿到修复方案请联系我们",
    ],
    "email": "9484571@qq.com",
}


class TermsValidationError(ValueError):
    pass


def _fail(message: str):
    raise TermsValidationError(message)


def default_terms() -> dict:
    return {
        "title": DEFAULTS["title"],
        "subtitle": DEFAULTS["subtitle"],
        "highlight": DEFAULTS["highlight"],
        "lines": list(DEFAULTS["lines"]),
        "email": DEFAULTS["email"],
    }


def get_terms(db: Session) -> dict:
    row = db.query(TermsConfig).filter(TermsConfig.id == 1).first()
    if row is None:
        out = default_terms()
        out["is_custom"] = False
        out["updated_at"] = None
        return out
    lines = [x.strip() for x in (row.body or "").splitlines() if x.strip()]
    return {
        "title": row.title or DEFAULTS["title"],
        "subtitle": row.subtitle if row.subtitle is not None else DEFAULTS["subtitle"],
        "highlight": row.highlight or DEFAULTS["highlight"],
        "lines": lines or list(DEFAULTS["lines"]),
        "email": row.email or DEFAULTS["email"],
        "is_custom": True,
        "updated_at": (row.updated_at.astimezone(timezone.utc).isoformat() if row.updated_at else None),
    }


def update_terms(db: Session, title: str, subtitle: str, highlight: str,
                 lines: list[str], email: str) -> dict:
    title = (title or "").strip()
    subtitle = (subtitle or "").strip()
    highlight = (highlight or "").strip()
    email = (email or "").strip()
    if not title:
        _fail("请填写标题")
    if len(title) > 80:
        _fail("标题最多 80 个字符")
    if len(subtitle) > 160:
        _fail("副标题最多 160 个字符")
    if not highlight:
        _fail("请填写首行强调文案")
    if len(highlight) > 160:
        _fail("首行强调文案最多 160 个字符")
    if not isinstance(lines, list):
        _fail("条款正文格式无效")
    cleaned = [str(x or "").strip() for x in lines]
    cleaned = [x for x in cleaned if x]
    if not cleaned:
        _fail("请至少填写一条条款正文")
    if len(cleaned) > MAX_LINES:
        _fail(f"条款正文最多 {MAX_LINES} 行")
    for line in cleaned:
        if len(line) > MAX_LINE_LEN:
            _fail(f"单行条款最多 {MAX_LINE_LEN} 个字符")
    if not email:
        _fail("请填写联系邮箱")
    if len(email) > 120 or not _EMAIL_RE.match(email):
        _fail("联系邮箱格式无效")
    row = db.query(TermsConfig).filter(TermsConfig.id == 1).first()
    if row is None:
        row = TermsConfig(id=1)
        db.add(row)
    row.title = title
    row.subtitle = subtitle
    row.highlight = highlight
    row.body = "\n".join(cleaned)
    row.email = email
    row.updated_at = utcnow()
    db.commit()
    db.refresh(row)
    return get_terms(db)
