"""Gives his figure what can come off and go on: a second step after figure.py.

    python costumes.py <folder with figure.bin, colour.png and normal.png>

His hat then hangs on PH_Hat and the sack on PH_BackpackPlayer, so that the hunt can shrink them away. The Santa hat (on
PH_ScubaMask) and the pumpkin (on PH_Headphone) are inside his skull at a quarter of their size, and are shown at four times
that. Both are made here, points and paint, and so is the top of his skull, which was open under the hat. Needs NumPy, SciPy and Pillow.
"""
import os
import struct
import sys

import numpy as np
from PIL import Image
from scipy.ndimage import gaussian_filter
from scipy.sparse import coo_matrix
from scipy.sparse.csgraph import connected_components
from scipy.spatial import ConvexHull

POINTS = 32_766
HAT, SACK, SANTA, PUMPKIN = "PH_Hat", "PH_BackpackPlayer", "PH_ScubaMask", "PH_Headphone"
AREA = (794, 1540, 1020, 2036)  # what is free in the pictures, pixels of 2048


def read(d):
    assert d[:8] == b"SILBON01"
    at, bones, levels = 12, [], []
    for _ in range(struct.unpack_from("<I", d, 8)[0]):
        n = d[at]
        bones.append((d[at + 1:at + 1 + n].decode(), *struct.unpack_from("<h3f", d, at + 1 + n)))
        at += n + 15
    for _ in range(struct.unpack_from("<I", d, at)[0]):
        v, t = struct.unpack_from("<II", d, at + 4)
        points = np.frombuffer(d, "<f4", v * 14, at + 12).reshape(v, 14)[:, :12].copy()
        weights = np.frombuffer(d, "u1", v * 56, at + 12).reshape(v, 56)[:, 48:].copy()
        triangles = np.frombuffer(d, "<u2", t * 3, at + 12 + v * 56).reshape(t, 3).copy()
        levels.append([points, weights, triangles])
        at += 8 + v * 56 + t * 6
    return bones, levels


def write(bones, levels):
    d = b"SILBON01" + struct.pack("<I", len(bones))
    for name, up, *place in bones:
        d += struct.pack("<B", len(name)) + name.encode() + struct.pack("<h3f", up, *place)
    d += struct.pack("<I", len(levels))
    for points, weights, triangles in levels:
        assert len(points) <= POINTS, len(points)
        d += struct.pack("<II", len(points), len(triangles)) + np.hstack([points.astype("<f4").view("u1"), weights]).tobytes() + triangles.astype("<u2").tobytes()
    return d


def parts(points, triangles):
    """The number of the piece that each point belongs to."""
    _, same = np.unique(points[:, :3].round(5), axis=0, return_inverse=True)
    same = same.ravel()
    a, b = same[triangles[:, [0, 1]].ravel()], same[triangles[:, [1, 2]].ravel()]
    return connected_components(coo_matrix((np.ones(len(a)), (a, b)), shape=(same.max() + 1,) * 2), directed=False)[1][same]


class Shape:
    def __init__(self):
        self.p, self.uv, self.t = [], [], []

    def tube(self, rings, u0, v0, u1, v1, turn=False):
        """RINGS of points, all as long, closed round; the first point comes twice for the seam."""
        first, n = len(self.p), len(rings[0]) + 1
        for k, ring in enumerate(rings):
            for i in range(n):
                self.p.append(ring[i % (n - 1)])
                self.uv.append((u0 + (u1 - u0) * i / (n - 1), v0 + (v1 - v0) * k / (len(rings) - 1)))
        for k in range(len(rings) - 1):
            for i in range(n - 1):
                a, b, c, e = first + k * n + i, first + k * n + i + 1, first + (k + 1) * n + i, first + (k + 1) * n + i + 1
                self.t += [(a, c, b), (b, c, e)] if turn else [(a, b, c), (b, e, c)]

    def finish(self):
        p, uv, t = np.array(self.p, float), np.array(self.uv, float), np.array(self.t)
        side = np.cross(p[t[:, 1]] - p[t[:, 0]], p[t[:, 2]] - p[t[:, 0]])
        keep = np.linalg.norm(side, axis=1) > 1e-10
        t, side = t[keep], side[keep]
        _, same = np.unique(p.round(6), axis=0, return_inverse=True)
        same = same.ravel()
        normal = np.zeros((same.max() + 1, 3))
        for k in range(3):
            np.add.at(normal, same[t[:, k]], side)
        normal = normal[same]
        normal /= np.linalg.norm(normal, axis=1)[:, None] + 1e-12
        along, down = np.zeros_like(p), np.zeros_like(p)  # as in figure.py
        e, f = p[t[:, 1]] - p[t[:, 0]], p[t[:, 2]] - p[t[:, 0]]
        d, h = uv[t[:, 1]] - uv[t[:, 0]], uv[t[:, 2]] - uv[t[:, 0]]
        way = np.where(d[:, 0] * h[:, 1] - d[:, 1] * h[:, 0] < 0, -1.0, 1.0)[:, None]
        for k in range(3):
            np.add.at(along, t[:, k], (e * h[:, 1:2] - f * d[:, 1:2]) * way)
            np.add.at(down, t[:, k], (f * d[:, 0:1] - e * h[:, 0:1]) * way)
        along -= normal * (normal * along).sum(1)[:, None]
        size = np.linalg.norm(along, axis=1)
        along[size < 1e-9] = np.cross(normal[size < 1e-9], (0.3, 0.9, 0.1))
        along /= np.linalg.norm(along, axis=1)[:, None]
        side = (np.cross(normal, along) * down).sum(1)
        return np.hstack([p, normal, along, np.where(side > 0, -1.0, 1.0)[:, None], uv]).astype("f4"), t


def places(head):
    """Where the pieces of the two are in the pictures: x0 y0 x1 y1 in pixels."""
    x0, y0, x1, y1 = AREA
    return {"fur": (x0, y0, x1, y0 + 84), "felt": (x0, y0 + 92, x1, y0 + 250), "face": (x0, y0 + 258, x0 + 168, y0 + 426), "skin": (x0 + 176, y0 + 258, x1, y0 + 426), "stem": (x0, y0 + 434, x0 + 90, y1), "scalp": (x0 + 98, y0 + 434, x1, y1)}


def uv_of(box, inset=3):
    x0, y0, x1, y1 = box
    return (x0 + inset) / 2048, (y0 + inset) / 2048, (x1 - inset) / 2048, (y1 - inset) / 2048


def santa(where, mid, rx, ry):
    """MID: the middle of his head where the brim sits; RX RY: how wide it is there."""
    s, turn = Shape(), np.linspace(0, 2 * np.pi, 12, endpoint=False)
    ring = lambda c, a, b, tilt=0.0: [c + np.array((a * np.cos(x) * np.cos(tilt), b * np.sin(x), -a * np.cos(x) * np.sin(tilt))) for x in turn]
    u0, v0, u1, v1 = uv_of(where["fur"])
    brim = [ring(mid + (0, 0, z), rx + w, ry + w) for z, w in ((-.030, -.004), (-.022, .020), (.004, .027), (.026, .014), (.032, -.010))]
    s.tube(brim, u0, v0, u1, v0 + (v1 - v0) * .55)
    # up, over to his left, and down
    path = [(0, .025), (.004, .075), (.022, .125), (.062, .160), (.112, .160), (.150, .125), (.168, .080)]
    wide = (1.0, .90, .72, .52, .36, .23, .13)
    tilt = (0, .10, .42, .95, 1.62, 2.25, 2.6)
    cone = [ring(mid + (x, .012 * k, z), (rx + .004) * w, (ry + .004) * w * (1 - .02 * k), a) for k, ((x, z), w, a) in enumerate(zip(path, wide, tilt))]
    s.tube(cone, *uv_of(where["felt"]))
    c, r = mid + (.178, .078, .050), .034
    ball = [[c + r * np.array((np.cos(x) * np.cos(b), np.sin(x) * np.cos(b), np.sin(b))) for x in np.linspace(0, 2 * np.pi, 6, endpoint=False)] for b in np.linspace(-1.5, 1.5, 5)]
    s.tube(ball, u0, v0 + (v1 - v0) * .6, u1, v1)
    return s.finish()


def pumpkin(where, mid):
    s, around, high = Shape(), 18, np.linspace(-np.pi / 2 + .02, np.pi / 2 - .02, 9)
    rx, ry, rz = .186, .186, .168

    def point(a, b):  # A from his left round by the front, which is -y
        rib = 1 - .055 * np.abs(np.cos(a * 4.5)) ** 3 * np.cos(b) ** .6
        dent = 1 - .16 * np.exp(-((abs(b) - np.pi / 2) / .5) ** 2)
        return mid + np.array((rx * rib * np.cos(a) * np.cos(b), -ry * rib * np.sin(a) * np.cos(b), rz * dent * np.sin(b)))
    u0, v0, u1, v1 = uv_of(where["face"])
    k0, w0, k1, w1 = uv_of(where["skin"])
    for front in (True, False):
        first, n = len(s.p), around // 2 + 1 if front else 7
        for b in high:
            for i in range(n):
                a = np.pi * i / (n - 1) + (0 if front else np.pi)
                s.p.append(point(a, b))
                flat = (.5 + .5 * np.cos(a) * np.cos(b), .5 - .5 * np.sin(b)) if front else (i / (n - 1), .5 - .5 * np.sin(b))
                s.uv.append((u0 + (u1 - u0) * flat[0], v0 + (v1 - v0) * flat[1]) if front else (k0 + (k1 - k0) * flat[0], w0 + (w1 - w0) * flat[1]))
        for r in range(len(high) - 1):
            for i in range(n - 1):
                a, b, c, e = first + r * n + i, first + r * n + i + 1, first + (r + 1) * n + i, first + (r + 1) * n + i + 1
                s.t += [(a, c, b), (b, c, e)]
    top = mid + (0, 0, rz * .82)
    stem = [[top + (.03 * z + w * np.cos(x), w * np.sin(x), .055 * z) for x in np.linspace(0, 2 * np.pi, 5, endpoint=False)] for z, w in ((0, .030), (.6, .017), (1.1, .021), (1.12, .002))]
    s.tube(stem, *uv_of(where["stem"]))
    return s.finish()


def scalp(where, points, triangles, low):
    """Closes the hole in his skull: from under its edge, up to a pole. POINTS, TRIANGLES: his skin; LOW: only holes over this."""
    _, same = np.unique(points.round(5), axis=0, return_inverse=True)
    same = same.ravel()
    at = np.zeros((same.max() + 1, 3))
    at[same] = points
    t = same[triangles]
    edges = np.sort(np.vstack([t[:, [0, 1]], t[:, [1, 2]], t[:, [2, 0]]]), axis=1)
    edges, times = np.unique(edges, axis=0, return_counts=True)
    edges = edges[(times == 1) & (at[edges].min(1)[:, 2] > low)]  # with a triangle on one side only
    loop = connected_components(coo_matrix((np.ones(len(edges)), (edges[:, 0], edges[:, 1])), shape=(len(at),) * 2), directed=False)[1]
    mine = np.unique(edges)
    rim = at[mine[loop[mine] == np.bincount(loop[mine]).argmax()]]
    mid, s, n = (rim.min(0) + rim.max(0)) / 2, Shape(), 11
    skin = at[np.unique(t)]
    skin = skin[skin[:, 2] > low]
    hull = rim[ConvexHull(rim[:, :2]).vertices, :2] - mid[:2]
    edge = []
    for a in np.arange(n) * 2 * np.pi / n:
        d = np.array((np.cos(a), np.sin(a)))
        p, q = hull, np.roll(hull, -1, 0) - hull
        with np.errstate(divide="ignore", invalid="ignore"):
            along, on = (p[:, 0] * q[:, 1] - p[:, 1] * q[:, 0]) / (d[0] * q[:, 1] - d[1] * q[:, 0]), (p[:, 0] * d[1] - p[:, 1] * d[0]) / (d[0] * q[:, 1] - d[1] * q[:, 0])
        edge.append(d * along[(along > 0) & (on >= 0) & (on <= 1)].max())
    edge = np.array(edge)

    def ring(k, over):
        xy = edge * k + mid[:2]
        near = np.argsort(np.hypot(skin[:, None, 0] - xy[None, :, 0], skin[:, None, 1] - xy[None, :, 1]), axis=0)[:3]
        return np.column_stack([xy, skin[near, 2].mean(0) + over])
    top = skin[:, 2].max() + .003
    inner = ring(1.0, .001)
    inner = np.column_stack([mid[:2] + edge * .55, inner[:, 2] + (top - inner[:, 2]) * .80])
    rings = [ring(1.18, -.005), ring(1.02, .0015), inner, np.tile((*mid[:2], top), (n, 1))]
    print("the hole in his skull: %.0f by %.0f mm" % tuple(1000 * np.ptp(rim, axis=0)[:2]))
    s.tube(rings, *uv_of(where["scalp"]))
    return s.finish()


def paint(folder, where):
    r = np.random.default_rng(3)
    colour, normal = (np.array(Image.open(os.path.join(folder, n + ".png")).convert("RGB")).astype(float) for n in ("colour", "normal"))
    x0, y0, x1, y1 = AREA
    normal[y0:y1, x0:x1] = (128, 128, 255)

    def noise(shape, *sizes):
        n = sum(gaussian_filter(r.standard_normal(shape), s) * s * g for s, g in sizes)
        return n / n.std()

    def bump(box, height, strength):
        a, b, c, d = box
        gy, gx = np.gradient(height)
        n = np.stack([-gx * strength, gy * strength, np.ones_like(gx)], 2)
        n /= np.linalg.norm(n, axis=2)[..., None]
        normal[b:d, a:c] = 127.5 + 127.5 * n

    def area(name):
        a, b, c, d = where[name]
        return where[name], (d - b, c - a), (slice(b, d), slice(a, c))

    box, shape, at = area("fur")
    n = noise(shape, (1, 1), (3, .7))
    colour[at] = (np.array((196, 188, 172)) * np.clip(.86 + .13 * n + .07 * noise(shape, (9, 1)), .35, 1.2)[..., None])
    bump(box, n, 1.3)
    box, shape, at = area("felt")
    n, stain = noise(shape, (.8, 1), (2, .3)), noise(shape, (14, 1))
    colour[at] = np.array((132, 17, 20)) * np.clip(.92 + .07 * n + .20 * stain, .25, 1.35)[..., None] + np.clip(-stain - .8, 0, 1)[..., None] * np.array((18, 14, 8))
    bump(box, n + 3 * gaussian_filter(stain, 2), .5)

    def rind(shape, wide):
        x = np.linspace(0, 1, shape[1])[None, :] * np.ones(shape)
        y = np.linspace(0, 1, shape[0])[:, None] * np.ones(shape)
        rib = np.abs(np.cos(x * np.pi * wide)) ** 6
        n = noise(shape, (1.5, 1), (6, .8))
        c = np.array((206, 98, 18)) * np.clip(1.02 - .42 * rib + .07 * n, .2, 1.2)[..., None]
        c = c * (1 - .35 * np.clip((y - .75) / .25, 0, 1))[..., None]
        return c, -rib * 6 + .5 * n
    box, shape, at = area("skin")
    c, h = rind(shape, 4.5)
    colour[at] = c
    bump(box, h, .35)
    box, shape, at = area("face")
    c, h = rind(shape, 4.5)
    k = 4  # finer first
    from PIL import ImageDraw
    m = Image.new("L", (shape[1] * k, shape[0] * k))
    d = ImageDraw.Draw(m)
    w = shape[1] * k
    pts = lambda *q: [(x * w, y * w) for x, y in q]
    d.polygon(pts((.20, .30), (.44, .44), (.40, .52), (.27, .50)), 255)  # slanting eyes, a hole for a nose, and too many teeth
    d.polygon(pts((.80, .30), (.56, .44), (.60, .52), (.73, .50)), 255)
    d.polygon(pts((.50, .50), (.455, .585), (.545, .585)), 255)
    upper = [(.14, .60), (.24, .655), (.27, .715), (.32, .665), (.385, .685), (.42, .755), (.46, .695), (.54, .695), (.58, .755), (.615, .685), (.68, .665), (.73, .715), (.76, .655), (.86, .60)]
    lower = [(.80, .745), (.71, .835), (.665, .775), (.60, .875), (.55, .805), (.50, .89), (.45, .805), (.40, .875), (.335, .775), (.29, .835), (.20, .745)]
    d.polygon(pts(*upper, *lower), 255)
    m = np.asarray(m.resize((shape[1], shape[0]), Image.LANCZOS)) / 255.0
    deep = gaussian_filter(m, 3.2)
    rim = np.clip(gaussian_filter(m, 1.6) * 2.2, 0, 1) * (1 - m)
    c = c * (1 - .72 * rim)[..., None] + rim[..., None] * np.array((60, 34, 6)) * .5
    y = np.linspace(0, 1, shape[0])[:, None]
    fire = np.stack([255 * np.ones(shape), 150 + 90 * deep ** 2, 30 + 70 * deep ** 3], 2) * (.72 + .28 * y)[..., None]
    colour[at] = c * (1 - m)[..., None] + fire * m[..., None]
    bump(box, h - 9 * gaussian_filter(m, 1.2), .35)
    box, shape, at = area("stem")
    n = noise((1, shape[1]), (1.5, 1)) * np.ones(shape)
    colour[at] = np.array((74, 80, 38)) * np.clip(.9 + .22 * n, .3, 1.4)[..., None]
    bump(box, n, .8)
    box, shape, at = area("scalp")
    n, stain = noise(shape, (1, 1), (3, .8)), noise(shape, (7, 1))
    colour[at] = np.array((122, 113, 94)) * np.clip(.9 + .08 * n + .13 * stain, .3, 1.3)[..., None]
    for _ in range(26):  # the last of his hair
        x, y, long = r.integers(0, shape[1]), r.integers(0, shape[0] - 12), r.integers(8, 34)
        for k in range(long):
            if y + k < shape[0]:
                colour[at][y + k, int(x + .12 * k * r.uniform(.6, 1.4)) % shape[1]] *= .35
    bump(box, n, .8)
    for name, x in (("colour", colour), ("normal", normal)):
        Image.fromarray(np.clip(x, 12 if name == "colour" else 0, 255).round().astype("u1")).save(os.path.join(folder, name + ".png"), optimize=True)


def main(folder):
    file = os.path.join(folder, "figure.bin")
    bones, levels = read(open(file, "rb").read())
    index = {b[0]: i for i, b in enumerate(bones)}
    used = {i for _, w, _ in levels for i in np.unique(w[:, :4][w[:, 4:] > 0])}
    assert index[SANTA] not in used, "this figure has its costumes already"

    # the bones that points follow come first, each after its parent: their numbers have to fit in a byte
    order = []

    def add(i):
        if i not in order:
            if bones[i][1] >= 0:
                add(bones[i][1])
            order.append(i)
    for i in sorted(used) + [index[n] for n in (HAT, SACK, SANTA, PUMPKIN)]:
        add(i)
    assert len(order) <= 256
    order += [i for i in range(len(bones)) if i not in set(order)]
    new = np.zeros(len(bones), int)
    new[order] = np.arange(len(bones))
    place = {b[0]: np.array(b[2:]) for b in bones}
    bones = [(bones[i][0], int(new[bones[i][1]]) if bones[i][1] >= 0 else -1, *bones[i][2:]) for i in order]
    head = place["SKEL_Head"]

    where = places(head)
    face = levels[0][0]
    x0, y0, x1, y1 = (v / 2048 for v in AREA)
    assert not any(((l[0][:, 10] > x0) & (l[0][:, 10] < x1) & (l[0][:, 11] > y0) & (l[0][:, 11] < y1)).any() for l in levels), "that part of the pictures is not free"
    skin = (face[:, 10] < .5) & (face[:, 11] < .5)
    top = face[skin & (np.abs(face[:, 2] - head[2] - .125) < .012) & (np.abs(face[:, 0]) < .15), :3]
    mid, rx, ry = np.array((0, (top[:, 1].min() + top[:, 1].max()) / 2, head[2] + .125)), np.abs(top[:, 0]).max(), np.ptp(top[:, 1]) / 2
    print("his head is %.0f by %.0f mm under the brim" % (2000 * rx, 2000 * ry))
    extra = [(SANTA, *santa(where, mid, rx, ry)), (PUMPKIN, *pumpkin(where, np.array((0, head[1] - .008, head[2] + .058))))]
    part = parts(face, levels[0][2])
    own = part == np.bincount(part[skin & (face[:, 2] > head[2] + .05)]).argmax()
    crown = scalp(where, face[:, :3], levels[0][2][own[levels[0][2]].all(1)], head[2] + .08)
    print("points of the two, and of his crown:", [len(e[1]) for e in extra], len(crown[0]))

    for k, (points, weights, triangles) in enumerate(levels):
        part = parts(points, triangles)
        number = new[weights[:, :4].astype(int)]
        number[weights[:, 4:] == 0] = 0
        hang = np.zeros(len(points), int)
        for i in range(part.max() + 1):
            s = part == i
            mean = points[s].mean(0)
            if .5 < mean[11] < .82 and mean[10] < .5 and mean[2] > head[2]:
                hang[s] = 1
            elif mean[1] > .19 and mean[2] < head[2] and mean[2] > .3:
                hang[s] = 2
        for tag, name in ((1, HAT), (2, SACK)):
            s = hang == tag
            number[s], weights[s, 4:] = (new[index[name]], 0, 0, 0), (255, 0, 0, 0)
            print("level %d: %s %d points" % (k, name, s.sum()))
        for name, p, t in [("SKEL_Head", *crown)] + extra:
            p = p.copy()
            if name != "SKEL_Head":
                p[:, :3] = place[name] + (p[:, :3] - place[name]) / 4
            w = np.zeros((len(p), 8), "u1")
            w[:, 0], w[:, 4] = new[index[name]], 255
            triangles = np.vstack([triangles, (t + len(points)).astype("<u2")])
            points, number, weights = np.vstack([points, p]), np.vstack([number, w[:, :4]]), np.vstack([weights, w])
        assert number.max() < 256
        weights[:, :4] = number
        levels[k] = [points, weights, triangles]
    paint(folder, where)
    open(file, "wb").write(write(bones, levels))
    print([(len(p), len(t)) for p, _, t in levels])


if __name__ == "__main__":
    main(sys.argv[1])
