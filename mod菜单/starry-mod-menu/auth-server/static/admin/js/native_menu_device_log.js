/* 管理后台 - 设备日志（新）：新 mod 菜单设备列表 / 详情（native_menu_* 独立数据）。
   只读：GET /v1/admin/native-menu/devices、GET /v1/admin/native-menu/devices/{device_id}。
   只分游客 / 账号，无卡密；不读旧 auth_events / online_presence。 */
let evnPage = 1;
let evnPageSize = 20;

const EVN_IDENTITY_LABELS = { account: '账号', guest: '游客' };
const EVN_VERSION_STATUS = { pending: '待审核', approved: '已发布', rejected: '已拒绝', retired: '已停用' };
function evnIdentityLabel(v) { return EVN_IDENTITY_LABELS[v] || ('未知身份（' + (v || '—') + '）'); }
function evnShortFp(fp) {
  const s = String(fp || '');
  return s ? (s.slice(0, 12) + '…') : '—';
}
function evnFpCell(fp) {
  return fp ? '<code title="' + escapeHtml(fp) + '">' + escapeHtml(evnShortFp(fp)) + '</code>' : '—';
}
function evnStatusTag(status) {
  const cls = { pending: 'warn', approved: 'ok', rejected: 'bad', retired: 'muted' }[status] || '';
  return '<span class="tag ' + cls + '">' + escapeHtml(EVN_VERSION_STATUS[status] || status || '') + '</span>';
}
function evnOnlineTag(online) {
  return online ? '<span class="tag ok">在线</span>' : '<span class="muted">离线</span>';
}
function evnAppVersion(v, code) {
  return escapeHtml(v || '—') + (code ? ' <span class="muted">(' + code + ')</span>' : '');
}

function onEvnGameFilterChange() {
  evnPage = 1;
  loadNativeMenuDeviceLog();
}

async function loadNativeMenuDeviceLog() {
  try {
    try { await loadNativeGamesCatalog(); } catch (e) { /* 游戏下拉失败不拦主列表 */ }
    const qs = new URLSearchParams();
    const device = (document.getElementById('evn-device')?.value || '').trim();
    const account = (document.getElementById('evn-account')?.value || '').trim();
    const gameId = getGamePickerValue('evn-game');
    const identity = document.getElementById('evn-identity')?.value || '';
    const fromIso = tpISOString('evn-from');
    const toIso = tpISOString('evn-to', true);
    if (device) qs.set('device_id', device);
    if (account) qs.set('account', account);
    if (gameId) qs.set('game_id', gameId);
    if (identity) qs.set('identity', identity);
    if (fromIso) qs.set('from_at', fromIso);
    if (toIso) qs.set('to_at', toIso);
    qs.set('page', String(evnPage));
    qs.set('page_size', String(evnPageSize));
    const resp = await api('/v1/admin/native-menu/devices?' + qs.toString());
    const rows = resp.data || [];
    const meta = resp.meta || { total: rows.length, page: evnPage, page_size: evnPageSize };
    evnPage = meta.page || evnPage;
    document.getElementById('evn-body').innerHTML = rows.length
      ? rows.map(r => {
          const dev = r.device_id_full
            ? '<code class="card-key" title="点击复制完整设备号" tabindex="0" data-copy="' + escapeHtml(r.device_id_full) + '">' + escapeHtml(r.device_id || '') + '</code>'
            : '<code>' + escapeHtml(r.device_id || '—') + '</code>';
          return `
            <tr>
              <td>${dev}</td>
              <td>${escapeHtml(evnIdentityLabel(r.identity))}</td>
              <td>${accountCell(r)}</td>
              <td><strong>${escapeHtml(r.game_name || r.game_id)}</strong><br><span class="muted"><code>${escapeHtml(r.game_id)}</code></span></td>
              <td>${evnOnlineTag(r.online)}</td>
              <td>${escapeHtml(fmtLocal(r.last_seen_at))}</td>
              <td>${escapeHtml(fmtLocal(r.first_seen_at))}</td>
              <td>${Number(r.report_count) || 0}</td>
              <td>${evnAppVersion(r.last_app_version, r.last_app_version_code)}</td>
              <td>${evnFpCell(r.last_manifest_fingerprint)}</td>
              <td>${r.device_id_full ? '<button class="btn sm ghost" type="button" data-evndev="' + escapeHtml(r.device_id_full) + '">详情</button>' : ''}</td>
            </tr>`;
        }).join('')
      : '<tr><td colspan="11" class="empty">' + (resp.meta && resp.meta.total ? '无匹配设备' : '暂无新 mod 菜单设备记录') + '</td></tr>';
    renderPager('evn-pager', meta,
      'evnPage=evnPage-1;loadNativeMenuDeviceLog()',
      'evnPage=evnPage+1;loadNativeMenuDeviceLog()');
  } catch (e) {
    const body = document.getElementById('evn-body');
    if (body) body.innerHTML = '<tr><td colspan="11" class="empty">' + escapeHtml(e.message || '加载失败') + '</td></tr>';
    renderPager('evn-pager', { total: 0, page: 1, page_size: evnPageSize }, '', '');
    toast(e.message);
  }
}

function evnOpenDetail(deviceId) {
  openModal('<div id="evn-detail-body" class="empty">加载中…</div>', true);
  api('/v1/admin/native-menu/devices/' + encodeURIComponent(deviceId)).then(data => {
    const d = data.data || {};
    const body = document.getElementById('evn-detail-body');
    if (!body) return;
    const pres = d.presence || [];
    const daily = d.daily || [];
    const vers = d.versions || [];
    const presRows = pres.map(r => `
      <tr>
        <td>${escapeHtml(r.game_name || r.game_id)}<br><span class="muted"><code>${escapeHtml(r.game_id)}</code></span></td>
        <td>${escapeHtml(evnIdentityLabel(r.identity))}</td>
        <td>${accountCell(r)}</td>
        <td>${evnOnlineTag(r.online)}</td>
        <td>${escapeHtml(fmtLocal(r.first_seen_at))}</td>
        <td>${escapeHtml(fmtLocal(r.last_seen_at))}</td>
        <td>${Number(r.report_count) || 0}</td>
        <td>${evnAppVersion(r.last_app_version, r.last_app_version_code)}</td>
        <td>${evnFpCell(r.last_manifest_fingerprint)}</td>
      </tr>`).join('');
    const dailyRows = daily.map(r => `
      <tr>
        <td>${escapeHtml(r.stat_day || '—')}</td>
        <td>${escapeHtml(r.game_name || r.game_id)}</td>
        <td>${escapeHtml(evnIdentityLabel(r.identity))}</td>
        <td>${escapeHtml(fmtLocal(r.first_seen_at))}</td>
        <td>${escapeHtml(fmtLocal(r.last_seen_at))}</td>
        <td>${Number(r.report_count) || 0}</td>
      </tr>`).join('');
    const verRows = vers.map(v => `
      <tr>
        <td>#${v.id || 0} · ${escapeHtml(v.version_label || '未命名')}</td>
        <td>${evnStatusTag(v.status)}</td>
        <td>${evnFpCell(v.fingerprint)}</td>
        <td>${v.feature_count || 0}</td>
        <td>${evnAppVersion(v.app_version_name, v.app_version_code)}</td>
        <td>${v.device_report_count || 0}</td>
        <td>${escapeHtml(fmtLocal(v.device_last_reported_at || v.last_reported_at))}</td>
      </tr>`).join('');
    body.classList.remove('empty');
    body.innerHTML = `
      <h3>设备 ${d.device_id_full
        ? '<code class="card-key" title="点击复制完整设备号" tabindex="0" data-copy="' + escapeHtml(d.device_id_full) + '">' + escapeHtml(d.device_id_full) + '</code>'
        : escapeHtml(d.device_id || '')}</h3>
      <p class="sub">新 mod 菜单设备日志 · 在线 = 近 ${d.online_window_seconds || 0} 秒内有 presence 上报 · 只分游客 / 账号，无卡密</p>
      <p class="sub">当前状态 ${pres.length} 条 · 按日记录 ${daily.length} 条 · 上报清单版本 ${vers.length} 个</p>
      <h4>当前设备状态</h4>
      <div class="table-wrap"><table>
        <thead><tr><th>游戏</th><th>身份</th><th>账号</th><th>在线</th><th>首次出现</th><th>最近在线</th><th>上报</th><th>App 版本</th><th>清单指纹</th></tr></thead>
        <tbody>${presRows || '<tr><td colspan="9" class="empty">无 presence 记录</td></tr>'}</tbody>
      </table></div>
      <h4>按日活跃</h4>
      <div class="table-wrap"><table>
        <thead><tr><th>日期</th><th>游戏</th><th>身份</th><th>首次出现</th><th>最近在线</th><th>上报</th></tr></thead>
        <tbody>${dailyRows || '<tr><td colspan="6" class="empty">无按日记录</td></tr>'}</tbody>
      </table></div>
      <h4>上报过的清单版本</h4>
      <div class="table-wrap"><table>
        <thead><tr><th>版本</th><th>状态</th><th>清单指纹</th><th>功能数</th><th>App 版本</th><th>本设备上报</th><th>最近上报</th></tr></thead>
        <tbody>${verRows || '<tr><td colspan="7" class="empty">无清单上报记录</td></tr>'}</tbody>
      </table></div>
      <p class="sub">说明：设备数≠人数；在线状态与看板同口径（last_seen_at 在 online_window_seconds 内）；按日记录来自 native_menu_daily。</p>`;
  }).catch(err => {
    const body = document.getElementById('evn-detail-body');
    if (body) body.textContent = err.message || '加载失败';
  });
}

document.addEventListener('click', (e) => {
  const btn = e.target && e.target.closest ? e.target.closest('button[data-evndev]') : null;
  if (btn) evnOpenDetail(btn.dataset.evndev);
});
