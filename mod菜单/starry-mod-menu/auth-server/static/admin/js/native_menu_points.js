/* 管理后台 - 积分消耗：原生菜单积分解锁功能的扣减日志。
   数据源：/v1/admin/native-menu/point-logs（native_menu_point_logs，与社区真实积分扣除一一对应）。 */
let nmPointsPage = 1, nmPointsSize = 20, nmPointsTotal = 0;

function onNmPointsGameFilterChange() {
  nmPointsSearch();
}

function nmPointsSearch() {
  nmPointsPage = 1;
  loadNativeMenuPointLogs();
}

function nmPointsGo(page) {
  nmPointsPage = Math.max(1, page);
  loadNativeMenuPointLogs();
}

async function loadNativeMenuPointLogs() {
  try { await loadNativeGamesCatalog(); } catch (e) { /* 游戏下拉失败不拦主列表 */ }
  const body = document.getElementById("nm-pt-body");
  if (!body) return;
  const qEl = document.getElementById("nm-pt-q");
  const q = qEl ? qEl.value : "";
  const gid = getGamePickerValue("nm-pt-game");
  const pager = document.getElementById("nm-pt-pager");
  try {
    const params = new URLSearchParams({ q: q.trim(), game_id: gid, page: String(nmPointsPage), page_size: String(nmPointsSize) });
    const resp = await api("/v1/admin/native-menu/point-logs?" + params.toString());
    const rows = resp.data || [];
    const meta = resp.meta || {};
    nmPointsTotal = Number(meta.total || 0);
    body.innerHTML = rows.map(function(r, i) {
      const mode = r.unlock_mode === "permanent" ? `<span class="tag acc">永久</span>`
        : (r.unlock_mode === "day" ? `<span class="tag warn">24 小时</span>` : escapeHtml(r.unlock_mode || "—"));
      return `<tr>
        <td>${(nmPointsPage - 1) * nmPointsSize + i + 1}</td>
        <td class="muted">${escapeHtml(fmtLocal(r.created_at))}</td>
        <td><div class="nm-pt-account">${escapeHtml(r.account_email || "—")}</div><div class="muted">UID ${Number(r.wp_user_id || 0)}</div></td>
        <td><div>${escapeHtml(r.game_name || r.game_id)}</div><div class="muted"><code>${escapeHtml(r.game_id)}</code></div></td>
        <td><div>${escapeHtml(r.feature_label || r.feature_key)}</div><div class="muted"><code>${escapeHtml(r.feature_key)}</code></div></td>
        <td>${mode}</td>
        <td><strong class="nm-pt-cost">${Number(r.cost || 0)}</strong></td>
        <td class="muted">${Number(r.points_before || 0)} → ${Number(r.points_after || 0)}</td>
      </tr>`;
    }).join("") || `<tr><td colspan="8" class="empty">暂无积分消耗记录</td></tr>`;
    if (pager) {
      const pages = Math.max(1, Math.ceil(nmPointsTotal / nmPointsSize));
      pager.innerHTML = `<span class="muted">共 ${nmPointsTotal} 条 · 第 ${nmPointsPage} / ${pages} 页</span>
        <button class="btn sm ghost" ${nmPointsPage <= 1 ? "disabled" : ""} onclick="nmPointsGo(${nmPointsPage - 1})">上一页</button>
        <button class="btn sm ghost" ${nmPointsPage >= pages ? "disabled" : ""} onclick="nmPointsGo(${nmPointsPage + 1})">下一页</button>`;
    }
  } catch (e) {
    body.innerHTML = `<tr><td colspan="8" class="empty">${escapeHtml(e.message || "加载失败")}</td></tr>`;
    toast(e.message);
  }
}
