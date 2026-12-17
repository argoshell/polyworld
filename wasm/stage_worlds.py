"""Built-in worlds for the browser version (wasm/worlds/worlds.json).

  stage_worlds.py sources        print each world's source worldfile
  stage_worlds.py stage <dir>    copy each to <dir>/<id>.wf and write
                                 <dir>/worlds.json for the page
"""
import json
import os
import shutil
import sys

MANIFEST = 'wasm/worlds/worlds.json'


def load():
    with open(MANIFEST) as f:
        manifest = json.load(f)
    ids = [w['id'] for w in manifest['worlds']]
    assert len(ids) == len(set(ids)), 'duplicate world id'
    assert manifest['default'] in ids, 'default world not listed'
    return manifest


def main():
    manifest = load()
    if sys.argv[1] == 'sources':
        print(' '.join(w['source'] for w in manifest['worlds']))
    elif sys.argv[1] == 'stage':
        out = sys.argv[2]
        os.makedirs(out, exist_ok=True)
        page = {'default': manifest['default'], 'worlds': []}
        for w in manifest['worlds']:
            shutil.copyfile(w['source'], os.path.join(out, w['id'] + '.wf'))
            entry = {k: v for k, v in w.items() if k != 'source'}
            entry['file'] = w['id'] + '.wf'
            entry['origin'] = w['source']
            page['worlds'].append(entry)
        with open(os.path.join(out, 'worlds.json'), 'w') as f:
            json.dump(page, f, indent=1)
        print('staged %d worlds in %s' % (len(page['worlds']), out))
    else:
        sys.exit(__doc__)


if __name__ == '__main__':
    main()
