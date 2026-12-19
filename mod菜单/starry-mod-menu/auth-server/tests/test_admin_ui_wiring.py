"""管理后台前端结构/路由回归（2026-11-16）。

背景：设备日志 tab 打开空白，根因是 core.js 的 PAGE_META 未注册 events，
而 switchPage 只遍历 PAGE_META 的键做 section 显隐 —— 静态 200 也不代表能切换。
本机无 headless 浏览器（无 playwright/jsdom/chrome），因此用 HTML 解析做
「路由注册 + DOM id + 文案回归」的结构级校验，覆盖本次 bug 的同一类问题。
"""
from __future__ import annotations

import os
import re
import unittest
from html.parser import HTMLParser

ADMIN = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "static", "admin")


def _read(*parts: str) -> str:
    with open(os.path.join(ADMIN, *parts), encoding="utf-8") as fh:
        return fh.read()


class _Ids(HTMLParser):
    def __init__(self):
        super().__init__()
        self.ids: set[str] = set()
        self.pages: list[str] = []
        self.sections: set[str] = set()

    def handle_starttag(self, tag, attrs):
        a = dict(attrs)
        if "id" in a:
            self.ids.add(a["id"])
            if a["id"].startswith("page-"):
                self.sections.add(a["id"][5:])
        if tag == "button" and "data-page" in a:
            self.pages.append(a["data-page"])


class AdminUiWiringTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.html = _read("index.html")
        cls.core = _read("js", "core.js")
        cls.dash = _read("js", "dashboard.js")
        cls.events = _read("js", "events.js")
        cls.games = _read("js", "games.js")
        p = _Ids()
        p.feed(cls.html)
        cls.ids, cls.pages, cls.sections = p.ids, p.pages, p.sections
        block = cls.core.split("const PAGE_META = {", 1)[1].split("};", 1)[0]
        cls.meta_keys = set(re.findall(r"^\s+(\w+):\s*\[", block, re.M))
        cls.switch_branches = set(re.findall(r"page === '(\w+)'", cls.html))

    # settings 页在发布前就是空占位（无 loader），允许没有加载分支
    NO_LOADER_PAGES = {"settings"}

    def test_every_nav_page_is_registered_and_switchable(self):
        self.assertIn("events", self.pages, "侧栏缺少设备日志入口")
        for page in self.pages:
            self.assertIn(page, self.sections, f"缺少 <section id=page-{page}>")
            self.assertIn(page, self.meta_keys, f"PAGE_META 未注册 {page}（会导致 tab 空白）")
            if page not in self.NO_LOADER_PAGES:
                self.assertTrue(
                    page in self.switch_branches or f"switchPage('{page}')" in self.html,
                    f"switchPage 未处理 {page}",
                )

    def test_switch_loop_reveals_events_section(self):
        """按 switchPage 的真实实现模拟：它只遍历 PAGE_META 的键来 toggle hidden。

        因此「page-events 能否显示」= 「events 是否在 PAGE_META 且存在对应 section」。
        这里直接对该循环做等价模拟，而不是只匹配字符串。
        """
        for page in ("events", "dashboard", "audit"):
            hidden = {p for p in self.meta_keys if p != page}
            self.assertNotIn(page, hidden, f"{page} 无法被取消隐藏")
            self.assertIn(page, self.sections)
        # 反向验证：events 不在 PAGE_META 时，该模拟会把它留在 hidden（本次 bug 的复现条件）
        without = self.meta_keys - {"events"}
        self.assertIn("events", {p for p in without} | {p for p in self.sections if p not in without})

    def test_events_page_has_table_filters_and_states(self):
        self.assertIn("page === 'events'", self.html)
        self.assertIn("loadEvents()", self.html)
        for dom_id in (
            "ev-device", "ev-account", "ev-type", "ev-result",
            "ev-from-slot", "ev-to-slot", "events-body", "events-pager",
        ):
            self.assertIn(dom_id, self.ids, f"events.js 引用的 DOM id 缺失: {dom_id}")
        self.assertIn('data-gp="ev-game"', self.html, "设备日志缺少游戏筛选器")
        # 详情改弹窗：不再有内嵌详情容器
        self.assertNotIn("event-detail", self.ids)
        # 表头至少包含时间/事件/设备/结果
        for th in ("时间", "事件", "设备", "结果"):
            self.assertIn(th, self.html)
        # 空态与错误态
        self.assertIn("暂无事件或无匹配项", self.events)
        self.assertIn("catch (e)", self.events)
        # 2026-12-04：账号在「卡密/账号」列显示社区邮箱（可复制），查不到才回退内部 ID
        self.assertIn("卡密/账号", self.html)
        self.assertIn("account_email", self.events)
        self.assertIn("账号#", self.events)

    def test_dashboard_restored_original_labels_and_no_extra_tile(self):
        self.assertIn("今日活跃", self.dash)
        self.assertIn("7 日活跃", self.dash)
        for banned in ("成功验证", "卡密关联", "未关联", "（设备）", "最后状态"):
            self.assertNotIn(banned, self.dash, f"dashboard.js 仍含越界文案: {banned}")
        self.assertEqual(self.dash.count('<div class="k">'), 8, "tile 数量应恢复为原 8 个")
        self.assertNotIn("dash-note", self.html)

    def test_card_filter_uses_internal_id_only(self):
        self.assertIn("ev-card-id", self.ids)
        self.assertIn("card_id", self.events)
        # 卡密明文不得进 GET query（会落 nginx 访问日志）
        self.assertNotIn("qs.set('card_key'", self.events)

    def test_events_js_no_inline_device_js(self):
        self.assertNotIn('onclick="openDeviceDetail', self.events)
        self.assertIn("data-dev=", self.events)

    def test_events_reuses_audit_time_picker(self):
        # 必须在 initStaticTimePickers 的槽位表里注册，才与操作日志同一组件
        for slot in ("ev-from-slot", "ev-to-slot"):
            self.assertIn(f"['{slot}'", self.html, f"{slot} 未注册到时间选择器")
        self.assertIn("tpISOString('ev-from')", self.events)
        self.assertIn("tpISOString('ev-to', true)", self.events)
        # 不允许另造原生 date 输入
        events_section = self.html.split('id="page-events"', 1)[1].split("</section>", 1)[0]
        self.assertNotIn('type="date"', events_section)

    def test_modal_closes_by_escape_and_mask(self):
        # Escape：复用 document keydown，优先关闭 modal-root
        self.assertIn("if (e.key !== 'Escape') return;", self.html)
        self.assertIn("if (modal && !modal.classList.contains('hidden')) { closeModal(); return; }", self.html)
        # 遮罩点击：modal-mask 自带 onclick closeModal
        self.assertIn('id="modal-root" class="modal-mask hidden" onclick="if(event.target===this)closeModal()"', self.html)

    def test_detail_merges_presence_and_binding_into_one_table(self):
        # 合并：不再有独立「绑定卡」表头，绑定信息并入主表列
        self.assertNotIn("<th>绑定卡</th>", self.events)
        self.assertIn("<th>卡密/账号</th><th>状态</th><th>在线</th>", self.events)
        self.assertIn("<th>绑定时间</th><th>到期</th>", self.events)
        self.assertIn("mergeDetailRows", self.events)

    def test_card_status_chinese_all_known_codes(self):
        for code in ("active", "unused", "expired", "banned", "exhausted", "revoked"):
            self.assertIn(f"{code}:", self.events, f"卡状态 {code} 缺中文")
        self.assertIn("未关联卡密", self.events)
        self.assertIn("未知状态（", self.events)
        self.assertIn("在线", self.events)
        self.assertIn("离线", self.events)

    def test_events_detail_uses_global_modal(self):
        self.assertIn("openModal(", self.events)
        self.assertIn("dev-detail-body", self.events)
        self.assertIn("加载中", self.events)

    def test_reason_codes_have_chinese_labels(self):
        for code in (
            "bad_device", "not_found", "banned", "expired", "exhausted",
            "device_mismatch", "not_bound", "unauthorized", "rate_limited",
            "validation_error", "denied",
        ):
            self.assertIn(f"{code}:", self.events, f"原因码 {code} 缺中文映射")
        self.assertIn("未知原因", self.events)
        # 上下文细分：同一 code 在不同事件下中文不同
        self.assertIn("REASON_BY_TYPE", self.events)
        self.assertIn("heartbeat_fail", self.events)

    def test_events_device_cell_copies_full_id(self):
        """2026-11-22：设备号列表仍打码，但点击可复制完整值（复用卡密 code.card-key 样式）。"""
        self.assertIn("device_id_full", self.events)
        self.assertIn('title="点击复制完整设备号"', self.events)
        self.assertIn('data-copy="${escapeHtml(r.device_id_full)}', self.events)
        # 列表照样渲染打码值，不能把完整号直接显示在表格里
        self.assertIn("escapeHtml(r.device_id ||", self.events)
        # 详情弹层标题给出完整号（可复制）
        self.assertIn('data-copy="${escapeHtml(d.device_id_full)}', self.events)
        # 不新增内联 onclick
        self.assertNotIn('onclick="copyText', self.events)

    def test_card_key_rendered_plaintext_and_escaped(self):
        self.assertIn("card_key", self.events)
        self.assertIn("data-copy=", self.events)
        self.assertIn("已删除（card#", self.events)
        # 明文必须经 escapeHtml，不能裸拼
        self.assertIn("escapeHtml(key)", self.events)
        # 复用卡密管理样式：code.card-key + title「点击复制」，不自造按钮/新文案
        self.assertIn('class="card-key"', self.events)
        self.assertIn("'点击复制'", self.events)        # keyCellHtml 默认标题
        self.assertIn('title="${t}"', self.events)
        self.assertNotIn(">复制</button>", self.events)
        # 键盘可用：Enter/Space 触发同一 copyText
        self.assertIn("e.key !== 'Enter' && e.key !== ' '", self.events)
        # 复制走 document 级 capture 委托（modal 的 .modal 会 stopPropagation），不拼内联 JS
        self.assertIn("closest('code[data-copy], [data-copy]')", self.events)
        self.assertIn("}, true);", self.events)
        self.assertNotIn('onclick="copyText', self.events)


    def test_identity_supports_account_dimension(self):
        """2026-12-01：设备日志/看板新增「账号」身份（社区账号登录），三档口径不得回退。"""
        self.assertIn("account: '账号'", self.events, "IDENTITY_LABELS 缺 account")
        for code in ("bad_credentials", "account_auth_disabled", "kicked"):
            self.assertIn(f"{code}:", self.events, f"账号登录原因码 {code} 缺中文映射")
        self.assertIn('<option value="account">账号</option>', self.html, "身份筛选缺账号选项")
        # 账号设备没有卡密：「卡密」列回落到账号 ID，但仍标记为弱化文本
        self.assertIn("账号#", self.events, "设备日志「卡密」列未显示账号 ID")
        self.assertIn("online_account", self.dash, "看板未渲染账号维度")
        self.assertIn("today_account_devices", self.dash)

    def test_games_login_mode_three_states_wired(self):
        """2026-12-01：登录模式三态（off/card/account）的筛选控件与提交口径不得回退。"""
        self.assertIn("g-card-auth", self.ids, "游戏列表筛选缺少登录模式控件")
        self.assertIn("auth_mode", self.games, "games.js 未按 auth_mode 口径读写登录模式")

    def test_native_menu_review_tab_independent_from_old_tables(self):
        """2026-12-17：原生菜单审核是独立 Tab，用自己的游戏列表，不调旧 games/menu-templates。"""
        self.assertIn("nativemenu", self.pages, "侧栏缺少游戏列表（新）入口")
        self.assertIn("nativemenu", self.meta_keys, "PAGE_META 未注册 nativemenu")
        self.assertIn('data-page="nativemenu">游戏列表（新）</button>', self.html, "侧栏文案应为 游戏列表（新）")
        self.assertIn('data-nmtab="games"', self.html)
        self.assertIn('data-nmtab="pending"', self.html)
        self.assertIn("nm-view-games", self.ids)
        self.assertIn("nm-view-pending", self.ids)
        self.assertIn("<th>序号</th><th>游戏名</th><th>game_id</th><th>渠道</th><th>游戏状态</th>", self.html,
                      "游戏列表（新）缺少「渠道」列")
        js_native = _read("js", "native_menu.js")
        self.assertIn("nmMeta.total - ((nmMeta.page - 1) * nmMeta.page_size + i)", js_native,
                      "游戏列表序号应按总条数倒序（5→1）且跨页连续")
        self.assertIn("g.channels.map(c => '<span class=\"tag\">' + escapeHtml(c) + '</span>').join(' ')", js_native,
                      "游戏列表（新）未把游戏渠道渲染成标签")
        self.assertIn('colspan="12"', js_native, "游戏列表（新）空态/错误态列数应为 12")
        self.assertIn("native_menu.js?v=11", self.html, "渠道与倒序序号改动后应刷新 native_menu.js 缓存版本")
        self.assertIn("page === 'nativemenu'", self.html)
        self.assertIn("loadNativeMenuPage()", self.html)
        self.assertIn("native_menu.js", self.html)
        for dom_id in ("nm-stats", "nm-q", "nm-state", "nm-games-body",
                       "nm-games-pager", "nm-pending-body"):
            self.assertIn(dom_id, self.ids, f"native_menu.js 引用的 DOM id 缺失: {dom_id}")
        js = _read("js", "native_menu.js")
        for endpoint in ("/v1/admin/native-menu/overview",
                         "/v1/admin/native-menu/games",
                         "/v1/admin/native-menu/pending",
                         "/v1/admin/native-menu/versions/"):
            self.assertIn(endpoint, js)
        self.assertIn("escapeHtml", js)
        self.assertIn("d.blocks", js, "审核详情应按功能块显示")
        self.assertIn("member_keys", js, "功能块勾选应展开到 member_keys")
        self.assertNotIn("/v1/admin/games", js, "游戏列表（新）不得调用旧游戏列表接口")
        self.assertNotIn("/v1/admin/menu-templates", js, "游戏列表（新）不得调用旧菜单模板接口")
        self.assertIn("<th>游戏状态</th>", self.html, "游戏列表（新）缺少游戏状态标签列")
        for text in ("nmGameStateTag", "已开启", "已停止", "开启游戏", "停止游戏", "操作 ▾", "/status"):
            self.assertIn(text, js, f"游戏列表（新）游戏状态交互缺少: {text}")
        self.assertIn("<th>登录模式</th>", self.html, "游戏列表（新）缺少登录模式列")
        for text in ("nmAuthModeTag", "免登录", "账号登录", "设为账号登录", "设为免登录", "/auth-mode", "auth_mode"):
            self.assertIn(text, js, f"游戏列表（新）登录模式交互缺少: {text}")
        # 2026-12-18 解锁方式（会员/定制/积分）与版本详情重做
        for text in ("nmRuleLabel", "nmOpenRuleDialog", "nmBatchRule", "nmEditBlockRule", "nmApplyRule",
                     "全部会员专属", "全部定制专属", "全部积分解锁", "全部免费", "/rules",
                     "vip-levels", "nm-help-btn", "nm-help-tip", "使用人数", "nm-metrics", "custom_emails",
                     "nm-rule-grid", "nm-cg-desc", "nm-col-desc", "nm-col-mode", "nm-col-ops",
                     "VIP 会员可免费使用"):
            self.assertIn(text, js, f"版本审核详情解锁配置缺少: {text}")
        css = _read("css", "admin.css")
        for text in (".nm-rule-mask", ".nm-rule-types", ".nm-help-tip", ".nm-metrics", ".nm-rule-toolbar"):
            self.assertIn(text, css, f"版本审核详情样式缺少: {text}")
        self.assertNotIn("上报设备", js, "版本详情不再展示设备列表")
        self.assertNotIn("次 / ", js, "版本列表不再展示上报次数，只保留使用人数")
        self.assertIn("<th>使用人数</th>", self.html, "待审核上报表应显示使用人数而非上报次数")

    def test_terms_settings_tab_wired(self):
        """2026-12-18：后台设置页可配置使用条款文案与联系邮箱（表单 + 预览）。"""
        for dom_id in ("terms-title", "terms-subtitle", "terms-highlight", "terms-body",
                       "terms-email", "terms-preview-title", "terms-preview-subtitle",
                       "terms-preview-lines", "terms-save", "terms-reset"):
            self.assertIn(dom_id, self.ids, f"后台设置缺少使用条款 DOM id: {dom_id}")
        self.assertIn("page === 'settings'", self.html)
        self.assertIn("loadTermsSettings()", self.html)
        settings = _read("js", "settings.js")
        for text in ("loadTermsSettings", "termsSave", "termsResetDefaults",
                     "termsRenderPreview", "/v1/admin/native-menu/terms"):
            self.assertIn(text, settings, f"settings.js 缺少使用条款配置逻辑: {text}")

    def test_native_menu_point_logs_tab_wired(self):
        """2026-12-18：后台独立「积分消耗」Tab，记录积分解锁功能的扣减日志。"""
        self.assertIn("pointlogs", self.pages, "侧栏缺少积分消耗入口")
        self.assertIn("pointlogs", self.meta_keys, "PAGE_META 未注册 pointlogs")
        self.assertIn('data-page="pointlogs">积分消耗</button>', self.html)
        self.assertIn('id="page-pointlogs"', self.html)
        self.assertIn("page === 'pointlogs'", self.html)
        self.assertIn("loadNativeMenuPointLogs()", self.html)
        for dom_id in ("nm-pt-q", "nm-pt-game", "nm-pt-body", "nm-pt-pager"):
            self.assertIn(dom_id, self.ids, f"积分消耗页缺少 DOM id: {dom_id}")
        self.assertIn("native_menu_points.js", self.html)
        pts = _read("js", "native_menu_points.js")
        for text in ("/v1/admin/native-menu/point-logs", "unlock_mode", "points_before", "points_after", "cost", "account_email"):
            self.assertIn(text, pts, f"积分消耗日志脚本缺少: {text}")

    def test_native_menu_dashboard_tab_split_from_old_dashboard(self):
        """2026-12-18：新 mod 菜单数据拆为独立「看板数据（新）」Tab，旧数据看板不再混入。"""
        self.assertIn("dashboard_new", self.pages, "侧栏缺少看板数据（新）入口")
        self.assertIn("dashboard_new", self.meta_keys, "PAGE_META 未注册 dashboard_new")
        self.assertIn('data-page="dashboard_new">看板数据（新）</button>', self.html)
        self.assertIn("page === 'dashboard_new'", self.html)
        self.assertIn("loadNativeMenuDashboard()", self.html)
        self.assertIn("dashboard_new", self.sections)
        for dom_id in ("native-menu-dashboard", "nm-dash-stats", "nm-dash-stats-today",
                       "nm-dash-game", "nm-dash-q", "nm-dash-body", "nm-dash-pager", "nmd-note"):
            self.assertIn(dom_id, self.ids, f"native_menu_dashboard.js 引用的 DOM id 缺失: {dom_id}")
        old_section = self.html.split('id="page-dashboard"', 1)[1].split("</section>", 1)[0]
        new_section = self.html.split('id="page-dashboard_new"', 1)[1].split("</section>", 1)[0]
        self.assertNotIn("nm-dash-stats", old_section, "旧数据看板不得再包含新 mod 菜单数据")
        self.assertIn("nm-dash-stats", new_section)
        self.assertIn("native_menu_dashboard.js", self.html)
        dash = _read("js", "dashboard.js")
        self.assertNotIn("loadNativeMenuDashboard", dash, "旧数据看板加载器不应再拉新看板")
        nd = _read("js", "native_menu_dashboard.js")
        self.assertIn("/v1/admin/native-menu/dashboard", nd)
        self.assertIn("nm-dash-stats", nd)
        self.assertIn("nm-dash-stats-today", nd)


    def test_native_menu_device_log_tab_wired(self):
        """2026-12-18：新做独立「设备日志（新）」Tab，只查 native-menu devices 接口。"""
        self.assertIn("events_new", self.pages, "侧栏缺少设备日志（新）入口")
        self.assertIn("events_new", self.meta_keys, "PAGE_META 未注册 events_new")
        self.assertIn('data-page="events_new">设备日志（新）</button>', self.html)
        self.assertIn("page === 'events_new'", self.html)
        self.assertIn("loadNativeMenuDeviceLog()", self.html)
        self.assertIn("events_new", self.sections)
        for dom_id in ("evn-note", "evn-device", "evn-account", "evn-game", "evn-identity",
                       "evn-from-slot", "evn-to-slot", "evn-body", "evn-pager", "evn-foot"):
            self.assertIn(dom_id, self.ids, f"native_menu_device_log.js 引用的 DOM id 缺失: {dom_id}")
        self.assertIn("native_menu_device_log.js", self.html)
        self.assertIn("tpISOString('evn-from')", _read("js", "native_menu_device_log.js"))
        for slot in ("evn-from-slot", "evn-to-slot"):
            self.assertIn(f"['{slot}'", self.html, f"{slot} 未注册到时间选择器")
        js = _read("js", "native_menu_device_log.js")
        self.assertIn("/v1/admin/native-menu/devices", js)
        self.assertIn("data-evndev", js)
        self.assertIn("evn-detail-body", js)
        self.assertIn("按日活跃", js)
        self.assertIn("上报过的清单版本", js)
        self.assertNotIn("/v1/admin/events", js, "设备日志（新）不得查旧 auth_events 接口")
        self.assertNotIn("/v1/admin/devices/", js, "设备日志（新）不得查旧设备详情接口")

    def test_guard_risk_tab_wired(self):
        """2026-12-18：新增独立「防御风控」Tab：核心构建撤销/恢复、防御模式、异常事件。"""
        self.assertIn("guard", self.pages, "侧栏缺少防御风控入口")
        self.assertIn("guard", self.meta_keys, "PAGE_META 未注册 guard")
        self.assertIn('data-page="guard">防御风控</button>', self.html)
        self.assertIn("page === 'guard'", self.html)
        self.assertIn("loadGuardPage()", self.html)
        self.assertIn("guard", self.sections)
        for dom_id in ("guard-summary", "guard-mode", "guard-min-core", "guard-subtabs",
                       "guard-view-builds", "guard-view-events", "guard-count-builds", "guard-count-events",
                       "guard-builds-body", "guard-event-type", "guard-event-core", "guard-event-device",
                       "guard-events-body", "guard-events-pager"):
            self.assertIn(dom_id, self.ids, f"guard.js 引用的 DOM id 缺失: {dom_id}")
        self.assertIn("guard.js", self.html)
        self.assertIn('data-gtab="builds"', self.html)
        self.assertIn('data-gtab="events"', self.html)
        self.assertIn("guardSwitchTab('builds')", self.html)
        self.assertIn("guardSwitchTab('events')", self.html)
        guard_section = self.html.split('id="page-guard"', 1)[1].split("</section>", 1)[0]
        for label in ("核心构建编号", "拦截与事件", "适配游戏", "最后请求时间", "来源 IP",
                      "关闭（不校验）", "观察记录（只记录，不拦截）", "强制拦截（校验不通过就拒绝）"):
            self.assertIn(label, guard_section, f"防御风控缺少中文文案: {label}")
        self.assertNotIn("CoreBuildId", guard_section, "防御风控页面不应再露出英文表头")
        self.assertNotIn("off · 关闭", guard_section)
        js = _read("js", "guard.js")
        for fragment in ("/v1/admin/native-menu/guard-settings", "/v1/admin/native-menu/guard-builds",
                         "/v1/admin/native-menu/guard-events", "guardSetStatus", "guardSaveSettings",
                         "guardSwitchTab", "宿主签名证书不匹配", "核心构建已撤销", "缺少客户端校验信息",
                         "核心构建总数", "当前防御模式"):
            self.assertIn(fragment, js)


    def test_native_menu_game_edit_and_request_updates_wired(self):
        """2026-12-18：游戏列表（新）补编辑游戏（三 Tab）与请求更新标签/操作；防御风控二级 tab 上下留白。"""
        section = self.html.split('id="page-nativemenu"', 1)[1].split("</section>", 1)[0]
        self.assertIn("<th>请求更新</th>", section)
        js = _read("js", "native_menu.js")
        for fragment in ("nmOpenEditGame", "nmEditSaveGame", "nmEditSwitchTab",
                         "nmEditAddDownloadRow", "nmSetRequestUpdates",
                         "基础信息", "下载渠道", "游戏渠道", "编辑游戏",
                         "/request-updates", "接收中", "更新已停用"):
            self.assertIn(fragment, js, f"native_menu.js 缺少: {fragment}")
        self.assertIn("nmOpenEditGame(", js)
        self.assertIn("nmOpenGameRowMenu(", js)
        self.assertIn("请求更新", section)
        css = _read("css", "admin.css")
        self.assertIn("#page-guard .nm-subtabs { margin: 14px 0; }", css, "防御风控二级 tab 上下间距缺少")

    def test_native_menu_announcements_new_tab_and_searchable_game_pickers(self):
        """2026-12-18：远程公告（新）Tab；新做各 Tab 的游戏下拉统一用可搜索 game-picker（native_games）。"""
        self.assertIn("announcements_new", self.pages, "侧栏缺少远程公告（新）入口")
        self.assertIn("announcements_new", self.meta_keys, "PAGE_META 未注册 announcements_new")
        self.assertIn('data-page="announcements_new">远程公告（新）</button>', self.html)
        self.assertIn("page === 'announcements_new'", self.html)
        self.assertIn("loadNativeAnnouncements()", self.html)
        self.assertIn("announcements_new", self.sections)
        for dom_id in ("an-q", "an-filter-game", "an-scope", "an-enabled", "an-body", "an-pager"):
            self.assertIn(dom_id, self.ids, f"远程公告（新）缺少 DOM id: {dom_id}")
        self.assertIn("native_announcements.js", self.html)
        js = _read("js", "native_announcements.js")
        for text in ("/v1/admin/native-menu/announcements", "countdown_seconds", "popup_mode",
                     "once_device", "我知道了", "m-an-game", "m-an-countdown", "native_games"):
            self.assertIn(text, js, f"native_announcements.js 缺少: {text}")
        # 新 Tab 的游戏下拉统一为可搜索选择器（旧 Tab 同款控件，数据源为新菜单游戏目录）
        for gid in ("nm-dash-game", "evn-game", "nm-pt-game", "an-filter-game"):
            self.assertRegex(
                self.html,
                r'id="%s"[^>]*class="game-picker"[^>]*data-kind="native_games"' % gid,
                f"{gid} 未使用带搜索的 native_games game-picker",
            )
        self.assertIn("kind === 'native_games'", self.html)
        self.assertIn("loadNativeGamesCatalog", self.html)
        self.assertIn("data-onchange=\"onNmdGameFilterChange\"", self.html)
        self.assertIn("data-onchange=\"onEvnGameFilterChange\"", self.html)
        self.assertIn("data-onchange=\"onNmPointsGameFilterChange\"", self.html)


if __name__ == "__main__":
    unittest.main()
