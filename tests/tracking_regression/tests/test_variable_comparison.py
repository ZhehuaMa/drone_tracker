"""New records are independent per case and cannot mix with historical evidence."""
import copy
import json
from pathlib import Path
import sys
import unittest
sys.path.insert(0,str(Path(__file__).resolve().parents[1]))
import baseline
import compare
import ground_truth
import model_bundle
import tracking_scores
import test_compare


class VariableComparisonTests(unittest.TestCase):
    setUp = test_compare.ComparisonTests.setUp
    run_fixture = test_compare.ComparisonTests.run_fixture
    rehash = test_compare.ComparisonTests.rehash

    def modern(self, name, case='short', duration=5_000_000):
        path=self.run_fixture(name,10)
        identity=baseline.read_json(path/'identity.json')
        identity.update(schema_version=2,case_id=case,duration_us=duration)
        windows={'full':{'start_us':0,'end_us':duration}}
        identity['input']={'frame_count':4,'width':32,'height':24,'start_us':10000000,
                           'end_us':10000000+duration,'analysis_windows':windows}
        identity['comparison_group']=copy.deepcopy(identity['comparison_group'])
        identity['comparison_group']['fixture']=baseline.canonical_digest({'case':case,'duration':duration})
        identity['comparison_group']['test_driver']={'configuration':{
            'schema_version':3,'case_id':case,'analysis_windows':windows,
            'deadlines':{'preparation_seconds':90,'cleanup_seconds':10}}}
        (path/'identity.json').write_text(json.dumps(identity))
        metrics=baseline.read_json(path/'metrics.json');metrics['schema_version']=2
        metrics['windows'].pop('core')
        for descriptor in metrics['windows']['full'].values():descriptor['window']=windows['full']
        (path/'metrics.json').write_text(json.dumps(metrics))
        self.rehash(path)
        completion=baseline.read_json(path/'completion.json');completion['schema_version']=2
        (path/'completion.json').write_text(json.dumps(completion))
        return path

    def test_short_case_freeze_compare_and_baseline_immutability(self):
        refs=[self.modern('reference-'+str(index)) for index in range(3)]
        candidates=[self.modern('candidate-'+str(index)) for index in range(3)]
        output=self.root/'base';baseline.freeze(refs,output)
        before=baseline.sha256(output/'baseline.json')
        report=compare.compare(output,candidates)
        self.assertEqual(report['status'],'comparable')
        self.assertEqual(report['schema_version'],2)
        self.assertEqual(report['decision']['status'],'not_set')
        self.assertEqual(before,baseline.sha256(output/'baseline.json'))
        with self.assertRaises(FileExistsError):baseline.freeze(refs,output)

    def test_cases_versions_and_ranges_cannot_mix(self):
        refs=[self.modern('reference-'+str(index)) for index in range(3)]
        baseline.freeze(refs,self.root/'base')
        changed=self.modern('candidate-other',case='other')
        with self.assertRaisesRegex(ValueError,'mixed'):baseline.validate_set([refs[0],refs[1],changed])
        historical=self.run_fixture('historical',10)
        with self.assertRaisesRegex(ValueError,'mixed'):baseline.validate_set([refs[0],refs[1],historical])
        candidates=[self.modern('candidate-'+str(index),duration=4_000_000) for index in range(3)]
        self.assertEqual(compare.compare(self.root/'base',candidates)['status'],'incomparable')
        self.assertEqual(compare.compare(self.root/'base',refs[:2])['status'],'incomparable')

    def test_unknown_version_and_bad_window_rejected(self):
        path=self.modern('reference-one')
        identity=baseline.read_json(path/'identity.json');identity['schema_version']=999
        (path/'identity.json').write_text(json.dumps(identity))
        with self.assertRaisesRegex(ValueError,'schema_version'):baseline.load_run(path)

    def test_scored_model_comparison_isolates_exact_roles_and_build(self):
        detector = model_bundle.MODEL_KEYS[0]
        original = dict.fromkeys(model_bundle.MODEL_KEYS, 'a' * 64)
        replacement = {**original, detector: 'b' * 64}
        def bundle(hashes):
            return {'content': {'models': {role: {'sha256': value} for role, value in hashes.items()}}}

        def checked(path):
            self.rehash(path)
            completion = baseline.read_json(path / 'completion.json')
            completion['schema_version'] = 2
            (path / 'completion.json').write_text(json.dumps(completion))

        def scored(name, selected):
            path = self.modern(name)
            labels = path / ground_truth.LABEL_ROWS
            labels.write_text('{"fixture_frame_id":0}\n')
            (path / tracking_scores.FRAME_SCORES).write_text('fixture_frame_id,hit_iou_50\n0,true\n')
            identity_path = path / 'identity.json'
            identity = baseline.read_json(identity_path)
            identity['code']['source_sha256'] = 'd' * 64
            identity['code']['project_libraries'] = {'node': {}, 'worker': {}}
            identity['comparison_group'].update(
                models=selected, observations={'protocol_version': 2, 'publish_prediction': False,
                                               'rate_filter_tau': .12, 'image_qos': 'sample',
                                               'bag_topics': 'sample'},
                ground_truth={'schema_version': 1, 'labels_sha256': baseline.sha256(labels),
                              'scoring_version': 1, 'scorer_sha256': 'f' * 64})
            identity_path.write_text(json.dumps(identity))
            metric_path = path / 'metrics.json'
            metrics = baseline.read_json(metric_path)
            metrics['scoring_version'] = 1
            row = test_compare.descriptor(.75 if name.startswith('candidate') else .5, 'ratio')
            row.update(window=identity['input']['analysis_windows']['full'], numerator=3, denominator=4)
            metrics['windows']['full']['visible_frame_success_iou_50'] = row
            metric_path.write_text(json.dumps(metrics))
            checked(path)
            return path

        refs = [scored(f'reference-{index}', original) for index in range(3)]
        candidates = [scored(f'candidate-{index}', replacement) for index in range(3)]
        destination = self.root / 'base'
        baseline.freeze(refs, destination)
        declaration = {'schema_version': 1, 'reference_bundle': bundle(original),
                       'candidate_bundle': bundle(replacement), 'changed_roles': [detector]}
        self.assertEqual(compare.compare(destination, candidates)['status'], 'incomparable')
        report = compare.compare(destination, candidates, model_comparison=declaration)
        self.assertEqual(report['status'], 'comparable')
        score = next(row for row in report['metrics'] if row['metric'] == 'full.visible_frame_success_iou_50')
        self.assertEqual(score['percentage_points'], 25)
        self.assertEqual(score['candidate']['runs'][0]['denominator'], 4)
        reference_run = baseline.load_run(refs[0])
        candidate_run = baseline.load_run(candidates[0])
        for run in (reference_run, candidate_run):
            del run['identity']['code']['project_libraries']
        missing = compare._verify_model_cohorts(declaration, [reference_run], [candidate_run])
        self.assertEqual([item['reason'] for item in missing],
                         ['missing_or_invalid_project_library_fingerprints'] * 2)

        self.assertEqual(compare.compare(destination, candidates[:2],
                                         model_comparison=declaration)['status'], 'incomparable')
        completion_path = candidates[2] / 'completion.json'
        qualified = baseline.read_json(completion_path)
        completion_path.write_text(json.dumps({**qualified, 'qualified': False, 'reasons': ['replay failed']}))
        rejected = compare.compare(destination, candidates, model_comparison=declaration)
        self.assertEqual(rejected['status'], 'incomparable')
        self.assertEqual(rejected['metrics'], [])
        self.assertTrue(any(item['field'] == 'candidate.runs[2]' and 'replay failed' in item['detail']
                            for item in rejected['differences']))
        completion_path.write_text(json.dumps(qualified))

        identity_path = candidates[0] / 'identity.json'
        original_identity = baseline.read_json(identity_path)
        cases = (
            ('comparison_group.models.' + model_bundle.MODEL_KEYS[1],
             lambda record: record['comparison_group']['models'].update({model_bundle.MODEL_KEYS[1]: 'c' * 64})),
            ('comparison_group.algorithm',
             lambda record: record['comparison_group'].update(algorithm='other-settings')),
            ('code.source_sha256',
             lambda record: record['code'].update(source_sha256='9' * 64)),
            ('code.project_libraries',
             lambda record: record['code'].pop('project_libraries')),
            ('comparison_group.ground_truth.scorer_sha256',
             lambda record: record['comparison_group']['ground_truth'].update(scorer_sha256='2' * 64)),
        )
        for field, alter in cases:
            with self.subTest(field=field):
                identity = copy.deepcopy(original_identity)
                alter(identity)
                identity_path.write_text(json.dumps(identity))
                checked(candidates[0])
                rejected = compare.compare(destination, candidates, model_comparison=declaration)
                self.assertEqual(rejected['status'], 'incomparable')
                self.assertTrue(any(item['field'].endswith(field) for item in rejected['differences']))

        labels = candidates[0] / ground_truth.LABEL_ROWS
        labels.write_text('{"fixture_frame_id":0,"new_label":true}\n')
        identity = copy.deepcopy(original_identity)
        identity['comparison_group']['ground_truth']['labels_sha256'] = baseline.sha256(labels)
        identity_path.write_text(json.dumps(identity))
        checked(candidates[0])
        rejected = compare.compare(destination, candidates, model_comparison=declaration)
        self.assertTrue(any(item['field'].endswith('ground_truth.labels_sha256') for item in rejected['differences']))
