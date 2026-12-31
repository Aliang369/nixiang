#!/usr/bin/env python3
"""工作区日常协作回归：一次性仓库、仅本地传输，不操作用户的工作树和设备。"""
import concurrent.futures
import os
from pathlib import Path
import shutil
import subprocess as sp
import sys
import tempfile
import unittest

HERE = Path(__file__).resolve().parent
COMMON = '04_scripts/_common/'
TWIN = '04_scripts/双机协作/'
CLAIM = TWIN + 'claim_game.sh'
TABLE = '10_docs/双机协作/本轮归属.tsv'
COORD = COMMON + 'workspace_coord.py'
STATE = '10_docs/_state/'


class Flow(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory(prefix='workspace test ')
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name) / 'repo'
        self.root.mkdir()
        self.env = {k: v for k, v in os.environ.items() if not k.startswith(
            ('GIT_', 'NX_', 'NIXIANG_', 'PUSH_', 'STUB_', 'BASH_ENV'))}
        self.env.update(PYTHONUTF8='1', PYTHONDONTWRITEBYTECODE='1', GIT_CONFIG_NOSYSTEM='1',
                        GIT_CONFIG_GLOBAL=os.devnull, GIT_ALLOW_PROTOCOL='file', GIT_TERMINAL_PROMPT='0',
                        GIT_AUTHOR_NAME='Fixture', GIT_AUTHOR_EMAIL='test@example.invalid',
                        GIT_COMMITTER_NAME='Fixture', GIT_COMMITTER_EMAIL='test@example.invalid',
                        NIXIANG_ROOT=str(self.root), PUSH_WAIT_SECS='0')
        self.git('init', '-q', '-b', 'main')
        for file in ('workspace_coord.py', 'gen_state_index.py', 'gen_game_doc_index.py',
                     'gen_scripts_index.py', 'audit_experience_registry.py', 'stage_shared_file.py',
                     'archive_scoped_git.sh', 'git_push_main.sh', 'push_preflight.py',
                     'preflight.sh', 'check_state_hash_sync.py', 'git-hooks/pre-push'):
            dst = self.root / COMMON / file
            dst.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy(HERE / file, dst)
        (self.root / TWIN).mkdir(exist_ok=True)
        shutil.copy(HERE.parent / '双机协作/claim_game.sh', self.root / CLAIM)
        self.write('AGENTS.md', 'twin_status\n')
        self.write('.gitattributes', '* text=auto eol=lf\n')
        self.write('example.txt', 'before\n')
        self.write(TWIN + 'twin_status.sh',
                   'test "$1" = --full && test "$NIXIANG_DAILY" = 1 || exit 1\n'
                   'echo full >> .tmp/checks\nexit "${FULL_RC:-0}"\n')
        self.git('add', '--', '.gitattributes', 'AGENTS.md', '04_scripts', 'example.txt')
        self.git('commit', '-qm', 'initial')
        self.git('init', '--bare', '-q', '../remote.git')
        self.git('remote', 'add', 'origin', '../remote.git')
        self.git('--git-dir=../remote.git', 'fetch', '-q', str(self.root), 'HEAD:refs/heads/main')
        self.git('fetch', '-q', 'origin', 'main')

    def command(self, *args, rc=0, extra=None, cwd=None):
        result = sp.run(args, cwd=cwd or self.root, env={**self.env, **(extra or {})},
                        stdin=sp.DEVNULL, stdout=sp.PIPE, stderr=sp.STDOUT, encoding='utf-8',
                        errors='replace', timeout=25)
        self.assertEqual(result.returncode, rc, result.stdout)
        return result.stdout.strip()

    def git(self, *args):
        return self.command('git', '--no-pager', *args)

    def py(self, name, *args, **kw):
        return self.command(sys.executable, '-B', COMMON + name + '.py', *args, **kw)

    def write(self, name, text):
        path = self.root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(text.encode('utf-8'))
        return path

    def claim(self, *args, **kw):
        return self.command('bash', CLAIM, *args, **kw)

    def start(self, who, *args, **kw):
        return self.py('workspace_coord', 'start', '--session', who, *args, **kw)

    def test_daily_checks_and_handoff(self):
        one = self.start('one', '--game', '游戏 甲', '--sync')
        two = self.start('two', '--game', '游戏 乙', '--sync')
        self.assertIn('CHECK=DAILY', two)
        self.assertIn('SYNC=DEFERRED', two)
        self.assertNotEqual(one.split('OUTPUT=')[-1], two.split('OUTPUT=')[-1])
        self.assertFalse((self.root / TABLE).exists())
        self.assertFalse((self.root / STATE / '机器心跳').exists())
        self.claim('--session', 'two', '--done')
        self.claim('--session', 'one', '--done')
        self.assertIn('SYNC=REUSED', self.start('new', '--game', '甲', '--sync'))
        self.start('new', '--game', '甲', '--handoff', extra={'FULL_RC': '1'}, rc=1)
        self.start('new', '--game', '甲')
        self.assertEqual((self.root / '.tmp/checks').read_text().splitlines(), ['full'] * 3)

    def test_handoff_refuses_deferred_sync(self):
        self.claim('--session', 'a', '--game', '甲')
        self.start('handoff', '--game', '乙', '--handoff', '--sync', rc=3)
        self.assertNotIn('handoff', self.claim('--list'))
        self.claim('--session', 'a', '--done')
        self.ahead()
        self.start('handoff', '--game', '乙', '--handoff', '--sync', rc=3)
        self.assertNotIn('handoff', self.claim('--list'))

    def test_concurrent_owners(self):
        def take(who):
            result = sp.run(['bash', CLAIM, '--session', who, '--game', '相同 游戏'],
                            env=self.env, cwd=self.root, capture_output=True, timeout=15)
            return result.returncode
        with concurrent.futures.ThreadPoolExecutor(2) as pool:
            results = list(pool.map(take, ('a', 'b')))
        self.assertEqual(sorted(results), [0, 3])
        winner, loser = 'ab'[results.index(0)], 'ab'[results.index(3)]
        self.claim('--session', loser, '--done', rc=3)
        self.claim('相同 游戏', rc=3)
        self.claim('--session', winner, '--game', '相同 游戏')
        self.claim('--session', loser, '--path', '10_docs/相同 游戏/a.md', rc=3)
        self.claim('--session', loser, '--game', '相同 游戏2')
        self.claim('--session', winner, '--done')
        self.claim('--session', loser, '--game', '相同 游戏')

    def test_shared_registry_and_legacy(self):
        shared = self.root.parent / 'shared'
        self.env['NIXIANG_CLAIMS_DIR'] = str(shared)
        self.claim('--session', 'a', '--game', '甲', rc=3)
        shared.mkdir()
        self.write(TABLE, '甲\tmac\t2026-01-01 00:00\tabc\n')
        self.claim('--session', 'a', '--game', '甲', rc=3)
        out = self.claim('--session', 'a', '--path', 'public/file.py')
        self.assertIn('SCOPE=shared', out)
        other = self.root.parent / 'second'
        other.mkdir()
        self.git('init', '-q', str(other))
        self.py('workspace_coord', 'claim', '--root', str(other), '--session', 'b',
                '--path', 'Public', rc=3)
        self.claim('--session', 'b', '--path', '../public', rc=1)
        self.assertIn('public/file.py', self.claim('--list'))

    def test_dirty_scope_and_git_guard(self):
        self.write('example.txt', 'working\n')
        self.assertIn('SYNC=DEFERRED', self.start('a', '--game', '甲', '--sync'))
        self.claim('--session', 'b', '--path', 'example.txt', rc=3)
        self.claim('--session', 'b', '--path', 'example.txt', '--accept-dirty')
        self.command('bash', COMMON + 'archive_scoped_git.sh', '--session', 'a',
                     '--no-push', '--message', 'other', '--path', 'example.txt', rc=3)
        self.assertEqual(self.git('diff', '--cached', '--name-only'), '')
        self.assertEqual(self.git('show', 'HEAD:example.txt'), 'before')

    def test_do_not_replace_shared_staging(self):
        self.claim('--session', 'one', '--path', 'example.txt')
        self.write('example.txt', 'before\nmine\nother\n')
        self.py('stage_shared_file', '--session', 'one', '--path', 'example.txt',
                '--drop-pattern', 'other', '--own-pattern', 'mine')
        self.py('stage_shared_file', '--session', 'one', '--path', 'example.txt', rc=3)
        self.assertEqual(self.git('show', ':example.txt'), 'before\nmine')
        self.assertIn('other', (self.root / 'example.txt').read_text())

    def test_shared_board_is_not_implicitly_allowed(self):
        path = STATE + 'archive_index.md'
        self.write(path, 'another writer\n')
        self.git('add', '--', path)
        original = self.git('write-tree')
        self.command('bash', COMMON + 'archive_scoped_git.sh', '--no-push',
                     '--message', 'unrelated', '--path', 'example.txt', rc=1)
        self.assertEqual(original, self.git('write-tree'))
        self.assertEqual('1', self.git('rev-list', '--count', 'HEAD'))

    def test_only_requested_game_checked(self):
        docs = ['10_docs/甲 1/a.md', '10_docs/乙/a.md']
        for name in docs:
            self.write(name, '# test\n')
        self.py('gen_game_doc_index', '--game', '甲 1', '--game', '乙')
        self.write(docs[1], '# changed\n')
        self.py('gen_game_doc_index', '--check', '--changed', docs[0])
        self.command('bash', COMMON + 'preflight.sh', docs[0], './' + docs[0])
        self.command('bash', COMMON + 'preflight.sh', docs[1], rc=1)
        self.assertIn('乙', self.py('gen_game_doc_index', '--check', rc=1))
        self.git('add', '--', '10_docs')
        self.git('commit', '-qm', 'docs')
        self.write(TABLE, '乙\tmac\t2026-01-01 00:00\tabc\n')
        index = self.root / '10_docs/乙/_index.md'
        before = index.read_bytes()
        self.assertIn('DEFERRED', self.py('gen_game_doc_index', '--refresh-existing', rc=1))
        self.assertEqual(before, index.read_bytes())

    def test_state_projection_and_idle_refresh(self):
        state = STATE + 'games/甲.md'
        text = '---\ngame: 甲\nstatus: active\nupdated: 2026-01-01\none_line: ok\n---\n'
        self.write(state, text)
        self.py('gen_state_index', '--check', '--game', '甲')
        self.claim('--session', 'a', '--game', '乙')
        self.py('gen_state_index', rc=1)
        self.assertFalse((self.root / STATE / 'current.md').exists())
        self.claim('--session', 'a', '--done')
        self.py('gen_state_index')
        files = [self.root / STATE / f for f in ('current.md', 'archive_index.md')]
        stamps = [(p.read_bytes(), p.stat().st_mtime_ns) for p in files]
        self.py('gen_state_index', '--check')
        self.py('gen_state_index')
        self.assertEqual(stamps, [(p.read_bytes(), p.stat().st_mtime_ns) for p in files])
        self.write(state, text.replace('ok', 'a' * 401))
        self.py('gen_state_index', '--check', '--game', '甲', rc=1)

    def test_script_writer_can_refresh_only_their_index(self):
        session = {'NIXIANG_SESSION': 'one'}
        self.claim('--session', 'one', '--path', COMMON + 'tool.py')
        self.py('gen_scripts_index', extra=session, rc=1)
        self.claim('--session', 'one', '--path', COMMON + 'scripts_index.tsv')
        self.claim('--session', 'game', '--game', '乙')
        self.py('gen_scripts_index', extra=session)
        self.claim('--session', 'two', '--path', COMMON + 'other.py')
        self.py('gen_scripts_index', extra=session, rc=1)
        self.py('gen_scripts_index', '--check', extra=session)

    def test_script_check_does_not_refresh_counts(self):
        self.py('gen_scripts_index')
        path = self.root / COMMON / 'scripts_index.tsv'
        lines = path.read_text(encoding='utf-8').splitlines()
        lines[1] = lines[1].rsplit('\t', 1)[0] + '\t99999'
        path.write_bytes(('\n'.join(lines) + '\n').encode())
        before = path.read_bytes(), path.stat().st_mtime_ns
        self.py('gen_scripts_index', '--check')
        self.py('gen_scripts_index', '--keep-refs')
        self.assertEqual(before, (path.read_bytes(), path.stat().st_mtime_ns))
        self.write(COMMON + 'another.py', 'print(1)\n')
        self.command('bash', COMMON + 'preflight.sh', COMMON + 'another.py', rc=1)

    def test_script_index_from_scripts_directory(self):
        self.py('gen_scripts_index')
        self.write(COMMON + 'tool.py', 'print(1)\n')
        self.write('04_scripts/game/tool.py', 'print(1)\n')
        scripts = self.root / '04_scripts'
        for path in ('_common/tool.py', './_common/tool.py', '_common/preflight.sh',
                     '_common/scripts_index.tsv'):
            with self.subTest(path=path):
                out = self.command('bash', '_common/preflight.sh', path, cwd=scripts, rc=1)
                self.assertIn('[脚本索引]', out)
        out = self.command('bash', '_common/preflight.sh', 'game/tool.py', cwd=scripts)
        self.assertNotIn('[脚本索引]', out)

    def test_archived_evidence_requires_real_blob(self):
        head = self.git('rev-parse', 'HEAD')
        card = '10_docs/_templates/经验_测试.md'
        prefix = ('---\nexperience_id: exp-20261231-check\nclass: tech\nstatus: candidate\n'
                  'scope: test\nevidence: example.txt\ntargets: example.txt\nsource: git:')
        for value, rc in ((head + ':example.txt', 0), (head + ':04_scripts', 1),
                          (head + ':gone.txt', 1), ('main:example.txt', 1)):
            with self.subTest(ref=value):
                self.write(card, prefix + value + '\n---\n')
                self.py('audit_experience_registry', '--root', '.', rc=rc)

    def ahead(self):
        self.write('example.txt', 'after\n')
        self.git('add', '--', 'example.txt')
        self.git('commit', '-qm', 'local')
        return self.git('rev-parse', 'HEAD')

    def push_stub(self, reason, rc, recover=False):
        # 仅替换传输层，保留真实分类、检查、待推标记和重试循环。
        script = '''source 04_scripts/_common/git_push_main.sh
        _pg_run_route() {
          printf '%s %s\\n' "$1" "$3" >> .tmp/route-calls
          if [ "$RECOVER" = 1 ] && [ "$(wc -l < .tmp/route-calls)" -gt 1 ]; then return 0; fi
          _pg_exec bash -c 'printf "%s\\n" "$REASON" hint1 hint2 >&2; exit 1'
        }
        push_main main
        '''
        return self.py('workspace_coord', 'git', '--', 'bash', '-c', script, rc=rc,
                       extra={'REASON': reason, 'RECOVER': str(int(recover))})

    def test_transient_retry_recovers(self):
        self.ahead()
        out = self.push_stub('Connection timed out', 0, recover=True)
        self.assertIn('attempts=2', out)
        self.assertEqual((self.root / '.tmp/route-calls').read_text().splitlines(),
                         ['ssh22 push', 'ssh443 push'])
        self.assertFalse((self.root / '.tmp/coord/pending-main').exists())

    def test_network_pending_replays_once_at_sync(self):
        head = self.ahead()
        self.assertIn('PUSH_RESULT=PENDING', self.push_stub('Connection reset', 1))
        marker = self.root / '.tmp/coord/pending-main'
        self.assertIn(head, marker.read_text())
        self.assertEqual(len((self.root / '.tmp/route-calls').read_text().splitlines()), 2)
        self.assertIn('SYNC=RETRY', self.start('a', '--game', '甲', '--sync'))
        self.assertFalse(marker.exists())
        self.assertEqual(self.git('--git-dir=../remote.git', 'rev-parse', 'main'), head)
        self.assertEqual(self.git('rev-list', '--count', 'HEAD'), '2')

    def test_never_replay_to_changed_origin_or_head(self):
        self.ahead()
        self.push_stub('Could not resolve host', 1)
        self.git('remote', 'set-url', 'origin', '../different.git')
        self.start('a', '--game', '甲', '--sync', rc=3)
        self.git('remote', 'set-url', 'origin', '../remote.git')
        self.git('commit', '--allow-empty', '-qm', 'another')
        self.start('a', '--game', '甲', '--sync', rc=3)
        self.assertNotEqual(self.git('--git-dir=../remote.git', 'rev-parse', 'main'),
                            self.git('rev-parse', 'HEAD'))

    def test_refusals_are_not_network_errors(self):
        self.ahead()
        for n, (error, rc) in enumerate([('Permission denied', 1), ('non-fast-forward', 3),
                                         ('remote rejected', 1), ('unknown', 1)], 1):
            self.push_stub(error, rc)
            self.assertEqual(len((self.root / '.tmp/route-calls').read_text().splitlines()), n)
            self.assertFalse((self.root / '.tmp/coord/pending-main').exists())

    def test_preflight_checkpoint_and_local_push(self):
        # 用记录调用的门禁替代完整工具链，其余走真实 Git 钩子与本地裸库。
        self.write(COMMON + 'preflight.sh', 'printf "%s\\n" "$@" >> .tmp/check-files\n')
        self.git('config', 'core.hooksPath', COMMON + 'git-hooks')
        self.git('add', '--', COMMON + 'preflight.sh')
        self.git('commit', '-qm', 'test gate')
        self.write('中文 路径.sh', 'echo ok\n')
        output = self.command('bash', COMMON + 'archive_scoped_git.sh', '--path',
                              '中文 路径.sh', '--message', 'local push')
        self.assertIn('PUSH_RESULT=OK', output)
        self.assertEqual((self.root / '.tmp/check-files').read_text(encoding='utf-8').splitlines(),
                         ['./' + COMMON + 'preflight.sh', './中文 路径.sh'])
        self.assertEqual(self.git('--git-dir=../remote.git', 'rev-parse', 'main'),
                         self.git('rev-parse', 'HEAD'))

    def test_modified_script_must_not_substitute_for_commit(self):
        self.write('example.sh', 'echo committed\n')
        self.git('add', '--', 'example.sh')
        self.git('commit', '-qm', 'new script')
        self.write('example.sh', 'echo changed\n')
        output = self.command('bash', '-c', 'source 04_scripts/_common/git_push_main.sh && push_main main', rc=1)
        self.assertIn('PREFLIGHT_FAILED', output)
        self.assertFalse((self.root / '.tmp/coord/pending-main').exists())


if __name__ == '__main__':
    unittest.main()
