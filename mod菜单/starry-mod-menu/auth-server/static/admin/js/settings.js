/* 管理后台 - 账号安全（修改密码弹窗，从后台设置页迁入账号菜单，2026-09-21）
   依赖：core.js 等在前。 */
    /* -------- 修改密码（账号下拉菜单弹窗） -------- */
    function openPasswordModal() {
      openModal(`
        <h3>修改密码</h3>
        <p class="sub">修改成功后需重新登录</p>
        <div class="field">
          <label for="pw-old">原密码</label>
          <input id="pw-old" type="password" autocomplete="current-password" />
        </div>
        <div class="field" style="margin-top:12px">
          <label for="pw-new">新密码（至少 6 位）</label>
          <input id="pw-new" type="password" autocomplete="new-password" />
        </div>
        <div class="field" style="margin-top:12px">
          <label for="pw-new2">确认新密码</label>
          <input id="pw-new2" type="password" autocomplete="new-password" />
        </div>
        <div class="modal-actions">
          <button class="btn ghost" onclick="closeModal()">取消</button>
          <button class="btn" onclick="changePassword()">保存新密码</button>
        </div>`);
    }

    async function changePassword() {
      try {
        const old_password = document.getElementById('pw-old').value;
        const new_password = document.getElementById('pw-new').value;
        const new2 = document.getElementById('pw-new2').value;
        if (new_password.length < 6) { toast('新密码至少 6 位'); return; }
        if (new_password !== new2) { toast('两次新密码不一致'); return; }
        await api('/v1/admin/change-password', { method: 'POST', body: JSON.stringify({ old_password, new_password }) });
        toast('密码已更新，请重新登录');
        // 改密成功直接退出，无需再走退出确认弹窗
        setTimeout(doLogout, 800);
      } catch (e) { toast(e.message); }
    }

    /* -------- 后台设置：使用条款配置（2026-12-18） -------- */
    let termsDefaults = null;

    function termsSetVals(data) {
      const d = data || {};
      const lines = Array.isArray(d.lines) ? d.lines : [];
      document.getElementById('terms-title').value = d.title || '';
      document.getElementById('terms-subtitle').value = d.subtitle || '';
      document.getElementById('terms-highlight').value = d.highlight || '';
      document.getElementById('terms-body').value = lines.join('\n');
      document.getElementById('terms-email').value = d.email || '';
      termsRenderPreview();
    }

    function termsRenderPreview() {
      const titleEl = document.getElementById('terms-preview-title');
      if (!titleEl) return;
      const title = document.getElementById('terms-title').value.trim() || '星光游戏社区-条款';
      const subtitle = document.getElementById('terms-subtitle').value.trim();
      const highlight = document.getElementById('terms-highlight').value.trim();
      const email = document.getElementById('terms-email').value.trim();
      const lines = document.getElementById('terms-body').value.split(/\r?\n/).map(function(s) { return s.trim(); }).filter(Boolean);
      titleEl.textContent = title;
      document.getElementById('terms-preview-subtitle').textContent = subtitle;
      let html = '';
      if (highlight) html += '<div class="terms-preview-line hl">' + escapeHtml(highlight) + '</div>';
      lines.forEach(function(line) { html += '<div class="terms-preview-line">' + escapeHtml(line) + '</div>'; });
      if (email) html += '<div class="terms-preview-line email">联系邮箱：' + escapeHtml(email) + '</div>';
      document.getElementById('terms-preview-lines').innerHTML = html || '<div class="terms-preview-empty">暂无条款正文</div>';
    }

    async function loadTermsSettings() {
      try {
        const resp = await api('/v1/admin/native-menu/terms');
        termsDefaults = resp.defaults || resp.data || null;
        termsSetVals(resp.data || {});
      } catch (e) { toast(e.message || '使用条款配置加载失败'); }
    }

    function termsResetDefaults() {
      const d = termsDefaults || {
        title: '星光游戏社区-条款',
        subtitle: '请勿破坏游戏平衡-仅供内部测试-违规后果自负',
        highlight: '此程序仅供交流学习',
        lines: ['请不要拿此程序做一些违法的事情', '包括但不限于，如贩卖，非法传播等', '否则与作者和星光游戏社区无关，后果自行负责', '如游戏官方想要游戏BUG', '免费拿到修复方案请联系我们'],
        email: '9484571@qq.com'
      };
      termsSetVals(d);
      toast('已填入默认文案，点击「保存配置」后生效');
    }

    async function termsSave() {
      const title = document.getElementById('terms-title').value.trim();
      const subtitle = document.getElementById('terms-subtitle').value.trim();
      const highlight = document.getElementById('terms-highlight').value.trim();
      const email = document.getElementById('terms-email').value.trim();
      const lines = document.getElementById('terms-body').value.split(/\r?\n/).map(function(s) { return s.trim(); }).filter(Boolean);
      if (!title) { toast('请填写标题'); return; }
      if (!highlight) { toast('请填写首行强调文案'); return; }
      if (!lines.length) { toast('请至少填写一条条款正文'); return; }
      if (lines.length > 8) { toast('条款正文最多 8 行'); return; }
      if (!email) { toast('请填写联系邮箱'); return; }
      try {
        const resp = await api('/v1/admin/native-menu/terms', {
          method: 'POST',
          body: JSON.stringify({ title: title, subtitle: subtitle, highlight: highlight, lines: lines, email: email })
        });
        if (resp.defaults) termsDefaults = resp.defaults;
        if (resp.data) termsSetVals(resp.data);
        toast(resp.message || '使用条款配置已保存');
      } catch (e) { toast(e.message || '保存失败'); }
    }
