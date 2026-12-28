//! A skeleton with El Silbon's bone lengths, written over a copy of one of the game's (`ambient_malebodyalien`).
//! After VicePeds' tools/zdd/skeleton.py (MIT, see NOTICE.md), which found out how it is stored.
//!
//! Only lengths change, never a bone's turn: the game's animations turn bones. A bone's place is in three tables: its
//! record (+0x10, under its parent), its place matrix and its inverse bind matrix.
use crate::hash::joaat;
use anyhow::{ensure, Context, Result};
use std::collections::HashMap;

/// The bytes of a bone's record.
const BONE: usize = 0x50;

type Matrix = [f64; 16];

/// Where the tables of the skeleton are.
struct Tables {
    at: usize,
    bones: usize,
    inverse: usize,
    local: usize,
    names: Vec<String>,
}

fn u32_(d: &[u8], o: usize) -> Option<u32> {
    Some(u32::from_le_bytes(d.get(o..o + 4)?.try_into().ok()?))
}
fn floats<const N: usize>(d: &[u8], o: usize) -> [f64; N] {
    std::array::from_fn(|i| f32::from_le_bytes(d[o + 4 * i..o + 4 * i + 4].try_into().unwrap()) as f64)
}
fn put(d: &mut [u8], o: usize, v: [f64; 3]) {
    for (i, x) in v.into_iter().enumerate() {
        d[o + 4 * i..o + 4 * i + 4].copy_from_slice(&(x as f32).to_le_bytes());
    }
}
fn parent(d: &[u8], record: usize) -> i16 {
    i16::from_le_bytes([d[record + 0x46], d[record + 0x47]])
}

fn tables(d: &[u8], virt: usize) -> Result<Tables> {
    let d = d.get(..virt).context("the skeleton file is cut short")?;
    let pointer = |o: usize| {
        let p = u64::from_le_bytes(d.get(o..o + 8)?.try_into().ok()?);
        p.checked_sub(0x5000_0000).filter(|&p| p < virt as u64).map(|p| p as usize)
    };
    let mut found = Vec::new();
    for at in (0..virt.saturating_sub(0x70)).step_by(8) {
        let (Some(b), Some(inv), Some(loc), Some(_)) = (pointer(at + 0x28), pointer(at + 0x30), pointer(at + 0x38), pointer(at + 0x40)) else { continue };
        let n = u16::from_le_bytes([d[at + 0x6C], d[at + 0x6D]]) as usize;
        if !(400..700).contains(&n) || (b + BONE * n).max(inv + 64 * n).max(loc + 64 * n) > virt {
            continue;
        }
        if u32_(d, b + 0x1C) == Some(joaat("SKEL_ROOT")) && parent(d, b) == -1 {
            found.push((at, b, inv, loc, n));
        }
    }
    ensure!(found.len() == 1, "the game's skeleton file holds {} skeletons, not one", found.len());
    let (at, bones, inverse, local, n) = found[0];
    let names = (0..n).map(|i| {
        let s = pointer(bones + BONE * i + 0x30).context("a bone without a name")?;
        let end = d[s..].iter().position(|&c| c == 0).context("a bone's name does not end")?;
        Ok(String::from_utf8_lossy(&d[s..s + end]).into_owned())
    }).collect::<Result<_>>()?;
    for i in 0..n {
        let p = parent(d, bones + BONE * i);
        ensure!(p < i as i16 && (p >= 0 || p == -1), "a bone comes before the one it hangs on");
    }
    Ok(Tables { at, bones, inverse, local, names })
}

/// Row vectors: a point times it.
fn matrix([x, y, z, w]: [f64; 4], t: [f64; 3]) -> Matrix {
    [
        1.0 - 2.0 * (y * y + z * z), 2.0 * (x * y + z * w), 2.0 * (x * z - y * w), 0.0,
        2.0 * (x * y - z * w), 1.0 - 2.0 * (x * x + z * z), 2.0 * (y * z + x * w), 0.0,
        2.0 * (x * z + y * w), 2.0 * (y * z - x * w), 1.0 - 2.0 * (x * x + y * y), 0.0,
        t[0], t[1], t[2], 1.0,
    ]
}
fn times(a: &Matrix, b: &Matrix) -> Matrix {
    std::array::from_fn(|n| (0..4).map(|k| a[n / 4 * 4 + k] * b[4 * k + n % 4]).sum())
}

/// The bones of the skeleton file, each with where it is and the one it hangs on.
pub fn bones(d: &[u8], virt: usize) -> Result<Vec<(String, [f64; 3], Option<usize>)>> {
    let t = tables(d, virt)?;
    let mut world: Vec<Matrix> = Vec::new();
    Ok(t.names.iter().enumerate().map(|(i, name)| {
        let rec = t.bones + BONE * i;
        let up = usize::try_from(parent(d, rec)).ok();
        let m = matrix(floats(d, rec), floats(d, rec + 16));
        world.push(up.map_or(m, |p| times(&m, &world[p])));
        (name.clone(), [world[i][12], world[i][13], world[i][14]], up)
    }).collect())
}

/// The skeleton file `d` as `name`, with every bone that `places` names at its place there.
pub fn own(d: &[u8], virt: usize, was: &str, name: &str, places: &HashMap<String, [f64; 3]>) -> Result<Vec<u8>> {
    let t = tables(d, virt)?;
    let mut out = d.to_vec();
    let mut world: Vec<Matrix> = Vec::new();
    let mut all = flate2::Crc::new();
    for (i, bone) in t.names.iter().enumerate() {
        let rec = t.bones + BONE * i;
        let (turn, mut at) = (floats::<4>(d, rec), floats::<3>(d, rec + 16));
        let up = usize::try_from(parent(d, rec)).ok().map(|p| world[p]);
        if let Some(want) = places.get(bone) {
            at = match up {
                // its place in the frame of the bone it hangs on
                Some(p) => std::array::from_fn(|j| (0..3).map(|k| (want[k] - p[12 + k]) * p[4 * j + k]).sum()),
                None => *want,
            };
        }
        let m = matrix(turn, at);
        let w = up.map_or(m, |p| times(&m, &p));
        world.push(w);
        put(&mut out, rec + 16, at);
        put(&mut out, t.local + 64 * i + 48, at);
        // the inverse of a turn and a move; its turn is the one already there
        put(&mut out, t.inverse + 64 * i + 48, std::array::from_fn(|j| -(0..3).map(|k| w[12 + k] * w[4 * j + k]).sum::<f64>()));
        all.update(&out[rec + 16..rec + 28]);
    }
    // the third checksum is of the places; the game takes any value of its own
    out[t.at + 0x68..t.at + 0x6C].copy_from_slice(&all.sum().to_le_bytes());

    // its name is in the file twice, as text
    ensure!(was.len() == name.len(), "the new name has to be as long as the old one");
    let at: Vec<usize> = (0..virt - was.len()).filter(|&i| &out[i..i + was.len()] == was.as_bytes()).collect();
    ensure!(at.len() == 2, "the skeleton file has its name {} times, not twice", at.len());
    for i in at {
        out[i..i + name.len()].copy_from_slice(name.as_bytes());
    }

    let worst = apart(&out, virt, places)?;
    ensure!(worst < 1e-3, "a bone came out {worst:.4} m from where it belongs");
    Ok(out)
}

/// The largest distance between a bone's place in `d`, by its records and by its inverse matrix, and `places`.
fn apart(d: &[u8], virt: usize, places: &HashMap<String, [f64; 3]>) -> Result<f64> {
    let t = tables(d, virt)?;
    let far = |a: [f64; 3], b: [f64; 3]| (0..3).map(|i| (a[i] - b[i]).powi(2)).sum::<f64>().sqrt();
    let mut worst = 0f64;
    for (i, (name, at, _)) in bones(d, virt)?.into_iter().enumerate() {
        let inv = floats::<16>(d, t.inverse + 64 * i);
        worst = worst.max(far(std::array::from_fn(|j| (0..3).map(|k| at[k] * inv[4 * k + j]).sum::<f64>() + inv[12 + j]), [0.0; 3]));
        worst = worst.max(far(floats(d, t.local + 64 * i + 48), floats(d, t.bones + BONE * i + 16)));
        if let Some(want) = places.get(&name) {
            worst = worst.max(far(at, *want));
        }
    }
    Ok(worst)
}

#[cfg(test)]
pub(crate) mod tests {
    use super::*;

    /// A bone: its name, the one it hangs on (-1: none), its turn and its place there.
    pub(crate) type Bone = (String, i16, [f64; 4], [f64; 3]);

    /// `n` bones made here, the first ones named `first`, each turned some way and hanging on an earlier one.
    pub(crate) fn made(n: usize, first: &[&str]) -> Vec<Bone> {
        (0..n).map(|i| {
            let q = [i as f64 % 5.0 - 2.0, i as f64 % 3.0, 1.0, 2.0];
            let len = q.iter().map(|x| x * x).sum::<f64>().sqrt();
            let up = if i == 0 { -1 } else { ((i - 1) / 2) as i16 };
            (first.get(i).map_or(format!("bone_{i}"), |s| s.to_string()), up, q.map(|x| x / len), [0.1, 0.01 * (i % 9) as f64, -0.05])
        }).collect()
    }

    /// A skeleton file of these bones, and how much of it is the virtual block.
    pub(crate) fn file(name: &str, of: &[Bone]) -> (Vec<u8>, usize) {
        let n = of.len();
        let (bones, inverse) = (0x100, 0x100 + BONE * n);
        let (local, text) = (inverse + 64 * n, inverse + 128 * n);
        let virt = (text + 64 * n + 0x100).next_multiple_of(16);
        let mut d = vec![0u8; virt];
        for (o, to) in [(0x28, bones), (0x30, inverse), (0x38, local), (0x40, text)] {
            d[0x20 + o..0x28 + o].copy_from_slice(&(0x5000_0000 + to as u64).to_le_bytes());
        }
        d[0x8C..0x8E].copy_from_slice(&(n as u16).to_le_bytes());
        for i in [0, 0x40] {
            d[text + 64 * n + i..][..name.len()].copy_from_slice(name.as_bytes());
        }
        let mut world: Vec<Matrix> = Vec::new();
        for (i, (bone, up, turn, at)) in of.iter().enumerate() {
            let (rec, m) = (bones + BONE * i, matrix(*turn, *at));
            turn.iter().enumerate().for_each(|(k, x)| d[rec + 4 * k..][..4].copy_from_slice(&(*x as f32).to_le_bytes()));
            put(&mut d, rec + 16, *at);
            d[rec + 0x1C..rec + 0x20].copy_from_slice(&joaat(bone).to_le_bytes());
            d[rec + 0x30..rec + 0x38].copy_from_slice(&(0x5000_0000 + (text + 64 * i) as u64).to_le_bytes());
            d[rec + 0x46..rec + 0x48].copy_from_slice(&up.to_le_bytes());
            d[text + 64 * i..][..bone.len()].copy_from_slice(bone.as_bytes());
            let w = usize::try_from(*up).map_or(m, |p| times(&m, &world[p]));
            for r in 0..3 {
                put(&mut d, inverse + 64 * i + 16 * r, std::array::from_fn(|c| w[4 * c + r]));
                put(&mut d, local + 64 * i + 16 * r, std::array::from_fn(|c| m[4 * r + c]));
            }
            world.push(w);
        }
        (d, virt)
    }

    #[test]
    fn bones_go_to_their_new_places() {
        let (d, virt) = file("the_old_name", &made(450, &["SKEL_ROOT", "SKEL_Pelvis", "SKEL_Spine0"]));
        let before = bones(&d, virt).unwrap();
        let places = HashMap::from([("SKEL_Spine0".to_string(), [0.3, -0.2, 0.9]), ("bone_7".to_string(), [1.0, 0.0, 2.0]), ("not_there".to_string(), [0.0; 3])]);
        let new = own(&d, virt, "the_old_name", "the_new_name", &places).unwrap();
        let after = bones(&new, virt).unwrap();
        let far = |a: [f64; 3], b: [f64; 3]| (0..3).map(|i| (a[i] - b[i]).abs()).fold(0.0, f64::max);
        assert!(far(after[2].1, [0.3, -0.2, 0.9]) < 1e-5 && far(after[7].1, [1.0, 0.0, 2.0]) < 1e-5);
        // what hangs on a bone goes with it, and the rest stays
        let moved: [f64; 3] = std::array::from_fn(|i| after[7].1[i] - before[7].1[i]);
        assert!(far(after[15].1, std::array::from_fn(|i| before[15].1[i] + moved[i])) < 1e-5);
        assert!(far(after[4].1, before[4].1) < 1e-6);
        // only places, their checksum and the name changed: no bone turns another way
        let t = tables(&d, virt).unwrap();
        assert!((0..450).all(|i| d[t.bones + BONE * i..][..16] == new[t.bones + BONE * i..][..16]));
        assert!(own(&d, virt, "the_old_name", "a_longer_new_name", &places).is_err());
        assert!(own(&d[..virt - 0x200], virt - 0x200, "the_old_name", "the_new_name", &places).is_err());
    }
}
