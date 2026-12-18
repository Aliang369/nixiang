/* 管理后台 - 远程公告（新）：仅服务新版原生自绘 mod 菜单（mod-menu）。
   与旧「远程公告」(announcements.js / 旧 announcements 表) 完全隔离：
   - 字段：范围（全游戏/单游戏）、弹出方式（每次程序打开/每设备一次）、排序、开始/结束时间、标题、内容、倒计时（秒，默认 0）
   - 倒计时 0 = 显示固定按钮「我知道了」；>0 = 倒计时归零自动关闭蒙版
   - 游戏选择统一走 native_games 可搜索选择器（loadNativeGamesCatalog / gamePickerMarkup） */
let nativeAnnCache = [];
let anPage = 1;
const anPageSize = 20;
let anMeta = { total: 0, page: 1, page_size: 20 };

function onNativeAnnFilterChange() {
  anPage = 1;
  loadNativeAnnouncements();
}

function anToLocalInput(iso) {
  const d = parseServerTime(iso);
  if (!d) return '';
  const pad = n => String(n).padStart(2, '0');
  return `${d.getFullYear()}-${pad(d.getMonth() + 1)}-${pad(d.getDate())}T${pad(d.getHours())}:${pad(d.getMinutes())}`;
}

function anPopupLabel(v) {
  return v === 'once_device' ? '每设备一次' : '每次打开（程序）';
}

function nativeAnnWindowState(a, nowMs) {
  if (!a.enabled) return { showing: false, reason: '已停用' };
  const sT = parseServerTime(a.start_at)?.getTime() ?? null;
  const eT = parseServerTime(a.end_at)?.getTime() ?? null;
  if (sT !== null && nowMs < sT) return { showing: false, reason: '未到开始时间' };
  if (eT !== null && nowMs > eT) return { showing: false, reason: '已结束' };
  return { showing: true, reason: '' };
}

async function loadNativeAnnouncements() {
  try {
    await loadNativeGamesCatalog();
  } catch (e) { /* 游戏下拉失败不拦主列表 */ }
  const qs = new URLSearchParams();
  const q = document.getElementById('an-q')?.value.trim() || '';
  const gameId = getGamePickerValue('an-filter-game');
  const scope = document.getElementById('an-scope')?.value || '';
  const en = boolParam(document.getElementById('an-enabled')?.value || '');
  if (q) qs.set('q', q);
  if (gameId) qs.set('game_id', gameId);
  if (scope) qs.set('scope', scope);
  if (en) qs.set('enabled', en);
  qs.set('page', String(anPage));
  qs.set('page_size', String(anPageSize));
  try {
    const data = await api('/v1/admin/native-menu/announcements?' + qs.toString());
    nativeAnnCache = data.data || [];
    anMeta = data.meta || { total: nativeAnnCache.length, page: anPage, page_size: anPageSize };
    anPage = anMeta.page || anPage;
    const nowMs = data.server_time ? Number(data.server_time) * 1000 : Date.now();
    document.getElementById('an-body').innerHTML = nativeAnnCache.map(a => {
      const st = nativeAnnWindowState(a, nowMs);
      const cd = Number(a.countdown_seconds || 0);
      const cdText = cd > 0 ? `${cd} 秒` : '0（按钮）';
      const statusHtml = st.showing
        ? '<span class="tag ok">显示</span>'
        : '<span class="tag warn">未显示</span>' + (st.reason ? '<div class="muted">' + escapeHtml(st.reason) + '</div>' : '');
      return `
        <tr>
          <td><strong>${escapeHtml(a.title)}</strong><div class="muted">${escapeHtml(a.content).slice(0, 80)}</div></td>
          <td>${a.scope === 'global' ? '全游戏' : '单游戏'}${a.game_id ? '<div class="muted">' + escapeHtml(gameLabel(a.game_id)) + '</div>' : ''}</td>
          <td>${escapeHtml(anPopupLabel(a.popup_mode))}</td>
          <td>${Number(a.sort_order || 0)}</td>
          <td>${escapeHtml(cdText)}</td>
          <td>${a.start_at ? fmtLocal(a.start_at) : '<span class="muted">—</span>'}</td>
          <td>${a.end_at ? fmtLocal(a.end_at) : '<span class="muted">—</span>'}</td>
          <td>${statusHtml}</td>
          <td class="row-actions">
            <button class="btn sm ghost" onclick="openNativeAnnModalById(${a.id})">编辑</button>
            <button class="btn sm ghost" onclick="toggleNativeAnn(${a.id}, ${!a.enabled})">${a.enabled ? '停用' : '启用'}</button>
            <button class="btn sm danger" onclick="delNativeAnn(${a.id})">删</button>
          </td>
        </tr>`;
    }).join('') || '<tr><td colspan="9" class="empty">暂无公告或无匹配项</td></tr>';
    renderPager('an-pager', anMeta,
      `anPage=${anPage - 1};loadNativeAnnouncements()`,
      `anPage=${anPage + 1};loadNativeAnnouncements()`);
  } catch (e) {
    const body = document.getElementById('an-body');
    if (body) body.innerHTML = '<tr><td colspan="9" class="empty">' + escapeHtml(e.message || '加载失败') + '</td></tr>';
    toast(e.message);
  }
}

function updateNativeAnnPreview() {
  const title = document.getElementById('m-an-title')?.value || '';
  const content = document.getElementById('m-an-content')?.value || '';
  const cd = Math.max(0, parseInt(document.getElementById('m-an-countdown')?.value || '0', 10) || 0);
  const box = document.getElementById('m-an-preview');
  if (!box) return;
  const actions = cd > 0
    ? `<div class="ann-preview-actions"><span class="muted">${cd} 秒后自动关闭蒙版</span></div>`
    : '<div class="ann-preview-actions"><button class="btn sm ghost" type="button">我知道了</button></div>';
  box.innerHTML = `
    <div class="ann-preview-title">${escapeHtml(title) || '<span class="muted">标题预览</span>'}</div>
    <p class="ann-preview-body">${escapeHtml(content) || '内容预览…'}</p>
    ${actions}`;
}

function openNativeAnnModal(a) {
  const isEdit = !!(a && a.id);
  const popup = a?.popup_mode || 'every_open';
  openModal(`
    <h3>${isEdit ? '编辑公告（新）' : '发布公告（新）'}</h3>
    <div class="form-grid">
      <div><label>范围</label>
        <select id="m-an-scope" onchange="onNativeAnnScopeChange()">
          <option value="global" ${!a || a.scope === 'global' ? 'selected' : ''}>全游戏</option>
          <option value="game" ${a && a.scope === 'game' ? 'selected' : ''}>单游戏</option>
        </select></div>
      <div id="m-an-game-wrap"><label>游戏</label>${gamePickerMarkup('m-an-game', { kind: 'native_games', emptyLabel: '请选择游戏', allowEmpty: false, searchPlaceholder: '搜索游戏名 / game_id' })}</div>
      <div><label>弹出方式</label>
        <select id="m-an-popup">
          <option value="every_open" ${popup === 'every_open' ? 'selected' : ''}>每次打开（程序每次打开，同使用条款）</option>
          <option value="once_device" ${popup === 'once_device' ? 'selected' : ''}>每设备一次</option>
        </select></div>
      <div><label>排序（越小越先展示）</label>
        <input id="m-an-sort" type="number" step="1" value="${a?.sort_order ?? 0}" /></div>
      <div><label>开始时间（可选）</label>
        ${timePickerMarkup('m-an-start', { value: anToLocalInput(a?.start_at) })}</div>
      <div><label>结束时间（可选）</label>
        ${timePickerMarkup('m-an-end', { value: anToLocalInput(a?.end_at) })}</div>
      <div class="full"><label>标题</label>
        <input id="m-an-title" maxlength="128" value="${escapeHtml(a?.title || '')}" oninput="updateNativeAnnPreview()" /></div>
      <div class="full"><label>内容</label>
        <textarea id="m-an-content" maxlength="4000" oninput="updateNativeAnnPreview()">${escapeHtml(a?.content || '')}</textarea></div>
      <div><label>倒计时（秒，默认 0）</label>
        <input id="m-an-countdown" type="number" min="0" max="86400" step="1" value="${Number(a?.countdown_seconds || 0)}" oninput="updateNativeAnnPreview()" />
        <p class="muted" style="margin:6px 0 0">0 = 不启用倒计时，显示固定按钮「我知道了」；大于 0 = 弹出后倒计时，归零自动关闭蒙版</p></div>
      <div class="full"><label>预览</label>
        <div class="ann-preview" id="m-an-preview"></div>
        <p class="muted" style="margin:8px 0 0">客户端仅在进程首次同意「使用条款」后弹出，在主界面上方叠加蒙版；多条生效公告按排序一条关闭后再弹下一条。</p></div>
    </div>
    <div class="modal-actions">
      <button class="btn ghost" onclick="closeModal()">取消</button>
      <button class="btn" onclick="saveNativeAnn(${isEdit ? a.id : 'null'})">保存</button>
    </div>`);
  fillGameSelects();
  if (a?.game_id) setGamePickerValue('m-an-game', a.game_id, true);
  onNativeAnnScopeChange();
  updateNativeAnnPreview();
}

function openNativeAnnModalById(id) {
  const a = nativeAnnCache.find(x => Number(x.id) === Number(id));
  if (a) openNativeAnnModal(a);
}

function onNativeAnnScopeChange() {
  const scope = document.getElementById('m-an-scope')?.value;
  const wrap = document.getElementById('m-an-game-wrap');
  if (wrap) wrap.style.display = scope === 'game' ? '' : 'none';
  if (scope !== 'game') setGamePickerValue('m-an-game', '', true);
}

async function saveNativeAnn(id) {
  try {
    const scope = document.getElementById('m-an-scope').value;
    const gameId = scope === 'game' ? (getGamePickerValue('m-an-game') || '') : '';
    const title = document.getElementById('m-an-title').value.trim();
    const content = document.getElementById('m-an-content').value.trim();
    const countdownRaw = document.getElementById('m-an-countdown').value.trim();
    const countdown = countdownRaw === '' ? 0 : parseInt(countdownRaw, 10);
    const startIso = tpISOString('m-an-start');
    const endIso = tpISOString('m-an-end');
    if (scope === 'game' && !gameId) { toast('单游戏公告请选择游戏'); return; }
    if (!title || !content) { toast('请填写标题和内容'); return; }
    if (!Number.isFinite(countdown) || countdown < 0 || countdown > 86400) { toast('倒计时请填写 0~86400 的整数秒'); return; }
    if (startIso && endIso && new Date(endIso).getTime() < new Date(startIso).getTime()) { toast('结束时间不能早于开始时间'); return; }
    const body = {
      scope,
      game_id: scope === 'game' ? gameId : null,
      title,
      content,
      enabled: id ? undefined : true,
      sort_order: parseInt(document.getElementById('m-an-sort').value, 10) || 0,
      popup_mode: document.getElementById('m-an-popup').value,
      start_at: startIso,
      end_at: endIso,
      countdown_seconds: countdown,
    };
    if (!id) delete body.enabled;
    if (id) await api('/v1/admin/native-menu/announcements/' + id, { method: 'PATCH', body: JSON.stringify(body) });
    else await api('/v1/admin/native-menu/announcements', { method: 'POST', body: JSON.stringify(body) });
    closeModal();
    toast('已保存');
    loadNativeAnnouncements();
  } catch (e) {
    toast(e.message);
  }
}

async function toggleNativeAnn(id, enabled) {
  try {
    await api('/v1/admin/native-menu/announcements/' + id, { method: 'PATCH', body: JSON.stringify({ enabled }) });
    loadNativeAnnouncements();
  } catch (e) {
    toast(e.message);
  }
}

async function delNativeAnn(id) {
  if (!(await confirmDialog({ title: '删除公告（新）', message: '删除后新 mod 菜单不再展示该公告，确定删除？', okText: '删除', danger: true }))) return;
  try {
    await api('/v1/admin/native-menu/announcements/' + id, { method: 'DELETE' });
    loadNativeAnnouncements();
  } catch (e) {
    toast(e.message);
  }
}
