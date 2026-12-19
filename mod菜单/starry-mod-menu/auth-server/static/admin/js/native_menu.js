/* 管理后台 - 游戏列表（新）：原生菜单审核（独立 Tab，不与旧「菜单模板」「游戏列表」混用）。
   数据源：/v1/admin/native-menu/*；客户端上报走 /v1/native-menu/*。 */
const NM_STATUS_LABEL = { pending: '待审核', approved: '已发布', rejected: '已拒绝', retired: '已停用' };
let nmPage = 1, nmPageSize = 20, nmMeta = { total: 0, page: 1, page_size: 20 };
let nmGames = [];
let nmDetail = null;
let nmTab = 'games';
let nmGameRowMenuEl = null;
let nmVipLevels = [];

function nmEnc(value) {
  return encodeURIComponent(String(value == null ? '' : value)).replace(/'/g, '%27');
}

function nmStatusTag(status) {
  const cls = { pending: 'warn', approved: 'ok', rejected: 'bad', retired: 'muted' }[status] || '';
  return '<span class="tag ' + cls + '">' + escapeHtml(NM_STATUS_LABEL[status] || status || '') + '</span>';
}

function nmShortFp(fp) {
  const s = String(fp || '');
  return s ? (s.slice(0, 12) + '…') : '—';
}

function nmGameStateTag(g) {
  return g.enabled === false
    ? '<span class="tag bad">已停止</span>'
    : '<span class="tag ok">已开启</span>';
}

function nmAuthModeTag(g) {
  return (g && g.auth_mode === 'account')
    ? '<span class="tag warn">账号登录</span>'
    : '<span class="tag muted">免登录</span>';
}

function nmRequestUpdatesTag(g) {
  return (g && g.request_updates_enabled === false)
    ? '<span class="tag bad">更新已停用</span>'
    : '<span class="tag ok">接收中</span>';
}

function nmCloseGameRowMenu() {
  if (nmGameRowMenuEl) { nmGameRowMenuEl.remove(); nmGameRowMenuEl = null; }
}

function nmOpenGameRowMenu(ev, gameId) {
  ev.stopPropagation(); ev.preventDefault();
  if (nmGameRowMenuEl && nmGameRowMenuEl.dataset.forId === String(gameId)) { nmCloseGameRowMenu(); return; }
  nmCloseGameRowMenu();
  const g = nmGames.find(x => x.game_id === gameId);
  if (!g) { toast('游戏数据不存在'); return; }
  const enabled = g.enabled !== false;
  const accountMode = g.auth_mode === 'account';
  const reqOff = g.request_updates_enabled === false;
  const menu = document.createElement('div');
  menu.className = 'card-row-menu';
  menu.dataset.forId = String(gameId);
  menu.innerHTML = `
    <div class="crm-item" data-act="edit">编辑游戏</div>
    <div class="crm-item" data-act="versions">查看版本</div>
    ${g.has_pending ? '<div class="crm-item" data-act="pull">拉取最新上报</div>' : ''}
    <div class="crm-item" data-act="auth">${accountMode ? '设为免登录' : '设为账号登录'}</div>
    <div class="crm-item" data-act="request">${reqOff ? '启用更新' : '停用更新'}</div>
    <div class="crm-item" data-act="status">${enabled ? '停止游戏' : '开启游戏'}</div>`;
  menu.addEventListener('click', e => e.stopPropagation());
  menu.addEventListener('click', e => {
    const item = e.target.closest('.crm-item');
    if (!item) return;
    const act = item.dataset.act;
    nmCloseGameRowMenu();
    if (act === 'edit') nmOpenEditGame(gameId);
    else if (act === 'versions') nmOpenGame(gameId);
    else if (act === 'pull') nmPullLatest(gameId);
    else if (act === 'auth') nmSetAuthMode(g, accountMode ? 'off' : 'account');
    else if (act === 'request') nmSetRequestUpdates(g, reqOff);
    else if (act === 'status') nmSetGameEnabled(g, !enabled);
  });
  document.body.appendChild(menu);
  nmGameRowMenuEl = menu;
  const r = ev.currentTarget.getBoundingClientRect();
  menu.style.left = Math.max(8, Math.min(r.left, window.innerWidth - 160)) + 'px';
  menu.style.top = Math.min(r.bottom + 4, window.innerHeight - 260) + 'px';
}

async function nmSetGameEnabled(game, enabled) {
  const ok = await confirmDialog({
    title: (enabled ? '开启游戏' : '停止游戏') + ' · ' + (game.name || game.game_id),
    message: enabled
      ? '开启后，该游戏恢复按各版本已放行的功能列表。确认开启？'
      : '停止后，该游戏全部版本、全部功能都将不可用，客户端统一显示「禁止使用」。\n确认停止？',
    okText: enabled ? '开启游戏' : '停止游戏',
    danger: !enabled
  });
  if (!ok) return;
  try {
    const resp = await api('/v1/admin/native-menu/games/' + encodeURIComponent(game.game_id) + '/status', {
      method: 'POST', body: JSON.stringify({ enabled: enabled })
    });
    toast(resp.message || (enabled ? '已开启游戏' : '已停止游戏'));
    await nmLoadGames();
  } catch (e) { toast(e.message); }
}

async function nmSetAuthMode(game, mode) {
  const toAccount = mode === 'account';
  const ok = await confirmDialog({
    title: (toAccount ? '设为账号登录' : '设为免登录') + ' · ' + (game.name || game.game_id),
    message: toAccount
      ? '账号登录：未登录账号时，该游戏所有功能一律禁止使用，客户端功能按钮显示「登录解锁」，点击直接打开登录。\n确认切换？'
      : '免登录：不再强制登录账号，功能按各版本原放行结果使用；仍可在「我的账号」自愿登录社区账号，已有登录会话保留。\n确认切换？',
    okText: toAccount ? '设为账号登录' : '设为免登录',
    danger: false
  });
  if (!ok) return;
  try {
    const resp = await api('/v1/admin/native-menu/games/' + encodeURIComponent(game.game_id) + '/auth-mode', {
      method: 'POST', body: JSON.stringify({ auth_mode: mode })
    });
    toast(resp.message || (toAccount ? '已设为账号登录' : '已设为免登录'));
    await nmLoadGames();
  } catch (e) { toast(e.message); }
}

function nmSwitchTab(tab) {
  nmTab = tab === 'pending' ? 'pending' : 'games';
  document.querySelectorAll('#nm-subtabs .nm-subtab').forEach(function(btn) {
    const on = btn.getAttribute('data-nmtab') === nmTab;
    btn.classList.toggle('active', on);
    btn.setAttribute('aria-selected', on ? 'true' : 'false');
  });
  const gv = document.getElementById('nm-view-games');
  const pv = document.getElementById('nm-view-pending');
  if (gv) gv.classList.toggle('hidden', nmTab !== 'games');
  if (pv) pv.classList.toggle('hidden', nmTab !== 'pending');
  if (nmTab === 'pending') nmLoadPending(); else nmLoadGames();
}

async function loadNativeMenuPage() {
  await Promise.all([nmLoadOverview(), nmLoadGames(), nmLoadPending()]);
}

async function nmReload() {
  nmPage = 1;
  await loadNativeMenuPage();
  toast('已刷新');
}

async function nmLoadOverview() {
  const box = document.getElementById('nm-stats');
  if (!box) return;
  try {
    const d = (await api('/v1/admin/native-menu/overview')).data || {};
    box.innerHTML = `
      <div class="stat"><div class="k">新菜单游戏数</div><div class="v">${d.games || 0}</div>
        <div class="s">已上线 ${d.games_published || 0} · 待审首报 ${d.games_pending_first || 0}</div></div>
      <div class="stat"><div class="k">待审核版本</div><div class="v">${d.pending_versions || 0}</div>
        <div class="s">未审核不放行任何功能</div></div>
      <div class="stat"><div class="k">已发布版本</div><div class="v">${d.approved_versions || 0}</div>
        <div class="s">可并行存在多个已批准清单</div></div>
      <div class="stat"><div class="k">已停用 / 已拒绝</div><div class="v">${d.retired_versions || 0} / ${d.rejected_versions || 0}</div>
        <div class="s">最近上报 ${escapeHtml(fmtLocal(d.last_reported_at))}</div></div>`;
    const cg = document.getElementById('nm-count-games');
    if (cg) cg.textContent = String(d.games_published || 0);
    const cp = document.getElementById('nm-count-pending');
    if (cp) {
      cp.textContent = String(d.pending_versions || 0);
      cp.classList.toggle('is-hot', (d.pending_versions || 0) > 0);
    }
  } catch (e) {
    box.innerHTML = '<div class="muted">' + escapeHtml(e.message || '加载失败') + '</div>';
  }
}

async function nmLoadGames() {
  const body = document.getElementById('nm-games-body');
  if (!body) return;
  nmCloseGameRowMenu();
  try {
    const qs = new URLSearchParams();
    const q = (document.getElementById('nm-q') || {}).value || '';
    const state = (document.getElementById('nm-state') || {}).value || 'published';
    if (q.trim()) qs.set('q', q.trim());
    qs.set('state', state);
    qs.set('page', String(nmPage));
    qs.set('page_size', String(nmPageSize));
    const resp = await api('/v1/admin/native-menu/games?' + qs.toString());
    nmGames = resp.data || [];
    nmMeta = resp.meta || { total: nmGames.length, page: nmPage, page_size: nmPageSize };
    nmPage = nmMeta.page || nmPage;
    body.innerHTML = nmGames.map((g, i) => `
      <tr>
        <td class="muted">${nmMeta.total - ((nmMeta.page - 1) * nmMeta.page_size + i)}</td>
        <td><strong>${escapeHtml(g.name || g.game_id)}</strong></td>
        <td><code>${escapeHtml(g.game_id)}</code></td>
        <td>${(g.channels && g.channels.length)
          ? g.channels.map(c => '<span class="tag">' + escapeHtml(c) + '</span>').join(' ')
          : '<span class="muted">—</span>'}</td>
        <td>${nmGameStateTag(g)}</td>
        <td>${nmAuthModeTag(g)}</td>
        <td>${nmRequestUpdatesTag(g)}</td>
        <td>${g.approved_count ? '<span class="tag ok">' + g.approved_count + '</span>' : '<span class="muted">0</span>'}</td>
        <td>${g.pending_count ? '<span class="tag warn">' + g.pending_count + '</span>' : '<span class="muted">0</span>'}</td>
        <td>${g.retired_count || 0} / ${g.rejected_count || 0}</td>
        <td class="muted">${escapeHtml(fmtLocal(g.last_reported_at))}</td>
        <td class="row-actions">
          <button class="btn sm ghost" onclick="nmOpenEditGame(decodeURIComponent('${nmEnc(g.game_id)}'))">编辑</button>
          <button class="btn sm ghost" onclick="nmOpenGameRowMenu(event, decodeURIComponent('${nmEnc(g.game_id)}'))">操作 ▾</button>
        </td>
      </tr>`).join('') || '<tr><td colspan="12" class="empty">' + (q ? '无匹配游戏' : '暂无符合条件的游戏') + '</td></tr>';
    renderPager('nm-games-pager', nmMeta,
      'nmPage=nmPage-1;nmLoadGames()',
      'nmPage=nmPage+1;nmLoadGames()');
  } catch (e) {
    body.innerHTML = '<tr><td colspan="12" class="empty">' + escapeHtml(e.message || '加载失败') + '</td></tr>';
    toast(e.message);
  }
}

async function nmLoadPending() {
  const body = document.getElementById('nm-pending-body');
  if (!body) return;
  try {
    const resp = await api('/v1/admin/native-menu/pending?limit=100');
    const list = resp.data || [];
    body.innerHTML = list.map((p, i) => `
      <tr>
        <td class="muted">${i + 1}</td>
        <td><strong>${escapeHtml(p.game_name || p.game_id)}</strong></td>
        <td><code>${escapeHtml(p.game_id)}</code></td>
        <td>${escapeHtml(p.version_label || '未命名')}<br><span class="muted"><code>${escapeHtml(nmShortFp(p.fingerprint))}</code></span></td>
        <td>${p.feature_count || 0}</td>
        <td>${p.device_count || 0} 人</td>
        <td class="muted">${escapeHtml(fmtLocal(p.last_reported_at))}</td>
        <td class="row-actions"><button class="btn sm" onclick="nmOpenVersion(${p.id})">查看审核</button></td>
      </tr>`).join('') || '<tr><td colspan="8" class="empty">暂无待审核上报</td></tr>';
  } catch (e) {
    body.innerHTML = '<tr><td colspan="8" class="empty">' + escapeHtml(e.message || '加载失败') + '</td></tr>';
    toast(e.message);
  }
}

async function nmOpenGame(gameId) {
  try {
    const resp = await api('/v1/admin/native-menu/games/' + encodeURIComponent(gameId) + '/versions');
    const vers = resp.data || [];
    const g = nmGames.find(x => x.game_id === gameId);
    const title = (g && g.name) ? g.name : gameId;
    const rows = vers.map(v => `
      <tr>
        <td><code>#${v.id}</code></td>
        <td>${escapeHtml(v.version_label || '未命名')}</td>
        <td><code title="${escapeHtml(v.fingerprint)}">${escapeHtml(nmShortFp(v.fingerprint))}</code></td>
        <td>${v.feature_count || 0}</td>
        <td>${nmStatusTag(v.status)}</td>
        <td>${v.device_count || 0} 人</td>
        <td class="muted">${escapeHtml(fmtLocal(v.last_reported_at))}</td>
        <td class="row-actions"><button class="btn sm ghost" onclick="nmOpenVersion(${v.id})">查看详情</button></td>
      </tr>`).join('') || '<tr><td colspan="8" class="empty">该游戏还没有上报记录</td></tr>';
    openModal(`
      <h3>${escapeHtml(title)} · 原生菜单版本</h3>
      <p class="sub">game_id: <code>${escapeHtml(gameId)}</code> · 共 ${vers.length} 个清单版本 · 每个版本独立审核、独立放行</p>
      <div class="table-wrap">
        <table>
          <thead><tr><th>#</th><th>版本标签</th><th>清单指纹</th><th>功能数</th><th>状态</th><th>使用人数</th><th>最近上报</th><th>操作</th></tr></thead>
          <tbody>${rows}</tbody>
        </table>
      </div>
      <div class="modal-actions"><button class="btn ghost" onclick="closeModal()">关闭</button></div>`, 'wide');
  } catch (e) { toast(e.message); }
}

async function nmPullLatest(gameId) {
  try {
    const resp = await api('/v1/admin/native-menu/games/' + encodeURIComponent(gameId) + '/versions');
    const pending = (resp.data || []).find(v => v.status === 'pending');
    if (!pending) { toast('该游戏暂无新的待审核上报'); return; }
    await nmOpenVersion(pending.id);
  } catch (e) { toast(e.message); }
}

function nmChangeTag(key) {
  const d = (nmDetail && nmDetail.diff) || {};
  if ((d.added || []).indexOf(key) >= 0) return '<span class="tag acc">新增</span>';
  if ((d.changed || []).indexOf(key) >= 0) return '<span class="tag bad">定义变化</span>';
  if ((d.renamed || []).indexOf(key) >= 0) return '<span class="tag warn">改名</span>';
  if ((d.copy_changed || []).indexOf(key) >= 0) return '<span class="tag warn">文案变化</span>';
  return '<span class="tag muted">未变</span>';
}

function nmCollectAllowed() {
  const checked = Array.from(document.querySelectorAll('#nm-detail-wrap input.nm-allow:checked'))
    .map(el => el.getAttribute('data-key'));
  const blocks = (nmDetail && nmDetail.blocks) || [];
  const out = [];
  const seen = new Set();
  checked.forEach(function(key) {
    const block = blocks.find(function(b) { return b.key === key; });
    const memberKeys = (block && block.member_keys && block.member_keys.length) ? block.member_keys : [key];
    memberKeys.forEach(function(k) { if (!seen.has(k)) { seen.add(k); out.push(k); } });
  });
  return out;
}

function nmToggleHelp(ev) {
  if (ev) ev.stopPropagation();
  const tip = document.getElementById("nm-help-tip");
  if (tip) tip.classList.toggle("show");
}

function nmVipName(level) {
  const hit = (nmVipLevels || []).find(function(x) { return Number(x.level) === Number(level); });
  return hit ? hit.name : (level ? "VIP " + level : "");
}

function nmRuleLabel(f) {
  const type = f.unlock_type || "free";
  if (type === "vip") {
    const nm = nmVipName(f.vip_level);
    return `<span class="tag acc">会员专属</span><span class="nm-rule-sub">${escapeHtml(nm)}及以上</span>`;
  }
  if (type === "custom") {
    const n = (f.custom_accounts || []).length;
    return `<span class="tag acc">定制专属</span><span class="nm-rule-sub">${n} 个账号</span>`;
  }
  if (type === "points") {
    const mode = f.points_mode === "permanent" ? "永久" : "24 小时";
    return `<span class="tag warn">${Number(f.points_cost || 0)} 积分 · ${mode}</span>`;
  }
  return `<span class="tag muted">免费</span>`;
}

function nmCollectAllKeys() {
  const out = [];
  const seen = new Set();
  ((nmDetail && nmDetail.blocks) || []).forEach(function(b) {
    const keys = (b.member_keys && b.member_keys.length) ? b.member_keys : [b.key];
    keys.forEach(function(k) { if (!seen.has(k)) { seen.add(k); out.push(k); } });
  });
  return out;
}

async function nmLoadVipLevels(force) {
  if (!force && nmVipLevels.length) return nmVipLevels;
  try {
    const resp = await api("/v1/admin/native-menu/vip-levels");
    nmVipLevels = ((resp.data && resp.data.levels) || []).filter(function(x) { return x.enabled; });
  } catch (e) {
    nmVipLevels = [];
    toast(e.message || "会员等级读取失败");
  }
  return nmVipLevels;
}

function nmOpenRuleDialog(opts) {
  return new Promise(function(resolve) {
    const init = opts.initial || {};
    const type = init.unlock_type || "free";
    const wrap = document.createElement("div");
    wrap.className = "nm-rule-mask";
    const vipOptions = (nmVipLevels || []).map(function(x) {
      return `<option value="${Number(x.level)}" ${Number(init.vip_level) === Number(x.level) ? "selected" : ""}>${escapeHtml(x.name)}（Lv${Number(x.level)}）</option>`;
    }).join("");
    const points = Number(init.points_cost || 0);
    const mode = init.points_mode === "permanent" ? "permanent" : "day";
    const emails = (init.custom_emails || []).join("\n");
    wrap.innerHTML = `
      <div class="nm-rule-card">
        <div class="nm-rule-head">
          <h3>${escapeHtml(opts.title || "解锁方式配置")}</h3>
          <button type="button" class="nm-rule-x" data-act="cancel">×</button>
        </div>
        <div class="nm-rule-body">
          <div class="nm-rule-field">
            <label>解锁方式（单选）</label>
            <div class="nm-rule-types">
              <label class="nm-rule-type"><input type="radio" name="nm-rule-type" value="free" ${type === "free" ? "checked" : ""} /><span>免费</span></label>
              <label class="nm-rule-type"><input type="radio" name="nm-rule-type" value="vip" ${type === "vip" ? "checked" : ""} /><span>会员专属</span></label>
              <label class="nm-rule-type"><input type="radio" name="nm-rule-type" value="custom" ${type === "custom" ? "checked" : ""} /><span>定制专属</span></label>
              <label class="nm-rule-type"><input type="radio" name="nm-rule-type" value="points" ${type === "points" ? "checked" : ""} /><span>积分解锁</span></label>
            </div>
          </div>
          <div class="nm-rule-param" data-param="vip">
            <label for="nm-rule-vip">所需会员等级（达到该等级及以上可用）</label>
            <select id="nm-rule-vip" class="nm-input">${vipOptions || `<option value="">社区暂无启用会员等级</option>`}</select>
          </div>
          <div class="nm-rule-param" data-param="custom">
            <label for="nm-rule-emails">定制账号邮箱（一行一个，仅限已注册社区账号）</label>
            <textarea id="nm-rule-emails" class="nm-input nm-rule-emails" placeholder="name@example.com">${escapeHtml(emails)}</textarea>
          </div>
          <div class="nm-rule-param" data-param="points">
            <div class="nm-rule-inline">
              <div><label for="nm-rule-cost">所需积分</label><input id="nm-rule-cost" class="nm-input" type="number" min="1" step="1" value="${points > 0 ? points : ""}" placeholder="如 100" /></div>
              <div><label for="nm-rule-mode">解锁有效期</label><select id="nm-rule-mode" class="nm-input"><option value="day" ${mode === "day" ? "selected" : ""}>24 小时</option><option value="permanent" ${mode === "permanent" ? "selected" : ""}>永久</option></select></div>
            </div>
            <div class="nm-feat-sub" style="margin-top:6px;">VIP 会员可免费使用该功能；普通用户需积分解锁。</div>
          </div>
        </div>
        <div class="nm-rule-foot">
          <button type="button" class="btn ghost" data-act="cancel">取消</button>
          <button type="button" class="btn" data-act="ok">确定</button>
        </div>
      </div>`;
    function currentType() {
      const el = wrap.querySelector("input[name=nm-rule-type]:checked");
      return el ? el.value : "free";
    }
    function syncParams() {
      const t = currentType();
      wrap.querySelectorAll(".nm-rule-param").forEach(function(el) {
        el.classList.toggle("show", el.getAttribute("data-param") === t);
      });
    }
    wrap.addEventListener("change", function(e) {
      if (e.target && e.target.name === "nm-rule-type") syncParams();
    });
    wrap.addEventListener("click", function(e) {
      const btn = e.target.closest("[data-act]");
      if (e.target === wrap) { wrap.remove(); resolve(null); return; }
      if (!btn) return;
      if (btn.getAttribute("data-act") === "cancel") { wrap.remove(); resolve(null); return; }
      const t = currentType();
      const out = { unlock_type: t, vip_level: 0, points_cost: 0, points_mode: "", custom_emails: null };
      if (t === "vip") {
        const lv = parseInt(wrap.querySelector("#nm-rule-vip").value || "0", 10);
        if (!lv) { toast("请选择会员等级"); return; }
        out.vip_level = lv;
      } else if (t === "points") {
        const cost = parseInt(wrap.querySelector("#nm-rule-cost").value || "0", 10);
        if (!cost || cost <= 0) { toast("请输入大于 0 的积分数量"); return; }
        out.points_cost = cost;
        out.points_mode = wrap.querySelector("#nm-rule-mode").value || "day";
      } else if (t === "custom") {
        out.custom_emails = wrap.querySelector("#nm-rule-emails").value.split(/[\s,;，；]+/).map(function(x) { return x.trim(); }).filter(function(x) { return !!x; });
        if (!out.custom_emails.length) { toast("请填写至少一个定制账号邮箱"); return; }
      }
      wrap.remove();
      resolve(out);
    });
    document.body.appendChild(wrap);
    syncParams();
  });
}

async function nmEditBlockRule(key) {
  if (!nmDetail) return;
  const block = (nmDetail.blocks || []).find(function(b) { return b.key === key; });
  if (!block) return;
  await nmLoadVipLevels(false);
  const emails = (block.custom_accounts || []).map(function(a) { return a.email; });
  const res = await nmOpenRuleDialog({
    title: "解锁配置 · " + (block.label || block.key),
    initial: { unlock_type: block.unlock_type || "free", vip_level: block.vip_level || 0,
      points_cost: block.points_cost || 0, points_mode: block.points_mode || "day", custom_emails: emails }
  });
  if (!res) return;
  const keys = (block.member_keys && block.member_keys.length) ? block.member_keys : [block.key];
  await nmApplyRule(keys, res);
}

async function nmBatchRule(kind) {
  if (!nmDetail) return;
  const allKeys = nmCollectAllKeys();
  if (!allKeys.length) { toast("该版本没有可配置的功能"); return; }
  let res;
  if (kind === "free") {
    const ok = await confirmDialog({
      title: "全部设为免费",
      message: "将当前版本全部 " + allKeys.length + " 项功能的解锁方式设为免费（仅保留放行开关控制）。\n确认应用？",
      okText: "全部设为免费"
    });
    if (!ok) return;
    res = { unlock_type: "free", vip_level: 0, points_cost: 0, points_mode: "", custom_emails: null };
  } else {
    await nmLoadVipLevels(false);
    res = await nmOpenRuleDialog({
      title: "批量配置 · 全部功能（" + allKeys.length + " 项）",
      initial: { unlock_type: kind, vip_level: 0, points_cost: 0, points_mode: "day", custom_emails: [] }
    });
    if (!res) return;
  }
  await nmApplyRule(allKeys, res);
}

async function nmApplyRule(keys, cfg) {
  if (!nmDetail) return;
  const body = {
    keys: keys,
    unlock_type: cfg.unlock_type,
    vip_level: cfg.vip_level || 0,
    points_cost: cfg.points_cost || 0,
    points_mode: cfg.points_mode || ""
  };
  if (cfg.unlock_type === "custom") body.custom_emails = cfg.custom_emails || [];
  try {
    const resp = await api("/v1/admin/native-menu/versions/" + nmDetail.id + "/rules", {
      method: "POST", body: JSON.stringify(body)
    });
    nmRenderDetail(resp.data);
    toast(resp.message || "解锁配置已保存");
    nmLoadOverview();
    nmLoadGames();
  } catch (e) { toast(e.message); }
}

function nmRenderDetail(d) {
  nmDetail = d;
  const diff = d.diff || {};
  const blocks = d.blocks || d.features || [];
  const allowedCount = blocks.filter(function(b) { return b.allowed; }).length;
  const frows = blocks.map(f => `
    <tr>
      <td class="nm-col-allow"><input type="checkbox" class="nm-allow" data-key="${escapeHtml(f.key)}" ${f.allowed ? "checked" : ""} /></td>
      <td class="nm-col-name">
        <div class="nm-feat-title"><strong>${escapeHtml(f.label || f.key)}</strong></div>
        <code>${escapeHtml(f.key)}</code>
        ${f.member_keys && f.member_keys.length > 1 ? `<div class="nm-feat-sub">含 ${f.member_keys.map(function(k) { return escapeHtml(k); }).join(" + ")}</div>` : ""}
      </td>
      <td class="nm-col-desc">${escapeHtml(f.description || "—")}</td>
      <td class="nm-col-mode">${nmRuleLabel(f)}</td>
      <td class="nm-col-ops">
        <button class="btn sm ghost" data-key="${escapeHtml(f.key)}" onclick="nmEditBlockRule(this.dataset.key)">配置</button>
        <div class="nm-change-cell">${nmChangeTag(f.key)}</div>
      </td>
    </tr>`).join("");
  const removed = (diff.removed || []).map(key => `
    <tr class="nm-removed-row">
      <td class="nm-col-allow">—</td>
      <td class="nm-col-name"><div class="nm-feat-title"><strong>${escapeHtml(key)}</strong></div><div class="nm-feat-sub">基线有、本版本已移除（旧版本另行保留）</div></td>
      <td class="nm-col-desc">—</td>
      <td class="nm-col-mode">—</td>
      <td class="nm-col-ops"><span class="tag bad">移除</span></td>
    </tr>`).join("");
  const base = d.baseline
    ? (`基线：已发布版本 #${d.baseline.id}（${escapeHtml(d.baseline.version_label || "未命名")} · ${escapeHtml(nmShortFp(d.baseline.fingerprint))}）`)
    : "基线：无已发布版本（该候选为首次上报）";
  const actions = [];
  if (d.status === "pending") {
    actions.push("<button class=\"btn\" onclick=\"nmApprove()\">通过并发布</button>");
    actions.push("<button class=\"btn danger\" onclick=\"nmReject()\">拒绝</button>");
  } else if (d.status === "approved") {
    actions.push("<button class=\"btn danger\" onclick=\"nmRetire()\">停用该版本</button>");
  } else if (d.status === "rejected") {
    actions.push("<button class=\"btn\" onclick=\"nmApprove()\">重新通过并发布</button>");
  } else if (d.status === "retired") {
    actions.push("<button class=\"btn\" onclick=\"nmRestore()\">恢复启用</button>");
  }
  actions.push(`<button class="btn ghost" onclick="nmOpenGame(decodeURIComponent('${nmEnc(d.game_id)}'))">返回版本列表</button>`);
  actions.push("<button class=\"btn ghost\" onclick=\"closeModal()\">关闭</button>");
  openModal(`
    <div id="nm-detail-wrap" class="nm-detail">
      <div class="nm-detail-head">
        <div>
          <h3>版本 #${d.id} · ${escapeHtml(d.game_id)}</h3>
          <div class="nm-detail-tags">${nmStatusTag(d.status)}<span class="tag muted">${escapeHtml(d.version_label || "未命名")}</span></div>
        </div>
        <div class="nm-help-wrap">
          <button type="button" class="nm-help-btn" aria-label="配置说明" onclick="nmToggleHelp(event)">i</button>
          <div class="nm-help-tip" id="nm-help-tip">
            <div class="nm-help-title">版本配置说明</div>
            <ul>
              <li><b>放行</b>：功能总开关；未勾选时客户端显示「该功能未放行」。</li>
              <li><b>解锁方式（单选）</b>：免费 / 会员专属 / 定制专属 / 积分解锁，三项解锁规则都要求登录账号。</li>
              <li><b>会员专属</b>：登录账号会员等级达到所选等级及以上即可使用。</li>
              <li><b>定制专属</b>：仅绑定邮箱对应的社区账号可用，一个功能可绑定多个账号。</li>
              <li><b>积分解锁</b>：普通用户扣除社区积分解锁（可选 24 小时或永久）；VIP 会员可免费使用。</li>
              <li><b>批量配置</b>：作用于当前版本全部功能块。</li>
              <li><b>继承</b>：新版本上报时，同 key 且定义未变的功能沿用本版本配置。</li>
              <li><b>使用人数</b>：上报过该版本的设备数。</li>
            </ul>
          </div>
        </div>
      </div>
      <div class="nm-metrics">
        <div class="nm-metric"><span>使用人数</span><strong>${d.device_count || 0}</strong></div>
        <div class="nm-metric"><span>功能块</span><strong>${blocks.length}</strong></div>
        <div class="nm-metric"><span>已放行</span><strong>${allowedCount} / ${blocks.length}</strong></div>
        <div class="nm-metric"><span>最近上报</span><strong class="nm-metric-time">${escapeHtml(fmtLocal(d.last_reported_at))}</strong></div>
      </div>
      <div class="nm-detail-meta">
        <span>指纹 <code title="${escapeHtml(d.fingerprint)}">${escapeHtml(nmShortFp(d.fingerprint))}</code></span>
        <span>APP ${escapeHtml(d.app_version_name || "—")} (${d.app_version_code || 0})</span>
        <span>首次上报 ${escapeHtml(fmtLocal(d.first_reported_at))}</span>
        <span>${base}</span>
      </div>
      <div class="nm-diff-chips">
        <span class="tag acc">新增 ${(diff.added || []).length}</span>
        <span class="tag warn">改名 ${(diff.renamed || []).length}</span>
        <span class="tag bad">定义变化 ${(diff.changed || []).length}</span>
        <span class="tag warn">文案变化 ${(diff.copy_changed || []).length}</span>
        <span class="tag bad">移除 ${(diff.removed || []).length}</span>
      </div>
      <div class="nm-rule-toolbar">
        <div class="nm-toolbar-label">批量配置 <span>作用于当前版本全部功能块</span></div>
        <div class="nm-toolbar-btns">
          <button class="btn sm ghost" data-kind="free" onclick="nmBatchRule(this.dataset.kind)">全部免费</button>
          <button class="btn sm ghost" data-kind="vip" onclick="nmBatchRule(this.dataset.kind)">全部会员专属</button>
          <button class="btn sm ghost" data-kind="custom" onclick="nmBatchRule(this.dataset.kind)">全部定制专属</button>
          <button class="btn sm ghost" data-kind="points" onclick="nmBatchRule(this.dataset.kind)">全部积分解锁</button>
        </div>
        <button class="btn sm" onclick="nmSavePolicies()">保存放行开关</button>
      </div>
      <div class="table-wrap nm-rule-table">
        <table class="nm-rule-grid">
          <colgroup><col class="nm-cg-allow" /><col class="nm-cg-name" /><col class="nm-cg-desc" /><col class="nm-cg-mode" /><col class="nm-cg-ops" /></colgroup>
          <thead><tr><th class="nm-col-allow">放行</th><th class="nm-col-name">功能</th><th class="nm-col-desc">描述</th><th class="nm-col-mode">解锁方式</th><th class="nm-col-ops">操作</th></tr></thead>
          <tbody>${frows || `<tr><td colspan="5" class="empty">该版本没有可配置的功能项</td></tr>`}${removed}</tbody>
        </table>
      </div>
      <details class="nm-json"><summary>查看清单 JSON</summary>
        <pre>${escapeHtml(JSON.stringify(d.manifest || {}, null, 2))}</pre>
      </details>
      <div class="modal-actions">${actions.join("")}</div>
    </div>`, "wide");
}

async function nmOpenVersion(versionId) {
  try {
    await nmLoadVipLevels(false);
    const resp = await api("/v1/admin/native-menu/versions/" + versionId);
    nmRenderDetail(resp.data);
  } catch (e) { toast(e.message); }
}

async function nmSavePolicies() {
  if (!nmDetail) return;
  try {
    const resp = await api('/v1/admin/native-menu/versions/' + nmDetail.id + '/policies', {
      method: 'POST', body: JSON.stringify({ allowed: nmCollectAllowed() })
    });
    nmRenderDetail(resp.data);
    toast(resp.message || '放行开关已保存');
    await loadNativeMenuPage();
  } catch (e) { toast(e.message); }
}

async function nmApprove() {
  if (!nmDetail) return;
  const allowed = nmCollectAllowed();
  const ok = await confirmDialog({
    title: '通过并发布该清单版本',
    message: '版本 #' + nmDetail.id + '（' + (nmDetail.version_label || '未命名') + '）将进入「游戏列表（新）」的已上线列表，并按当前勾选的 ' + allowed.length + ' 项功能放行。\n确认通过？',
    okText: '通过并发布'
  });
  if (!ok) return;
  try {
    const resp = await api('/v1/admin/native-menu/versions/' + nmDetail.id + '/approve', {
      method: 'POST', body: JSON.stringify({ allowed: allowed, note: '' })
    });
    toast(resp.message || '已通过并发布');
    closeModal();
    await loadNativeMenuPage();
  } catch (e) { toast(e.message); }
}

async function nmReject() {
  if (!nmDetail) return;
  const note = prompt('拒绝原因（可留空）：', '');
  if (note === null) return;
  try {
    const resp = await api('/v1/admin/native-menu/versions/' + nmDetail.id + '/reject', {
      method: 'POST', body: JSON.stringify({ note: note || '' })
    });
    toast(resp.message || '已拒绝');
    closeModal();
    await loadNativeMenuPage();
  } catch (e) { toast(e.message); }
}

async function nmRetire() {
  if (!nmDetail) return;
  const ok = await confirmDialog({
    title: '停用该清单版本',
    message: '停用后，客户端携带该清单指纹将取不到任何放行功能（status=retired）。\n该游戏的其他已发布版本不受影响。确认停用？',
    okText: '停用', danger: true
  });
  if (!ok) return;
  try {
    const resp = await api('/v1/admin/native-menu/versions/' + nmDetail.id + '/retire', {
      method: 'POST', body: JSON.stringify({ note: '' })
    });
    toast(resp.message || '该版本已停用');
    closeModal();
    await loadNativeMenuPage();
  } catch (e) { toast(e.message); }
}

async function nmRestore() {
  if (!nmDetail) return;
  try {
    const resp = await api('/v1/admin/native-menu/versions/' + nmDetail.id + '/restore', { method: 'POST' });
    toast(resp.message || '已恢复启用');
    nmRenderDetail(resp.data);
    await loadNativeMenuPage();
  } catch (e) { toast(e.message); }
}

document.addEventListener('click', function () { nmCloseGameRowMenu(); });
window.addEventListener('resize', function () { nmCloseGameRowMenu(); });

/* ===== 游戏列表（新）：编辑游戏弹窗（三 Tab：基础信息 / 下载渠道 / 游戏渠道）+ 请求更新开关 ===== */
const NM_GM_CHANNELS = ["TapTap", "九游", "4399", "好游快爆", "B站", "国际服"];
const NM_GM_CHANNEL_MAX = 12;
const NM_GM_DL_CHANNELS = ["123网盘", "百度网盘", "夸克网盘", "蓝奏云", "其它"];
let nmEditGame = null;
let nmEditTab = "basic";

function nmParseDownloads(raw) {
  const s = String(raw || "").trim();
  if (!s) return [];
  if (s.startsWith("[")) {
    try {
      const arr = JSON.parse(s);
      if (Array.isArray(arr)) {
        return arr.map(function(it) {
          if (it && typeof it === "object") return { name: it.name || "其它", url: it.url || "" };
          return { name: "其它", url: String(it) };
        }).filter(function(it) { return !!it.url; }).slice(0, 3);
      }
    } catch (e) { /* 非法 JSON 按纯 URL 处理 */ }
  }
  return [{ name: "其它", url: s }];
}

function nmEditReadDownloads() {
  const box = document.getElementById("gm-dl-rows");
  if (!box) return [];
  return Array.from(box.querySelectorAll(".gm-dl-row")).map(function(row) {
    return {
      name: row.querySelector(".gm-dl-ch").value,
      url: row.querySelector(".gm-dl-url").value.trim()
    };
  });
}

function nmEditRefreshDlAdd() {
  const btn = document.getElementById("gm-dl-add");
  if (!btn) return;
  const n = document.querySelectorAll("#gm-dl-rows .gm-dl-row").length;
  btn.style.display = n >= 3 ? "none" : "";
}

function nmEditRenderDownloads(list) {
  const box = document.getElementById("gm-dl-rows");
  if (!box) return;
  const rows = (list && list.length) ? list : [{ name: "百度网盘", url: "" }];
  box.innerHTML = rows.map(function(it) {
    return `<div class="gm-dl-row">
      <select class="gm-dl-ch">
        ${NM_GM_DL_CHANNELS.map(function(c) {
          return '<option value="' + escapeHtml(c) + '"' + (c === it.name ? ' selected' : '') + '>' + escapeHtml(c) + '</option>';
        }).join('')}
      </select>
      <input class="gm-dl-url" placeholder="下载链接" value="${escapeHtml(it.url || '')}" />
      <button type="button" class="btn sm ghost" onclick="nmEditRemoveDownloadRow(this)">删除</button>
    </div>`;
  }).join('');
  nmEditRefreshDlAdd();
}

function nmEditAddDownloadRow() {
  const rows = nmEditReadDownloads();
  if (rows.length >= 3) { toast("最多添加 3 个下载渠道"); return; }
  rows.push({ name: "其它", url: "" });
  nmEditRenderDownloads(rows);
}

function nmEditRemoveDownloadRow(btn) {
  const row = btn.closest(".gm-dl-row");
  if (row) row.remove();
  const box = document.getElementById("gm-dl-rows");
  if (box && !box.querySelector(".gm-dl-row")) nmEditRenderDownloads(null);
  nmEditRefreshDlAdd();
}

function nmEditSwitchTab(tab) {
  nmEditTab = (tab === "download" || tab === "channels") ? tab : "basic";
  document.querySelectorAll("#gm-tabs .nm-subtab").forEach(function(btn) {
    const on = btn.getAttribute("data-gmtab") === nmEditTab;
    btn.classList.toggle("active", on);
    btn.setAttribute("aria-selected", on ? "true" : "false");
  });
  ["basic", "download", "channels"].forEach(function(name) {
    const pane = document.getElementById("gm-pane-" + name);
    if (pane) pane.classList.toggle("hidden", name !== nmEditTab);
  });
}

function nmEditCollectChannels() {
  const box = document.getElementById("gm-channels");
  const picked = box ? Array.from(box.querySelectorAll("input[type=checkbox]")).filter(function(i) { return i.checked; }).map(function(i) { return i.value; }) : [];
  const raw = (document.getElementById("gm-channels-custom") || {}).value || "";
  const custom = raw.split(/[,，;；\n]/).map(function(s) { return s.trim(); }).filter(Boolean);
  const out = [];
  picked.concat(custom).forEach(function(c) {
    const v = String(c).slice(0, 64);
    if (v && out.indexOf(v) < 0) out.push(v);
  });
  return out;
}

async function nmOpenEditGame(gameId) {
  try {
    const resp = await api("/v1/admin/native-menu/games/" + encodeURIComponent(gameId));
    const game = resp.data || {};
    nmEditGame = game;
    const channels = Array.isArray(game.channels) ? game.channels.slice() : [];
    const preset = channels.filter(function(c) { return NM_GM_CHANNELS.indexOf(c) >= 0; });
    const custom = channels.filter(function(c) { return NM_GM_CHANNELS.indexOf(c) < 0; }).join("，");
    const channelBoxes = NM_GM_CHANNELS.map(function(c) {
      return `<label class="chk"><input type="checkbox" value="${escapeHtml(c)}"${preset.indexOf(c) >= 0 ? ' checked' : ''} />${escapeHtml(c)}</label>`;
    }).join("");
    openModal(`
      <h3>编辑游戏 · ${escapeHtml(game.name || game.game_id)}</h3>
      <p class="sub">基础信息、下载渠道、游戏渠道分标签页编辑，点击下方「保存」后统一生效。game_id 不可修改。</p>
      <div class="nm-subtabs gm-tabs" id="gm-tabs" role="tablist" aria-label="编辑游戏分区">
        <button type="button" class="nm-subtab active" data-gmtab="basic" role="tab" aria-selected="true" onclick="nmEditSwitchTab('basic')">基础信息</button>
        <button type="button" class="nm-subtab" data-gmtab="download" role="tab" aria-selected="false" onclick="nmEditSwitchTab('download')">下载渠道</button>
        <button type="button" class="nm-subtab" data-gmtab="channels" role="tab" aria-selected="false" onclick="nmEditSwitchTab('channels')">游戏渠道</button>
      </div>
      <div id="gm-pane-basic" class="gm-pane">
        <div class="form-grid">
          <div class="full"><label>game_id（不可修改）</label><input id="gm-game-id" value="${escapeHtml(game.game_id || '')}" disabled /></div>
          <div class="full"><label>游戏名称</label><input id="gm-name" value="${escapeHtml(game.name || '')}" placeholder="请输入游戏名称" /></div>
          <div class="full"><label>登录模式</label>
            <select id="gm-auth-mode">
              <option value="off"${game.auth_mode === 'account' ? '' : ' selected'}>免登录（不强制账号，按版本放行结果使用；仍可自愿登录）</option>
              <option value="account"${game.auth_mode === 'account' ? ' selected' : ''}>账号登录（未登录时全部功能禁止，显示登录解锁）</option>
            </select>
          </div>
          <div class="full"><label>游戏状态</label>
            <select id="gm-enabled">
              <option value="1"${game.enabled === false ? '' : ' selected'}>启用（正常使用）</option>
              <option value="0"${game.enabled === false ? ' selected' : ''}>停止（全部功能显示禁止使用）</option>
            </select>
          </div>
          <div class="full"><label>请求更新</label>
            <select id="gm-request-updates">
              <option value="1"${game.request_updates_enabled === false ? '' : ' selected'}>开启（接收更新请求）</option>
              <option value="0"${game.request_updates_enabled === false ? ' selected' : ''}>停用（不接收更新请求）</option>
            </select>
            <p class="gm-hint">目前先提供后台开关与接口，社区前台「请求更新」页面后续再对接。</p>
          </div>
        </div>
      </div>
      <div id="gm-pane-download" class="gm-pane hidden">
        <div class="form-grid">
          <div class="full"><label>下载渠道（最多 3 个，可空）</label>
            <div id="gm-dl-rows"></div>
            <button type="button" class="btn sm ghost" id="gm-dl-add" onclick="nmEditAddDownloadRow()" style="width:100%;border-style:dashed;margin-top:2px">+ 添加下载渠道</button>
            <p class="gm-hint">每行 = 下载方式 + 下载链接；链接留空的行保存时会被忽略。</p>
          </div>
        </div>
      </div>
      <div id="gm-pane-channels" class="gm-pane hidden">
        <div class="form-grid">
          <div class="full"><label>游戏渠道（可多选，最多 ${NM_GM_CHANNEL_MAX} 个）</label>
            <div class="chk-grid" id="gm-channels">${channelBoxes}</div>
            <input id="gm-channels-custom" placeholder="其它渠道：多个用逗号分隔，可留空" style="margin-top:10px" value="${escapeHtml(custom)}" />
            <p class="gm-hint">用于标记游戏来源渠道（如 TapTap、B站、九游等）；后续与社区请求更新页面联动。</p>
          </div>
        </div>
      </div>
      <div class="modal-actions">
        <button class="btn ghost" onclick="closeModal()">取消</button>
        <button class="btn" onclick="nmEditSaveGame()">保存</button>
      </div>`);
    nmEditRenderDownloads(nmParseDownloads(game.download_url || ""));
    nmEditSwitchTab("basic");
  } catch (e) { toast(e.message || "加载游戏详情失败"); }
}

async function nmEditSaveGame() {
  if (!nmEditGame) return;
  const name = ((document.getElementById("gm-name") || {}).value || "").trim();
  if (!name) { toast("请填写游戏名称"); return; }
  const rows = nmEditReadDownloads().filter(function(r) { return !!r.url; });
  if (rows.length > 3) { toast("下载渠道最多 3 个"); return; }
  const channels = nmEditCollectChannels();
  if (channels.length > NM_GM_CHANNEL_MAX) { toast("游戏渠道最多 " + NM_GM_CHANNEL_MAX + " 个"); return; }
  const body = {
    name: name,
    auth_mode: (document.getElementById("gm-auth-mode") || {}).value || "off",
    enabled: ((document.getElementById("gm-enabled") || {}).value || "1") === "1",
    request_updates_enabled: ((document.getElementById("gm-request-updates") || {}).value || "1") === "1",
    download_url: rows.length ? JSON.stringify(rows.map(function(r) { return { name: r.name, url: r.url }; })) : "",
    channels: channels
  };
  try {
    const resp = await api("/v1/admin/native-menu/games/" + encodeURIComponent(nmEditGame.game_id), {
      method: "PATCH", body: JSON.stringify(body)
    });
    toast(resp.message || "游戏已保存");
    closeModal();
    await nmLoadGames();
  } catch (e) { toast(e.message || "保存失败"); }
}

async function nmSetRequestUpdates(game, enabled) {
  try {
    const resp = await api("/v1/admin/native-menu/games/" + encodeURIComponent(game.game_id) + "/request-updates", {
      method: "POST", body: JSON.stringify({ enabled: !!enabled })
    });
    toast(resp.message || (enabled ? "已开启请求更新" : "已停用请求更新"));
    await nmLoadGames();
  } catch (e) { toast(e.message || "操作失败"); }
}
