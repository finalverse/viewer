"""Validate the bundled source language and Simplified Chinese string catalogs."""
import json
from pathlib import Path
root = Path(__file__).resolve().parents[2]
data = json.loads((root / 'indra/newview/app_settings/finalverse_strings.json').read_text())
assert data['schema'] == 'finalverse.viewer-strings/1'
assert set(data['en']) == set(data['zh-Hans'])
for locale in ('en', 'zh-Hans'):
    for key, text in data[locale].items():
        assert isinstance(text, str) and text.strip(), (locale, key)
        assert '\ufffd' not in text, (locale, key)
print(f"PASS: {len(data['en'])} bilingual keys, identical coverage, valid Unicode")
