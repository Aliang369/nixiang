#!/usr/bin/env python3
"""离线回归设备绑定、卸载阻断和预检结果；所有外部设备命令均由替身接管。"""
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parent))
import precheck_result as receipt
import session_stats

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]


def shell_function(source, name):
    start = source.index(name + '() {')
    return source[start:source.index('\n}', start) + 3]


class WorkflowSafetyTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix='workflow-safety-', dir=ROOT / '.tmp')
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.common = self.root / '04_scripts/_common'
        self.common.mkdir(parents=True)
        self.bin = self.root / 'bin'
        self.bin.mkdir()
        for name in ('post_install_precheck.sh', 'precheck_result.py'):
            shutil.copy2(HERE / name, self.common / name)
        self.log = self.root / 'device-calls'
        self.source = (HERE / 'post_install_precheck.sh').read_text(encoding='utf-8')
        self.env = os.environ.copy()
        self.env.pop('BASH_ENV', None)
        self.env.pop('ENV', None)
        self.env.update(TEST_ROOT=self.root.as_posix(), PYTHONUTF8='1',
                        PYTHONDONTWRITEBYTECODE='1', MSYS_NO_PATHCONV='1')
        self.tool('adb', r'''#!/usr/bin/env bash
printf '%s\n' "$*" >> "$TEST_ROOT/device-calls"
case "$*" in
  *get-state) printf 'device\n' ;;
  *'shell pm path '*) printf 'package:/synthetic/base.apk\n' ;;
  *'exec logcat '*)
    if [ "${FAKE_MODE:-pass}" = pass ]; then printf 'StarryApp loaded\n'; fi
    printf 'native menu shown\n' ;;
  *'shell cat /data/local/tmp/'*) printf '900001\n' ;;
  *'shell pidof '*) printf '123\n' ;;
  *'shell command -v monkey'*) printf '/synthetic/monkey\n' ;;
esac
exit 0
''')
        self.tool('date', r'''#!/usr/bin/env bash
if [ "$1" = +%s ]; then
  n=0
  [ ! -f "$TEST_ROOT/clock" ] || read -r n < "$TEST_ROOT/clock"
  n=$((n + 20))
  printf '%s\n' "$n" > "$TEST_ROOT/clock"
  printf '%s\n' "$n"
else
  printf '20000101_000000\n'
fi
''')
        self.tool('sleep', '#!/usr/bin/env bash\npython3 -B -c "import time; time.sleep(0.01)"\n')

    def tool(self, name, text):
        path = self.bin / name
        path.write_text(text, encoding='utf-8', newline='\n')
        path.chmod(0o755)

    def run_script(self, path, *args, mode='pass'):
        return subprocess.run(
            ['bash', '--noprofile', '--norc', '-c',
             'fixture_bin=$1; shift; '
             'case "$fixture_bin" in [A-Za-z]:/*) '
             'fixture_bin=$(cygpath -u "$fixture_bin") || exit 97 ;; esac; '
             'PATH="$fixture_bin:$PATH"; export PATH; '
             'for tool in adb date sleep; do '
             '[ "$(command -v "$tool")" = "$fixture_bin/$tool" ] || exit 97; '
             'done; exec bash "$@"',
             'fixture', self.bin.as_posix(), str(path), *map(str, args)],
            cwd=self.root, env=dict(self.env, FAKE_MODE=mode),
            text=True, encoding='utf-8', errors='replace', capture_output=True, timeout=20)

    def precheck(self, *args, mode='pass'):
        return self.run_script(self.common / 'post_install_precheck.sh',
                               '--game', 'Demo', '--pkg', 'com.example.demo',
                               '--idle-min', '0', *args, mode=mode)

    def fixture_script(self, name, content):
        path = self.root / name
        path.write_text(content, encoding='utf-8', newline='\n')
        return path

    def binding(self, serial='emulator-fixture'):
        target = self.root / 'target.txt'
        target.write_text(serial + '\n', encoding='utf-8')
        stamp = self.root / 'installed.txt'
        stamp.write_text('0' * 32 + ' fixture\nserial=' + serial +
                         '\npackage=com.example.demo\n', encoding='utf-8')
        return target, stamp

    def result(self, output):
        return next(json.loads(line) for line in output.splitlines()
                    if line.startswith('{') and 'schema_version' in line)

    def test_active_quit_never_reports_completion(self):
        for loaded, shown in ((0, 0), (1, 1)):
            with self.subTest(loaded=loaded, shown=shown):
                script = self.fixture_script('quit.sh',
                    f'OUT=offline\nso_ok={loaded}; shown_ok={shown}\n' +
                    shell_function(self.source, 'say_downgrade_a') +
                    '\nsay_downgrade_a USER_REQUESTED\n')
                result = self.run_script(script)
                self.assertEqual(result.returncode, 5, result.stdout + result.stderr)
                self.assertNotIn('PASS_TO_HUMAN', result.stdout)

    def test_missing_target_and_help_do_not_call_device(self):
        result = self.precheck()
        self.assertEqual(result.returncode, 3, result.stdout + result.stderr)
        self.assertEqual(self.result(result.stdout)['status'], 'BLOCKED')
        self.assertFalse(self.log.exists())
        help_result = self.run_script(self.common / 'post_install_precheck.sh', '--help')
        self.assertEqual(help_result.returncode, 0)
        self.assertFalse(self.log.exists())

    def test_target_mismatch_and_legacy_stamp_block_before_adb(self):
        target, stamp = self.binding()
        result = self.precheck('--serial', 'other-target', '--serial-file', target,
                               '--install-stamp', stamp)
        self.assertEqual(result.returncode, 3, result.stdout + result.stderr)
        self.assertFalse(self.log.exists())
        stamp.write_text('0' * 32 + ' historical\n', encoding='utf-8')
        result = self.precheck('--serial-file', target, '--install-stamp', stamp)
        self.assertEqual(result.returncode, 3, result.stdout + result.stderr)
        self.assertFalse(self.log.exists())

    def test_complete_precheck_and_missing_load_control(self):
        target, stamp = self.binding()
        latest = self.root / 'latest-result.json'
        for mode, expected in (('pass', 0), ('missing-load', 5)):
            with self.subTest(mode=mode):
                result = self.precheck('--serial-file', target, '--install-stamp', stamp,
                                       '--result-file', latest, mode=mode)
                self.assertEqual(result.returncode, expected, result.stdout + result.stderr)
                record = self.result(result.stdout)
                self.assertEqual(record['status'], 'PASS' if expected == 0 else 'NOT_PROVEN')
                self.assertEqual(json.loads(latest.read_text(encoding='utf-8')), record)
                self.assertEqual(record['next']['human_test_allowed'], expected == 0)
                self.assertEqual('PASS_TO_HUMAN' in result.stdout, expected == 0)
                self.assertIn(f'PRECHECK_RC={expected}', result.stdout)
                calls = self.log.read_text(encoding='utf-8').splitlines()
                self.assertTrue(calls)
                self.assertTrue(all(line.startswith('-s emulator-fixture ') for line in calls))
                self.assertTrue(list((self.root / '13_scratch/com.example.demo').glob('*/result.json')))

    def test_receipt_write_failure_never_prints_pass(self):
        out = self.root / 'out'
        out.mkdir()
        (out / 'result.json').mkdir()
        log = self.root / 'observed.log'
        log.write_text('synthetic observation\n', encoding='utf-8')
        script = self.fixture_script('write-failure.sh',
            'SCRIPT_DIR=' + json.dumps(self.common.as_posix()) + '\nOUT=' +
            json.dumps(out.as_posix()) + '\nLOG=' + json.dumps(log.as_posix()) +
            '\nGAME=Demo; PKG=com.example.demo; SERIAL=fixture\n' +
            'so_ok=1; shown_ok=1; OBSERVATION_COMPLETE=1\n' +
            shell_function(self.source, 'precheck_exit') + '\ntrap precheck_exit EXIT\nexit 0\n')
        result = self.run_script(script)
        self.assertEqual(result.returncode, 6, result.stdout + result.stderr)
        self.assertNotIn('PASS_TO_HUMAN', result.stdout)
        self.assertNotIn('现可按已确认范围', result.stdout)
        self.assertIn('PRECHECK_RC=6', result.stdout)

    def test_receipt_rejects_missing_required_evidence(self):
        log = self.root / 'runtime.log'
        log.write_text('synthetic\n', encoding='utf-8')
        facts = dict(loaded=True, shown=True, observation_complete=True,
                     hook_required=False, hook_hit=False, auth_required=False, auth_ok=False)
        for missing in ('loaded', 'shown', 'observation_complete'):
            with self.subTest(missing=missing), self.assertRaises(ValueError):
                receipt.build_result('Demo', 'com.example.demo', 'fixture', 0,
                                     dict(facts, **{missing: False}), str(log))
        for required, observed in (('hook_required', 'hook_hit'), ('auth_required', 'auth_ok')):
            with self.subTest(required=required), self.assertRaises(ValueError):
                receipt.build_result('Demo', 'com.example.demo', 'fixture', 0,
                                     dict(facts, **{required: True, observed: False}), str(log))
        record = receipt.build_result('Demo', 'com.example.demo', 'fixture', 5, facts, str(log))
        self.assertFalse(record['next']['human_test_allowed'])

    def test_session_output_uses_utf8_bytes(self):
        text = '中文 observation'
        events = [
            {'type': 'tool/call', 'data': {'callId': 'read-1', 'name': 'read',
                                          'arguments': '{}', 'turn': 1}},
            {'type': 'tool/result', 'data': {'toolCallId': 'read-1', 'message': {
                'content': [{'type': 'text', 'text': text}]}}},
        ]
        path = self.root / 'session.jsonl'
        path.write_text('\n'.join(json.dumps(event, ensure_ascii=False) for event in events),
                        encoding='utf-8')
        _, _, results, _, _, _ = session_stats.load(str(path))
        self.assertEqual(results['read-1'][0], len(text.encode('utf-8')))
        self.assertGreater(results['read-1'][0], len(text))

    def test_duplicate_binding_fields_are_rejected(self):
        target, stamp = self.binding()
        with stamp.open('a', encoding='utf-8') as stream:
            stream.write('serial=emulator-fixture\n')
        with self.assertRaises(ValueError):
            receipt.bound_serial(target, stamp, '', 'com.example.demo')

    def test_install_failure_never_reuses_historical_uninstall_switch(self):
        paths = [
            ROOT / '04_scripts/苍翼混沌效应/cyhdxy_install.sh',
            ROOT / '04_scripts/遇见/yujian_install.sh',
            ROOT / '04_scripts/山海幻境/shhj_install.sh',
            ROOT / 'mod-menu/mod-menu-games/zhmr/scripts/install_zhmr.sh',
        ]
        for path in paths:
            source = path.read_text(encoding='utf-8')
            start = source.index('if ! printf' if path.name == 'cyhdxy_install.sh' else 'if ! adb')
            end_marker = '\nbash "$NIXIANG/04_scripts/_common/verify_installed_apk.sh"'
            if path.name == 'install_zhmr.sh':
                end_marker = '\necho "[install] 校验设备包与本地一致"'
            branch = source[start:source.index(end_marker, start)]
            for failed in (True, False):
                with self.subTest(path=path.name, failed=failed):
                    failure = 'Failure [INSTALL_FAILED_UPDATE_INCOMPATIBLE]' if failed else 'Success'
                    script = self.fixture_script('install-branch.sh',
                        'SERIAL=fixture; PKG=com.example.demo; APK_PUSH=synthetic.apk\n' +
                        'CYHDXY_ALLOW_UNINSTALL=1; YUJIAN_ALLOW_UNINSTALL=1; SHHJ_ALLOW_UNINSTALL=1\n' +
                        'INSTALL_OUT=' + json.dumps(failure) + '\n' +
                        'adb() { printf "CALL:%s\\n" "$*"; return ' + str(int(failed)) + '; }\n' +
                        branch + '\n')
                    result = self.run_script(script)
                    self.assertEqual(result.returncode, 3 if failed else 0, result.stdout + result.stderr)
                    self.assertNotIn(' uninstall ', result.stdout)
                    self.assertNotIn('rm -rf', result.stdout)


if __name__ == '__main__':
    unittest.main()
