#!/usr/bin/env python3
"""The configs tools/gizwits_schema_to_yaml.py drafts for the MD-4 dosers against their examples.

python tests/draft_test.py [work directory]
"""

from concurrent.futures import ThreadPoolExecutor
import json
from pathlib import Path
import re
import subprocess
import sys
import tempfile

import yaml

ROOT = Path(__file__).resolve().parent.parent
MODELS = {
    "jebao-md44": "1aa33c38ba9d4b78a9e7796705b2fad7",
    "jebao-md45": "5ab6019f2dbb4ae7a42b48d2b8ce0530",
}
PLATFORMS = ("switch", "select", "number", "sensor", "binary_sensor", "text_sensor")
SECRETS = """\
api_key: "MDEyMzQ1Njc4OWFiY2RlZjAxMjM0NTY3ODlhYmNkZWY="
wifi_ssid: ci
wifi_password: ci-password
"""


class Loader(yaml.SafeLoader):
    """The output of 'esphome config', tags dropped."""


Loader.add_multi_constructor("!", lambda loader, tag, node: node.value)


def validate(file: Path) -> dict:
    result = subprocess.run(
        [sys.executable, "-m", "esphome", "config", str(file)],
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
        check=False,
    )
    if result.returncode != 0:
        raise RuntimeError(f"{file.name}: {(result.stdout + result.stderr)[-1500:]}")
    return yaml.load(result.stdout, Loader)


def summary(config: dict) -> dict:
    """What the draft and the example must share: all but the ids, the model names and the watchdog."""
    hub = config["jebao"][0] if isinstance(config["jebao"], list) else config["jebao"]
    result = {key: hub[key] for key in hub if key not in ("id", "mcu_watchdog")}
    for platform in PLATFORMS:
        for entity in config.get(platform) or []:
            if entity["platform"] != "jebao" or "model" in entity:
                continue
            result[f"{platform} {entity.get('device_id', '')} {entity['name']}"] = {
                key: value for key, value in entity.items() if key != "id"
            }
    return json.loads(json.dumps(result))


def main() -> int:
    failed = 0
    with (
        tempfile.TemporaryDirectory(
            dir=sys.argv[1] if len(sys.argv) > 1 else None
        ) as work,
        ThreadPoolExecutor() as pool,
    ):
        folder = Path(work)
        (folder / "secrets.yaml").write_text(SECRETS, encoding="utf-8")
        for file in (ROOT / "examples").glob("jebao-md4*.yaml"):
            (folder / file.name).write_bytes(file.read_bytes())
        for model, key in MODELS.items():
            subprocess.run(
                [
                    sys.executable,
                    str(ROOT / "tools" / "gizwits_schema_to_yaml.py"),
                    str(ROOT / "docs" / "schemas" / f"{key}.json"),
                    "-o",
                    str(folder / f"{model}-draft.yaml"),
                ],
                check=True,
            )
        local = f"source:\n      type: local\n      path: {(ROOT / 'components').as_posix()}"
        for file in folder.glob("jebao-*.yaml"):
            text = file.read_text(encoding="utf-8")
            text = re.sub(r"source: github://Bl00d-B0b/esphome-jebao@\S+", local, text)
            file.write_text(text, encoding="utf-8")
        jobs = {
            name: pool.submit(validate, folder / f"{name}.yaml")
            for model in MODELS
            for name in (model, f"{model}-draft")
        }
        for model in MODELS:
            example = summary(jobs[model].result())
            draft = summary(jobs[f"{model}-draft"].result())
            for key in sorted(example.keys() | draft.keys()):
                if example.get(key) != draft.get(key):
                    failed += 1
                    print(f"FAIL {model} {key}: {example.get(key)} != {draft.get(key)}")
            print(f"{model}: {len(example)} settings and entities compared")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
