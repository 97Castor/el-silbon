//! The other direction of `convert` for models: the `.glb` it wrote (`<entry>.glb`), edited, back into the
//! drawable resource it came from (`.zdr`, `.zdd`, `.zft`). The original entry is the template: only the
//! vertex values the file changes are written, and an unedited file gives the entry's own bytes.
//!
//! What goes back, for geometries whose triangles are the ones `convert` wrote (the same vertices and
//! the same triangles, the vertices in the same order or in another one that the triangles show):
//! - positions, quantized again; where a new position leaves the range of the buffer's offsets and scales
//!   (`positions`: +0x60 and +0x70 of the vertex data) those are fitted again, per axis;
//! - normals, in the slot's own format (the octahedral 32-bit form, the three 10-bit fields, floats);
//! - the first set of texture coordinates (16-bit integers, 8192 a texture, or floats);
//! - the bounds: the model's boxes, the drawable's box and sphere, and each meshlet's radius (widened by
//!   what its vertices moved).
//!
//! What is refused, with what to do: a changed number of vertices or triangles (the topology), a missing
//! or an added mesh, another material, another skeleton. Bone numbers and weights, tangents, colours and
//! the lower levels of detail are left as the entry has them. Only a tangent in the normal's own word turns
//! with the normal.
//!
//! shortcut: a meshlet's other culling values (its centre and its cone) are not known (docs/FORMAT.md,
//! "Meshlets"), so they stay; a vertex moved far from its meshlet's old sphere may be culled early.

use anyhow::{bail, Result};

// ---- values in the vertex data -----------------------------------------------------------------

/// The octahedral map of a unit vector: x and y in -1..1 (the form `model::normals` unfolds).
pub fn oct(n: [f32; 3]) -> [f32; 2] {
    let l = n[0].abs() + n[1].abs() + n[2].abs();
    if l == 0.0 {
        return [0.0, 0.0];
    }
    let (x, y) = (n[0] / l, n[1] / l);
    if n[2] >= 0.0 {
        [x, y]
    } else {
        let s = |v: f32| if v >= 0.0 { 1.0 } else { -1.0 };
        [(1.0 - y.abs()) * s(x), (1.0 - x.abs()) * s(y)]
    }
}

/// A field of `bits` bits for a value of -1 to 1 (`v / max * 2 - 1` is the way back).
fn field(v: f32, bits: u32) -> u32 {
    let max = ((1u32 << bits) - 1) as f32;
    ((v.clamp(-1.0, 1.0) + 1.0) / 2.0 * max).round() as u32
}

/// The vertex normal word `w` of the slot's format with the normal `n` in it, the bits that are not the
/// fields kept; None for a format that is not known. Format 0x29, bit 31 set: 10-bit fields at bits 0 and
/// 10; clear: 8-bit fields at bits 0 and 8. Format 0x18: three 10-bit fields.
pub fn encode_normal(ty: u8, w: u32, n: [f32; 3]) -> Option<u32> {
    match ty {
        0x29 => {
            let (bits, keep) = if w >> 31 == 1 { (10, !0xF_FFFFu32) } else { (8, !0xFFFFu32) };
            let p = oct(n);
            Some(w & keep | field(p[0], bits) | field(p[1], bits) << bits)
        }
        0x18 => Some(w & !0x3FFF_FFFF | field(n[0], 10) | field(n[1], 10) << 10 | field(n[2], 10) << 20),
        _ => None,
    }
}

/// The word `w` of format 0x29 (bit 31 set, the normal in it) with the way U runs along the surface in bits 20 to 29, and
/// in bit 30 whether V runs along normal x tangent. The angle goes around the normal the word holds, 1024 steps a turn.
/// `tangent` is a direction, then a side below 0 where V runs along normal x tangent.
pub fn encode_tangent(w: u32, tangent: [f64; 4]) -> u32 {
    let [_, zero, quarter] = frame(w);
    let turn = dot(quarter, tangent).atan2(dot(zero, tangent)) / std::f64::consts::TAU;
    w & !(0x7FF << 20) | ((-turn * 1024.0).round() as i32 as u32 & 0x3FF) << 20 | ((tangent[3] < 0.0) as u32) << 30
}

/// A unit vector from its octahedral map: what `model::normals` does with the fields.
pub fn unoct(p: [f32; 2]) -> [f32; 3] {
    let (x, y) = (p[0], p[1]);
    let z = 1.0 - x.abs() - y.abs();
    let fold = (-z).max(0.0);
    let v = [x - fold.copysign(x), y - fold.copysign(y), z];
    let l = (v[0] * v[0] + v[1] * v[1] + v[2] * v[2]).sqrt();
    if l > 0.0 { [v[0] / l, v[1] / l, v[2] / l] } else { [0.0, 0.0, 1.0] }
}

/// The normal the word `w` of format 0x29 holds (bit 31 set), and the ways of the angle 0 and of a quarter turn around it.
fn frame(w: u32) -> [[f64; 3]; 3] {
    let part = |k: u32| (w >> (10 * k) & 0x3FF) as f32 / 1023.0 * 2.0 - 1.0;
    let [x, y, z] = unoct([part(0), part(1)]).map(f64::from);
    // two ways at right angles to the normal, without a square root (Duff and others, 2017)
    let s = if z >= 0.0 { 1.0 } else { -1.0 };
    let a = -1.0 / (s + z);
    let b = x * y * a;
    [[x, y, z], [1.0 + s * x * x * a, s * b, -s * x], [b, s + y * y * a, -y]]
}

/// The first three numbers of `a` and `b`.
fn dot<const N: usize>(a: [f64; 3], b: [f64; N]) -> f64 {
    a[0] * b[0] + a[1] * b[1] + a[2] * b[2]
}

/// How the position fields are laid out: the axis (0 x, 1 y, 2 z) each of the three fields holds, from the
/// axis order word at +0x6C of the vertex data.
pub(crate) fn field_axes(mode: u32) -> Result<[usize; 3]> {
    Ok(match mode {
        0 => [2, 1, 0],
        1 => [2, 0, 1],
        2 => [0, 1, 2],
        m => bail!("position axis order {m} is not known"),
    })
}

pub(crate) const FIELD_MAX: [f64; 3] = [16_777_215.0, 16_777_215.0, 65_535.0];

pub(crate) fn fields(q: u64) -> [u64; 3] {
    [(q >> 8) & 0xFF_FFFF, ((q >> 32) & 0xFFFF) << 8 | (q & 0xFF), q >> 48]
}

pub(crate) fn pack(f: [u64; 3]) -> u64 {
    f[0] << 8 | (f[1] >> 8) << 32 | (f[1] & 0xFF) | f[2] << 48
}
