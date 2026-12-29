//! El Silbon himself: `figure.bin`, which tools/figure.py makes of the Blender model. All of it is little-endian, in the
//! game's axes (z up, facing -y), counted from the point the game counts a ped's parts from:
//!   "SILBON01", u32 bones, each { u8 length of the name, the name, i16 the bone it hangs on (-1: none), 3 f32 its place },
//!   u32 levels of detail, the finest first, each { u32 vertices, u32 triangles, the vertices, the triangles }.
//!   A vertex: 3 f32 position, 3 f32 normal, 4 f32 tangent, 2 f32 texture, 4 u8 bones, 4 u8 weights. A triangle: 3 u16.
use crate::carwrite::{self, Vertex};
use crate::hash::joaat;
use crate::pedwrite::Mesh;
use anyhow::{ensure, Context, Result};
use std::collections::HashMap;

pub struct Bone {
    pub name: String,
    pub up: Option<usize>,
    pub place: [f64; 3],
}

pub struct Figure {
    pub bones: Vec<Bone>,
    /// Vertices that follow bones by their number here.
    levels: Vec<(Vec<Vertex>, Vec<Vec<(usize, f64)>>, Vec<[u32; 3]>)>,
}

/// The bones whose height the animations may set: they stay where the game has them, and what hangs on them moves.
const KEPT: [&str; 2] = ["SKEL_ROOT", "SKEL_Pelvis"];

struct Reader<'a>(&'a [u8]);
impl<'a> Reader<'a> {
    fn take(&mut self, n: usize) -> Result<&'a [u8]> {
        ensure!(n <= self.0.len(), "figure.bin is cut short");
        let (a, b) = self.0.split_at(n);
        self.0 = b;
        Ok(a)
    }
    fn count(&mut self) -> Result<usize> {
        Ok(u32::from_le_bytes(self.take(4)?.try_into()?) as usize)
    }
    fn floats<const N: usize>(&mut self) -> Result<[f64; N]> {
        let b = self.take(4 * N)?;
        Ok(std::array::from_fn(|i| f32::from_le_bytes(b[4 * i..4 * i + 4].try_into().unwrap()) as f64))
    }
}

impl Figure {
    pub fn read(b: &[u8]) -> Result<Figure> {
        let mut r = Reader(b);
        ensure!(r.take(8)? == b"SILBON01", "figure.bin is not the one that belongs to this version");
        let mut bones: Vec<Bone> = Vec::new();
        for i in 0..r.count()? {
            let n = r.take(1)?[0] as usize;
            let name = String::from_utf8(r.take(n)?.to_vec())?;
            let up = usize::try_from(i16::from_le_bytes(r.take(2)?.try_into()?)).ok();
            ensure!(up.is_none_or(|u| u < i), "figure.bin has a bone before the one it hangs on");
            bones.push(Bone { name, up, place: r.floats()? });
        }
        let mut levels = Vec::new();
        for _ in 0..r.count()? {
            let (nv, nt) = (r.count()?, r.count()?);
            let (mut vertices, mut follow, mut triangles) = (Vec::with_capacity(nv), Vec::with_capacity(nv), Vec::with_capacity(nt));
            for _ in 0..nv {
                let (position, normal, tangent, uv) = (r.floats()?, r.floats()?, r.floats()?, r.floats()?);
                let b = r.take(8)?;
                let of: Vec<_> = (0..4).filter(|&k| b[4 + k] > 0).map(|k| (b[k] as usize, b[4 + k] as f64)).collect();
                vertices.push(Vertex { position, normal, tangent, uv: [Some(uv); 4], colours: [None; 2], bone: None });
                follow.push(of);
            }
            for _ in 0..nt {
                let b = r.take(6)?;
                triangles.push([0, 2, 4].map(|o| u16::from_le_bytes([b[o], b[o + 1]]) as u32));
            }
            ensure!(triangles.iter().flatten().all(|&i| (i as usize) < nv), "figure.bin has a triangle past its vertices");
            levels.push((vertices, follow, triangles));
        }
        ensure!(r.0.is_empty() && levels.len() == 4, "figure.bin is not as expected");
        Ok(Figure { bones, levels })
    }

    /// Where the bones of the game's skeleton go, by name, when he is `size` times himself.
    pub fn places(&self, size: f64) -> HashMap<String, [f64; 3]> {
        self.bones.iter().filter(|b| !KEPT.contains(&b.name.as_str())).map(|b| (b.name.clone(), b.place.map(|x| x * size))).collect()
    }

    /// The figure at each level of detail and `size` times himself, on the bones `have` names. What follows another one
    /// goes to the nearest above it that is there.
    pub fn meshes(&self, size: f64, have: impl Fn(&str) -> bool) -> Result<Vec<Mesh>> {
        self.levels.iter().map(|(vertices, follow, triangles)| {
            let bones = follow.iter().map(|f| {
                f.iter().map(|&(b, w)| {
                    let mut at = b;
                    loop {
                        let bone = self.bones.get(at).context("figure.bin has a vertex that follows no bone")?;
                        match bone.up {
                            Some(up) if !have(&bone.name) => at = up,
                            _ => return Ok((joaat(&bone.name), w)),
                        }
                    }
                }).collect()
            }).collect::<Result<_>>()?;
            let vertices = vertices.iter().map(|v| Vertex { position: v.position.map(|x| x * size), ..v.clone() }).collect();
            Ok(Mesh { shape: carwrite::Mesh { vertices, triangles: triangles.clone() }, bones })
        }).collect()
    }
}
