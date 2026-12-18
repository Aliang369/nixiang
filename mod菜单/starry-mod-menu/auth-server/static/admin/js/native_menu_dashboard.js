/* 管理后台 - 看板数据（新）：新 mod 菜单独立看板（仅游客/账号，无卡密，独立于旧 online_presence）。 */
let nmdCache = [];
let nmdPage = 1;
const nmdPageSize = 20;

async function loadNativeMenuDashboard(silent) {
  try {
    try { await loadNativeGamesCatalog(); } catch (e) { /* 游戏下拉失败不拦主列表 */ }
    const d = (await api('/v1/admin/native-menu/dashboard')).data || {};
    nmdCache = d.online_by_game || [];
    const box = document.getElementById('nm-dash-stats');
    if (box) {
      box.innerHTML = `
        <div class="stat" title="近 ${d.online_window_seconds || 0} 秒内有 presence 上报的设备（按设备去重）">
          <div class="k">新菜单总在线</div><div class="v">${d.total_online || 0}</div>
          <div class="s">账号 ${d.online_account || 0} · 游客 ${d.online_guest || 0}</div>
        </div>
        <div class="stat"><div class="k">在线账号</div><div class="v">${d.online_account || 0}</div>
          <div class="s">当前在线设备中已登录账号</div></div>
        <div class="stat"><div class="k">在线游客</div><div class="v">${d.online_guest || 0}</div>
          <div class="s">当前在线设备中未登录账号</div></div>
        <div class="stat"><div class="k">游戏数</div><div class="v">${nmdCache.length}</div>
          <div class="s">新 mod 菜单已上报游戏</div></div>`;
    }
    const todayBox = document.getElementById('nm-dash-stats-today');
    if (todayBox) {
      todayBox.innerHTML = `
        <div class="stat"><div class="k">今日活跃</div><div class="v">${d.today_active_devices || 0}</div>
          <div class="s">账号 ${d.today_account_devices || 0} · 游客 ${d.today_guest_devices || 0}</div></div>
        <div class="stat"><div class="k">7 日活跃</div><div class="v">${d.d7_active_devices || 0}</div>
          <div class="s">账号 ${d.d7_account_devices || 0} · 游客 ${d.d7_guest_devices || 0}</div></div>
        <div class="stat"><div class="k">30 日活跃</div><div class="v">${d.d30_active_devices || 0}</div>
          <div class="s">账号 ${d.d30_account_devices || 0} · 游客 ${d.d30_guest_devices || 0}</div></div>
        <div class="stat"><div class="k">历史活跃</div><div class="v">${d.all_active_devices || 0}</div>
          <div class="s">账号 ${d.all_account_devices || 0} · 游客 ${d.all_guest_devices || 0}</div></div>`;
    }
    const note = document.getElementById('nmd-note');
    if (note) note.textContent = (d.data_note || '') + (d.last_presence_at ? (' · 最近 presence：' + fmtLocal(d.last_presence_at)) : '');
    renderNativeMenuDashboard();
  } catch (e) {
    const body = document.getElementById('nm-dash-body');
    if (body) body.innerHTML = '<tr><td colspan="9" class="empty">' + escapeHtml(e.message || '加载失败') + '</td></tr>';
    if (!silent) toast(e.message);
  }
}

function renderNativeMenuDashboard() {
  const body = document.getElementById('nm-dash-body');
  if (!body) return;
  const q = (document.getElementById('nm-dash-q') || {}).value || '';
  const gameId = getGamePickerValue('nm-dash-game');
  const rows = nmdCache.filter(r => (!gameId || r.game_id === gameId) && textMatch(q, r.name, r.game_id));
  const total = rows.length;
  const pages = Math.max(1, Math.ceil(total / nmdPageSize));
  if (nmdPage > pages) nmdPage = pages;
  const pageRows = rows.slice((nmdPage - 1) * nmdPageSize, nmdPage * nmdPageSize);
  body.innerHTML = pageRows.length
    ? pageRows.map(r => `
      <tr>
        <td><strong>${escapeHtml(r.name || r.game_id)}</strong></td>
        <td><code>${escapeHtml(r.game_id)}</code></td>
        <td>${r.online || 0}</td>
        <td>${r.online_account || 0}</td>
        <td>${r.online_guest || 0}</td>
        <td>${r.today_active || 0}</td>
        <td>${r.d7_active || 0}</td>
        <td>${r.d30_active || 0}</td>
        <td>${r.all_active || 0}</td>
      </tr>`).join('')
    : '<tr><td colspan="9" class="empty">' + (nmdCache.length ? '无匹配游戏' : '暂无新 mod 菜单数据') + '</td></tr>';
  renderPager('nm-dash-pager', { total, page: nmdPage, page_size: nmdPageSize },
    'nmdPage=nmdPage-1;renderNativeMenuDashboard()',
    'nmdPage=nmdPage+1;renderNativeMenuDashboard()');
}

function onNmdGameFilterChange() {
  nmdPage = 1;
  renderNativeMenuDashboard();
}
