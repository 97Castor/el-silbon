//! Writes one geometry of a vehicle or prop model anew, with its own numbers of vertices, triangles and meshlets, which
//! `modeledit` does not do. The geometry follows one bone as a whole, or each of its vertices follows one
//! bone, also where the geometry has room for weights. A new vertex takes what the mesh does not say (colours, a
//! texture coordinate set left out) from the closest vertex of the entry's own. The
//! new buffers go to the end of the physical block and the old ones stay where they are, unused, so every other
//! part of the entry keeps its bytes. The result has another physical length: `to_sized` stores it with both
//! lengths (docs/FORMAT.md, "Writing a geometry with other counts").

use crate::model::R;
use crate::modeledit::{fields, pack, FIELD_MAX};
use anyhow::{ensure, Context, Result};
use std::collections::{BTreeSet, HashMap, HashSet};

/// The most vertices and the most triangles of a meshlet.
const MESHLET: usize = 128;
/// The physical block is stored in blocks of this size and a rest; no buffer may lie across the two.
pub(crate) const BLOCK: usize = 0x10000;
const TABLE: u16 = 0x4000;
/// With this many triangles next to a group no more are added to choose from. Without a limit, tens of thousands of
/// triangles around one point would take minutes.
const NEXT: usize = 512;
/// How many triangles are looked at in all for the closest one with none next to the group. After that only the first
/// `FEW` left are looked at each time.
const LOOKS: usize = 400_000_000;
const FEW: usize = 1024;

#[derive(Clone, Copy, Debug)]
pub struct Place {
    pub level: usize,
    pub model: usize,
    pub geometry: usize,
}

#[derive(Clone, Debug)]
pub struct Vertex {
    pub position: [f64; 3],
    pub normal: [f64; 3],
    /// The way the second texture set (slot 29) runs along U, then 1, or -1 where that set is mirrored (as in glTF). In a
    /// geometry without a tangent stream (slot 9), such as a prop's, it is the first set's (slot 28).
    pub tangent: [f64; 4],
    /// Texture coordinate sets 0 to 3; one left out is the closest vertex's, and one the geometry does not have is not
    /// written.
    pub uv: [Option<[f64; 2]>; 4],
    /// What it gets in the two colour streams (slots 24 and 25); one left out is the closest vertex's.
    pub colours: [Option<[u8; 4]>; 2],
    /// The name of the bone it follows. In a geometry that follows one bone as a whole it may be left out.
    pub bone: Option<String>,
}

/// A triangle's corners run so that `cross(b - a, c - a)` points out of the body.
#[derive(Clone, Debug, Default)]
pub struct Mesh {
    pub vertices: Vec<Vertex>,
    pub triangles: Vec<[u32; 3]>,
}

pub(crate) struct Meshlet {
    pub(crate) triangles: Vec<[u32; 3]>,
    /// Vertex numbers, in the order the triangles first name them.
    pub(crate) references: Vec<u32>,
    /// Its entry in the bone table.
    bone: u16,
}

/// The triangles are a u16 of the meshlet object, a meshlet's first reference has 17 bits.
pub(crate) fn limits(triangles: usize, references: usize) -> Result<()> {
    ensure!(triangles <= 65_535, TooLarge(format!("{triangles} triangles are more than the 65,535 a geometry can hold")));
    ensure!(references <= 131_071, TooLarge(format!("{references} vertex references are more than the 131,071 a geometry can hold")));
    Ok(())
}

/// The error of a mesh that is too large for any geometry.
#[derive(Debug)]
pub struct TooLarge(String);

impl std::fmt::Display for TooLarge {
    fn fmt(&self, f: &mut std::fmt::Formatter) -> std::fmt::Result {
        f.write_str(&self.0)
    }
}

impl std::error::Error for TooLarge {}

/// A texture coordinate as two signed 16-bit integers, 8192 a tile, when it fits.
pub(crate) fn short(uv: [f64; 2]) -> Option<[i16; 2]> {
    let q = uv.map(|c| (c * 8192.0).round_ties_even());
    q.iter().all(|q| (-32768.0..=32767.0).contains(q)).then(|| q.map(|q| q as i16))
}

pub(crate) fn check(mesh: &Mesh) -> Result<()> {
    ensure!(!mesh.triangles.is_empty(), "the mesh has no triangles");
    limits(mesh.triangles.len(), 0)?;
    for (i, v) in mesh.vertices.iter().enumerate() {
        let numbers = v.position.iter().chain(&v.normal).chain(&v.tangent).chain(v.uv.iter().flatten().flatten());
        ensure!(numbers.clone().all(|c| c.is_finite()), "vertex {i} has a value that is not a number");
        ensure!(v.uv.iter().flatten().flatten().all(|c| (*c as f32).is_finite()), "vertex {i} has a texture coordinate too large for a float");
        ensure!(v.position.iter().all(|c| c.abs() < 127.0), "vertex {i} is more than 127 m from the model's origin");
        let [x, y, z, side] = v.tangent;
        ensure!(side.abs() == 1.0, "vertex {i} has a tangent that says neither 1 nor -1 for its side");
        ensure!([v.normal, [x, y, z]].iter().all(|n| dot(*n, *n) > 1e-12), "vertex {i} has a normal or tangent without length");
    }
    for (i, t) in mesh.triangles.iter().enumerate() {
        ensure!(t.iter().all(|&v| (v as usize) < mesh.vertices.len()), "triangle {i} names a vertex the mesh does not have");
        ensure!(t[0] != t[1] && t[1] != t[2] && t[2] != t[0], "triangle {i} names a vertex twice");
    }
    Ok(())
}

/// The models of a level of the drawable at `d`; none when it has no such level.
pub(crate) fn model_list(r: &R, d: usize, level: usize) -> Result<Option<Vec<usize>>> {
    ensure!(level < 4, "a drawable has levels 0 to 3, no level {level}");
    match r.v(d + 0x50 + 8 * level) {
        Some(l) => Ok(Some(r.models(l).with_context(|| format!("the model list of level {level} does not read"))?)),
        None => Ok(None),
    }
}

pub(crate) fn meshlet(triangles: Vec<[u32; 3]>, bone: u16) -> Meshlet {
    let mut seen = BTreeSet::new();
    let references = triangles.iter().flatten().copied().filter(|&v| seen.insert(v)).collect();
    Meshlet { triangles, references, bone }
}

/// The triangles in groups of up to 128 triangles and 128 vertices. A group starts at the first triangle
/// left and grows by the triangle next to it that adds the fewest vertices, then the closest one; with none next
/// to it, by the closest one left. Vertices at one position count as neighbours (a hard edge has two of each).
/// The triangles of a group stay in their order. `NEXT` and `LOOKS` limit the search in a mesh made to be slow.
pub(crate) fn group(triangles: &[[u32; 3]], positions: &[[f64; 3]]) -> Vec<Vec<usize>> {
    group_within(triangles, positions, LOOKS)
}

/// `group` with another limit than `LOOKS`.
fn group_within(triangles: &[[u32; 3]], positions: &[[f64; 3]], limit: usize) -> Vec<Vec<usize>> {
    let key = |v: u32| positions[v as usize].map(f64::to_bits);
    let mut around: HashMap<[u64; 3], Vec<usize>> = HashMap::new();
    for (t, c) in triangles.iter().enumerate() {
        for &v in c {
            around.entry(key(v)).or_default().push(t);
        }
    }
    let centre: Vec<[f64; 3]> = triangles.iter().map(|t| [0, 1, 2].map(|k| t.iter().map(|&v| positions[v as usize][k]).sum::<f64>() / 3.0)).collect();
    let mut left: BTreeSet<usize> = (0..triangles.len()).collect();
    let mut free = vec![true; triangles.len()];
    let mut looks = 0;
    let mut out = Vec::new();
    while let Some(&start) = left.iter().next() {
        let (mut ts, mut vs, mut next, mut sum) = (Vec::new(), BTreeSet::new(), BTreeSet::new(), [0.0; 3]);
        // the positions whose triangles are in `next` already
        let mut seen = HashSet::new();
        let mut take = Some(start);
        while let Some(t) = take {
            left.remove(&t);
            free[t] = false;
            next.remove(&t);
            ts.push(t);
            for k in 0..3 {
                sum[k] += centre[t][k];
            }
            for &v in &triangles[t] {
                if vs.insert(v) && next.len() < NEXT && seen.insert(key(v)) {
                    next.extend(around[&key(v)].iter().copied().filter(|&t| free[t]).take(NEXT));
                }
            }
            if ts.len() == MESHLET {
                break;
            }
            let middle = sum.map(|s| s / ts.len() as f64);
            let added = |t: usize| triangles[t].iter().filter(|v| !vs.contains(v)).count();
            let better = |a: &usize, b: &usize| distance(centre[*a], middle).total_cmp(&distance(centre[*b], middle)).then(a.cmp(b));
            let near = next.iter().map(|&t| (added(t), distance(centre[t], middle), t));
            take = near.min_by(|a, b| a.0.cmp(&b.0).then(a.1.total_cmp(&b.1)).then(a.2.cmp(&b.2))).map(|n| n.2);
            if take.is_none() {
                let most = if looks < limit { left.len() } else { FEW };
                looks += left.len().min(most);
                take = left.iter().copied().take(most).min_by(better);
            }
            take = take.filter(|&t| vs.len() + added(t) <= MESHLET);
        }
        ts.sort_unstable();
        out.push(ts);
    }
    out
}

/// The meshlet buffer of a geometry: the header, a record a meshlet, the
/// triangles, the references and, with bit 14 of the flags set (a ped part's have it clear), the bone table.
pub(crate) fn meshlet_block(meshlets: &[Meshlet], positions: &[[f64; 3]], flags: u16) -> Result<Vec<u8>> {
    ensure!(meshlets.len() <= 65_535, "{} meshlets are more than the 65,535 a geometry can hold", meshlets.len());
    let triangles: usize = meshlets.iter().map(|m| m.triangles.len()).sum();
    let references: usize = meshlets.iter().map(|m| m.references.len()).sum();
    let mut out = Vec::new();
    out.extend((meshlets.len() as u16).to_le_bytes());
    out.extend(flags.to_le_bytes());
    out.extend((triangles as u32).to_le_bytes());
    out.extend((references as u32).to_le_bytes());
    let (mut r0, mut t0) = (0usize, 0usize);
    for (k, m) in meshlets.iter().enumerate() {
        ensure!(m.references.len() <= MESHLET && m.triangles.len() <= MESHLET, "meshlet {k} is too large");
        let points = m.references.iter().map(|&v| positions[v as usize]);
        let (lo, hi) = bounds(points.clone());
        // the centre is a cell of a sixteenth of a metre
        let cell = [0, 1, 2].map(|a| ((lo[a] + hi[a]) / 2.0 * 16.0).floor());
        ensure!(cell.iter().all(|c| (-2048.0..2048.0).contains(c)), "meshlet {k} is more than 128 m from the model's origin");
        let centre = cell.map(|c| (c + 0.5) / 16.0);
        let radius = points.map(|p| distance(centre, p)).fold(0.0, f64::max).sqrt();
        let cell = cell.map(|c| (c + 2048.0) as u32);
        out.extend(((m.triangles.len() as u16 - 1) << 7 | (m.references.len() as u16 - 1) | ((r0 >> 16) as u16) << 14).to_le_bytes());
        out.extend(half_up(radius).to_le_bytes());
        out.extend((r0 as u16).to_le_bytes());
        out.extend((t0 as u16).to_le_bytes());
        out.extend((cell[0] | cell[1] << 12).to_le_bytes());
        out.extend((cell[2] as u16).to_le_bytes());
        // no cone of normals: the meshlet draws from every side
        out.extend(0u16.to_le_bytes());
        r0 += m.references.len();
        t0 += m.triangles.len();
    }
    for (k, m) in meshlets.iter().enumerate() {
        let local: HashMap<u32, u32> = m.references.iter().enumerate().map(|(i, &v)| (v, i as u32)).collect();
        for t in &m.triangles {
            let [a, b, c] = t.map(|v| local[&v]);
            out.extend((a | b << 7 | c << 14 | (k as u32 & 0x7FF) << 21).to_le_bytes());
        }
    }
    for m in meshlets {
        out.extend(m.references.iter().flat_map(|&v| (v as u16).to_le_bytes()));
    }
    // the table follows the references at once; the buffer's length counts it from a multiple of 4
    let table = if flags & TABLE != 0 { meshlets } else { &[] };
    let length = (out.len().next_multiple_of(4) + 2 * table.len()).next_multiple_of(16);
    out.extend(table.iter().flat_map(|m| m.bone.to_le_bytes()));
    out.resize(length, 0);
    Ok(out)
}

/// `x` as a half-float, rounded up.
pub(crate) fn half_up(x: f64) -> u16 {
    let e = if x > 0.0 { (x.log2().floor() as i32).max(-14) } else { return 0 };
    let f = ((x / 2f64.powi(e) - 1.0) * 1024.0).ceil() as i32;
    (((e + 15) << 10) + f) as u16
}

/// Where buffers of `sizes` bytes go after `old` bytes, on multiples of 16, and the block's new length. None lies
/// across the last multiple of 64 KiB, where the stored blocks end and the rest begins; the shortest such block.
/// The entry's page map has a slot for each memory block of the old length, one for its whole 64 KiB blocks and one
/// for the rest, so the new length has as many: whole blocks alone stay whole blocks alone.
pub(crate) fn lay_out(old: usize, sizes: [usize; 2]) -> ([usize; 2], usize) {
    let mut best: Option<([usize; 2], usize)> = None;
    for choice in 0..8 {
        let step = |bit: usize| if choice >> bit & 1 == 1 { BLOCK } else { 16 };
        let a = old.next_multiple_of(step(0));
        let b = (a + sizes[0]).next_multiple_of(step(1));
        let end = (b + sizes[1]).next_multiple_of(step(2));
        let rest = end / BLOCK * BLOCK;
        let whole = |start: usize, size: usize| start >= rest || start + size <= rest;
        if whole(a, sizes[0]) && whole(b, sizes[1]) && best.is_none_or(|(_, l)| end < l) {
            best = Some(([a, b], end));
        }
    }
    let (starts, mut end) = best.expect("a block without a rest has no buffer across it");
    let blocks = |v: usize| (v & 0xFFFF_0000 != 0) as usize + (v & 0xFFF0 != 0) as usize;
    if blocks(end) > blocks(old) {
        end = end.next_multiple_of(BLOCK);
    } else if blocks(end) < blocks(old) {
        end += 16;
    }
    (starts, end)
}

/// The grid the packed positions lie on; `axes` is the axis each of the three fields holds.
pub(crate) struct Grid {
    pub(crate) offset: [f32; 3],
    pub(crate) scale: [f32; 3],
    pub(crate) axes: [usize; 3],
}

impl Grid {
    pub(crate) fn unpack(&self, q: u64) -> [f64; 3] {
        let (f, mut p) = (fields(q), [0.0; 3]);
        for k in 0..3 {
            p[self.axes[k]] = f[k] as f64 * self.scale[k] as f64 + self.offset[k] as f64;
        }
        p
    }

    pub(crate) fn cell(&self, k: usize, p: [f64; 3]) -> f64 {
        ((p[self.axes[k]] - self.offset[k] as f64) / self.scale[k] as f64).round_ties_even()
    }

    pub(crate) fn pack(&self, p: [f64; 3]) -> u64 {
        pack([0, 1, 2].map(|k| self.cell(k, p).clamp(0.0, FIELD_MAX[k]) as u64))
    }

}


pub(crate) fn put(d: &mut [u8], at: usize, bytes: &[u8]) {
    d[at..at + bytes.len()].copy_from_slice(bytes);
}

pub(crate) fn dot(a: [f64; 3], b: [f64; 3]) -> f64 {
    a[0] * b[0] + a[1] * b[1] + a[2] * b[2]
}

/// The square of the distance.
pub(crate) fn distance(a: [f64; 3], b: [f64; 3]) -> f64 {
    let d = [a[0] - b[0], a[1] - b[1], a[2] - b[2]];
    dot(d, d)
}

pub(crate) fn unit(v: [f64; 3]) -> [f64; 3] {
    let l = dot(v, v).sqrt();
    v.map(|c| c / l)
}

pub(crate) fn bounds(points: impl Iterator<Item = [f64; 3]>) -> ([f64; 3], [f64; 3]) {
    points.fold(([f64::MAX; 3], [f64::MIN; 3]), |(lo, hi), p| ([0, 1, 2].map(|k| lo[k].min(p[k])), [0, 1, 2].map(|k| hi[k].max(p[k]))))
}
