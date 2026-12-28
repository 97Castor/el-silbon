//! Models: drawables (`.zdr`), drawable dictionaries (`.zdd`) and fragments (`.zft`) to glTF binary
//! (`.glb`), with their diffuse textures from the package's texture stores (`data/ttdb/**/*.ttpf`),
//! where a texture the stores lack under its own hash is looked up through the duplicates tables.
//!
//! What is read (docs/FORMAT.md, "Models", has the layouts):
//! - drawables: pointer to the shader group at +0x10, the high-detail model list at +0x50; found by
//!   that shape, so dictionaries and fragments (whose drawables sit inside other structures) need no
//!   parsing of their own. A drawable without shaders (a fragment's child) uses the first one's.
//! - models: geometries (+0x08, count +0x36) and their shader indices (+0x20, u16 each).
//! - geometries: a vertex buffer (+0x08: data +0x18, declaration +0x40: 52 stream offsets, sizes and
//!   formats) and meshlets (+0x40: buffer with a header, 16-byte meshlets, 32-bit triangles of three
//!   7-bit local indices, and u16 vertex references).
//! - positions: 64 bits a vertex (fields of 24, 24 and 16 bits, offset and scale in the stream
//!   header, axis order by header +0x6C) or three floats; UV sets 0 to 7 (streams 28 to 35):
//!   16-bit integers, 8192 a texture, or two floats.
//! - normals (stream 4): in 32 bits, an octahedral map of two 10-bit fields (bit 31 set) or of two
//!   8-bit fields (bit 31 clear; the bits above the fields are not decoded), or three 10-bit
//!   fields, or three floats.
//! - skeletons: the pointer at +0x18 of a drawable: 0x50-byte bones (+0x28, count +0x6C) with a name,
//!   a parent and a local translation, rotation and scale, and inverse bind matrices (+0x30).
//! - skins: bone numbers (streams 20 and 21) and weights (streams 16 and 17), up to eight a vertex.
//!   A ped's parts name their bones by hash (a list at +0x28 of the model); its skeleton is in
//!   another entry, so those bones come out without a place unless `join` gives them that
//!   skeleton's.
//!
//! A `.zvert` is a dictionary of vertex buffers alone (other vertices for a model's triangles); its
//! positions go to glTF as points.
//!
//! shortcut: no tangents, colours or lower LODs.

use anyhow::{bail, ensure, Context, Result};

/// joaat("DiffuseTex"): the shader parameter of the base colour map.
const DIFFUSE: u32 = 0xC8E8_C282;
/// joaat("BumpTex"): the normal map's.
const BUMP: u32 = 0x1E77_BF4C;
/// The texture hash a shader names for "no texture" (docs/FORMAT.md, "Models").
pub const NO_TEXTURE: u64 = 0x5D7A_3A87_CC19_967D;

#[derive(Clone)]
pub struct Geometry {
    pub positions: Vec<[f32; 3]>,
    pub uvs: Option<Vec<[f32; 2]>>,
    /// The UV sets after the first, streams 29 to 35, one pair a vertex; `None` where a geometry
    /// skips a set, so that a set keeps its number.
    pub more_uvs: Vec<Option<Vec<[f32; 2]>>>,
    /// Unit vectors in the model's own space, one a vertex; empty when the geometry has none.
    pub normals: Vec<[f32; 3]>,
    pub indices: Vec<u32>,
    pub shader: usize,
    /// Per vertex, up to eight bones (indices into the drawable's `bones`) and their weights, of
    /// 255, as the entry has them. Both are empty when the geometry follows no bone.
    pub joints: Vec<[u16; 8]>,
    pub weights: Vec<[u8; 8]>,
}

pub struct Bone {
    /// The name the entry gives; empty for a bone a model names by hash alone.
    pub name: String,
    /// joaat of the name.
    pub hash: u32,
    pub parent: Option<usize>,
    /// Relative to the parent, in the game's axes; the rotation is a quaternion (x, y, z, w).
    pub translation: [f32; 3],
    pub rotation: [f32; 4],
    pub scale: [f32; 3],
    /// Model space to the bone's space, the 16 floats of the entry: the translation is 12 to 14.
    pub inverse_bind: [f32; 16],
}

pub struct Drawable {
    pub geometries: Vec<Geometry>,
    /// Per shader, its diffuse texture's hash (the texture stores' key).
    pub diffuse: Vec<Option<u64>>,
    /// Per shader, its normal map's hash (BumpTex), when it names one; empty when none was read.
    pub bump: Vec<Option<u64>>,
    /// The skeleton's bones, parents first, then the bones a model names that the skeleton lacks.
    /// Empty with geometries that follow bones: those of the drawable before it (see `join`).
    pub bones: Vec<Bone>,
    /// What its nodes are called in the glTF; empty for the file's name and the drawable's number.
    pub name: String,
}

pub(crate) struct R<'a> {
    pub(crate) d: &'a [u8],
    pub(crate) virt: usize,
}

impl R<'_> {
    pub(crate) fn u16(&self, o: usize) -> Result<u16> {
        Ok(u16::from_le_bytes(self.d.get(o..o + 2).context("model: read past the end")?.try_into()?))
    }
    pub(crate) fn u32(&self, o: usize) -> Result<u32> {
        Ok(u32::from_le_bytes(self.d.get(o..o + 4).context("model: read past the end")?.try_into()?))
    }
    pub(crate) fn u64(&self, o: usize) -> Result<u64> {
        Ok(u64::from_le_bytes(self.d.get(o..o + 8).context("model: read past the end")?.try_into()?))
    }
    pub(crate) fn f32(&self, o: usize) -> Result<f32> {
        Ok(f32::from_bits(self.u32(o)?))
    }
    /// The virtual-block offset a pointer at `o` points to.
    pub(crate) fn v(&self, o: usize) -> Option<usize> {
        let p = self.u64(o).ok()?;
        (0x5000_0000..0x5000_0000 + self.virt as u64).contains(&p).then(|| (p - 0x5000_0000) as usize)
    }
    /// The entry offset of the physical-block pointer at `o`.
    pub(crate) fn p(&self, o: usize) -> Option<usize> {
        let p = self.u64(o).ok()?;
        (0x6000_0000..0x6000_0000 + (self.d.len() - self.virt) as u64).contains(&p).then(|| self.virt + (p - 0x6000_0000) as usize)
    }
    fn geometry_like(&self, g: usize) -> bool {
        (|| Some(self.p(self.v(g + 8)? + 0x18)? > 0 && self.v(self.v(g + 8)? + 0x40).is_some() && self.p(self.v(self.v(g + 0x40)?)? + 0x18).is_some()))().unwrap_or(false)
    }
    /// The models of the model list at `l`, when it is one. The longest of the game's own holds 89, the Ferris wheel's
    /// (`prefab_am_ferris_wheel_hd`), and only its three files have more than 64. 256 leaves room for a mod's.
    pub(crate) fn models(&self, l: usize) -> Option<Vec<usize>> {
        let (a, n) = (self.v(l)?, self.u16(l + 8).ok()? as usize);
        if n == 0 || n > 256 {
            return None;
        }
        let ms: Option<Vec<usize>> = (0..n).map(|i| self.v(a + 8 * i)).collect();
        ms.filter(|ms| ms.iter().all(|&m| self.model_like(m)))
    }
    fn model_like(&self, m: usize) -> bool {
        let (Some(ga), Ok(gn)) = (self.v(m + 8), self.u16(m + 0x36)) else { return false };
        (1..=1024).contains(&gn) && (0..gn as usize).all(|i| self.v(ga + 8 * i).is_some_and(|g| self.geometry_like(g)))
    }
    /// The models of the nearest level of a drawable at `o`; none when no drawable is there. An error for a list whose first
    /// model reads but not the whole list. The third level of a drawable also looks like the nearest of one 0x10 bytes on: an
    /// error when the real nearest one doesn't read, so that a far level never stands in for it.
    pub(crate) fn nearest(&self, o: usize) -> Result<Option<Vec<usize>>> {
        let Some(l) = self.v(o + 0x50) else { return Ok(None) };
        let list = self.models(l);
        if list.is_none() {
            // only the first: other data with a number at +8 that is no count often leads to a model further on
            let (first, n) = (self.v(l).and_then(|a| self.v(a)), self.u16(l + 8).unwrap_or(0));
            ensure!(n == 0 || !first.is_some_and(|m| self.model_like(m)), "the model list at 0x{l:x} does not read ({n} models, at most 256)");
        } else if (0x5000_0000..0x6000_0000).contains(&self.u64(o + 0x40)?) {
            let near = self.v(o + 0x40).and_then(|l| self.models(l));
            ensure!(near.is_some(), "the model list of the nearest level (named at 0x{:x}) does not read", o + 0x40);
        }
        Ok(list)
    }
}

/// Every drawable of a decoded `.zdr`, `.zdd` or `.zft` entry whose virtual block is `virt` bytes.
pub fn drawables(d: &[u8], virt: usize) -> Result<Vec<Drawable>> {
    ensure!(virt <= d.len(), "virtual block past the end");
    let r = R { d, virt };
    let mut out = Vec::new();
    let mut first_shaders: Option<(Vec<Option<u64>>, Vec<Option<u64>>)> = None;
    for o in (0..virt.saturating_sub(0x60)).step_by(16) {
        let Some(models) = r.nearest(o)? else { continue };
        let sg = r.u64(o + 0x10)?;
        let (diffuse, bump) = match r.v(o + 0x10) {
            Some(sg) => (shaders(&r, sg, DIFFUSE)?, shaders(&r, sg, BUMP)?.into_iter().map(|h| h.filter(|&h| h != NO_TEXTURE)).collect()),
            None if sg == 0 => first_shaders.clone().unwrap_or_default(),
            None => continue,
        };
        first_shaders.get_or_insert_with(|| (diffuse.clone(), bump.clone()));
        let mut bones = match r.v(o + 0x18) {
            Some(s) => skeleton(&r, s).unwrap_or_else(|e| {
                eprintln!("skeleton at 0x{s:x}: {e:#}");
                Vec::new()
            }),
            None => Vec::new(),
        };
        let mut geometries = Vec::new();
        for m in models {
            let (ga, gn) = (r.v(m + 8).unwrap(), r.u16(m + 0x36)? as usize);
            let map = r.v(m + 0x20);
            for i in 0..gn {
                let shader = match map {
                    Some(s) => r.u16(s + 2 * i)? as usize,
                    None => 0,
                };
                let g = r.v(ga + 8 * i).unwrap();
                let mut geo = geometry(&r, g, shader).with_context(|| format!("geometry at 0x{g:x}"))?;
                if let Err(e) = bind(&r, m, &mut bones, &mut geo) {
                    eprintln!("geometry at 0x{g:x}: {e:#}");
                    (geo.joints, geo.weights) = (Vec::new(), Vec::new());
                }
                geometries.push(geo);
            }
        }
        if bones.is_empty() {
            // numbers without a weight leave no bone: nothing to follow (and `glb` would take the
            // geometry for a joined part)
            geometries.iter_mut().for_each(|g| (g.joints, g.weights) = (Vec::new(), Vec::new()));
        }
        out.push(Drawable { geometries, diffuse, bump, bones, name: String::new() });
    }
    Ok(out)
}

/// Where the drawables `drawables` returns lie, in its order: each one's virtual-block offset and the
/// offsets (model, geometry) of its geometries (the models' in order, a model's geometries in order).
pub(crate) fn locate(d: &[u8], virt: usize) -> Result<Vec<(usize, Vec<(usize, usize)>)>> {
    ensure!(virt <= d.len(), "virtual block past the end");
    let r = R { d, virt };
    let mut out = Vec::new();
    for o in (0..virt.saturating_sub(0x60)).step_by(16) {
        let Some(models) = r.nearest(o)? else { continue };
        if r.v(o + 0x10).is_none() && r.u64(o + 0x10)? != 0 {
            continue;
        }
        let mut geos = Vec::new();
        for m in models {
            let ga = r.v(m + 8).context("model without geometries")?;
            for i in 0..r.u16(m + 0x36)? as usize {
                geos.push((m, r.v(ga + 8 * i).context("geometry pointer")?));
            }
        }
        out.push((o, geos));
    }
    Ok(out)
}

/// The bones of the skeleton at `s`: 0x50 bytes each at +0x28, their count at +0x6C, and at +0x30 a
/// 4x4 inverse bind matrix for each.
pub(crate) fn skeleton(r: &R, s: usize) -> Result<Vec<Bone>> {
    let (bones, inverse) = (r.v(s + 0x28).context("no bones")?, r.v(s + 0x30).context("no inverse bind matrices")?);
    let floats = |o: usize, n: usize| (0..n).map(|k| r.f32(o + 4 * k)).collect::<Result<Vec<f32>>>();
    let mut out = Vec::new();
    for i in 0..r.u16(s + 0x6C)? as usize {
        let b = bones + 0x50 * i;
        let parent = r.u16(b + 0x46)? as i16;
        ensure!((parent as i32) < i as i32, "bone {i}: its parent {parent} does not come before it");
        let name = match r.v(b + 0x30) {
            Some(n) => String::from_utf8_lossy(r.d[n..r.virt].split(|&c| c == 0).next().unwrap_or_default()).into_owned(),
            None => String::new(),
        };
        out.push(Bone {
            name,
            hash: r.u32(b + 0x1C)?,
            parent: usize::try_from(parent).ok(),
            translation: floats(b + 0x10, 3)?.try_into().unwrap(),
            rotation: floats(b, 4)?.try_into().unwrap(),
            scale: floats(b + 0x20, 3)?.try_into().unwrap(),
            inverse_bind: floats(inverse + 0x40 * i, 16)?.try_into().unwrap(),
        });
    }
    Ok(out)
}

/// Turns the bone numbers of a geometry of the model at `m` into indices of `bones`. They are the
/// skeleton's own, except in a model that names its bones by hash: +0x28 then points to a sorted
/// list of name hashes (their count at +0x14) and a number is a place in that list. Such a list is
/// there when +0x31 has bit 2 and neither bit 4 nor 5 (0x05 and 0x0D: the parts of peds); with bit
/// 4 the pointer leads to something else, and with bit 5 alone it is null. A hash the skeleton
/// lacks (a ped's skeleton is in another entry) becomes a bone without a place.
fn bind(r: &R, m: usize, bones: &mut Vec<Bone>, g: &mut Geometry) -> Result<()> {
    let list = match r.d.get(m + 0x31) {
        Some(f) if f & 0x34 == 4 => r.v(m + 0x28),
        _ => None,
    };
    if list.is_none() && bones.is_empty() {
        // no skeleton to count in: a drawable without one, or a lower level of detail that the
        // search took for a drawable (its skeleton is not at +0x18)
        (g.joints, g.weights) = (Vec::new(), Vec::new());
        return Ok(());
    }
    let mut places = vec![None; if list.is_some() { r.u16(m + 0x14)? as usize } else { 0 }];
    for (joints, weights) in g.joints.iter_mut().zip(&g.weights) {
        for (j, _) in joints.iter_mut().zip(weights).filter(|(_, w)| **w != 0) {
            let Some(list) = list else {
                ensure!((*j as usize) < bones.len(), "bone {j} of {}", bones.len());
                continue;
            };
            let place = places.get_mut(*j as usize).with_context(|| format!("bone {j} past the model's list"))?;
            if place.is_none() {
                let hash = r.u32(list + 4 * *j as usize)?;
                *place = Some(bones.iter().position(|b| b.hash == hash).unwrap_or_else(|| {
                    let unit = [1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0];
                    bones.push(Bone { name: String::new(), hash, parent: None, translation: [0.0; 3], rotation: [0.0, 0.0, 0.0, 1.0], scale: [1.0; 3], inverse_bind: unit });
                    bones.len() - 1
                }));
            }
            *j = u16::try_from(place.unwrap()).context("more than 65,536 bones")?;
        }
    }
    Ok(())
}

/// Per shader of the shader group at `sg`, the hash of its texture for the parameter `param` (DIFFUSE, BUMP):
/// `NO_TEXTURE` for the parameter without a texture (the skin shaders of ped heads), None for a shader without it.
fn shaders(r: &R, sg: usize, param: u32) -> Result<Vec<Option<u64>>> {
    let (Some(a), n) = (r.v(sg + 0x10), r.u16(sg + 0x18)? as usize) else { return Ok(Vec::new()) };
    let mut out = Vec::with_capacity(n);
    for i in 0..n {
        let found = (|| -> Option<u64> {
            let s = r.v(a + 8 * i)?;
            let (texs, params) = (r.v(s + 0x10), r.v(s + 0x20)?);
            let count = *r.d.get(params + 1)? as usize;
            (0..count).find_map(|k| {
                let e = params + 8 + 8 * k;
                (r.u32(e).ok()? == param).then_some(())?;
                let t = texs.and_then(|texs| r.v(texs + 8 * (r.u32(e + 4).ok()? as usize / 4)));
                // the texture's name record: its hash
                Some(t.and_then(|t| r.u64(r.v(t + 0x30)? + 8).ok()).unwrap_or(NO_TEXTURE))
            })
        })();
        out.push(found);
    }
    Ok(out)
}

/// Every texture the shaders of the shader group at `sg` name, as (the parameter's name hash, the
/// texture's hash), "no texture" left out: the first entries of a shader's parameter table (its byte +1
/// counts them) are its textures, each with its place among the shader's texture pointers.
fn shader_maps(r: &R, sg: usize) -> Vec<(u32, u64)> {
    let (Some(a), Ok(n)) = (r.v(sg + 0x10), r.u16(sg + 0x18)) else { return Vec::new() };
    let mut out = Vec::new();
    for i in 0..n as usize {
        let Some(s) = r.v(a + 8 * i) else { continue };
        let (Some(texs), Some(params)) = (r.v(s + 0x10), r.v(s + 0x20)) else { continue };
        for k in 0..r.d.get(params + 1).copied().unwrap_or(0) as usize {
            let e = params + 8 + 8 * k;
            let tex = (|| r.u64(r.v(r.v(texs + 8 * (r.u32(e + 4).ok()? as usize / 4))? + 0x30)? + 8).ok())();
            if let (Ok(p), Some(t)) = (r.u32(e), tex.filter(|&t| t != NO_TEXTURE)) {
                out.push((p, t));
            }
        }
    }
    out
}

/// The shader parameter whose texture is the model's own, in no store: 18,581 of the 18,775 textures under it that a
/// sampled seventh of the package's models name are not in the model's texture list (measured 2026-12-21).
const OWN_TEXTURE: u32 = 0x2C8D_7182;

/// The textures an archive lists for a model entry (`COL_TEXTURES`; the game makes them ready for its far levels, and
/// draws a model without the list with no textures from about 10 m): every one its shaders name but `OWN_TEXTURE`'s.
pub fn listed_textures(d: &[u8], virt: usize) -> Result<Vec<u64>> {
    Ok(maps(d, virt)?.into_iter().filter(|m| m.1.iter().any(|&p| p != OWN_TEXTURE)).map(|m| m.0).collect())
}

/// The textures the shaders of a `.zdr`, `.zdd` or `.zft` entry (virtual block `virt` bytes) name, every map
/// (DiffuseTex, BumpTex, SpecularTex, the rest of a shader's texture entries), each texture once in the order
/// met with the parameters that name it. The geometry is not read.
pub fn maps(d: &[u8], virt: usize) -> Result<Vec<(u64, Vec<u32>)>> {
    ensure!(virt <= d.len(), "virtual block past the end");
    let r = R { d, virt };
    let mut out: Vec<(u64, Vec<u32>)> = Vec::new();
    for o in (0..virt.saturating_sub(0x60)).step_by(16) {
        let (Some(_), Some(sg)) = (r.nearest(o)?, r.v(o + 0x10)) else { continue };
        for (p, t) in shader_maps(&r, sg) {
            match out.iter_mut().find(|m| m.0 == t) {
                Some(m) if !m.1.contains(&p) => m.1.push(p),
                Some(_) => {}
                None => out.push((t, vec![p])),
            }
        }
    }
    Ok(out)
}

pub(crate) fn geometry(r: &R, g: usize, shader: usize) -> Result<Geometry> {
    let vb = r.v(g + 8).context("no vertex buffer")?;
    let vd = r.p(vb + 0x18).context("vertex data not in the physical block")?;
    let decl = r.v(vb + 0x40).context("no vertex declaration")?;
    let ml = r.v(r.v(g + 0x40).context("no meshlets")?).context("no meshlet buffer")?;
    let md = r.p(ml + 0x18).context("meshlets not in the physical block")?;
    let md_len = r.u32(ml + 8)? as usize * (r.u16(ml + 0xC)? & 0xFFF) as usize;

    // meshlets: { u16 count, u16, u32 triangles, u32 references }, 16 bytes each, triangles, references
    let (cnt, ntri, nref) = (r.u16(md)? as usize, r.u32(md + 4)? as usize, r.u32(md + 8)? as usize);
    let tris = md + 12 + 16 * cnt;
    let refs = tris + 4 * ntri;
    ensure!(refs + 2 * nref <= r.d.len(), "its {ntri} triangles and {nref} references run past the end of the file");
    let wide = 12 + 16 * cnt + 4 * ntri + 2 * nref > md_len.max(1) && md_len > 0;
    let rf = |i: usize| -> Result<u32> { if wide { r.u32(refs + 4 * i) } else { Ok(r.u16(refs + 2 * i)? as u32) } };
    // a meshlet's first reference and triangle, as u16s that wrap
    let (mut starts, mut last) = (Vec::with_capacity(cnt), (0usize, 0usize));
    for k in 0..cnt {
        let (mut v, mut t) = (r.u16(md + 12 + 16 * k + 4)? as usize, r.u16(md + 12 + 16 * k + 6)? as usize);
        while v < last.0 { v += 1 << 16 }
        while t < last.1 { t += 1 << 16 }
        starts.push((v, t));
        last = (v, t);
    }
    let mut indices = Vec::with_capacity(3 * ntri);
    for k in 0..cnt {
        let (vb0, t0) = starts[k];
        let (vb1, t1) = if k + 1 < cnt { starts[k + 1] } else { (nref, ntri) };
        ensure!(t0 <= t1 && t1 <= ntri && vb0 <= vb1 && vb1 <= nref, "meshlet {k} out of range");
        for t in t0..t1 {
            let w = r.u32(tris + 4 * t)?;
            for l in [w & 127, (w >> 7) & 127, (w >> 14) & 127] {
                ensure!((l as usize) < vb1 - vb0, "meshlet {k}: index {l} past its {} vertices", vb1 - vb0);
                indices.push(rf(vb0 + l as usize)?);
            }
        }
    }
    let n = indices.iter().max().map_or(0, |&m| m as usize + 1);
    let positions = positions(r, vd, decl, n)?;
    let uvs = uv_set(r, vd, decl, n, 0)?;
    // a set that can't be read is no reason to lose the model
    let mut more_uvs: Vec<_> = (1..UV_SETS)
        .map(|set| {
            uv_set(r, vd, decl, n, set).unwrap_or_else(|e| {
                eprintln!("geometry at 0x{g:x}: UV set {set}: {e:#}");
                None
            })
        })
        .collect();
    while more_uvs.last().is_some_and(Option::is_none) {
        more_uvs.pop();
    }
    let normals = normals(r, vd, decl, n).unwrap_or_else(|e| {
        eprintln!("geometry at 0x{g:x}: {e:#}");
        Default::default()
    });
    let (joints, weights) = skin(r, vd, decl, n).unwrap_or_else(|e| {
        eprintln!("geometry at 0x{g:x}: {e:#}");
        Default::default()
    });
    Ok(Geometry { positions, uvs, more_uvs, normals, indices, shader, joints, weights })
}

/// How many UV sets a vertex declaration has room for: streams 28 to 35.
pub const UV_SETS: usize = 8;

/// The first `n` pairs of UV set `set` of the vertex data at `vd`, `None` when the declaration at
/// `decl` has no such stream or has it in a format that isn't known.
fn uv_set(r: &R, vd: usize, decl: usize, n: usize, set: usize) -> Result<Option<Vec<[f32; 2]>>> {
    let s = 28 + set;
    let at = vd + r.u32(decl + 4 * s)? as usize;
    Ok(match (r.d[decl + 0xD0 + s], r.d[decl + 0x104 + s]) {
        (4, 0x26) => Some((0..n).map(|i| Ok([r.u16(at + 4 * i)? as i16 as f32 / 8192.0, r.u16(at + 4 * i + 2)? as i16 as f32 / 8192.0])).collect::<Result<_>>()?),
        (8, 0x10) => Some((0..n).map(|i| Ok([r.f32(at + 8 * i)?, r.f32(at + 8 * i + 4)?])).collect::<Result<_>>()?),
        _ => None,
    })
}

/// The first `n` normals of the vertex data at `vd` (stream 4 of the declaration at `decl`), as unit
/// vectors; none when the declaration has no such stream. The 32-bit form (format 0x29) is an
/// octahedral map: two fields, each `v / max * 2 - 1`, are x and y; z is `1 - |x| - |y|`, and where
/// that is negative x and y are folded over the diagonals. The fields are 10 bits wide, at bits 0
/// and 10, when bit 31 is set, and 8 bits wide, at bits 0 and 8, when it is clear; the bits above are
/// not read (`modeledit::encode_tangent` writes them). With format 0x18 the three 10-bit fields are x, y and z.
fn normals(r: &R, vd: usize, decl: usize, n: usize) -> Result<Vec<[f32; 3]>> {
    let (size, ty) = (r.d[decl + 0xD0 + 4], r.d[decl + 0x104 + 4]);
    let at = vd + r.u32(decl + 4 * 4)? as usize;
    let unit = |v: [f32; 3]| {
        let l = (v[0] * v[0] + v[1] * v[1] + v[2] * v[2]).sqrt();
        if l > 0.0 { [v[0] / l, v[1] / l, v[2] / l] } else { [0.0, 0.0, 1.0] }
    };
    let field = |w: u32, k: u32, bits: u32| (w >> (bits * k) & ((1 << bits) - 1)) as f32 / ((1 << bits) - 1) as f32 * 2.0 - 1.0;
    (0..n * (size != 0) as usize)
        .map(|i| {
            let v = match (size, ty) {
                (4, 0x29) => {
                    let w = r.u32(at + 4 * i)?;
                    let bits = if w >> 31 == 1 { 10 } else { 8 };
                    let (x, y) = (field(w, 0, bits), field(w, 1, bits));
                    let z = 1.0 - x.abs() - y.abs();
                    let fold = (-z).max(0.0);
                    [x - fold.copysign(x), y - fold.copysign(y), z]
                }
                (4, 0x18) => {
                    let w = r.u32(at + 4 * i)?;
                    [field(w, 0, 10), field(w, 1, 10), field(w, 2, 10)]
                }
                (12, 6) => [r.f32(at + 12 * i)?, r.f32(at + 12 * i + 4)?, r.f32(at + 12 * i + 8)?],
                (s, t) => bail!("normals of {s} bytes, format 0x{t:x}, are not known"),
            };
            Ok(unit(v))
        })
        .collect()
}

/// The first `n` vertices' bone numbers and weights, as the entry has them. Slots 20 and 21 hold up
/// to four numbers each and slots 16 and 17 their weights (four bytes); a vertex with numbers and
/// no weights follows its first bone alone. A number is a byte, a u16, or the low 12 bits of a u32
/// (what the 20 bits above are is not known). A bone without weight gets the number 0.
fn skin(r: &R, vd: usize, decl: usize, n: usize) -> Result<(Vec<[u16; 8]>, Vec<[u8; 8]>)> {
    let slot = |s: usize| Ok::<_, anyhow::Error>((vd + r.u32(decl + 4 * s)? as usize, r.d[decl + 0xD0 + s], r.d[decl + 0x104 + s]));
    if slot(20)?.1 == 0 {
        return Ok(Default::default());
    }
    let (mut joints, mut weights) = (vec![[0u16; 8]; n], vec![[0u8; 8]; n]);
    for (set, (js, ws)) in [(20, 16), (21, 17)].into_iter().enumerate() {
        let ((jo, jsize, jty), (wo, wsize, wty)) = (slot(js)?, slot(ws)?);
        if jsize == 0 {
            continue;
        }
        let (width, count) = match (jsize, jty) {
            (1, 0x3E) => (1, 1),
            (2, 0x39) => (2, 1),
            (4, 0x1E) => (1, 4),
            (8, 0x0C) => (2, 4),
            (16, 0x03) => (4, 4),
            (s, t) => bail!("bone numbers of {s} bytes, format 0x{t:x}, are not known"),
        };
        ensure!(matches!((wsize, wty), (0, _) | (4, 0x1C)), "weights of {wsize} bytes, format 0x{wty:x}, are not known");
        for i in 0..n {
            for k in 0..count {
                let w = if wsize == 0 { [255, 0, 0, 0][k] } else { *r.d.get(wo + 4 * i + k).context("model: read past the end")? };
                let at = jo + jsize as usize * i + width * k;
                let j = match width {
                    1 => *r.d.get(at).context("model: read past the end")? as u16,
                    2 => r.u16(at)?,
                    _ => r.u32(at)? as u16 & 0xFFF,
                };
                (joints[i][4 * set + k], weights[i][4 * set + k]) = (if w == 0 { 0 } else { j }, w);
            }
        }
    }
    Ok((joints, weights))
}

/// The first `n` positions of the vertex data at `vd`, laid out by the declaration at `decl`.
pub(crate) fn positions(r: &R, vd: usize, decl: usize, n: usize) -> Result<Vec<[f32; 3]>> {
    ensure!(decl + 0x138 <= r.virt, "vertex declaration past the virtual block");
    let (psize, pty) = (r.d[decl + 0xD0], r.d[decl + 0x104]);
    let pos = vd + r.u32(decl)? as usize;
    ensure!(n <= r.d.len().saturating_sub(pos) / (psize as usize).max(1), "its {n} vertices run past the end of the file");
    let mut positions = Vec::with_capacity(n);
    match (psize, pty) {
        (8, 0x10) => {
            // fields: bits 8-31, bits 32-47 above bits 0-7, bits 48-63; header +0x60 offsets, +0x70 scales
            let o = [r.f32(vd + 0x60)?, r.f32(vd + 0x64)?, r.f32(vd + 0x68)?];
            let s = [r.f32(vd + 0x70)?, r.f32(vd + 0x74)?, r.f32(vd + 0x78)?];
            let order: [usize; 3] = match r.u32(vd + 0x6C)? {
                0 => [2, 1, 0], // fields are z, y, x: the 16-bit one is x
                1 => [1, 2, 0], // z, x, y
                2 => [0, 1, 2], // x, y, z
                m => bail!("position axis order {m} is not known"),
            };
            for i in 0..n {
                let q = r.u64(pos + 8 * i)?;
                let f = [((q >> 8) & 0xFF_FFFF) as f32, (((q >> 32) & 0xFFFF) << 8 | (q & 0xFF)) as f32, (q >> 48) as f32];
                let v: Vec<f32> = (0..3).map(|k| f[k] * s[k] + o[k]).collect();
                positions.push([v[order[0]], v[order[1]], v[order[2]]]);
            }
        }
        (12, 6) => {
            for i in 0..n {
                positions.push([r.f32(pos + 12 * i)?, r.f32(pos + 12 * i + 4)?, r.f32(pos + 12 * i + 8)?]);
            }
        }
        (s, t) => bail!("positions of {s} bytes, format 0x{t:x}, are not known"),
    }
    Ok(positions)
}
