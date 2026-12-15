"""Read immutable version-one Offline records without execution dependencies."""
import hashlib
import json
from pathlib import Path


def sha256(path):
    digest = hashlib.sha256()
    with Path(path).open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def unique_object(items):
    result = {}
    for key, value in items:
        if key in result:
            raise ValueError(f"Duplicate JSON key: {key}")
        result[key] = value
    return result


def read_json(path):
    return json.loads(Path(path).read_text(), object_pairs_hook=unique_object)


def read_lines(path):
    return [json.loads(line, object_pairs_hook=unique_object)
            for line in Path(path).read_text().splitlines() if line.strip()]


def read_run(directory):
    root = Path(directory).resolve(strict=True)
    result = {"root": root}
    result["record_issues"] = []
    for name in ("run", "preparation", "completion"):
        path = root / f"{name}.json"
        if not path.exists() and name != "run":
            result[name] = dict(schema_version=1, complete=False, reason=f"missing_{name}_record")
            result["record_issues"].append(f"Missing {name} record; evidence is incomplete")
        else:
            result[name] = read_json(path)
        if result[name].get("schema_version") != 1:
            raise ValueError(f"Unsupported {name} schema version")
    for name in ("frames", "replay", "publications"):
        path = root / f"{name}.jsonl"
        result[name] = read_lines(path) if path.exists() else []
        if not path.exists():
            result["record_issues"].append(f"Missing {name} records")
        if any(not isinstance(row, dict) or row.get("schema_version") != 1 for row in result[name]):
            raise ValueError(f"Unsupported {name} record version")
    path = root / "frame-dispositions.json"
    result["dispositions"] = read_json(path) if path.exists() else []
    if not path.exists():
        result["record_issues"].append("Missing terminal frame dispositions")
    return result


def analysis_settings(path):
    if path is None:
        return {}
    path = Path(path).resolve(strict=True)
    try:
        settings = read_json(path)
    except json.JSONDecodeError:
        try:
            import yaml
        except ImportError as error:
            raise ValueError("YAML analysis requires PyYAML; JSON analysis also works") from error
        class UniqueLoader(yaml.SafeLoader):
            pass
        def mapping(loader, node):
            return unique_object(loader.construct_pairs(node, deep=True))
        UniqueLoader.add_constructor(yaml.resolver.BaseResolver.DEFAULT_MAPPING_TAG, mapping)
        settings = yaml.load(path.read_text(), Loader=UniqueLoader)
    if not isinstance(settings, dict) or set(settings) - {"labels", "source_sha256", "target_label", "windows"}:
        raise ValueError("Analysis accepts only labels, source_sha256, target_label, and windows")
    if "labels" in settings:
        settings["labels"] = str((path.parent / settings["labels"]).resolve(strict=True))
    return settings
