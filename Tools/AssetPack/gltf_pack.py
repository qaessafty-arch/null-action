"""
glTF -> single-mesh GLB packer for the NULL-ACTION real-asset pack.

Poly Haven ships many models as one glTF holding several variants side by side (tree_a, tree_b...)
or one object in several parts (crate body + lid). Unreal imports each glTF node as its own mesh,
which is awkward to place from code. This tool turns them into one clean GLB per object:

  * variants are split into separate files, each re-centred on its own origin;
  * the parts of one object are merged into one mesh, transforms baked into the vertices;
  * LOD1+ nodes are dropped (Nanite makes them unnecessary);
  * foliage that Poly Haven marks as BLEND with a JPG colour map (no alpha channel) gets its
    separate alpha map merged into a PNG and becomes MASK (cut-out), which Nanite can draw;
  * textures are embedded, so each GLB is a single self-contained file.

Pure Python + numpy + Pillow. No Blender needed.
"""
import io
import json
import mimetypes
import os
import re
import struct

import numpy as np

COMPONENT = {5120: np.int8, 5121: np.uint8, 5122: np.int16, 5123: np.uint16, 5125: np.uint32, 5126: np.float32}
WIDTH = {'SCALAR': 1, 'VEC2': 2, 'VEC3': 3, 'VEC4': 4, 'MAT4': 16}
LOD_REST = re.compile(r'_LOD[1-9]\d*$', re.IGNORECASE)


def quat_matrix(q):
    x, y, z, w = q
    return np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
                     [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
                     [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])


def node_matrix(node):
    """4x4 local transform of a glTF node."""
    if 'matrix' in node:
        return np.array(node['matrix'], dtype=np.float64).reshape(4, 4).T
    m = np.eye(4)
    rs = quat_matrix(node['rotation']) if 'rotation' in node else np.eye(3)
    m[:3, :3] = rs @ np.diag(np.array(node.get('scale', [1, 1, 1]), dtype=np.float64))
    m[:3, 3] = node.get('translation', [0, 0, 0])
    return m


class Source:
    def __init__(self, path):
        self.path = path
        self.dir = os.path.dirname(path)
        self.g = json.load(open(path))
        self.buffers = [open(os.path.join(self.dir, b['uri']), 'rb').read() for b in self.g['buffers']]

    def accessor(self, index):
        a = self.g['accessors'][index]
        view = self.g['bufferViews'][a['bufferView']]
        dtype = np.dtype(COMPONENT[a['componentType']])
        width = WIDTH[a['type']]
        offset = view.get('byteOffset', 0) + a.get('byteOffset', 0)
        stride = view.get('byteStride', 0) or dtype.itemsize * width
        raw = np.frombuffer(self.buffers[view['buffer']], dtype=np.uint8,
                            count=stride * (a['count'] - 1) + dtype.itemsize * width, offset=offset)
        rows = np.lib.stride_tricks.as_strided(raw, shape=(a['count'], dtype.itemsize * width), strides=(stride, 1)).copy()
        return rows.view(dtype).reshape(a['count'], width), a

    def objects(self):
        """[(name, [(mesh_node_index, 4x4 world matrix relative to the object's root)])], one per object."""
        nodes = self.g['nodes']
        scene = self.g['scenes'][self.g.get('scene', 0)]
        roots = list(scene['nodes'])
        # A single empty root holding several children: the children are the objects.
        if len(roots) == 1 and 'mesh' not in nodes[roots[0]] and len(nodes[roots[0]].get('children', [])) > 1:
            roots = list(nodes[roots[0]]['children'])

        def collect(index, parent, out):
            node = nodes[index]
            if LOD_REST.search(node.get('name', '')):
                return
            world = parent @ node_matrix(node)
            if 'mesh' in node:
                out.append((index, world))
            for child in node.get('children', []):
                collect(child, world, out)

        result = []
        for root in roots:
            parts = []
            collect(root, np.eye(4), parts)
            if parts:
                result.append((nodes[root].get('name', 'object'), parts))
        return result


class Output:
    def __init__(self):
        self.bin = bytearray()
        self.g = {'asset': {'version': '2.0', 'generator': 'NullAction AssetPack'}, 'buffers': [], 'bufferViews': [],
                  'accessors': [], 'meshes': [], 'nodes': [], 'scenes': [{'nodes': [0]}], 'scene': 0,
                  'materials': [], 'textures': [], 'images': [], 'samplers': []}

    def view(self, data, target=None):
        while len(self.bin) % 4:
            self.bin.append(0)
        entry = {'buffer': 0, 'byteOffset': len(self.bin), 'byteLength': len(data)}
        if target:
            entry['target'] = target
        self.bin += data
        self.g['bufferViews'].append(entry)
        return len(self.g['bufferViews']) - 1

    def accessor(self, array, like, target, with_bounds=False):
        array = np.ascontiguousarray(array.astype(COMPONENT[like['componentType']]))
        entry = {'bufferView': self.view(array.tobytes(), target), 'componentType': like['componentType'],
                 'count': len(array), 'type': like['type']}
        if like.get('normalized'):
            entry['normalized'] = True
        if with_bounds:
            entry['min'] = array.min(0).tolist()
            entry['max'] = array.max(0).tolist()
        self.g['accessors'].append(entry)
        return len(self.g['accessors']) - 1

    def write(self, path, name):
        for key in ['textures', 'images', 'samplers', 'materials']:
            if not self.g[key]:
                del self.g[key]
        while len(self.bin) % 4:
            self.bin.append(0)
        self.g['buffers'] = [{'byteLength': len(self.bin)}]
        text = json.dumps(self.g, separators=(',', ':')).encode()
        text += b' ' * ((4 - len(text) % 4) % 4)
        with open(path, 'wb') as f:
            f.write(struct.pack('<III', 0x46546C67, 2, 12 + 8 + len(text) + 8 + len(self.bin)))
            f.write(struct.pack('<II', len(text), 0x4E4F534A))
            f.write(text)
            f.write(struct.pack('<II', len(self.bin), 0x004E4942))
            f.write(self.bin)


def pack_object(src, parts, out_path, recentre=True, offset=(0, 0, 0), alpha_maps=None, scale=1.0):
    """Write one GLB holding every primitive of `parts` (from Source.objects) as one mesh."""
    alpha_maps = alpha_maps or {}
    out = Output()
    materials, textures, images, samplers = {}, {}, {}, {}

    def sampler(i):
        if i not in samplers:
            out.g['samplers'].append(src.g['samplers'][i])
            samplers[i] = len(out.g['samplers']) - 1
        return samplers[i]

    def image(i):
        if i not in images:
            im = src.g['images'][i]
            path = os.path.join(src.dir, im['uri'])
            mime = im.get('mimeType') or mimetypes.guess_type(path)[0] or 'image/jpeg'
            out.g['images'].append({'bufferView': out.view(open(path, 'rb').read()), 'mimeType': mime,
                                    'name': os.path.splitext(os.path.basename(path))[0]})
            images[i] = len(out.g['images']) - 1
        return images[i]

    def texture(i):
        if i not in textures:
            t = dict(src.g['textures'][i])
            t['source'] = image(t['source'])
            if 'sampler' in t:
                t['sampler'] = sampler(t['sampler'])
            out.g['textures'].append(t)
            textures[i] = len(out.g['textures']) - 1
        return textures[i]

    def rgba_texture(colour_texture, alpha_path):
        from PIL import Image
        im = src.g['images'][src.g['textures'][colour_texture]['source']]
        rgb = Image.open(os.path.join(src.dir, im['uri'])).convert('RGB')
        rgb.putalpha(Image.open(alpha_path).convert('L').resize(rgb.size))
        buf = io.BytesIO()
        rgb.save(buf, 'PNG', optimize=True)
        name = os.path.splitext(os.path.basename(im['uri']))[0] + '_rgba'
        out.g['images'].append({'bufferView': out.view(buf.getvalue()), 'mimeType': 'image/png', 'name': name})
        t = dict(src.g['textures'][colour_texture])
        t['source'] = len(out.g['images']) - 1
        if 'sampler' in t:
            t['sampler'] = sampler(t['sampler'])
        out.g['textures'].append(t)
        return len(out.g['textures']) - 1

    def remap(value):
        if isinstance(value, dict):
            result = {}
            for key, item in value.items():
                if key.endswith('Texture') and isinstance(item, dict) and 'index' in item:
                    item = dict(item)
                    item['index'] = texture(item['index'])
                    result[key] = item
                else:
                    result[key] = remap(item)
            return result
        if isinstance(value, list):
            return [remap(item) for item in value]
        return value

    def material(i):
        if i not in materials:
            original = src.g['materials'][i]
            m = remap(original)
            mode = original.get('alphaMode')
            alpha = alpha_maps.get(original.get('name', ''))
            base = original.get('pbrMetallicRoughness', {}).get('baseColorTexture')
            if alpha and base:
                # Poly Haven sometimes leaves foliage opaque in the glTF but ships its alpha map separately.
                m['pbrMetallicRoughness']['baseColorTexture'] = dict(m['pbrMetallicRoughness']['baseColorTexture'],
                                                                     index=rgba_texture(base['index'], alpha))
            if mode in ('BLEND', 'MASK') or (alpha and base):
                # Cut-out: Nanite can draw it and it sorts correctly in dense foliage.
                m['alphaMode'] = 'MASK'
                m['alphaCutoff'] = 0.4
                m['doubleSided'] = True
            out.g['materials'].append(m)
            materials[i] = len(out.g['materials']) - 1
        return materials[i]

    # Re-centre a variant on its own spot (x/z of its root), keeping its height.
    shift = np.zeros(3)
    if recentre == 'bbox' and parts:
        # A merged patch (clumps, pebbles): centre the whole patch on its origin.
        low, high = np.full(3, np.inf), np.full(3, -np.inf)
        for node_index, world in parts:
            for prim in src.g['meshes'][src.g['nodes'][node_index]['mesh']]['primitives']:
                points = src.accessor(prim['attributes']['POSITION'])[0].astype(np.float64) @ world[:3, :3].T + world[:3, 3]
                low, high = np.minimum(low, points.min(0)), np.maximum(high, points.max(0))
        shift = -np.array([(low[0] + high[0]) * 0.5, 0.0, (low[2] + high[2]) * 0.5])
    elif recentre and parts:
        shift = -np.array([parts[0][1][0, 3], 0.0, parts[0][1][2, 3]])
    shift = shift + np.array(offset, dtype=np.float64)

    primitives = []
    for node_index, world in parts:
        linear = world[:3, :3]
        move = world[:3, 3]
        normal_matrix = np.linalg.inv(linear).T
        for prim in src.g['meshes'][src.g['nodes'][node_index]['mesh']]['primitives']:
            attributes = {}
            for name, index in prim['attributes'].items():
                data, info = src.accessor(index)
                if info['componentType'] == 5126:
                    data = data.astype(np.float64)
                if name == 'POSITION':
                    data = (data @ linear.T + move + shift) * scale
                elif name == 'NORMAL':
                    data = data @ normal_matrix.T
                    data /= np.maximum(np.linalg.norm(data, axis=1, keepdims=True), 1e-12)
                elif name == 'TANGENT':
                    xyz = data[:, :3] @ linear.T
                    xyz /= np.maximum(np.linalg.norm(xyz, axis=1, keepdims=True), 1e-12)
                    data = np.hstack([xyz, data[:, 3:4]])
                attributes[name] = out.accessor(data, info, 34962, name == 'POSITION')
            new_prim = {'attributes': attributes, 'mode': prim.get('mode', 4)}
            if 'indices' in prim:
                data, info = src.accessor(prim['indices'])
                info = dict(info)
                info['componentType'] = 5125
                new_prim['indices'] = out.accessor(data.astype(np.uint32), info, 34963)
            if 'material' in prim:
                new_prim['material'] = material(prim['material'])
            primitives.append(new_prim)

    name = os.path.splitext(os.path.basename(out_path))[0]
    out.g['meshes'].append({'name': name, 'primitives': primitives})
    out.g['nodes'].append({'name': name, 'mesh': 0})
    if 'extensionsUsed' in src.g:
        out.g['extensionsUsed'] = list(src.g['extensionsUsed'])
    out.write(out_path, name)
    triangles = sum(out.g['accessors'][p['indices']]['count'] // 3 for p in primitives if 'indices' in p)
    return triangles
