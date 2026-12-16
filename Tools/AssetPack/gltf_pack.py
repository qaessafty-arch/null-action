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


def read_glb(path):
    """(json dict, binary chunk) of a .glb file."""
    data = open(path, 'rb').read()
    magic, _version, _length = struct.unpack('<III', data[:12])
    if magic != 0x46546C67:
        raise ValueError('not a GLB: ' + path)
    offset, gltf, binary = 12, None, b''
    while offset < len(data):
        size, kind = struct.unpack('<II', data[offset:offset + 8])
        chunk = data[offset + 8:offset + 8 + size]
        if kind == 0x4E4F534A:
            gltf = json.loads(chunk)
        elif kind == 0x004E4942:
            binary = chunk
        offset += 8 + size
    return gltf, binary


def write_glb(path, gltf, binary):
    text = json.dumps(gltf, separators=(',', ':')).encode()
    text += b' ' * ((4 - len(text) % 4) % 4)
    binary = bytes(binary) + b'\0' * ((4 - len(binary) % 4) % 4)
    with open(path, 'wb') as f:
        f.write(struct.pack('<III', 0x46546C67, 2, 12 + 8 + len(text) + 8 + len(binary)))
        f.write(struct.pack('<II', len(text), 0x4E4F534A))
        f.write(text)
        f.write(struct.pack('<II', len(binary), 0x004E4942))
        f.write(binary)


class Source:
    def __init__(self, path):
        self.path = path
        self.dir = os.path.dirname(path)
        if path.lower().endswith('.glb'):
            self.g, binary = read_glb(path)
            self.buffers = [binary if 'uri' not in b else open(os.path.join(self.dir, b['uri']), 'rb').read()
                            for b in self.g['buffers']]
        else:
            self.g = json.load(open(path))
            self.buffers = [open(os.path.join(self.dir, b['uri']), 'rb').read() for b in self.g['buffers']]

    def image_bytes(self, image):
        """(bytes, mime, name) of a glTF image, whether it's a file next to the glTF or inside the GLB."""
        if 'uri' in image and not image['uri'].startswith('data:'):
            path = os.path.join(self.dir, image['uri'])
            return (open(path, 'rb').read(), image.get('mimeType') or mimetypes.guess_type(path)[0] or 'image/jpeg',
                    os.path.splitext(os.path.basename(path))[0])
        if 'uri' in image:
            import base64
            header, payload = image['uri'].split(',', 1)
            return base64.b64decode(payload), header[5:].split(';')[0], image.get('name', 'image')
        view = self.g['bufferViews'][image['bufferView']]
        start = view.get('byteOffset', 0)
        return (bytes(self.buffers[view['buffer']][start:start + view['byteLength']]), image.get('mimeType', 'image/png'),
                image.get('name', 'image%d' % image['bufferView']))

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
        roots = [(index, np.eye(4)) for index in scene['nodes']]
        # Walk down wrapper nodes (Sketchfab adds several): while there is one empty root, its children are the roots.
        while len(roots) == 1 and 'mesh' not in nodes[roots[0][0]] and nodes[roots[0][0]].get('children'):
            index, parent = roots[0]
            world = parent @ node_matrix(nodes[index])
            roots = [(child, world) for child in nodes[index]['children']]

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
        for root, parent in roots:
            parts = []
            collect(root, parent, parts)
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


def pack_object(src, parts, out_path, recentre=True, offset=(0, 0, 0), alpha_maps=None, scale=1.0, fit_height=None, ground=False):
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
            data, mime, name = src.image_bytes(src.g['images'][i])
            out.g['images'].append({'bufferView': out.view(data), 'mimeType': mime, 'name': name})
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
        data, _mime, base_name = src.image_bytes(src.g['images'][src.g['textures'][colour_texture]['source']])
        rgb = Image.open(io.BytesIO(data)).convert('RGB')
        rgb.putalpha(Image.open(alpha_path).convert('L').resize(rgb.size))
        buf = io.BytesIO()
        rgb.save(buf, 'PNG', optimize=True)
        name = base_name + '_rgba'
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
    low, high = np.full(3, np.inf), np.full(3, -np.inf)
    if (recentre == 'bbox' or fit_height or ground) and parts:
        for node_index, world in parts:
            for prim in src.g['meshes'][src.g['nodes'][node_index]['mesh']]['primitives']:
                points = src.accessor(prim['attributes']['POSITION'])[0].astype(np.float64) @ world[:3, :3].T + world[:3, 3]
                low, high = np.minimum(low, points.min(0)), np.maximum(high, points.max(0))
        if fit_height:
            # Sketchfab models come in any units: size them to a real-world height (metres).
            scale = fit_height / max(1e-6, high[1] - low[1])
    if recentre == 'bbox' and parts:
        # A merged patch (clumps, pebbles) or a downloaded model: centre it on its origin.
        shift = -np.array([(low[0] + high[0]) * 0.5, 0.0, (low[2] + high[2]) * 0.5])
    elif recentre and parts:
        shift = -np.array([parts[0][1][0, 3], 0.0, parts[0][1][2, 3]])
    if ground and parts:
        shift[1] = -low[1]  # Stand it on the ground.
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


def node_worlds(g):
    """World matrix of every node in the active scene (rest pose)."""
    worlds = {}

    def walk(index, parent):
        world = parent @ node_matrix(g['nodes'][index])
        worlds[index] = world
        for child in g['nodes'][index].get('children', []):
            walk(child, world)
    for root in g['scenes'][g.get('scene', 0)]['nodes']:
        walk(root, np.eye(4))
    return worlds


def posed_points(src, step=1):
    """
    Vertex positions as the model actually appears: skinned meshes are placed by their skeleton
    (joint world x inverse bind matrix, using each vertex's strongest joint); others by their node.
    """
    worlds = node_worlds(src.g)
    out = []
    for node_index, node in enumerate(src.g['nodes']):
        if 'mesh' not in node or node_index not in worlds:
            continue
        skin = src.g['skins'][node['skin']] if 'skin' in node else None
        joint_mats = None
        if skin:
            ibms = src.accessor(skin['inverseBindMatrices'])[0].reshape(-1, 4, 4).transpose(0, 2, 1) if 'inverseBindMatrices' in skin \
                else np.tile(np.eye(4), (len(skin['joints']), 1, 1))
            joint_mats = np.array([worlds.get(j, np.eye(4)) @ ibms[k] for k, j in enumerate(skin['joints'])])
        for prim in src.g['meshes'][node['mesh']]['primitives']:
            pos = src.accessor(prim['attributes']['POSITION'])[0].astype(np.float64)[::step]
            homo = np.hstack([pos, np.ones((len(pos), 1))])
            if joint_mats is not None and 'JOINTS_0' in prim['attributes'] and 'WEIGHTS_0' in prim['attributes']:
                joints = src.accessor(prim['attributes']['JOINTS_0'])[0][::step].astype(np.int64)
                weights = src.accessor(prim['attributes']['WEIGHTS_0'])[0][::step].astype(np.float64)
                strongest = joints[np.arange(len(joints)), weights.argmax(1)]
                mats = joint_mats[np.clip(strongest, 0, len(joint_mats) - 1)]
                out.append(np.einsum('nij,nj->ni', mats, homo)[:, :3])
            else:
                out.append((homo @ worlds[node_index].T)[:, :3])
    return np.vstack(out) if out else np.zeros((0, 3))


def prepare_animal(path_in, path_out, head, length_m):
    """
    A rigged, animated model is copied as-is (re-packing would break its skin), wrapped in one extra root
    node that turns its head to +X, sizes it to a real body length, and puts its tail at the origin with
    its feet on the ground. The game then knows which way it faces in Unreal from its bounds alone
    (FNAModelSlot::bAutoFace), and its size is already right.
    head: roughly where its head points as delivered, as a glTF axis ('+x', '-x', '+z', '-z') or an angle in
    degrees (atan2(z, x)); the exact body axis is then measured from the mesh.
    """
    gltf, binary = read_glb(path_in)
    src = Source(path_in)
    points = posed_points(src)
    guess = {'+x': 0.0, '+z': 90.0, '-x': 180.0, '-z': -90.0}.get(head, head)
    guess_dir = np.array([np.cos(np.radians(float(guess))), np.sin(np.radians(float(guess)))])
    flat = points[:, [0, 2]] - points[:, [0, 2]].mean(0)
    _values, vectors = np.linalg.eigh(np.cov(flat.T))
    axis = vectors[:, -1]  # The body's long axis.
    if axis @ guess_dir < 0:
        axis = -axis
    angle = np.arctan2(axis[1], axis[0])
    # Rotation about Y that turns `axis` onto +X (glTF: x' = x cos t + z sin t, z' = -x sin t + z cos t).
    rot = np.array([[np.cos(angle), 0, np.sin(angle)], [0, 1, 0], [-np.sin(angle), 0, np.cos(angle)]])
    turned = points @ rot.T
    scale = length_m / max(1e-6, turned[:, 0].max() - turned[:, 0].min())
    turned *= scale
    low, high = turned.min(0), turned.max(0)
    translation = [-low[0], -low[1], -(low[2] + high[2]) * 0.5]
    # `rot` is the standard rotation about +Y by `angle`; its quaternion is (0, sin(a/2), 0, cos(a/2)).
    half = angle / 2.0
    scene = gltf['scenes'][gltf.get('scene', 0)]
    gltf['nodes'].append({'name': 'NA_AnimalRoot', 'children': list(scene['nodes']),
                          'rotation': [0.0, float(np.sin(half)), 0.0, float(np.cos(half))],
                          'scale': [float(scale)] * 3,
                          'translation': [float(v) for v in translation]})
    scene['nodes'] = [len(gltf['nodes']) - 1]
    write_glb(path_out, gltf, binary)
    check = posed_points(Source(path_out))
    return {'length_m': float(np.ptp(check[:, 0])), 'height_m': float(np.ptp(check[:, 1])),
            'head_end_x': float(check[:, 0].max()), 'tail_x': float(check[:, 0].min()),
            'animations': [a.get('name', '') for a in gltf.get('animations', [])]}
