"""Build the offline scene shared by both desktop hosts. Python 3.9+, standard library."""
import base64
import hashlib
import json
from pathlib import Path
import re
import wave


ROOT = Path(__file__).resolve().parent
SCENE = ROOT / 'scene'
ASSETS = ROOT / 'assets'


def encode(data):
    return base64.b64encode(data).decode('ascii')


def load_images():
    names = json.loads((SCENE / 'image-order.json').read_text(encoding='utf-8'))
    images = {}
    for name in names:
        if not re.fullmatch(r'[A-Za-z0-9-]+', name) or name in images:
            raise ValueError(f'Invalid or duplicate image key: {name}')
        data = (ASSETS / 'images' / (name + '.png')).read_bytes()
        if not data.startswith(b'\x89PNG\r\n\x1a\n'):
            raise ValueError(f'Expected PNG: {name}')
        images[name] = 'data:image/png;base64,' + encode(data)
    return images


def load_sound(index):
    path = ASSETS / 'sounds' / f'fish{index}.wav'
    with wave.open(str(path), 'rb') as sound:
        if sound.getparams()[:3] != (1, 2, 24000) or sound.getcomptype() != 'NONE':
            raise ValueError(f'Expected 24 kHz mono 16-bit PCM: {path}')
        data = sound.readframes(sound.getnframes())
        if not data or len(data) != sound.getnframes() * 2:
            raise ValueError(f'Empty or truncated audio: {path}')
        return encode(data)


def main():
    template = (SCENE / 'Desktop.template.html').read_text(encoding='utf-8')

    def vector(match):
        path = ASSETS / 'vectors' / (match[1] + '.canvas')
        return path.read_text(encoding='utf-8').removesuffix('\n')

    html = re.sub(r'/\* @vector:([a-z-]+) \*/', vector, template)
    for name, data in [('images', load_images()), ('sounds', [load_sound(i) for i in range(9)])]:
        token = f'/* @{name} */'
        if html.count(token) != 1:
            raise ValueError(f'Expected exactly one {token}')
        html = html.replace(token, json.dumps(data))
    if '/* @vector:' in html:
        raise ValueError('Unresolved drawing in scene template')
    output = ROOT / 'build' / 'Desktop.html'
    output.parent.mkdir(exist_ok=True)
    payload = html.encode('utf-8')
    output.write_bytes(payload)
    print('Desktop.html SHA-256:', hashlib.sha256(payload).hexdigest())


if __name__ == '__main__':
    main()
