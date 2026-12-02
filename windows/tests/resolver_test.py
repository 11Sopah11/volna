"""Run the embedded optional resolver against a stub of the service client."""
import contextlib
import io
import json
from pathlib import Path
import re
import sys
from types import SimpleNamespace
from unittest.mock import patch

source = (Path(__file__).resolve().parents[1] / 'python_library.cpp').read_text()
script = compile(re.search(r'R"py\((.*?)\)py"', source, re.S)[1], '<volna-by-id>', 'exec')
api = 'http://127.0.0.1:8913'


def fmt(rate, preview=False, codec='mp3', direct=False, address=None):
    return SimpleNamespace(bitrate_in_kbps=rate, preview=preview, codec=codec,
                           download_info_url=address or f'{api}/get-mp3/42/{rate}', direct=direct)


def invoke(samples, expected_keys, argv=None):
    calls = []

    class Client:
        def __init__(self, token, base_url):
            assert token == 'unit-test-only' and base_url == api

        def tracks_download_info(self, key, timeout):
            calls.append(key)
            assert timeout == 10
            return samples.get(key, ())

    task = dict(fixture=api, token='unit-test-only', id='42', album='17')
    out = io.StringIO()
    with (patch.dict(sys.modules, {'yandex_music': SimpleNamespace(Client=Client)}),
          patch.object(sys, 'stdin', SimpleNamespace(buffer=io.BytesIO(json.dumps(task).encode()))),
          patch.object(sys, 'argv', ['resolve_track_22.py', *(argv or ())]),
          contextlib.redirect_stdout(out)):
        if argv:
            try:
                exec(script, {})
            except SystemExit as e:
                assert e.code == 0
        else:
            exec(script, {})
    text = out.getvalue()
    assert 'unit-test-only' not in text
    assert calls == expected_keys, calls
    if argv:
        assert text == 'VOLNA_LIBRARY_OK\n'
        return []
    assert len(text.encode()) <= 60000
    return json.loads(text) if text else []


def main():
    invoke({}, [], ['--check'])
    picks = invoke({'42:17': [fmt(320, True), fmt(192), fmt(320, False, 'aac'), fmt('junk')],
                    '42': [fmt(128), fmt(256, False, 'MP3', True), fmt(192)]},
                   ['42:17', '42'])
    assert [(p['kbps'], bool(p['url'])) for p in picks] == [(256, True), (192, False), (128, False)], picks
    picks = invoke({'42:17': [fmt(320, False, direct=True), fmt(192)], '42': [fmt(384)]}, ['42:17'])
    assert [p['kbps'] for p in picks] == [320, 192]
    assert not invoke({'42:17': [fmt(320, 'true'), fmt(192, True)]}, ['42:17', '42'])
    picks = invoke({'42:17': [fmt(256), fmt(384), fmt(192)]}, ['42:17', '42'])
    assert [p['kbps'] for p in picks] == [384, 256, 192]
    picks = invoke({'42:17': [fmt(240 + i, address=f'{api}/{i}/' + 'a' * 11000) for i in range(8)]}, ['42:17', '42'])
    assert len(picks) == 5 and picks[0]['kbps'] == 247
    print('OPTIONAL_RESOLVER_PASS: exact ID, bitrate preference and fallback, preview/codec filtering, bounded JSON')


if __name__ == '__main__':
    main()
