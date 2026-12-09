"""Whole-request validation must finish before any case can start."""
import copy
import json
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import common
import configuration
import model_bundle
import run_suite


def example():
    return {'schema_version':1,'suite_id':'suite','operation':'prepare','output_root':'out',
            'prepare':{},'deadlines':{'preparation_seconds':90,'cleanup_seconds':10},
            'clips':[{'case_id':'a','source':{'video':'video.mkv','frame_logs':['frames.jsonl'],
                       'attitude_bags':['imu.db3'],'session':'session.json'},
                      'frame_selection_interval':{'start_seconds':55,'end_seconds':75}}]}


class ConfigurationTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.root = Path(self.tmp.name)
        self.path = self.root / 'config.yaml'

    def load(self, value):
        self.path.write_text(json.dumps(value))
        return configuration.load_config(self.path)

    def test_relative_paths_exact_microseconds_and_end(self):
        result = self.load(example())
        self.assertEqual(result['parsed']['clips'][0]['source']['video'],str(self.root/'video.mkv'))
        self.assertEqual(result['parsed']['clips'][0]['frame_selection_interval'],
                         {'start_us':55000000,'end_us':75000000})
        value = example()
        value['clips'][0]['frame_selection_interval'] = {'start_seconds':165,'end_seconds':'end'}
        self.assertEqual(self.load(value)['parsed']['clips'][0]['frame_selection_interval']['end_us'],'end')
        self.path.write_text(json.dumps(example()).replace('55,','55.000001,'))
        self.assertEqual(configuration.load_config(self.path)['parsed']['clips'][0]['frame_selection_interval']['start_us'],55000001)
        self.path.write_text(json.dumps(example()).replace('55,','1e-6,'))
        self.assertEqual(configuration.load_config(self.path)['parsed']['clips'][0]['frame_selection_interval']['start_us'],1)

    def test_rejections_point_to_fields(self):
        cases = []
        value = example();value['clips']=[];cases.append((value,'clips'))
        value = example();value['clips']*=2;cases.append((value,'case_id'))
        value = example();value['surprise']=True;cases.append((value,'surprise'))
        for bad in (None,{}, {'start_seconds':55}, {'end_seconds':75},
                    {'start_seconds':True,'end_seconds':75}, {'start_seconds':-1,'end_seconds':75},
                    {'start_seconds':55.0000001,'end_seconds':75},
                    {'start_seconds':55,'end_seconds':'END'}, {'start_seconds':75,'end_seconds':55}):
            value=example();value['clips'][0]['frame_selection_interval']=bad
            cases.append((value,'frame_selection_interval'))
        value=example();value['output_root']='.';value['clips'][0]['source']['video']='fixtures/source.mkv'
        cases.append((value,'output_root'))
        for value, field in cases:
            with self.subTest(value=value), self.assertRaisesRegex(ValueError,field):self.load(value)
        self.path.write_text('schema_version: 1\nschema_version: 1\n')
        with self.assertRaisesRegex(ValueError,'duplicate'):configuration.load_config(self.path)
        for number in ('.nan','.inf','-.inf'):
            self.path.write_text(json.dumps(example()).replace('55,',number+','))
            with self.assertRaisesRegex(ValueError,'frame_selection_interval.start_seconds'):configuration.load_config(self.path)

    def test_second_invalid_case_never_starts_first(self):
        value=example();second=copy.deepcopy(value['clips'][0]);second['case_id']='b'
        second['frame_selection_interval']['end_seconds']=1;value['clips'].append(second)
        self.path.write_text(json.dumps(value))
        with patch.object(run_suite,'prepare_case') as prepare, self.assertRaisesRegex(ValueError,r'clips\[1\]'):
            run_suite.main([str(self.path)])
        prepare.assert_not_called()
        self.assertFalse((self.root/'out').exists())

    def test_ground_truth_paths_and_excerpt_fields(self):
        value = example()
        clip = value['clips'][0]
        clip['ground_truth'] = {'labels': 'labels.jsonl'}
        self.assertEqual(self.load(value)['parsed']['clips'][0]['ground_truth'],
                         {'labels': str(self.root / 'labels.jsonl')})
        clip['ground_truth'].update(video='excerpt.mp4', source_start_frame=120)
        self.assertEqual(self.load(value)['parsed']['clips'][0]['ground_truth'], {
            'labels': str(self.root / 'labels.jsonl'), 'video': str(self.root / 'excerpt.mp4'),
            'source_start_frame': 120})
        clip['ground_truth']['source_start_frame'] = True
        with self.assertRaisesRegex(ValueError, 'source_start_frame'):
            self.load(value)
        del clip['ground_truth']['source_start_frame']
        with self.assertRaisesRegex(ValueError, 'required together'):
            self.load(value)

    def test_run_uses_frozen_labels_and_checks_any_repeated_inputs(self):
        value = example()
        clip = value['clips'][0]
        clip['ground_truth'] = {'labels': 'labels.jsonl', 'video': 'excerpt.mp4', 'source_start_frame': 120}
        value.update(operation='run', rounds=3, run={
            'cohort_id': 'ref', 'source_repo': '.', 'binary': 'node', 'worker': 'worker',
            'settings': {'input_mode': 'predecode_all', 'max_supply_lateness_us': 50000,
                         'queue_capacity': 32, 'clock_jump_tolerance_us': 5000, 'ros_domain_id': 83},
        })
        labels = self.root / 'labels.jsonl'
        video = self.root / 'excerpt.mp4'
        labels.write_bytes(b'labels')
        video.write_bytes(b'video')
        for binary in ('node', 'worker'):
            (self.root / binary).touch()
        manifest = {'schema_version': 2, 'case_id': 'a', 'source_start_us': 0, 'source_end_us': 100_000_000,
                    'start_us': 55_000_000, 'end_us': 75_000_000,
                    'analysis_windows': {'full': {'start_us': 0, 'end_us': 20_000_000}},
                    'ground_truth': {'source_start_frame': 120, 'label_sha256': common.sha256(labels),
                                     'video_sha256': common.sha256(video)}}
        with patch('verify_fixture.verify', return_value=manifest):
            run_suite.preflight_inputs(self.load(value)['parsed'])
            for key, path in (('labels', labels), ('video', video)):
                with self.subTest(key=key):
                    original = path.read_bytes()
                    path.write_bytes(b'new content at the same path and excerpt offset')
                    with self.assertRaisesRegex(ValueError, rf'ground_truth\.{key}: .*sha256 mismatch'):
                        run_suite.preflight_inputs(self.load(value)['parsed'])
                    path.write_bytes(original)
            del clip['ground_truth']
            labels.unlink()
            video.unlink()
            run_suite.preflight_inputs(self.load(value)['parsed'])

    def test_model_bundle_is_resolved_and_changed_roles_are_exact(self):
        manifests = self.root / 'models'
        manifests.mkdir()
        detector = model_bundle.MODEL_KEYS[0]
        models = {role: {'path': role + '.rknn', 'sha256': 'a' * 64} for role in model_bundle.MODEL_KEYS}
        (manifests / 'ref.yaml').write_text(json.dumps({'schema_version': 1, 'models': models}))
        models[detector]['sha256'] = 'b' * 64
        (manifests / 'cand.yaml').write_text(json.dumps({'schema_version': 1, 'models': models}))

        value = example()
        value.update(operation='run', rounds=3, run={
            'cohort_id': 'ref', 'source_repo': '.', 'binary': 'node', 'worker': 'worker',
            'model_bundle': 'models/ref.yaml',
            'settings': {'input_mode': 'predecode_all', 'max_supply_lateness_us': 50000,
                         'queue_capacity': 32, 'clock_jump_tolerance_us': 5000, 'ros_domain_id': 83},
        })
        bundle = self.load(value)['parsed']['run']['model_bundle']
        self.assertEqual(bundle['content']['models'][detector]['path'], str(manifests / (detector + '.rknn')))
        value['run']['settings']['model_paths'] = {}
        with self.assertRaisesRegex(ValueError, 'mutually exclusive'):
            self.load(value)
        del value['run']
        value.update(operation='compare', compare={
            'comparison_id': 'compare', 'cases': {'a': {'baseline': 'base', 'candidates': ['new']}},
            'model_comparison': {'reference_bundle': 'models/ref.yaml', 'candidate_bundle': 'models/cand.yaml',
                                 'changed_roles': [detector]},
        })
        self.assertEqual(self.load(value)['parsed']['compare']['model_comparison']['changed_roles'], [detector])
        value['compare']['model_comparison']['changed_roles'] = [detector, model_bundle.MODEL_KEYS[1]]
        with self.assertRaisesRegex(ValueError, 'manifests differ'):
            self.load(value)
        value['compare']['model_comparison']['changed_roles'] = [detector]
        value['compare']['cases']['a']['affinity_experiment'] = 'affinity.json'
        with self.assertRaisesRegex(ValueError, 'mutually exclusive'):
            self.load(value)
        del models[detector]
        (manifests / 'cand.yaml').write_text(json.dumps({'schema_version': 1, 'models': models}))
        with self.assertRaisesRegex(ValueError, 'missing required field'):
            self.load(value)

    def test_snapshot_survives_external_change_and_no_cli_override(self):
        value=example();second=copy.deepcopy(value['clips'][0]);second['case_id']='b';value['clips'].append(second)
        record=self.load(value)
        observed=[]
        def prepare(clip, output, budget):
            observed.append(clip['frame_selection_interval']['end_us'])
            self.path.write_text('invalid after operation started')
            return {'operation_success':True,'resources_recovered':True}
        with patch.object(run_suite,'preflight_inputs'), patch.object(run_suite,'prepare_case',side_effect=prepare):run_suite.execute(record)
        self.assertEqual(observed,[75000000,75000000])
        output=self.root/'out/fixtures'
        self.assertEqual((output/'config-source.yaml').read_text(),record['raw'])
        with self.assertRaisesRegex(ValueError,'Usage'):run_suite.main([str(self.path),'--rounds','5'])

class RetainedOperationSectionTests(unittest.TestCase):
    def test_future_freeze_paths_do_not_conflict_with_current_run_output(self):
        with tempfile.TemporaryDirectory() as tmp:
            value=example();value['operation']='run';value['rounds']=3
            value['run']={'cohort_id':'ref','source_repo':'.','binary':'node','worker':'worker',
                          'settings':{'input_mode':'predecode_all','max_supply_lateness_us':50000,
                                      'queue_capacity':32,'clock_jump_tolerance_us':5000,'ros_domain_id':83}}
            value['freeze']={'baseline_id':'base','cases':{'a':{'runs':[
                f'out/runs/ref/a/run-{index:03d}' for index in range(1,4)]}}}
            path=Path(tmp)/'config.yaml';path.write_text(json.dumps(value))
            configuration.load_config(path)
