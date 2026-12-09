"""Resolve explicit, checksummed model selections for run and comparison."""

import hashlib
from pathlib import Path
import re

import yaml


MODEL_KEYS = ('tracker.yolo_engine', 'tracker.nano_template_backbone',
              'tracker.nano_search_backbone', 'tracker.nano_head')


def load_bundle(path):
    from configuration import StrictLoader, fields, path_value

    path = Path(path)
    raw = path.read_bytes()
    try:
        data = yaml.load(raw, Loader=StrictLoader)
    except yaml.YAMLError as error:
        raise ValueError(f'{path}: invalid model bundle YAML: {error}') from error
    fields(data, {'schema_version', 'models'}, {'schema_version', 'models'}, str(path))
    if type(data['schema_version']) is not int or data['schema_version'] != 1:
        raise ValueError(f'{path}: unsupported model bundle schema_version')
    roles = set(MODEL_KEYS)
    fields(data['models'], roles, roles, f'{path}.models')
    models = {}
    for role in MODEL_KEYS:
        item = data['models'][role]
        field = f'{path}.models.{role}'
        fields(item, {'path', 'sha256'}, {'path', 'sha256'}, field)
        digest = item['sha256']
        if not isinstance(digest, str) or not re.fullmatch(r'[0-9a-f]{64}', digest):
            raise ValueError(f'{field}.sha256: expected 64 lowercase hexadecimal characters')
        models[role] = {'path': path_value(item['path'], path.parent, field + '.path'), 'sha256': digest}
    return {'path': str(path), 'sha256': hashlib.sha256(raw).hexdigest(),
            'content': {'schema_version': 1, 'models': models}}


def hashes(bundle):
    return {role: item['sha256'] for role, item in bundle['content']['models'].items()}


def load_comparison(declaration, directory):
    from configuration import fields, path_value

    at = '$.compare.model_comparison'
    bundle_keys = ('reference_bundle', 'candidate_bundle')
    keys = {*bundle_keys, 'changed_roles'}
    fields(declaration, keys, keys, at)
    changed = declaration['changed_roles']
    if (not isinstance(changed, list) or not changed or any(role not in MODEL_KEYS for role in changed)
            or len(set(changed)) != len(changed)):
        raise ValueError(at + '.changed_roles: expected unique, nonempty list of known model roles')
    manifests = {key: load_bundle(path_value(declaration[key], directory, at + '.' + key))
                 for key in bundle_keys}
    reference, candidate = (hashes(manifests[key]) for key in bundle_keys)
    actual = [role for role in MODEL_KEYS if reference[role] != candidate[role]]
    if set(actual) != set(changed):
        raise ValueError(f'{at}.changed_roles: expected {sorted(changed)}, manifests differ at {actual}')
    return {**manifests, 'schema_version': 1, 'changed_roles': actual}
