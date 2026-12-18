<?php
// CLI helper for the Starlight auth API: native community account registration.
// Reads one JSON object from STDIN, prints one JSON object to STDOUT.
// Not reachable over HTTP (CLI only). Never accept credentials via argv.
if (PHP_SAPI !== 'cli') { http_response_code(404); exit; }

// WordPress wp-settings.php runs in global scope and uses common names like $action / $in.
// Keep the raw request in a constant so it survives the require.
define('STARRY_CLI_INPUT', (string)stream_get_contents(STDIN));
$starry_cli_env = json_decode(STARRY_CLI_INPUT, true);
if (!is_array($starry_cli_env)) {
    echo json_encode(array('ok' => false, 'code' => 'bad_request', 'message' => '请求格式错误'), JSON_UNESCAPED_UNICODE);
    exit(0);
}
$starry_cli_load = getenv('STARRY_WP_LOAD');
if (!$starry_cli_load) { $starry_cli_load = '/www/wwwroot/154_94_232_231/wp-load.php'; }
if (!is_file($starry_cli_load)) {
    echo json_encode(array('ok' => false, 'code' => 'unavailable', 'message' => '社区服务暂不可用'), JSON_UNESCAPED_UNICODE);
    exit(0);
}
if (!empty($starry_cli_env['ip']) && is_string($starry_cli_env['ip'])) { $_SERVER['REMOTE_ADDR'] = $starry_cli_env['ip']; }
require $starry_cli_load;

function starry_wp_out($ok, $extra = array()) {
    echo json_encode(array_merge(array('ok' => (bool)$ok), $extra), JSON_UNESCAPED_UNICODE);
    exit(0);
}

$starry_cli_req = json_decode(STARRY_CLI_INPUT, true);
$starry_cli_action = isset($starry_cli_req['action']) ? (string)$starry_cli_req['action'] : '';

if ($starry_cli_action === 'send_code') {
    $starry_mail = isset($starry_cli_req['email']) ? trim((string)$starry_cli_req['email']) : '';
    $starry_code = isset($starry_cli_req['code']) ? trim((string)$starry_cli_req['code']) : '';
    if ($starry_mail === '' || $starry_code === '') { starry_wp_out(false, array('code' => 'invalid', 'message' => '参数错误')); }
    $starry_showname = function_exists('_pz') ? (string)_pz('mail_showname') : '';
    if ($starry_showname === '') { $starry_showname = '星光游戏'; }
    $starry_prefix = function_exists('_pz') ? (string)_pz('mail_title_prefix') : '';
    $starry_subject = $starry_prefix . '【' . $starry_showname . '】注册验证码';
    $starry_html = '<div style="font-size:14px;color:#333;line-height:1.7;">'
        . '<p>您正在星光游戏社区注册账号，本次验证码为：</p>'
        . '<p style="font-size:30px;font-weight:bold;color:#3095f1;letter-spacing:2px;">' . esc_html($starry_code) . '</p>'
        . '<p>验证码 5 分钟内有效。如非本人操作，请忽略此邮件。</p>'
        . '</div>';
    $starry_sent = wp_mail($starry_mail, $starry_subject, $starry_html, array('Content-Type: text/html; charset=UTF-8'));
    if (!$starry_sent) { starry_wp_out(false, array('code' => 'mail_failed', 'message' => '验证码发送失败，请稍后重试')); }
    starry_wp_out(true);
}

if ($starry_cli_action === 'create_user') {
    $starry_user = isset($starry_cli_req['username']) ? trim((string)$starry_cli_req['username']) : '';
    $starry_mail = isset($starry_cli_req['email']) ? trim((string)$starry_cli_req['email']) : '';
    $starry_pass = isset($starry_cli_req['password']) ? (string)$starry_cli_req['password'] : '';
    if ($starry_user === '' || $starry_mail === '' || $starry_pass === '') { starry_wp_out(false, array('code' => 'invalid', 'message' => '参数错误')); }
    if (username_exists($starry_user)) { starry_wp_out(false, array('code' => 'username_taken', 'message' => '用户名已被注册')); }
    if (email_exists($starry_mail)) { starry_wp_out(false, array('code' => 'email_taken', 'message' => '该邮箱已注册，请登录')); }
    $starry_uid = wp_create_user($starry_user, $starry_pass, $starry_mail);
    if (is_wp_error($starry_uid)) {
        $starry_msg = wp_strip_all_tags($starry_uid->get_error_message());
        if ($starry_msg === '' || preg_match('/[A-Za-z]{4,}/', $starry_msg)) { $starry_msg = '注册失败，请稍后重试'; }
        starry_wp_out(false, array('code' => (string)$starry_uid->get_error_code(), 'message' => $starry_msg));
    }
    starry_wp_out(true, array('user_id' => (int)$starry_uid));
}

if ($starry_cli_action === 'deduct_points' || $starry_cli_action === 'refund_points') {
    $starry_uid  = isset($starry_cli_req['user_id']) ? (int)$starry_cli_req['user_id'] : 0;
    $starry_cost = isset($starry_cli_req['cost']) ? (int)$starry_cli_req['cost'] : 0;
    if ($starry_uid <= 0 || $starry_cost <= 0) { starry_wp_out(false, array('code' => 'invalid', 'message' => '参数错误')); }
    if (!function_exists('zibpay_update_user_points') || !function_exists('zibpay_get_user_points')) {
        starry_wp_out(false, array('code' => 'unavailable', 'message' => '社区积分服务暂不可用'));
    }
    $starry_before = (int) zibpay_get_user_points($starry_uid);
    $starry_delta  = ($starry_cli_action === 'deduct_points') ? -$starry_cost : $starry_cost;
    if ($starry_cli_action === 'deduct_points' && $starry_before < $starry_cost) {
        starry_wp_out(false, array('code' => 'insufficient_points', 'message' => '积分不足', 'balance' => $starry_before));
    }
    $starry_ok = zibpay_update_user_points($starry_uid, array(
        'value' => $starry_delta,
        'type'  => ($starry_cli_action === 'deduct_points') ? 'mod_unlock' : 'mod_unlock_refund',
        'desc'  => ($starry_cli_action === 'deduct_points') ? '星光菜单积分解锁' : '星光菜单积分解锁补偿',
    ));
    if (!$starry_ok) { starry_wp_out(false, array('code' => 'save_failed', 'message' => '社区积分变动失败')); }
    $starry_after = (int) zibpay_get_user_points($starry_uid);
    starry_wp_out(true, array('before' => $starry_before, 'after' => $starry_after));
}

starry_wp_out(false, array('code' => 'bad_action', 'message' => '不支持的操作'));
