"""Makes the three files El Silbon is put together from in the game: figure.bin, colour.png and normal.png.

    python figure.py <VicePeds folder> <atlas folder> <out folder>

The Blender model goes through VicePeds (MIT, https://github.com/FrosttysBots/VicePeds) first: its importer puts it on the
game's bones and tools/zdd/atlas.py puts all its pictures in one (atlas.glb, colour.png, normal.png). Here it gets four
levels of detail and the layout that figure/src/figure.rs reads. Needs Pillow.
"""
import json
import math
import os
import struct
import sys
from multiprocessing import Pool

# Triangles of each level, the finest first. The game's own parts stop at 32,766 points.
LEVELS = [52_000, 20_000, 8_000, 4_000]
POINTS = 32_766


def tools(vicepeds):
    sys.path.insert(0, os.path.join(vicepeds, "tools", "zdd"))
    import reduce
    import skeleton
    import writer
    return reduce, skeleton, writer


def tangents(ch):
    """Along rising U, at a right angle to the normal. The last number is 1 where V runs against normal x tangent: the
    game's ordinary side (vicerpf, docs/FORMAT.md, "Models")."""
    along, down = ([[0.0] * 3 for _ in ch.positions] for _ in range(2))
    P, U = ch.positions, ch.uvs
    for t in ch.triangles:
        a, b, c = t
        e, f = ([P[x][k] - P[a][k] for k in range(3)] for x in (b, c))
        (d, g), (h, i) = ([U[x][k] - U[a][k] for k in range(2)] for x in (b, c))
        turn = -1.0 if d * i - g * h < 0 else 1.0
        for v in t:
            for k in range(3):
                along[v][k] += (e[k] * i - f[k] * g) * turn
                down[v][k] += (f[k] * d - e[k] * h) * turn
    out = []
    for n, u, v in zip(ch.normals, along, down):
        for w in (u, (0.0, 0.0, 1.0), (1.0, 0.0, 0.0)):
            dot = sum(x * y for x, y in zip(n, w))
            w = [y - x * dot for x, y in zip(n, w)]
            size = math.sqrt(sum(x * x for x in w))
            if size > 1e-9:
                break
        t = [x / size for x in w]
        side = (n[1] * t[2] - n[2] * t[1]) * v[0] + (n[2] * t[0] - n[0] * t[2]) * v[1] + (n[0] * t[1] - n[1] * t[0]) * v[2]
        out.append((*t, -1.0 if side > 0 else 1.0))
    return out


def level(job):
    vicepeds, glb, most, head = job
    reduce, _, writer = tools(vicepeds)
    rest = writer.game_rest(os.path.join(vicepeds, "importer", "data", "skeleton_male.json"))
    ch = reduce.weld(writer.load_character(glb, rest, keep_shape=True, whole=False), writer.Character)

    def care(p):
        """The face, the hands and the skull on the sack keep more of their shape."""
        if abs(p[0]) < 0.11 and p[1] < head[1] and -0.1 < p[2] - head[2] < 0.16:
            return 25
        return 4 if abs(p[0]) > 0.72 or abs(p[0]) < 0.12 and p[1] > 0.33 and 0.52 < p[2] < 0.78 else 1
    small = reduce.reduce(ch, most, writer.Character, care)
    while len(small.positions) > POINTS:
        most -= 1000
        small = reduce.reduce(small, most, writer.Character, care)
    return small


def main(vicepeds, atlas, out):
    from PIL import Image
    _, skeleton, writer = tools(vicepeds)
    file = os.path.join(vicepeds, "importer", "data", "skeleton_male.json")
    bones, rest, glb = json.load(open(file, encoding="utf-8"))["bones"], writer.game_rest(file), os.path.join(atlas, "atlas.glb")
    places = {n: writer.to_game(m[12:15]) for n, m in skeleton.own_rest(glb, rest, bones).items()}
    with Pool(len(LEVELS)) as pool:
        levels = pool.map(level, [(vicepeds, glb, n, places["SKEL_Head"]) for n in LEVELS], 1)

    # what hangs on SKEL_ROOT, the bones the vertices follow first: their numbers have to fit in a byte
    up = {b["n"]: bones[b["p"]]["n"] if b["p"] >= 0 else None for b in bones}
    order = {}

    def add(name):
        if name not in order:
            if up[name]:
                add(up[name])
            order[name] = len(order)
    for ch in levels:
        for inf in ch.influences:
            for name, _ in inf[:4]:
                add(name)
    assert len(order) <= 256 and next(iter(order)) == "SKEL_ROOT"
    for b in bones:
        top = b
        while top["p"] >= 0:
            top = bones[top["p"]]
        if top["n"] == "SKEL_ROOT":
            add(b["n"])
    d = b"SILBON01" + struct.pack("<I", len(order))
    for name in order:
        d += struct.pack("<B", len(name)) + name.encode() + struct.pack("<h3f", order[up[name]] if up[name] else -1, *places[name])
    d += struct.pack("<I", len(levels))
    for ch in levels:
        assert len(ch.positions) <= POINTS
        d += struct.pack("<II", len(ch.positions), len(ch.triangles))
        for p, n, t, uv, inf in zip(ch.positions, ch.normals, tangents(ch), ch.uvs, ch.influences):
            inf = inf[:4]
            of, w = [order[b] for b, _ in inf], [round(255 * x / sum(y for _, y in inf)) for _, x in inf]
            w[0] += 255 - sum(w)
            pad = [0] * (4 - len(inf))
            d += struct.pack("<12f8B", *p, *n, *t, *uv, *of, *pad, *w, *pad)
        d += b"".join(struct.pack("<3H", *t) for t in ch.triangles)
        print(f"{len(ch.triangles):,} triangles, {len(ch.positions):,} points")
    os.makedirs(out, exist_ok=True)
    open(os.path.join(out, "figure.bin"), "wb").write(d)
    print(f"{len(order)} bones, {len(d):,} bytes")
    # places that are all but black show light specks in the game
    Image.open(os.path.join(atlas, "colour.png")).convert("RGB").point(lambda v: max(v, 12)).save(os.path.join(out, "colour.png"), optimize=True)
    Image.open(os.path.join(atlas, "normal.png")).convert("RGB").save(os.path.join(out, "normal.png"), optimize=True)


if __name__ == "__main__":
    main(*sys.argv[1:])
