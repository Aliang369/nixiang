#!/usr/bin/env python3
"""真实管线入口的隔离回归，只执行临时目录中的合成文件命令。"""
import copy
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]


class PipelineContractTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix='pipeline-contract-', dir=ROOT / '.tmp')
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.common = self.root / '04_scripts/_common'
        self.common.mkdir(parents=True)
        self.pipeline = self.root / '04_scripts/pipeline.sh'
        shutil.copy2(HERE.parent / 'pipeline.sh', self.pipeline)
        for name in ('workspace_coord.py', 'pipeline_contract.py'):
            source = HERE / name
            if source.is_file():
                shutil.copy2(source, self.common / name)
        digest = hashlib.sha256(self.pipeline.read_bytes()).hexdigest()
        contract_digest = hashlib.sha256((self.common / 'pipeline_contract.py').read_bytes()).hexdigest()
        (self.common / 'pipeline.lock').write_text('pipeline_sh_sha256=' + digest +
                                                  '\npipeline_contract_sha256=' + contract_digest + '\n')
        self.path = self.root / '04_scripts/Demo/pipeline.json'
        self.path.parent.mkdir()
        (self.root / 'src.txt').write_text('source\n')
        (self.root / 'config.txt').write_text('config\n')
        self.data = {'game': 'Demo', 'workdir': self.root.as_posix(), 'stages': [
            {'id': 'build', 'status': 'pending', 'requires': [], 'replay_safe': True,
             'command': 'cat src.txt config.txt > build.txt',
             'input_paths': ['src.txt', 'config.txt'],
             'verify': [{'type': 'file_exists', 'path': 'build.txt'}]},
            {'id': 'package', 'status': 'pending', 'requires': ['build'], 'replay_safe': True,
             'command': 'cp build.txt package.txt',
             'verify': [{'type': 'file_exists', 'path': 'package.txt'}]},
        ]}
        self.save()
        self.env = {k: v for k, v in os.environ.items()
                    if not k.startswith(('NIXIANG_', 'STAGE_NEXT_', 'MSYS', 'BASH_ENV'))}
        self.env.update(PYTHONUTF8='1', PYTHONDONTWRITEBYTECODE='1')

    def save(self):
        self.path.write_text(json.dumps(self.data), encoding='utf-8')

    def state(self):
        return json.loads(self.path.read_text(encoding='utf-8'))

    def run_pipeline(self, *args, success=True):
        result = subprocess.run(['bash', str(self.pipeline), 'Demo', *args], cwd=self.root,
                                env=self.env, capture_output=True, encoding='utf-8',
                                errors='replace', timeout=20)
        if success:
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        else:
            self.assertNotEqual(result.returncode, 0, result.stdout + result.stderr)
        return result

    def test_verify_does_not_write_state(self):
        output = self.root / 'build.txt'
        output.write_text('existing output')
        self.data['stages'][0]['artifacts'] = {'build.txt': {'md5': hashlib.md5(output.read_bytes()).hexdigest()}}
        self.save()
        before = self.path.read_bytes(), self.path.stat().st_mtime_ns
        self.run_pipeline('verify', 'build')
        self.assertEqual((self.path.read_bytes(), self.path.stat().st_mtime_ns), before)

    def test_unknown_rule_is_rejected(self):
        self.data['stages'][0]['verify'] = [{'type': 'unsupported_check', 'path': 'build.txt'}]
        self.save()
        self.run_pipeline('verify', 'build', success=False)

    def test_empty_rule_needs_explicit_command_completion(self):
        stage = self.data['stages'][0]
        stage['verify'] = []
        self.save()
        self.run_pipeline('run', 'build', success=False)
        self.assertFalse((self.root / 'build.txt').exists())
        stage['completion'] = 'command'
        self.save()
        self.run_pipeline('run', 'build')
        self.assertEqual(self.state()['stages'][0]['status'], 'done')

    def test_unexecuted_verify_set_cannot_create_provenance(self):
        (self.root / 'build.txt').write_text('old')
        before = self.path.read_bytes()
        self.run_pipeline('verify', 'build', '--set', success=False)
        self.assertEqual(self.path.read_bytes(), before)

    def test_source_change_and_next_rebuild_only_dependencies(self):
        self.run_pipeline('next', '--loop', '2')
        before = self.state()['stages'][0]['provenance']
        (self.root / 'src.txt').write_text('changed source\n')
        state_before_query = self.path.read_bytes()
        plan = self.run_pipeline('plan')
        self.assertIn('STALE', plan.stdout)
        self.assertEqual(self.path.read_bytes(), state_before_query)
        self.run_pipeline('run', 'package', success=False)
        self.run_pipeline('next', '--loop', '2')
        self.assertEqual((self.root / 'package.txt').read_text(), 'changed source\nconfig\n')
        self.assertNotEqual(self.state()['stages'][0]['provenance']['run_id'], before['run_id'])

    def test_unrelated_document_does_not_invalidate(self):
        self.run_pipeline('next', '--loop', '2')
        (self.root / 'notes.md').write_text('documentation only')
        plan = self.run_pipeline('plan')
        self.assertNotIn('STALE', plan.stdout)
        self.assertIn('REUSABLE', plan.stdout)

    def test_input_changed_during_build_is_not_accepted(self):
        self.data['stages'][0]['command'] += '; printf changed > src.txt'
        self.save()
        self.run_pipeline('run', 'build', success=False)
        state = self.state()['stages'][0]
        self.assertNotEqual(state['status'], 'done')
        self.assertNotIn('provenance', state)

    def test_reset_invalidates_descendants_but_keeps_provenance(self):
        self.run_pipeline('next', '--loop', '2')
        before = copy.deepcopy(self.state()['stages'])
        self.run_pipeline('reset', 'build')
        after = self.state()['stages']
        self.assertEqual([stage['status'] for stage in after], ['pending', 'pending'])
        for old, new in zip(before, after):
            self.assertEqual(old['provenance'], new['provenance'])

    def test_definition_change_invalidates_and_cannot_be_reblessed(self):
        self.run_pipeline('run', 'build')
        self.data = self.state()
        old = copy.deepcopy(self.data['stages'][0]['provenance'])
        self.data['stages'][0]['command'] += '; true'
        self.save()
        self.run_pipeline('verify', 'build', '--set', success=False)
        self.assertEqual(self.state()['stages'][0]['provenance'], old)

    def test_json_verdict_rule(self):
        (self.root / 'result.json').write_text(json.dumps({'status': 'NOT_PROVEN'}))
        self.data['stages'][0]['verify'] = [
            {'type': 'json_equals', 'path': 'result.json', 'expected': {'status': 'PASS'}}]
        self.save()
        self.run_pipeline('verify', 'build', success=False)
        (self.root / 'result.json').write_text(json.dumps({'status': 'PASS'}))
        self.run_pipeline('verify', 'build')

    def test_missing_declared_input_blocks_before_command(self):
        (self.root / 'config.txt').unlink()
        self.run_pipeline('run', 'build', success=False)
        self.assertFalse((self.root / 'build.txt').exists())

    def test_nonreplayable_stage_blocks_automatic_resume(self):
        self.data['stages'][1]['replay_safe'] = False
        self.save()
        self.run_pipeline('next', '--loop', '2')
        original = (self.root / 'package.txt').read_bytes()
        (self.root / 'src.txt').write_text('changed')
        self.run_pipeline('next', success=False)
        self.assertEqual((self.root / 'package.txt').read_bytes(), original)

    def test_cleaned_intermediate_keeps_final_artifact_valid(self):
        self.run_pipeline('next', '--loop', '2')
        self.data = self.state()
        original = copy.deepcopy(self.data['stages'][1]['provenance'])
        self.data['stages'][0]['cleaned'] = {'fixture': ['build.txt']}
        self.data['stages'][0].pop('artifacts', None)
        self.data['stages'][1].pop('inputs', None)
        self.save()
        (self.root / 'build.txt').unlink()
        plan = self.run_pipeline('plan')
        self.assertIn('build status=done validity=CLEANED', plan.stdout)
        self.assertIn('package status=done validity=REUSABLE', plan.stdout)
        self.run_pipeline('verify', 'package', '--set')
        self.assertEqual(self.state()['stages'][1]['provenance'], original)
        self.run_pipeline('run', 'package', success=False)

    def test_tool_and_environment_changes_invalidate(self):
        tool = self.root / ('synthetic.exe' if os.name == 'nt' else 'synthetic')
        tool.write_bytes(b'fixture tool, never executed')
        tool.chmod(0o755)
        self.data['stages'][0]['input_tools'] = [str(tool)]
        self.data['stages'][0]['input_env'] = ['PIPELINE_FIXTURE_OPTION']
        self.env['PIPELINE_FIXTURE_OPTION'] = 'first'
        self.save()
        self.run_pipeline('run', 'build')
        self.env['PIPELINE_FIXTURE_OPTION'] = 'second'
        self.assertIn('STALE', self.run_pipeline('plan').stdout)
        self.env['PIPELINE_FIXTURE_OPTION'] = 'first'
        tool.write_bytes(b'changed tool')
        self.assertIn('STALE', self.run_pipeline('plan').stdout)
        proof = json.dumps(self.state()['stages'][0]['provenance'])
        self.assertNotIn('first', proof)

    def test_state_write_failure_cannot_print_completion(self):
        self.data['stages'][0]['command'] += '; mv 04_scripts/Demo/pipeline.json 04_scripts/Demo/previous.json; mkdir 04_scripts/Demo/pipeline.json'
        self.save()
        result = self.run_pipeline('run', 'build', success=False)
        self.assertNotIn('✅ 阶段 [build] 完成', result.stdout)


if __name__ == '__main__':
    unittest.main()
