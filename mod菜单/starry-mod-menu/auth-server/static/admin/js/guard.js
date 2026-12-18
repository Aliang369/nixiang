/* 防御风控（2026-12-18）：核心构建/防御模式/拦截事件，全部中文展示，页内二级 tab。 */
let guardEventsPage = 1, guardEventsSize = 30, guardEventsTotal = 0;
let guardTab = 'builds';

const GUARD_EVENT_TYPE = {
  guard_blocked: '拦截',
  core_registered: '核心登记',
  core_revoked: '核心撤销',
  core_restored: '核心恢复'
};

const GUARD_REASON = {
  guard_required: '缺少客户端校验信息',
  host_cert_mismatch: '宿主签名证书不匹配',
  core_revoked: '核心构建已撤销',
  core_unknown: '核心构建未登记',
  challenge_invalid: '握手请求无效',
  challenge_expired: '握手请求已过期',
  challenge_mismatch: '握手参数不匹配',
  bad_proof: '握手校验失败',
  session_invalid: '会话无效或已过期',
  session_mismatch: '会话与设备/核心不匹配',
  timestamp_invalid: '请求时间超出允许范围',
  bad_signature: '请求签名错误',
  bad_signature_log: '请求签名错误（仅记录）',
  replay: '重复请求（重放）',
  core_version_too_low: '核心版本低于最低要求',
  admin: '管理员操作',
  '': '—'
};

function guardEsc(v) { return escapeHtml(v == null ? '' : String(v)); }
function guardModeLabel(mode) {
  return { off: '关闭', log: '观察记录', enforce: '强制拦截' }[mode] || '未知';
}
function guardEventTypeLabel(type) {
  return GUARD_EVENT_TYPE[type] || (type ? '其他事件' : '—');
}
function guardReasonLabel(reason) {
  if (!reason) return '—';
  return GUARD_REASON[reason] || '其他原因（' + reason + '）';
}
function guardDetailLabel(detail) {
  if (!detail) return '—';
  if (detail.indexOf('min=') === 0) return '最低版本：' + detail.slice(4);
  if (detail.charAt(0) === 'v') return '版本：' + detail.slice(1);
  return detail;
}
function guardErrorText(e, fallback) {
  const raw = e && e.message ? String(e.message) : '';
  if (!raw) return fallback || '操作失败';
  return GUARD_REASON[raw] || raw;
}

async function loadGuardPage() {
  await loadGuardSettings();
  await loadGuardBuilds();
  await loadGuardEvents();
  guardApplyTab();
}

function guardSwitchTab(tab) {
  guardTab = tab === 'events' ? 'events' : 'builds';
  guardApplyTab();
  if (guardTab === 'events') loadGuardEvents(); else loadGuardBuilds();
}

function guardApplyTab() {
  document.querySelectorAll('#guard-subtabs .nm-subtab').forEach(function(btn) {
    const on = btn.getAttribute('data-gtab') === guardTab;
    btn.classList.toggle('active', on);
    btn.setAttribute('aria-selected', on ? 'true' : 'false');
  });
  const builds = document.getElementById('guard-view-builds');
  const events = document.getElementById('guard-view-events');
  if (builds) builds.classList.toggle('hidden', guardTab !== 'builds');
  if (events) events.classList.toggle('hidden', guardTab !== 'events');
}

async function loadGuardSettings() {
  try {
    const resp = await api('/v1/admin/native-menu/guard-settings');
    const d = resp.data || {};
    const modeEl = document.getElementById('guard-mode');
    if (modeEl) modeEl.value = d.mode || 'log';
    const minEl = document.getElementById('guard-min-core');
    if (minEl) minEl.value = d.min_core_version || '';
    const sum = document.getElementById('guard-summary');
    if (sum) {
      sum.innerHTML = `
        <div class="nm-metric"><span>核心构建总数</span><strong>${Number(d.core_count || 0)}</strong></div>
        <div class="nm-metric"><span>启用中</span><strong>${Number(d.active_core_count || 0)}</strong></div>
        <div class="nm-metric"><span>当前防御模式</span><strong>${guardEsc(guardModeLabel(d.mode))}</strong></div>`;
    }
  } catch (e) { toast(guardErrorText(e, '防御设置加载失败')); }
}

async function guardSaveSettings() {
  const mode = (document.getElementById('guard-mode') || {}).value || 'log';
  const min = ((document.getElementById('guard-min-core') || {}).value || '').trim();
  try {
    const resp = await api('/v1/admin/native-menu/guard-settings', {
      method: 'POST', body: JSON.stringify({ mode: mode, min_core_version: min })
    });
    toast(resp.message || '防御设置已保存');
    await loadGuardSettings();
  } catch (e) { toast(guardErrorText(e, '保存失败')); }
}

async function loadGuardBuilds() {
  const body = document.getElementById('guard-builds-body');
  if (!body) return;
  try {
    const resp = await api('/v1/admin/native-menu/guard-builds');
    const rows = resp.data || [];
    const countEl = document.getElementById('guard-count-builds');
    if (countEl) countEl.textContent = String(rows.length);
    body.innerHTML = rows.map(function(b) {
      const active = b.status === 'active';
      const statusTag = active ? '<span class="tag acc">启用中</span>' : '<span class="tag bad">已撤销</span>';
      const action = active
        ? `<button class="btn sm ghost" onclick="guardSetStatus('${guardEsc(b.core_build_id)}','revoked')">撤销</button>`
        : `<button class="btn sm ghost" onclick="guardSetStatus('${guardEsc(b.core_build_id)}','active')">恢复</button>`;
      return `<tr>
        <td><code>${guardEsc(b.core_build_id)}</code></td>
        <td>${guardEsc(b.core_version || '—')}</td>
        <td>${(b.games || []).map(guardEsc).join('、') || '—'}</td>
        <td>${guardEsc(b.watermark || '—')}</td>
        <td>${statusTag}</td>
        <td class="muted">${escapeHtml(fmtLocal(b.created_at))}</td>
        <td class="muted">${escapeHtml(fmtLocal(b.last_seen_at))}</td>
        <td>${Number(b.request_count || 0)}</td>
        <td>${action}</td>
      </tr>`;
    }).join('') || '<tr><td colspan="9" class="empty">暂无核心构建（使用一键打包脚本发布后会自动登记）</td></tr>';
  } catch (e) {
    body.innerHTML = `<tr><td colspan="9" class="empty">${guardEsc(guardErrorText(e, '加载失败'))}</td></tr>`;
  }
}

async function guardSetStatus(coreBuildId, status) {
  if (status === 'revoked') {
    const ok = await confirmDialog({
      title: '确认撤销核心构建',
      message: '核心构建：' + coreBuildId + '。撤销后该构建的客户端握手和联网请求会被拒绝，无法再获取新配置；设备本地已有缓存不会立刻被清除。之后可以随时点「恢复」重新启用。',
      okText: '确认撤销',
      cancelText: '取消',
      danger: true
    });
    if (!ok) return;
  }
  try {
    const resp = await api('/v1/admin/native-menu/guard-builds/' + encodeURIComponent(coreBuildId) + '/status', {
      method: 'POST', body: JSON.stringify({ status: status })
    });
    toast(resp.message || '操作成功');
    await loadGuardSettings();
    await loadGuardBuilds();
    await loadGuardEvents();
    guardApplyTab();
  } catch (e) { toast(guardErrorText(e, '操作失败')); }
}

function guardEventsSearch() {
  guardEventsPage = 1;
  loadGuardEvents();
}

function guardEventsGo(page) {
  guardEventsPage = Math.max(1, page);
  loadGuardEvents();
}

async function loadGuardEvents() {
  const body = document.getElementById('guard-events-body');
  if (!body) return;
  const type = (document.getElementById('guard-event-type') || {}).value || '';
  const core = ((document.getElementById('guard-event-core') || {}).value || '').trim();
  const device = ((document.getElementById('guard-event-device') || {}).value || '').trim();
  const pager = document.getElementById('guard-events-pager');
  try {
    const params = new URLSearchParams({
      event_type: type, core_build_id: core, device_id: device,
      page: String(guardEventsPage), page_size: String(guardEventsSize)
    });
    const resp = await api('/v1/admin/native-menu/guard-events?' + params.toString());
    const rows = resp.data || [];
    const meta = resp.meta || {};
    guardEventsTotal = Number(meta.total || 0);
    const countEl = document.getElementById('guard-count-events');
    if (countEl) countEl.textContent = String(guardEventsTotal);
    body.innerHTML = rows.map(function(r) {
      return `<tr>
        <td class="muted">${escapeHtml(fmtLocal(r.created_at))}</td>
        <td>${guardEsc(guardEventTypeLabel(r.event_type))}</td>
        <td>${guardEsc(guardReasonLabel(r.reason))}</td>
        <td><code>${guardEsc(r.core_build_id || '—')}</code></td>
        <td><code>${guardEsc(r.device_id || '—')}</code></td>
        <td class="muted">${guardEsc(r.ip || '—')}</td>
        <td class="muted">${guardEsc(guardDetailLabel(r.detail))}</td>
      </tr>`;
    }).join('') || '<tr><td colspan="7" class="empty">暂无拦截或登记事件</td></tr>';
    if (pager) {
      const pages = Math.max(1, Math.ceil(guardEventsTotal / guardEventsSize));
      pager.innerHTML = `<span class="muted">共 ${guardEventsTotal} 条，第 ${guardEventsPage} / ${pages} 页</span>
        <button class="btn sm ghost" ${guardEventsPage <= 1 ? 'disabled' : ''} onclick="guardEventsGo(${guardEventsPage - 1})">上一页</button>
        <button class="btn sm ghost" ${guardEventsPage >= pages ? 'disabled' : ''} onclick="guardEventsGo(${guardEventsPage + 1})">下一页</button>`;
    }
  } catch (e) {
    body.innerHTML = `<tr><td colspan="7" class="empty">${guardEsc(guardErrorText(e, '加载失败'))}</td></tr>`;
  }
}
