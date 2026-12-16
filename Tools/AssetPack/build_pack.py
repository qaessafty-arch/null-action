"""
Builds the NULL-ACTION RealAssets pack from manifest.json.

    python -I Tools/AssetPack/build_pack.py <work_dir> <out_dir>

Downloads each CC0 Poly Haven model (and the foliage alpha maps), packs it with gltf_pack into
<out_dir>/Models/*.glb, downloads the terrain photo textures into <out_dir>/Terrain, and writes
<out_dir>/pack.json (what each mesh is for) plus <out_dir>/DefaultGame_snippet.ini (the asset
settings that Config/DefaultGame.ini uses). Re-running skips models that are already built.
"""
import json
import os
import shutil
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gltf_pack  # noqa: E402

API = 'https://api.polyhaven.com/files/'
ROOT = '/Game/NullAction/Real'


def fetch(url, path):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    if not os.path.exists(path):
        subprocess.run(['curl', '-sS', '-m', '1800', '-L', '--retry', '3', '-o', path, url], check=True)


SKETCHFAB = 'https://api.sketchfab.com/v3/models/'
ALLOWED_LICENCES = {'cc0', 'by'}  # Public domain, or free with credit. Never NC/ND/SA/editorial/paid.


def sketchfab_glb(uid, work):
    """Downloads a Sketchfab model as GLB after checking its licence. Needs the owner's Sketchfab API
    token, which the network proxy adds to requests to api.sketchfab.com (it is never stored here)."""
    meta_path = os.path.join(work, 'meta', 'sketchfab_' + uid + '.json')
    fetch(SKETCHFAB + uid, meta_path)
    meta = json.load(open(meta_path))
    slug = (meta.get('license') or {}).get('slug')
    if slug not in ALLOWED_LICENCES or not meta.get('isDownloadable'):
        raise SystemExit('Sketchfab model %s (%s) has licence %s or is not downloadable: refusing.' % (uid, meta.get('name'), slug))
    target = os.path.join(work, 'sketchfab', uid + '.glb')
    if not os.path.exists(target):
        for attempt in range(8):
            links = json.loads(subprocess.run(['curl', '-sS', '-m', '120', SKETCHFAB + uid + '/download'],
                                              capture_output=True, text=True, check=True).stdout)
            if 'Too many requests' not in str(links.get('detail', '')):
                break
            wait = 30 * (attempt + 1)  # Sketchfab limits downloads per minute: wait and try again.
            print('   Sketchfab rate limit, waiting %d s...' % wait, flush=True)
            time.sleep(wait)
        if 'glb' not in links:
            raise SystemExit('Sketchfab gave no GLB for %s: %s' % (uid, str(links)[:200]))
        fetch(links['glb']['url'], target)
    credit = {'name': meta.get('name'), 'author': meta['user']['username'], 'url': meta.get('viewerUrl'),
              'licence': meta['license'].get('label'), 'slug': slug}
    return target, credit


def files_of(asset_id, work):
    path = os.path.join(work, 'meta', asset_id + '.json')
    fetch(API + asset_id, path)
    return json.load(open(path))


def alpha_for(material_name, asset_id, files, alpha_dir, res):
    """Poly Haven keeps foliage alpha as a separate map: <part>_alpha (or Alpha for single-part assets)."""
    keys = [k for k in files if k.lower().endswith('alpha')]
    if not keys:
        return None
    part = material_name[len(asset_id) + 1:] if material_name.startswith(asset_id + '_') else ''
    chosen = None
    for key in keys:
        prefix = key[:-len('_alpha')] if key.lower().endswith('_alpha') else ''
        if prefix and (prefix == part or prefix in material_name):
            chosen = key
            break
    if not chosen:
        chosen = 'Alpha' if 'Alpha' in keys else (keys[0] if len(keys) == 1 else None)
    if not chosen:
        return None
    entry = files[chosen].get(res) or files[chosen].get('1k')
    url = (entry.get('jpg') or entry.get('png'))['url']
    path = os.path.join(alpha_dir, asset_id, chosen + os.path.splitext(url)[1])
    fetch(url, path)
    return path


def build(work, out):
    manifest = json.load(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'manifest.json')))
    models = os.path.join(out, 'Models')
    os.makedirs(models, exist_ok=True)
    pack = []
    for asset in manifest['assets']:
        if 'sketchfab' in asset:
            pack += build_sketchfab(asset, work, out, models)
            continue
        asset_id, res = asset['id'], asset.get('res', '1k')
        files = files_of(asset_id, work)
        gltf = files['gltf'][res]['gltf']
        src_dir = os.path.join(work, 'src', asset_id)
        main = os.path.join(src_dir, os.path.basename(gltf['url']))
        outputs_exist = os.path.exists(os.path.join(work, 'done', asset_id + '.json'))
        if outputs_exist:
            pack += json.load(open(os.path.join(work, 'done', asset_id + '.json')))
            continue
        fetch(gltf['url'], main)
        for rel, info in gltf.get('include', {}).items():
            fetch(info['url'], os.path.join(src_dir, rel))
        source = gltf_pack.Source(main)

        alpha_maps = {}
        for material in source.g.get('materials', []):
            # Any material with a matching alpha map is foliage, whatever the glTF says.
            found = alpha_for(material.get('name', ''), asset_id, files, os.path.join(work, 'alpha'), res)
            if found:
                alpha_maps[material['name']] = found

        objects = source.objects()
        exclude = asset.get('exclude', [])
        if exclude:
            nodes = source.g['nodes']
            objects = [(name, [p for p in parts if not any(x in nodes[p[0]].get('name', '') for x in exclude)])
                       for name, parts in objects if not any(x in name for x in exclude)]
            objects = [o for o in objects if o[1]]
        if asset.get('merge'):
            objects = [(asset['out'], [p for _, parts in objects for p in parts])]
        if 'pick' in asset:
            objects = [objects[i] for i in asset['pick'] if i < len(objects)]
        elif 'max' in asset:
            objects = objects[:asset['max']]

        built = []
        for index, (_, parts) in enumerate(objects):
            name = asset['out'] if len(objects) == 1 else '%s_%s' % (asset['out'], chr(ord('A') + index))
            target = os.path.join(models, name + '.glb')
            recentre = 'bbox' if asset.get('centre') else not asset.get('merge')
            tris = gltf_pack.pack_object(source, parts, target, recentre=recentre,
                                         offset=asset.get('offset', (0, 0, 0)), alpha_maps=alpha_maps,
                                         scale=asset.get('scale', 1.0))
            built.append({'mesh': name, 'source': asset_id, 'use': asset['use'], 'triangles': tris,
                          'kb': os.path.getsize(target) // 1024})
            print('%-22s %-24s %8d tris %7d KB' % (name, asset_id, tris, built[-1]['kb']), flush=True)
        os.makedirs(os.path.join(work, 'done'), exist_ok=True)
        json.dump(built, open(os.path.join(work, 'done', asset_id + '.json'), 'w'))
        pack += built
        shutil.rmtree(src_dir, ignore_errors=True)  # Sources are big; the packed GLB is all we need.

    terrain = os.path.join(out, 'Terrain')
    for texture_id in manifest['terrain']:
        files = files_of(texture_id, work)
        for key in ['Diffuse', 'nor_dx', 'Rough']:
            entry = files.get(key, {}).get('2k', {})
            item = entry.get('jpg') or entry.get('png')
            if item:
                fetch(item['url'], os.path.join(terrain, os.path.basename(item['url'])))

    json.dump({'meshes': pack, 'terrain': manifest['terrain']}, open(os.path.join(out, 'pack.json'), 'w'), indent=1)
    write_config(pack, os.path.join(out, 'DefaultGame_snippet.ini'))


def group_overlapping(source, objects):
    """Packs often store one tree as several objects (trunk, leaves). Objects whose ground footprints
    mostly overlap are one model: merge them."""
    import numpy as np
    boxes = []
    for _, parts in objects:
        points = []
        for node_index, world in parts:
            for prim in source.g['meshes'][source.g['nodes'][node_index]['mesh']]['primitives']:
                pos = source.accessor(prim['attributes']['POSITION'])[0].astype(np.float64)[::7]
                points.append(pos @ world[:3, :3].T + world[:3, 3])
        stack = np.vstack(points)
        boxes.append((stack[:, 0].min(), stack[:, 0].max(), stack[:, 2].min(), stack[:, 2].max()))
    parent = list(range(len(objects)))

    def root(i):
        while parent[i] != i:
            i = parent[i]
        return i
    for i in range(len(boxes)):
        for j in range(i + 1, len(boxes)):
            a, b = boxes[i], boxes[j]
            overlap = max(0, min(a[1], b[1]) - max(a[0], b[0])) * max(0, min(a[3], b[3]) - max(a[2], b[2]))
            smaller = min((a[1] - a[0]) * (a[3] - a[2]), (b[1] - b[0]) * (b[3] - b[2])) or 1e-9
            if overlap / smaller > 0.5:
                parent[root(j)] = root(i)
    groups = {}
    for i, (name, parts) in enumerate(objects):
        groups.setdefault(root(i), (name, []))[1].extend(parts)
    return list(groups.values())


def build_sketchfab(asset, work, out, models):
    """One Sketchfab entry: a static model (split/merged/sized like Poly Haven ones) or a rigged animal (kept whole)."""
    uid = asset['sketchfab']
    done = os.path.join(work, 'done', 'sketchfab_' + uid + '.json')
    if os.path.exists(done):
        return json.load(open(done))
    glb, credit = sketchfab_glb(uid, work)
    built = []
    if 'animal' in asset:
        animals = os.path.join(out, 'Animals')
        os.makedirs(animals, exist_ok=True)
        target = os.path.join(animals, asset['out'] + '.glb')
        info = gltf_pack.prepare_animal(glb, target, asset.get('head', '+x'), asset['length_m'])
        print('   measured: %.2f m long, %.2f m tall, tail at x=%.2f' % (info['length_m'], info['height_m'], info['tail_x']))
        built.append({'mesh': asset['out'], 'source': 'sketchfab:' + uid, 'use': ['animal:' + asset['animal']],
                      'length_m': asset['length_m'], 'credit': credit, 'kb': os.path.getsize(target) // 1024,
                      'animations': len(info['animations'])})
        print('%-22s %-24s %3d clips %7d KB  (%s by %s)' % (asset['out'], uid[:8], len(info['animations']),
                                                         built[-1]['kb'], credit['licence'], credit['author']), flush=True)
    else:
        source = gltf_pack.Source(glb)
        objects = source.objects() if asset.get('no_group') else group_overlapping(source, source.objects())
        if asset.get('merge'):
            objects = [(asset['out'], [p for _, parts in objects for p in parts])]
        if 'pick' in asset:
            objects = [objects[i] for i in asset['pick'] if i < len(objects)]
        elif 'max' in asset:
            objects = objects[:asset['max']]
        scale = asset.get('scale', 1.0)
        if 'scene_height' in asset:
            # A pack of several models: size the whole set together so big stays big and small stays small.
            ys = gltf_pack.posed_points(source)[:, 1]
            scale = asset['scene_height'] / max(1e-6, float(ys.max() - ys.min()))
        for index, (_, parts) in enumerate(objects):
            name = asset['out'] if len(objects) == 1 else '%s_%s' % (asset['out'], chr(ord('A') + index))
            target = os.path.join(models, name + '.glb')
            tris = gltf_pack.pack_object(source, parts, target, recentre='bbox', scale=scale,
                                         fit_height=asset.get('height'), ground=True)
            built.append({'mesh': name, 'source': 'sketchfab:' + uid, 'use': asset['use'], 'triangles': tris,
                          'kb': os.path.getsize(target) // 1024, 'credit': credit})
            print('%-22s %-24s %8d tris %7d KB  (%s by %s)' % (name, uid[:8], tris, built[-1]['kb'],
                                                             credit['licence'], credit['author']), flush=True)
    os.makedirs(os.path.dirname(done), exist_ok=True)
    json.dump(built, open(done, 'w'))
    return built


def path_of(mesh):
    return '"%s/%s/%s.%s"' % (ROOT, mesh, mesh, mesh)


def write_config(pack, target):
    biomes = {'grassland': 'Grassland', 'forest': 'Forest', 'mountains': 'Mountains', 'desert': 'Desert'}
    roles = {'trees': 'Trees', 'rocks': 'Rocks', 'details': 'Details', 'plants': 'Plants', 'bushes': 'Bushes'}
    lines = []
    for biome, field in biomes.items():
        parts = []
        for role, role_field in roles.items():
            meshes = [m['mesh'] for m in pack if '%s:%s' % (biome, role) in m['use']]
            if meshes:
                parts.append('%s=(%s)' % (role_field, ','.join(path_of(x) for x in meshes)))
        lines.append('%s=(%s)' % (field, ','.join(parts)))
    special = {'prop:campfire': 'Campfire=(Mesh=%s,Scale=0.75)', 'prop:crate': 'LootCrate=(Mesh=%s,Scale=0.85)',
               'weapon:pistol': 'Pistol=(Model=(Mesh=%s,Scale=1.0))',
               'weapon:rifle': 'AssaultRifle=(Model=(Mesh=%s,Scale=1.0))\nSniperRifle=(Model=(Mesh=%s,Scale=1.0))'}
    for m in pack:
        for use in m['use']:
            if use.startswith('animal:'):
                slot = use.split(':', 1)[1]
                lines.append('%s=(Mesh="%s/Animals/%s/%s.%s",Scale=1.0,bAutoFace=True)' % (
                    slot, ROOT, m['mesh'], m['mesh'], m['mesh']))
    for use, template in special.items():
        for m in pack:
            if use in m['use']:
                lines.append(template.replace('%s', path_of(m['mesh'])))
    lines.append('FireMaterial="%s/Effects/M_NA_Fire.M_NA_Fire"' % ROOT)
    lines.append('SmokeMaterial="%s/Effects/M_NA_Smoke.M_NA_Smoke"' % ROOT)
    open(target, 'w').write('\n'.join(lines) + '\n')


if __name__ == '__main__':
    build(sys.argv[1], sys.argv[2])
