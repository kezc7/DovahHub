"""Validate translator catalogues and bundle offline browser/native fallbacks."""
from pathlib import Path
import json
import re

# DHUB-214: inside DovahHub, the catalogues are web/menu/locales and the native fallback src/features/menu/English.h
root = Path(__file__).resolve().parents[2]
directory = root / 'web/menu/locales'
codes = ['en', 'fr', 'de', 'it', 'es', 'pl', 'tr', 'zh-CN', 'ja', 'ko']
catalogues = {code: json.loads((directory / (code + '.json')).read_text(encoding='utf-8')) for code in codes}
source = catalogues['en']
for code, strings in catalogues.items():
    assert strings.keys() == source.keys(), f'{code}: missing or extra messages'
    for key, text in strings.items():
        assert isinstance(text, str) and text.strip(), f'{code}/{key}: empty message'
        assert sorted(re.findall(r'\{\w+\}', text)) == sorted(re.findall(r'\{\w+\}', source[key])), f'{code}/{key}: placeholder mismatch'
        assert '<' not in text and '>' not in text, f'{code}/{key}: use plain text'
bundle = '/* Offline message catalogues. Rebuild with tools/menu/build-locales.py. */\nwindow.DovahMenuLocales = ' + json.dumps(catalogues, ensure_ascii=False, separators=(',', ':')) + ';\n'
(directory / 'catalogs.js').write_text(bundle, encoding='utf-8')
english = json.dumps(source, ensure_ascii=False, separators=(',', ':'))
assert ')DOVAH_EN"' not in english
(root / 'src/features/menu/English.h').write_text('#pragma once\n// English fallback for missing locale files.\ninline constexpr const char* kDovahMenuEnglish = R"DOVAH_EN(' + english + ')DOVAH_EN";\n', encoding='utf-8')
print(f'{len(codes)} catalogues validated: {len(source)} messages each; browser bundle and native fallback written.')
