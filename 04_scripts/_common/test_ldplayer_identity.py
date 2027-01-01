#!/usr/bin/env python3
"""雷电身份和设备占用的隔离回归；不执行真实控制台或 ADB。"""
import concurrent.futures
import copy
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest import mock

import ldplayer_identity as identity
import workspace_coord as coord
import pipeline_contract as contract

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
BOOT1 = '11111111-1111-4111-8111-111111111111'
BOOT2 = '22222222-2222-4222-8222-222222222222'


class DeviceIdentityTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix='device-identity-', dir=ROOT / '.tmp')
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.console = self.root / 'ldconsole.exe'
        self.console.write_bytes(b'not executable: fixture only')
        self.console.with_name('adb.exe').write_bytes(b'not executable: fixture only')
        self.calls = []
        self.environment = mock.patch.dict(os.environ, {}, clear=False)
        self.environment.start()
        self.addCleanup(self.environment.stop)
        os.environ.pop('NIXIANG_CLAIMS_DIR', None)
        host = mock.patch.object(identity.socket, 'gethostname', return_value='fixture-host')
        host.start()
        self.addCleanup(host.stop)

    def runner(self, argv):
        self.calls.append(argv)
        if argv[-1] == 'list2':
            return ('0,Stopped,0,0,0,-1,-1,1600,900,240\n'
                    '1,One,10,20,1,100,200,1600,900,240\n'
                    '2,Two,11,21,1,101,201,1600,900,240')
        if '--command' in argv:
            index = int(argv[argv.index('--index') + 1])
            if argv[-1] == 'get-serialno':
                return {1: 'emulator-5556', 2: 'emulator-5558'}[index]
            self.assertEqual(argv[-1], 'shell cat /proc/sys/kernel/random/boot_id')
            return {1: BOOT1, 2: BOOT2}[index]
        target = argv[argv.index('-s') + 1]
        if argv[-1] == 'get-state':
            return 'device'
        self.assertEqual(argv[-3:], ['shell', 'cat', '/proc/sys/kernel/random/boot_id'])
        return {'emulator-5556': BOOT1, '127.0.0.1:5557': BOOT1, 'emulator-5558': BOOT2}[target]

    def observe(self, index=1, **kwargs):
        return identity.observe(self.console, index, runner=self.runner, **kwargs)

    @unittest.skipUnless(os.name == 'nt', 'Windows 原生代码页回归')
    def test_native_console_encoding_under_utf8_python(self):
        raw = '1,雷电模拟器,10,20,1,100,200'.encode('mbcs')
        result = subprocess.CompletedProcess(['fixture'], 0, raw, b'')
        with mock.patch.object(identity.subprocess, 'run', return_value=result):
            text = identity.read_command(['fixture'])
        self.assertEqual(identity.parse_instances(text)[1]['title'], '雷电模拟器')

    def test_aliases_share_resource_but_instances_do_not(self):
        first = self.observe()
        alias = self.observe(serial='127.0.0.1:5557')
        second = self.observe(2)
        self.assertEqual(first['facts']['resource_key'], alias['facts']['resource_key'])
        self.assertNotEqual(first['facts']['resource_key'], second['facts']['resource_key'])
        self.assertEqual(first['facts']['boot_id'], alias['facts']['boot_id'])
        self.assertFalse(first['next']['operation_authorized'])
        self.assertTrue(all('launch' not in argv and 'connect' not in argv for argv in self.calls))

    def test_physical_device_and_stopped_instance_never_queried(self):
        with self.assertRaises(identity.IdentityError):
            self.observe(serial='physical-fixture')
        self.assertEqual(self.calls, [])
        with self.assertRaises(identity.IdentityError):
            self.observe(0)
        self.assertEqual(len(self.calls), 1)

    def test_target_mismatch_fails(self):
        with self.assertRaisesRegex(identity.IdentityError, '启动标识不一致'):
            self.observe(serial='emulator-5558')

    def test_restart_during_observation_fails(self):
        boot_reads = 0
        def changing(argv):
            nonlocal boot_reads
            result = self.runner(argv)
            if '--command' in argv and argv[-1].startswith('shell cat'):
                boot_reads += 1
                if boot_reads == 2:
                    return BOOT2
            return result
        with self.assertRaisesRegex(identity.IdentityError, '重启或发生变化'):
            identity.observe(self.console, 1, runner=changing)

    def test_duplicate_instances_and_malformed_list_fail(self):
        for text in ('1,short', '1,One,0,0,1,1,2\n1,Again,0,0,1,3,4',
                     '1,One,0,0,1,-1,-1', ''):
            with self.subTest(text=text), self.assertRaises(identity.IdentityError):
                identity.parse_instances(text)
        with self.assertRaises(identity.IdentityError):
            identity.observe_many(self.console, [1, 1], runner=self.runner)
        rows = identity.observe_many(self.console, [1, 2], runner=self.runner)
        self.assertEqual(len(rows), 2)
        def cloned(argv):
            value = self.runner(argv)
            return BOOT1 if value == BOOT2 else value
        with self.assertRaisesRegex(identity.IdentityError, '同一运行身份'):
            identity.observe_many(self.console, [1, 2], runner=cloned)

    def test_claim_check_release_and_other_owner(self):
        observation = self.observe()
        first = coord.update_device_claim(self.root, 'one', observation)
        self.assertFalse(first['next']['operation_authorized'])
        alias = self.observe(serial='127.0.0.1:5557')
        with self.assertRaises(coord.Busy):
            coord.update_device_claim(self.root, 'two', alias)
        with self.assertRaises(coord.Busy):
            coord.release_device_claim(self.root, 'two', first['facts']['resource_key'])
        checked = coord.update_device_claim(self.root, 'one', alias, 'check')
        self.assertEqual(checked['status'], 'PASS')
        coord.release_device_claim(self.root, 'one', first['facts']['resource_key'])
        with self.assertRaises(coord.Busy):
            coord.update_device_claim(self.root, 'one', observation, 'check')
        coord.update_device_claim(self.root, 'two', alias)

    def test_restart_does_not_steal_or_refresh_claim(self):
        observation = self.observe()
        coord.update_device_claim(self.root, 'one', observation)
        changed = copy.deepcopy(observation)
        changed['facts']['boot_id'] = BOOT2
        for owner in ('one', 'two'):
            with self.subTest(owner=owner), self.assertRaises(coord.Busy):
                coord.update_device_claim(self.root, owner, changed)
        key = observation['facts']['resource_key']
        coord.release_device_claim(self.root, 'one', key)
        coord.update_device_claim(self.root, 'one', changed)

    def test_different_instances_can_be_claimed_independently(self):
        coord.update_device_claim(self.root, 'one', self.observe(1))
        coord.update_device_claim(self.root, 'two', self.observe(2))
        self.assertEqual(len(coord.device_records(coord.registry(self.root))), 2)

    def test_same_boot_under_different_key_is_ambiguous(self):
        first, second = self.observe(1), self.observe(2)
        coord.update_device_claim(self.root, 'one', first)
        second['facts']['boot_id'] = first['facts']['boot_id']
        with self.assertRaisesRegex(coord.Busy, '相同启动身份'):
            coord.update_device_claim(self.root, 'two', second)

    def test_corrupt_claim_is_not_overwritten(self):
        observation = self.observe()
        coord.update_device_claim(self.root, 'one', observation)
        path = next(coord.registry(self.root).glob('nx-device-*.json'))
        path.write_text('{}', encoding='utf-8')
        with self.assertRaises(coord.Busy):
            coord.update_device_claim(self.root, 'one', observation)
        self.assertEqual(path.read_text(), '{}')

    def test_stage_checks_current_claim_without_granting_it(self):
        serial_file = self.root / 'serial.txt'
        serial_file.write_text('emulator-5556', encoding='utf-8')
        stage = {'device_claim': {'serial_file': 'serial.txt'}}
        with self.assertRaises(ValueError):
            contract.require_device_claim(stage, self.root, self.root, environ={})
        env = {'NIXIANG_SESSION': 'one', 'NIXIANG_LDPLAYER_CONSOLE': str(self.console),
               'NIXIANG_LDPLAYER_INDEX': '1'}
        observation = self.observe()
        with mock.patch.object(identity, 'observe', return_value=observation) as observe:
            with self.assertRaises(coord.Busy):
                contract.require_device_claim(stage, self.root, self.root, environ=env)
            coord.update_device_claim(self.root, 'one', observation)
            contract.require_device_claim(stage, self.root, self.root, environ=env)
            self.assertEqual(observe.call_count, 2)
            with self.assertRaises(coord.Busy):
                contract.require_device_claim(stage, self.root, self.root,
                                              environ=dict(env, NIXIANG_SESSION='two'))

    def test_process_race_has_one_owner(self):
        observation = self.observe()
        coord.local(self.root)
        program = (
            'import json,sys; from pathlib import Path; '
            'sys.path.insert(0,sys.argv[1]); import workspace_coord as c; '
            'root=Path(sys.argv[2]); observation=json.loads(sys.argv[4]); '
            '\ntry: c.update_device_claim(root,sys.argv[3],observation)\n'
            'except c.Busy: sys.exit(3)\n')
        env = dict(os.environ, PYTHONUTF8='1', PYTHONDONTWRITEBYTECODE='1')
        def claim(owner):
            return subprocess.run([sys.executable, '-B', '-c', program, str(HERE),
                                   str(self.root), owner, json.dumps(observation)],
                                  env=env, capture_output=True, timeout=10).returncode
        with concurrent.futures.ThreadPoolExecutor(2) as pool:
            results = list(pool.map(claim, ('one', 'two')))
        self.assertEqual(sorted(results), [0, 3])
        self.assertEqual(len(coord.device_records(coord.registry(self.root))), 1)


if __name__ == '__main__':
    unittest.main()
