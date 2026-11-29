// 运行期直取菜单文案：调 bin.wb.WBText.get(i)，绕过 wbKeyPart() 的 native 密钥
Java.perform(function () {
    var T = null;
    try { T = Java.use('bin.wb.WBText'); } catch (e) { console.log('NO_CLASS ' + e); return; }
    var valid = false;
    try { valid = T.isValid(); } catch (e) {}
    console.log('isValid=' + valid);
    var lines = [];
    for (var i = 0; i < 146; i++) {
        var s = '';
        try { s = T.get(i); } catch (e) { s = '<ERR ' + e + '>'; }
        lines.push(i + '\t' + s);
    }
    console.log('WB_TEXT_BEGIN');
    console.log(lines.join('\n'));
    console.log('WB_TEXT_END');
});
