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

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gltf_pack  # noqa: E402

API = 'https://api.polyhaven.com/files/'
ROOT = '/Game/NullAction/Real'


def fetch(url, path):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    if not os.path.exists(path):
        subprocess.run(['curl', '-sS', '-m', '1800', '-L', '--retry', '3', '-o', path, url], check=True)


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
    for use, template in special.items():
        for m in pack:
            if use in m['use']:
                lines.append(template.replace('%s', path_of(m['mesh'])))
    open(target, 'w').write('\n'.join(lines) + '\n')


if __name__ == '__main__':
    build(sys.argv[1], sys.argv[2])
