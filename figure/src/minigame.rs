//! A game folder small enough to be made here, for the tests. No byte of it is the game's: it has the names and the
//! tables `assemble` looks for, laid out as vicerpf's docs/FORMAT.md and its own tests have them.
use super::*;
use crate::rpf::{COL_CHUNKS, COL_HASH32, COL_LOC, COL_LOC_RSC, COL_NAME};
use crate::{pedwrite::tests as part, skeleton::tests as skeleton};
use std::path::PathBuf;

/// The names of the clothes' own pictures, and of the one kit they are made of.
const WORN: [u64; 3] = [0x1111_2222_3333_4444, 0x5555_6666_7777_8888, 0x9999_AAAA_BBBB_CCCC];
const KIT: u32 = 0x0101_0101;
const OUTFIT: u32 = 0x0BAD_F00D;

fn le<const N: usize>(v: [u32; N]) -> Vec<u8> {
    v.iter().flat_map(|x| x.to_le_bytes()).collect()
}

/// The game's program, as far as archives go: the names of the file types, one key and two tables for ciphers.
fn exe() -> Vec<u8> {
    const AT: u64 = 0x1_4000_1000;
    let mut rd = vec![0u8; 0xE000];
    let first = "rpf zmf zdr zft zdd ztd zbn zbd zpd zbs zsd zmt zsc zcs zdatb zbdr zbdd zbft zvert".split(' ').map(String::from);
    let second = (0..52).map(|i| match i { 0 => "mrf".into(), 49 => "zkit".into(), _ => format!("zx{i}") });
    for (i, (slot, name)) in first.enumerate().chain((0x20..).zip(second)).enumerate() {
        lists::put(&mut rd, 8 * slot, &(AT + 0x1000 + 16 * i as u64).to_le_bytes());
        lists::put(&mut rd, 0x1000 + 16 * i, name.as_bytes());
    }
    lists::put(&mut rd, 0x800, &[0x1000_0001_0200_0000, AT + 0x2000, 4340].map(u64::to_le_bytes).concat());
    lists::put(&mut rd, 0x2000, &crate::exe::MAGIC_DEC.to_le_bytes());
    for set in [0x4000, 0x9000] {
        (0..0x1000).for_each(|i| rd[set + i] = i as u8);
    }
    let mut d = vec![0u8; 0x1000];
    lists::put(&mut d, 0, b"MZ");
    d[0x3C] = 0x80;
    lists::put(&mut d, 0x80, b"PE\0\0");
    (d[0x86], d[0x94]) = (1, 0xF0);
    lists::put(&mut d, 0x80 + 48, &0x1_4000_0000u64.to_le_bytes());
    lists::put(&mut d, 0x80 + 24 + 0xF0, b".rdata");
    lists::put(&mut d, 0x80 + 24 + 0xF8, &le([rd.len() as u32, 0x1000, rd.len() as u32, 0x1000]));
    d.extend(rd);
    d
}

/// A list of assets: rows of 0x40 bytes in the first table, of 0x60 in the others, each with its bytes.
fn assets(rows: &[(usize, Vec<u8>)]) -> Vec<u8> {
    let (mut root, mut blocks) = (vec![0u8; 80], Vec::new());
    for table in 0..4 {
        let size = if table == 0 { 0x40 } else { 0x60 };
        let own: Vec<_> = rows.iter().filter(|r| r.0 == table).collect();
        if own.is_empty() {
            continue;
        }
        let mut group = vec![0u8; 16 + 16 * size];
        group[..16].fill(0x80);
        for (i, (_, row)) in own.iter().enumerate() {
            group[i] = row[0] & 0x7F;
            lists::put(&mut group, 16 + i * size, row);
        }
        blocks.push((0x101, group));
        lists::put(&mut root, 16 * table, &le([1, own.len() as u32]));
        lists::put(&mut root, 16 * table + 8, &(blocks.len() as u64).to_le_bytes());
    }
    blocks.push((0x1EDE_E47E, root));
    lists::tests::psin(&blocks)
}

/// A row that has its name twice, then `more`.
fn row(size: usize, name: u64, more: &[u64]) -> Vec<u8> {
    let mut r = vec![0u8; size];
    lists::put(&mut r, 0, &name.to_le_bytes());
    lists::put(&mut r, 0x20, &name.to_le_bytes());
    more.iter().enumerate().for_each(|(i, m)| lists::put(&mut r, 0x28 + 8 * i, &m.to_le_bytes()));
    r
}

/// Kits: a resource of described data (`0DRP`) whose root has one kit and one outfit in it.
fn kits() -> Vec<u8> {
    type Member = (u32, u32, u8, u32);
    let kit: &[Member] = &[(0x6512_1749, 0, 74, 0), (0x41AC_F8EB, 8, 79, 0), (0xEAD7_33FC, 16, 79, 0), (0xD689_B17F, 24, 79, 0), (0x9D10_00D8, 32, 79, 0)];
    let structs: [(u32, u32, &[Member]); 3] = [(0xC0, 48, &[(0x901, 0, 5, 0xF795_E8BA), (0x902, 40, 5, 0xA9D5_7751)]), (0xF795_E8BA, 40, kit), (0xA9D5_7751, 8, &[(0x6512_1749, 0, 74, 0)])];
    let p = |o: usize| (0x5000_0000 + o as u64).to_le_bytes();
    let mut d = vec![0u8; 0x60 + 32 * structs.len()];
    lists::put(&mut d, 0x10, b"0DRP\x7a");
    lists::put(&mut d, 0x20, &1u64.to_le_bytes());
    lists::put(&mut d, 0x28, &p(0x60));
    (d[0x48], d[0x4C]) = (structs.len() as u8, 1);
    for (i, (name, size, members)) in structs.into_iter().enumerate() {
        let (at, here) = (0x60 + 32 * i, d.len());
        lists::put(&mut d, at, &name.to_le_bytes());
        lists::put(&mut d, at + 16, &p(here));
        lists::put(&mut d, at + 24, &le([size, (members.len() as u32) << 16]));
        members.iter().for_each(|&(name, off, ty, extra)| d.extend(le([name, off, ty as u32, extra])));
    }
    let table = d.len();
    lists::put(&mut d, 0x38, &p(table));
    let data = [&KIT.to_le_bytes()[..], &[0; 4], &name64(PIECE).to_le_bytes(), &WORN.map(u64::to_le_bytes).concat(), &OUTFIT.to_le_bytes(), &[0; 4]].concat();
    d.extend(le([0xC0, data.len() as u32]));
    d.extend(p(table + 16));
    d.extend(data);
    d
}

/// One of the three files of the piece: vicerpf's own part for tests, with its name and a shader with its picture.
fn piece() -> Vec<u8> {
    let mut d = part::part();
    assert!(d[0x1900..part::VIRT].iter().all(|&b| b == 0));
    let v = |o: u64| (0x5000_0000 + o).to_le_bytes();
    lists::put(&mut d, 0x20, &v(0x1900));
    lists::put(&mut d, 0x1900, &joaat(PIECE).to_le_bytes());
    lists::put(&mut d, 0x1910, format!("{PIECE}.#dr").as_bytes());
    // the drawable's shaders, the one shader, its picture and what it uses it for
    lists::put(&mut d, 0x320 + 0x10, &v(0x1A00));
    lists::put(&mut d, 0x320 + 0x70, &[15f32, 1000.0, 9998.0, 9998.0].map(f32::to_le_bytes).concat());
    lists::put(&mut d, 0x1A10, &v(0x1A40));
    d[0x1A18] = 1;
    lists::put(&mut d, 0x1A40, &v(0x1A50));
    lists::put(&mut d, 0x1A60, &v(0x1A80));
    lists::put(&mut d, 0x1A70, &v(0x1A90));
    lists::put(&mut d, 0x1A80, &v(0x1AB0));
    d[0x1A91] = 1;
    lists::put(&mut d, 0x1A98, &joaat("DiffuseTex").to_le_bytes());
    lists::put(&mut d, 0x1AE0, &v(0x1AF0));
    lists::put(&mut d, 0x1AF8, &WORN[0].to_le_bytes());
    d
}

/// A texture store with pictures of the form `desc`, without the pictures.
fn store(pictures: &[(u64, [u32; 4])]) -> Vec<u8> {
    let mut words = Vec::new();
    let (mut page, mut off, mut index) = (0u64, 0u64, Vec::new());
    let mut sorted = pictures.to_vec();
    sorted.sort();
    for (name, mut desc) in sorted {
        let (starts, total) = picture::tests::pieces(&desc);
        desc[2] |= page as u32;
        index.push((name, desc));
        for s in starts {
            words.push([page + (s >> 12), off]);
            off += 256;
        }
        page += total >> 12;
    }
    let n = words.len() + 2;
    let first = 4096 + (16 + 24 * index.len() as u64).next_multiple_of(4096);
    let word = |[page, at]: [u64; 2]| page << 30 | 8 << 26 | (first + at) >> 8;
    let mut d = [&b"RDS5"[..], &(n as u32).to_le_bytes(), &(0x16u64 << 56 | page << 12).to_le_bytes(), &(4096u64 >> 8).to_le_bytes()].concat();
    words.iter().for_each(|&w| d.extend(word(w).to_le_bytes()));
    d.extend(word([page, off]).to_le_bytes());
    d.resize(4096, 0);
    d.extend(b"ETPF\0\x02\0\0");
    d.extend(le([index.len() as u32, 0]));
    index.iter().for_each(|i| d.extend(le(i.1)));
    index.iter().for_each(|i| d.extend(i.0.to_le_bytes()));
    d.resize((first + off) as usize, 0);
    d
}

/// The description of a square opaque picture: BC7, its three largest levels in pieces of their own.
fn form(side: u32) -> [u32; 4] {
    [side - 1 | (side - 1) << 14 | (side.ilog2() - 2) << 28, 3 | 99 << 3 | 1 << 24, 0, 0]
}

fn archive(exe: &Exe, at: &Path, files: Vec<Change>) -> Vec<u8> {
    write::empty_archive(at, &[(COL_LOC, 24), (COL_NAME, 8), (COL_HASH32, 4), (COL_CHUNKS, 8)]);
    let empty = in_memory(exe, std::fs::read(at).unwrap(), "empty").unwrap();
    let mut out = Vec::new();
    write::rebuild(exe, &empty, files, &mut out).unwrap();
    out
}

/// An archive of resources of one type: name, how much of it is the virtual block, bytes.
fn resources(exe: &Exe, at: &Path, ty: u8, files: &[(String, usize, Vec<u8>)]) -> Vec<u8> {
    let (first, virt, bytes) = &files[0];
    // the columns in the order of their numbers, as an archive has them
    let mut cols = vec![(COL_LOC_RSC, 20), (COL_NAME, 8), (COL_CHUNKS, 8), (COL_TEXTURES, 8)];
    cols.sort();
    write::resource_archive(at, &cols, name64(first), ty, *virt as u32, bytes);
    let one = in_memory(exe, std::fs::read(at).unwrap(), "one").unwrap();
    let more: Vec<_> = files[1..].iter().map(|(n, virt, b)| Change { name: name64(n), hash32: None, ty: Some(ty), bytes: b.clone(), raw: false, virt: Some(*virt as u64) }).collect();
    let edits = Edits { like: more.iter().map(|c| ((c.name, c.ty), (name64(first), Some(ty)))).collect(), ..Default::default() };
    let mut out = Vec::new();
    write::rebuild_edits(exe, &one, more, &edits, &mut out).unwrap();
    out
}

/// The names of the bones of the small game's skeleton.
pub const BONES_OF_IT: [&str; 6] = ["SKEL_ROOT", "SKEL_Pelvis", "SKEL_Spine0", "SKEL_Head", "SKEL_L_UpperArm", "SKEL_R_UpperArm"];

/// The bones of its skeleton. ELSILBON_BONES can name a list of a real one's: name, number of the bone above, turn, place.
fn bones() -> Vec<skeleton::Bone> {
    let Ok(list) = std::env::var("ELSILBON_BONES") else { return skeleton::made(450, &BONES_OF_IT) };
    std::fs::read_to_string(list).unwrap().lines().map(|l| {
        let w: Vec<_> = l.split_whitespace().collect();
        let v = |i: usize| w[i].parse().unwrap();
        (w[0].into(), w[1].parse().unwrap(), std::array::from_fn(|i| v(2 + i)), std::array::from_fn(|i| v(6 + i)))
    }).collect()
}

/// Makes the game in `dir`, its two pictures with sides of `side`.
pub fn write(dir: &Path, side: u32) {
    let _ = std::fs::remove_dir_all(dir);
    for f in [STORE, PICTURES] {
        std::fs::create_dir_all(dir.join(f).parent().unwrap()).unwrap();
    }
    std::fs::write(dir.join(EXE), exe()).unwrap();
    let exe = Exe::load(&dir.join(EXE)).unwrap();
    let tmp = dir.join("tmp.rpf");
    let file = |name: &str, bytes: Vec<u8>| {
        let (hash, ty, hash32) = write::naming(&exe, name);
        Change { name: hash, hash32, ty, bytes, raw: ty == Some(0), virt: None }
    };

    let peds = lists::tests::peds(&["cs_someone_else", LIKE, CLOTHES]);
    let outfits = lists::tests::outfits(&[joaat(CLOTHES), 0x1234_5678]);
    let level = LEVELS[1..].iter().map(|l| name64(&format!("{PIECE}{l}"))).collect::<Vec<_>>();
    let pieces = assets(&[(0, row(0x40, 0x7777, &[1, 2])), (0, row(0x40, name64(PIECE), &level))]);
    let pictures = assets(&[(1, row(0x60, COLOUR, &[])), (1, row(0x60, 0x8888, &[])), (2, row(0x60, 0x9999, &[]))]);
    let (bones, virt) = skeleton::file(BONES, &bones());
    let bones = resources(&exe, &tmp, 3, &[("another_skeleton".into(), 0x40, vec![5; 0x50]), (BONES.into(), virt, bones)]);
    let models: Vec<_> = LEVELS.iter().map(|l| (format!("{PIECE}{l}"), part::VIRT, piece())).collect();
    let kits = kits();
    let kits = resources(&exe, &tmp, 113, &[(CLOTHES.into(), kits.len(), kits)]);
    let packs = archive(&exe, &tmp, vec![
        file("packs/base/data/metapeds.zmt", peds), file("packs/base/data/kitped_definitions.zmt", outfits), file("packs/base/data/character_kits_streamed.rpf", kits),
        file("packs/base/models/metaped_fragments.rpf", bones), file(&format!("{PIECES}.rpf"), resources(&exe, &tmp, 4, &models)), file(&format!("{PIECES}.zmt"), pieces),
        file("packs/base/models/metaped_textures_g.zmt", pictures),
    ]);
    std::fs::write(dir.join("packs.rpf"), packs).unwrap();

    let list = |names: &[&str]| {
        let items: String = names.iter().map(|n| format!("    <Item>\r\n      <filename>{n}</filename>\r\n      <flags>Persistent</flags>\r\n    </Item>\r\n")).collect();
        format!("<x>\r\n  <dataFiles>\r\n{items}  </dataFiles>\r\n</x>\r\n").into_bytes()
    };
    let common = archive(&exe, &tmp, vec![
        file("changesets/ccs_core_metaped.meta", list(&["platform:/packs/base/data/character_kits_streamed.rpf", "platform:/other.rpf"])),
        file("changesets/ccs_core_metaped_nonrpf.meta", list(&["$(target)/packs/base/data/kitped_definitions", "$(target)/packs/base/data/metapeds", "$(target)/packs/base/models/metapeds_player"])),
        file("data/other.txt", b"something else".to_vec()),
    ]);
    std::fs::write(dir.join(COMMON), common).unwrap();
    std::fs::remove_file(tmp).unwrap();
    std::fs::write(dir.join(STORE), store(&[(0x42, form(256)), (0x17, form(512))])).unwrap();
    std::fs::write(dir.join(PICTURES), store(&[(COLOUR, form(side)), (0x99, form(256)), (NORMAL, form(side))])).unwrap();
}

/// A figure on the bones of the small game: a sheet for each level, and a bone more, which that game does not have.
pub fn parts(side: usize) -> Parts {
    let mut f = b"SILBON01".to_vec();
    let names: Vec<_> = BONES_OF_IT.into_iter().chain(["SKEL_Sack"]).collect();
    f.extend((names.len() as u32).to_le_bytes());
    for (i, name) in names.iter().enumerate() {
        f.push(name.len() as u8);
        f.extend(name.as_bytes());
        f.extend((i as i16 - 1).to_le_bytes());
        [0.1 * i as f32, 0.02, 0.3 * i as f32 - 1.0].iter().for_each(|x| f.extend(x.to_le_bytes()));
    }
    f.extend(4u32.to_le_bytes());
    for n in [40u32, 20, 10, 5] {
        f.extend(((n + 1) * (n + 1)).to_le_bytes());
        f.extend((2 * n * n).to_le_bytes());
        for i in 0..(n + 1) * (n + 1) {
            let (x, z) = ((i % (n + 1)) as f32 / n as f32, (i / (n + 1)) as f32 / n as f32);
            [x - 0.5, 0.1 * x, z - 1.0, 0.0, -1.0, 0.0, 1.0, 0.0, 0.0, 1.0, x, z].iter().for_each(|v| f.extend(v.to_le_bytes()));
            f.extend([(i % 7) as u8, 2, 0, 0, 200, 55, 0, 0]);
        }
        for i in (0..n * (n + 1)).filter(|i| i % (n + 1) < n) {
            [i, i + 1, i + n + 2, i, i + n + 2, i + n + 1].iter().for_each(|&v| f.extend((v as u16).to_le_bytes()));
        }
    }
    let png = |px: &dyn Fn(usize, usize) -> [u8; 3]| {
        let mut out = Vec::new();
        let mut e = png::Encoder::new(&mut out, side as u32, side as u32);
        e.set_color(png::ColorType::Rgb);
        e.write_header().unwrap().write_image_data(&(0..side * side).flat_map(|i| px(i % side, i / side)).collect::<Vec<_>>()).unwrap();
        out
    };
    let shade = |v: usize| (v * 255 / side) as u8;
    Parts { figure: f, colour: png(&|x, y| [shade(x), shade(y), 40 + 100 * ((x / 16 + y / 16) % 2) as u8]), normal: png(&|x, _| [96 + shade(x) / 4, 128, 250]) }
}

/// A new folder for a test, in the one for such things.
pub fn folder(name: &str) -> PathBuf {
    std::env::temp_dir().join(format!("elsilbon-{name}-{}", std::process::id()))
}
