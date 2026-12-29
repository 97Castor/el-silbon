//! Puts El Silbon into copies of two small files of the player's own game: `common.rpf`, which names what the game loads,
//! and the smallest texture store. The game's own files are only read.
//!
//! He is a new ped with a skeleton, a body and two pictures of his own. Everything a new ped needs besides those is made
//! of what the game has: the record of one ped (walk, voice), the clothes of another (one piece for the whole body).
//! How the lists go together is vicerpf's src/newped.rs; how the files are named in common.rpf is VicePeds'
//! tools/characters/loader (both MIT, see NOTICE.md).
use crate::exe::Exe;
use crate::figure::Figure;
use crate::hash::{joaat, name64};
use crate::lists::{self, Kits, Names, Outfits};
use crate::pedwrite::{self, Mesh};
use crate::psin::Dict;
use crate::rpf::{Archive, Entry, Source, COL_TEXTURES};
use crate::write::{self, Change, Edits};
use crate::{model, picture, pso, skeleton, store};
use anyhow::{ensure, Context, Result};
use rayon::prelude::*;
use std::collections::BTreeSet;
use std::path::Path;
use std::sync::Arc;

pub const PED: &str = "el_silbon";
/// He comes in three sizes, each a ped of its own: the game scales nobody's bones that far. His name, his skeleton's (as long
/// as BONES), and how many times himself he is. hunt/src/him.h knows the same three.
const BODIES: [(&str, &str, f64); 3] = [(PED, "el_silbon_body_frame1", 1.0), ("el_silbon_giant", "el_silbon_giant_frame", 10.0), ("el_silbon_mini", "el_silbon_mini_frame1", 0.27)];
pub const COMMON: &str = "common.rpf";
pub const STORE: &str = "data/ttdb/ui/platform.ttpf";
pub const EXE: &str = "game_scarlett_master.exe";

/// Whose record his is a copy of, and whose clothes: the one ped that wears a single piece for the whole body.
const LIKE: &str = "cs_lance_the_dancer";
const CLOTHES: &str = "cs_ricardo_diaz";
const PIECE: &str = "cs_ricky_diaz_legacypedcs_mr1_000_fullbody_ws00_full";
const PIECES: &str = "packs/base/models/metapeds_cutscene_m_r";
/// The skeleton his are written over.
const BONES: &str = "ambient_malebodyalien";
/// The two pictures whose form ours take, and the store they are in.
const COLOUR: u64 = 0x120d_713e_5b4b_c26b;
const NORMAL: u64 = 0xf912_ffb0_fec5_ccd3;
const PICTURES: &str = "data/ttdb/peds/ttdb_peds_3_3.ttpf";
/// The files of a piece, for the middle, near and far, and which of the figure's levels of detail go in each.
const LEVELS: [&str; 3] = ["", "+hi", "+lo"];

/// What of him is not the game's: the figure and its two pictures.
pub struct Parts {
    pub figure: Vec<u8>,
    pub colour: Vec<u8>,
    pub normal: Vec<u8>,
}

/// A file in memory: one that is open by its name could not be replaced.
struct Memory(Vec<u8>);
impl Source for Memory {
    fn read_at(&self, off: u64, len: usize) -> Result<Vec<u8>> {
        let end = (off as usize).checked_add(len).context("range overflow")?;
        Ok(self.0.get(off as usize..end).context("past the end of the file")?.to_vec())
    }
}
fn in_memory(exe: &Exe, bytes: Vec<u8>, label: &str) -> Result<Archive> {
    let n = bytes.len() as u64;
    Archive::open_source(exe, Arc::new(Memory(bytes)), Path::new(label), 0, n, label.into())
}

struct Game {
    exe: Exe,
    packs: Vec<Archive>,
}
impl Game {
    fn open(game: &Path) -> Result<Game> {
        let exe = Exe::load(&game.join(EXE))?;
        let packs = ["packs.rpf", "packs_concat.rpf"].iter().map(|f| game.join(f)).filter(|p| p.is_file()).map(|p| Archive::open(&exe, &p)).collect::<Result<Vec<_>>>()?;
        ensure!(!packs.is_empty(), "packs.rpf is not in {}", game.display());
        Ok(Game { exe, packs })
    }
    fn find<'a>(&self, a: &'a Archive, name: &str) -> Option<&'a Entry> {
        let (hash, ty, _) = write::naming(&self.exe, name);
        a.entries.iter().find(|e| e.name == hash && e.ty == ty)
    }
    fn change(&self, a: &Archive, name: &str) -> Result<Change> {
        let e = self.find(a, name).with_context(|| format!("{} has no {name}", a.label))?;
        Ok(Change { name: e.name, hash32: e.hash32, ty: e.ty, bytes: a.read(&self.exe, e).with_context(|| name.to_string())?, raw: e.ty == Some(0), virt: (e.virt != 0).then_some(e.virt) })
    }
    /// The contents of a file of packs.rpf.
    fn stock(&self, name: &str) -> Result<Vec<u8>> {
        let a = self.packs.iter().find(|a| self.find(a, name).is_some()).with_context(|| format!("the game has no {name}"))?;
        Ok(self.change(a, name)?.bytes)
    }
    /// An archive in packs.rpf.
    fn inner(&self, name: &str) -> Result<Archive> {
        self.packs.iter().find_map(|a| Some(a.nested(&self.exe, self.find(a, name)?, name))).with_context(|| format!("the game has no {name}"))?
    }
    fn named(&self, name: &str, bytes: Vec<u8>, virt: Option<u64>) -> Change {
        let (hash, ty, hash32) = write::naming(&self.exe, name);
        Change { name: hash, hash32, ty, bytes, raw: ty == Some(0), virt }
    }

    /// An archive with `files` and nothing else, made after the archive `a` of the game. Each file gets what the
    /// archive's own columns say of the entry `like`, and a model a list of its own textures. `name` gives it its id.
    fn archive(&self, a: &Archive, name: &str, files: Vec<Change>, like: &str) -> Result<Vec<u8>> {
        let like = self.find(a, like).with_context(|| format!("{} has no {like}", a.label))?;
        let mut edits = Edits { delete: a.entries.iter().map(|e| (e.name, e.ty)).collect(), ..Default::default() };
        edits.like = files.iter().map(|c| ((c.name, c.ty), (like.name, like.ty))).collect();
        if a.columns.iter().any(|c| c.0 == COL_TEXTURES) {
            let at = a.entries.iter().position(|e| std::ptr::eq(e, like)).context("no entry")?;
            let has = a.texture_lists(&self.exe)?.swap_remove(at).unwrap_or_default();
            for c in files.iter().filter(|c| c.virt.is_some()) {
                let list = model::listed_textures(&c.bytes, c.virt.unwrap_or(0) as usize)?;
                if list.iter().any(|t| !has.contains(t)) {
                    edits.textures.push(((c.name, c.ty), list));
                }
            }
        }
        let want: Vec<_> = files.iter().map(|c| (c.name, c.ty, c.bytes.clone())).collect();
        let mut out = Vec::new();
        write::rebuild_edits(&self.exe, a, files, &edits, &mut out)?;
        lists::put(&mut out, 0x10, &name64(name).to_le_bytes());
        let back = in_memory(&self.exe, out.clone(), name)?;
        ensure!(back.entries.len() == want.len(), "{name} came out with {} files, not {}", back.entries.len(), want.len());
        for (n, ty, bytes) in &want {
            let e = back.entries.iter().find(|e| (e.name, e.ty) == (*n, *ty)).with_context(|| format!("{name} lacks a file"))?;
            ensure!(back.read(&self.exe, e)? == *bytes, "a file of {name} reads back differently");
        }
        Ok(out)
    }
}

/// The game's part `d` with `mesh` in one geometry of each of its levels, and nothing in the others: he is as fine from
/// afar as from close by. After vicerpf's src/ydd.rs.
fn fill(d: &[u8], virt: usize, mesh: &Mesh) -> Result<(Vec<u8>, u64)> {
    let bone = mesh.bones[0].first().context("a vertex follows no bone")?.0;
    let (mut parts, mut levels) = (Vec::new(), BTreeSet::new());
    for p in pedwrite::places(d, virt)? {
        let m = if levels.insert(p.level) { mesh.clone() } else { pedwrite::blank(bone, mesh.shape.vertices[0].position) };
        parts.push((p, m));
    }
    let (mut blocks, virt) = pedwrite::write(d, virt, &parts)?;
    let at = model::locate(&blocks, virt)?.first().context("the body has no drawable")?.0 + 0x70;
    lists::put(&mut blocks, at, &[9998f32; 4].map(f32::to_le_bytes).concat()); // his first level is for ever
    // what the game would read has to be what was meant
    let read = model::drawables(&blocks, virt)?;
    let first = read.first().and_then(|d| d.geometries.first()).context("the body does not read back")?;
    ensure!(first.positions.len() == mesh.shape.vertices.len() && first.indices.len() == 3 * mesh.shape.triangles.len(), "the body reads back with another number of points");
    let far = first.positions.iter().zip(&mesh.shape.vertices).flat_map(|(a, b)| (0..3).map(|i| (a[i] as f64 - b.position[i]).abs())).fold(0.0, f64::max);
    ensure!(far < 0.001, "the body reads back with a point {far:.4} m from where it was put");
    Ok((blocks, virt as u64))
}

/// Adds `items` (file, type) to a list of files the game loads, after the one named `after`.
fn insert(text: &mut String, after: &str, items: &[(&str, &str)]) -> Result<()> {
    let nl = if text.contains("\r\n") { "\r\n" } else { "\n" };
    let key = format!("<filename>{after}</filename>");
    ensure!(text.matches(&key).count() == 1, "{after} is not where it is expected in the game's lists");
    let from = text.find(&key).unwrap_or(0);
    let end = from + text[from..].find("</Item>").context("the game's lists are not as expected")? + "</Item>".len();
    let add: String = items.iter().map(|(file, ty)| {
        let ty = if ty.is_empty() { String::new() } else { format!("      <fileType>{ty}</fileType>{nl}") };
        format!("{nl}    <Item>{nl}      <filename>common:/data/els/{file}</filename>{nl}{ty}      <flags>Persistent</flags>{nl}    </Item>")
    }).collect();
    text.insert_str(end, &add);
    Ok(())
}

/// The game's file `common` with him in it, and the texture store `ui` with his pictures. `say` is told what is done.
pub fn build(game: &Path, common: Vec<u8>, ui: &[u8], parts: &Parts, say: &dyn Fn(&str)) -> Result<(Vec<u8>, Vec<u8>)> {
    let figure = Figure::read(&parts.figure)?;
    let g = Game::open(game)?;
    let exe = &g.exe;
    say("the game's archives are open");
    let names = BODIES.map(|(ped, ..)| Names { piece: format!("{ped}_body_full"), picture: format!("{PED}_colour") });
    let (colour, bumps) = (name64(&names[0].picture), name64(&format!("{PED}_normal")));

    // who he is: the record of another man, with a skeleton of his own
    let stock = g.stock("packs/base/data/metapeds.zmt")?;
    let like = lists::record(&stock, LIKE)?.with_context(|| format!("the game has no {LIKE}"))?;
    let mut people = stock.clone();
    for (i, (ped, bones, _)) in BODIES.into_iter().enumerate() {
        ensure!(lists::record(&stock, ped)?.is_none(), "the game already has {ped}");
        let mut record = lists::renamed(like, LIKE, ped)?;
        lists::put(&mut record, 0x10, &name64(bones).to_le_bytes());
        people = lists::listed(&people, &record, i == 0)?;
    }

    // what he wears
    let mut outfits = g.stock("packs/base/data/kitped_definitions.zmt")?;
    let rows = Outfits::of(&outfits)?.rows(&outfits, joaat(CLOTHES))?.with_context(|| format!("{CLOTHES} has no outfits"))?.to_vec();
    let kits = g.inner("packs/base/data/character_kits_streamed.rpf")?;
    let kit = g.change(&kits, &format!("{CLOTHES}.zkit"))?;
    let xml = pso::to_xml(&kit.bytes, kit.bytes.len() as u64, &Dict(&|_| None))?.context("the kits are not as expected")?;
    let worn = Kits::of(&xml)?;
    ensure!(worn.pieces == [name64(PIECE)] && !worn.normals.is_empty() && !worn.masks.is_empty(), "{CLOTHES} does not wear what is expected");
    let look = Some([bumps, lists::FLAT_MASK]);
    let mut own = Vec::new();
    for ((ped, ..), names) in BODIES.into_iter().zip(&names) {
        let (bytes, keys) = lists::own_kits(&kit.bytes, &worn, ped, names, look)?;
        ensure!(lists::kits_xml(&xml, &kit.bytes, &bytes, &worn, ped, names, look)?, "the kits did not come out as they should");
        outfits = lists::dressed(&outfits, joaat(ped), &lists::own_rows(&rows, &keys, CLOTHES)?)?;
        own.push(Change { name: name64(ped), hash32: Some(joaat(ped)), bytes, ..kit });
    }
    let outfit = g.archive(&kits, "els_outfit.rpf", own, &format!("{CLOTHES}.zkit"))?;
    say("his record and clothes are made");

    // his skeletons
    let fragments = g.inner("packs/base/models/metaped_fragments.rpf")?;
    let file = format!("{BONES}.zft");
    let body = g.change(&fragments, &file)?;
    let virt = body.virt.context("the game's skeleton is not as expected")? as usize;
    let have: BTreeSet<String> = skeleton::bones(&body.bytes, virt)?.into_iter().map(|b| b.0).collect();
    let bones = BODIES.iter().map(|(_, bones, size)| Ok(g.named(&format!("{bones}.zft"), skeleton::own(&body.bytes, virt, BONES, bones, &figure.places(*size))?, body.virt))).collect::<Result<_>>()?;
    let bones = g.archive(&fragments, "els_body.rpf", bones, &file)?;
    say("his skeletons are made");

    // his bodies, each in the three files for near, middle and far
    let models = g.inner(&format!("{PIECES}.rpf"))?;
    let old = LEVELS.iter().map(|l| g.change(&models, &format!("{PIECE}{l}.zdd"))).collect::<Result<Vec<_>>>()?;
    let meshes = BODIES.iter().map(|b| figure.meshes(b.2, |b| have.contains(b))).collect::<Result<Vec<_>>>()?;
    let files: Vec<_> = (0..BODIES.len() * LEVELS.len()).map(|i| (i / LEVELS.len(), i % LEVELS.len())).collect();
    let files = files.into_par_iter().map(|(body, l)| {
        let file = format!("{PIECE}{}.zdd", LEVELS[l]);
        let virt = old[l].virt.with_context(|| format!("{file} is not as expected"))? as usize;
        let (bytes, virt) = fill(&old[l].bytes, virt, &meshes[body][0]).with_context(|| file.clone())?;
        let (bytes, _) = lists::own_piece(&bytes, PIECE, &names[body].piece, &worn.colours, colour).with_context(|| file)?;
        Ok(g.named(&format!("{}{}.zdd", names[body].piece, LEVELS[l]), bytes, Some(virt)))
    }).collect::<Result<Vec<_>>>()?;
    let bodies = g.archive(&models, "els_model.rpf", files, &format!("{PIECE}.zdd"))?;
    say("his bodies are made");

    // the lists that name his bodies and pictures
    let level = |n: &str| LEVELS.map(|l| name64(&format!("{n}{l}")).to_le_bytes().to_vec());
    let pieces = lists::own_assets(&g.stock(&format!("{PIECES}.zmt"))?, 0, name64(PIECE), &names.each_ref().map(|n| name64(&n.piece)), |row, i| {
        let (new, times) = lists::swapped(row, &level(PIECE).into_iter().zip(level(&names[i].piece)).collect::<Vec<_>>());
        ensure!(times == [2, 1, 1], "the row of {PIECE} is not as expected");
        row.copy_from_slice(&new);
        Ok(())
    })?.with_context(|| format!("{PIECE} is not in the list of pieces"))?;
    let (painted, bumped) = (picture::read_png(&parts.colour)?, picture::read_png(&parts.normal)?);
    let stock = g.stock("packs/base/models/metaped_textures_g.zmt")?;
    let [r, gr, b] = picture::average(&painted);
    let mut pictures = lists::own_assets(&stock, 1, COLOUR, &[colour], |row, _| {
        let (new, times) = lists::swapped(row, &[(COLOUR.to_le_bytes().to_vec(), colour.to_le_bytes().to_vec())]);
        ensure!(times == [2], "the row of the game's own picture is not as expected");
        row.copy_from_slice(&new);
        lists::put(row, 0x58, &[r, gr, b, 255]);
        Ok(())
    })?.context("the game's own picture is not in its list")?;
    lists::with_bumps(&mut pictures, &stock, bumps)?;

    // his pictures
    let known = game.join(PICTURES);
    let mut stores: Vec<_> = known.parent().and_then(|d| std::fs::read_dir(d).ok()).into_iter().flatten().flatten().map(|f| f.path()).filter(|p| p.extension().is_some_and(|x| x == "ttpf")).collect();
    stores.sort_by_key(|p| (*p != known, p.clone()));
    let form = |name: u64| stores.iter().find_map(|p| picture::form(p, name).with_context(|| p.display().to_string()).transpose()).with_context(|| format!("the game has no picture {name:016x}"))?;
    let (painted, bumped) = (picture::pack(&form(COLOUR)?, &painted)?, picture::pack(&form(NORMAL)?, &bumped)?);
    let ui = store::grow(ui, &[(colour, &painted), (bumps, &bumped)])?;
    ensure!([colour, bumps].iter().all(|n| store::names(&ui).is_ok_and(|v| v.contains(n))), "his pictures are missing from what was written");
    say("his pictures are made");

    // and all of it named in common.rpf
    let under = in_memory(exe, common, COMMON)?;
    let (core, loose) = ("changesets/ccs_core_metaped.meta", "changesets/ccs_core_metaped_nonrpf.meta");
    let text = |name: &str| -> Result<String> { Ok(String::from_utf8(g.change(&under, name)?.bytes)?) };
    let (mut core_text, mut loose_text) = (text(core)?, text(loose)?);
    insert(&mut core_text, "platform:/packs/base/data/character_kits_streamed.rpf", &[("els_outfit.rpf", ""), ("els_model.rpf", ""), ("els_body.rpf", "")])?;
    let was = "<filename>$(target)/packs/base/data/kitped_definitions</filename>";
    ensure!(loose_text.matches(was).count() == 1, "another mod already replaces the game's list of outfits");
    loose_text = loose_text.replace(was, "<filename>common:/data/els/els_kitped</filename>");
    insert(&mut loose_text, "$(target)/packs/base/data/metapeds", &[("els_metapeds", "PED_METADATA_FILE")])?;
    insert(&mut loose_text, "$(target)/packs/base/models/metapeds_player", &[("els_models", "METAPED_ASSETS"), ("els_images", "METAPED_ASSETS")])?;
    let files = [
        (core, core_text.into_bytes()), (loose, loose_text.into_bytes()),
        ("data/els/els_kitped.zmt", outfits), ("data/els/els_metapeds.zmt", people), ("data/els/els_models.zmt", pieces), ("data/els/els_images.zmt", pictures),
        ("data/els/els_outfit.rpf", outfit), ("data/els/els_model.rpf", bodies), ("data/els/els_body.rpf", bones),
    ];
    let mut out = Vec::new();
    write::rebuild(exe, &under, files.iter().map(|(n, b)| g.named(n, b.clone(), None)).collect(), &mut out)?;
    let back = in_memory(exe, out.clone(), COMMON)?;
    for (n, b) in &files {
        ensure!(g.change(&back, n)?.bytes == *b, "{n} reads back differently");
    }
    ensure!(back.entries.len() == under.entries.len() + files.len() - 2, "files are missing from what was written");
    say("common.rpf is put together");
    Ok((out, ui))
}

#[cfg(test)]
#[path = "minigame.rs"]
pub(crate) mod minigame;

#[cfg(test)]
mod tests {
    use super::*;

    /// All of `build`, in a game made here. With ELSILBON_KEEP naming a folder, game and result stay there to be looked at
    /// with other tools; ELSILBON_SIDE is the size of the pictures (the game's are 2048). ELSILBON_PARTS names the folder
    /// with the real figure (package/ElSilbon), which then goes in, on the bones of ELSILBON_BONES.
    #[test]
    fn a_small_game_gets_him() {
        let keep = std::env::var_os("ELSILBON_KEEP").map(std::path::PathBuf::from);
        let side = std::env::var("ELSILBON_SIDE").map_or(256, |s| s.parse().unwrap());
        let dir = keep.clone().unwrap_or_else(|| minigame::folder("build"));
        minigame::write(&dir, side);
        let read = |f: &str| std::fs::read(dir.join(f)).unwrap();
        let parts = || std::env::var_os("ELSILBON_PARTS").map(std::path::PathBuf::from).map_or_else(|| minigame::parts(2 * side as usize), |p| {
            let [figure, colour, normal] = ["figure.bin", "colour.png", "normal.png"].map(|f| std::fs::read(p.join(f)).unwrap());
            Parts { figure, colour, normal }
        });
        let begun = std::time::Instant::now();
        let say = |t: &str| println!("{:.2} s  {t}", begun.elapsed().as_secs_f32());
        // our pictures are twice the size of the game's: they are made smaller
        let (common, ui) = build(&dir, read(COMMON), &read(STORE), &parts(), &say).unwrap();

        let exe = Exe::load(&dir.join(EXE)).unwrap();
        let g = Game { packs: vec![in_memory(&exe, common.clone(), COMMON).unwrap()], exe };
        let text = String::from_utf8(g.stock("changesets/ccs_core_metaped_nonrpf.meta").unwrap()).unwrap();
        assert!(!text.contains("packs/base/data/kitped_definitions") && text.contains("<filename>common:/data/els/els_kitped</filename>\r\n"));
        // each of the three is there with all that is his, and as large as he should be
        let people = g.stock("data/els/els_metapeds.zmt").unwrap();
        let outfits = g.stock("data/els/els_kitped.zmt").unwrap();
        let file = |inner: &str, file: &str| g.change(&g.inner(&format!("data/els/{inner}.rpf")).unwrap(), file).unwrap();
        let place = |d: &Change, bone: &str| skeleton::bones(&d.bytes, d.virt.unwrap() as usize).unwrap().into_iter().find(|b| b.0 == bone).unwrap().1[2];
        let head = place(&file("els_body", &format!("{}.zft", BODIES[0].1)), "SKEL_Head");
        let high: Vec<f64> = Figure::read(&parts().figure).unwrap().meshes(1.0, |_| true).unwrap()[0].shape.vertices.iter().map(|v| v.position[2]).collect();
        let (low, high) = (high.iter().copied().fold(f64::MAX, f64::min), high.iter().copied().fold(f64::MIN, f64::max));
        for (ped, bones, size) in BODIES {
            assert_eq!(lists::record(&people, ped).unwrap().unwrap()[0x10..0x18], name64(bones).to_le_bytes());
            assert!(Outfits::of(&outfits).unwrap().rows(&outfits, joaat(ped)).unwrap().is_some());
            file("els_outfit", &format!("{ped}.zkit"));
            let skeleton = file("els_body", &format!("{bones}.zft"));
            assert!((place(&skeleton, "SKEL_Head") - head * size).abs() < 1e-3 && (place(&skeleton, "SKEL_Pelvis") - place(&file("els_body", &format!("{}.zft", BODIES[0].1)), "SKEL_Pelvis")).abs() < 1e-6);
            for l in LEVELS {
                let d = file("els_model", &format!("{ped}_body_full{l}.zdd"));
                let virt = d.virt.unwrap() as usize;
                let drawable = model::locate(&d.bytes, virt).unwrap()[0].0;
                let f = |o: usize| f32::from_le_bytes(d.bytes[drawable + o..drawable + o + 4].try_into().unwrap()) as f64;
                // its box is his, a metre higher, and the game never goes to a coarser level
                assert!((f(0x38) - 1.0 - low * size).abs() < 0.02 * size && (f(0x48) - 1.0 - high * size).abs() < 0.02 * size, "{ped}{l}: {} to {}", f(0x38), f(0x48));
                assert_eq!([f(0x70), f(0x74), f(0x78), f(0x7C)], [9998.0; 4]);
            }
        }
        assert_eq!(g.stock("data/other.txt").unwrap(), b"something else");
        assert_eq!(store::names(&ui).unwrap().len(), 4);
        // a game that has him already is left alone
        let again = build(&dir, common.clone(), &ui, &parts(), &|_| ()).unwrap_err();
        assert!(format!("{again:#}").contains("name is taken"), "{again:#}");
        match keep {
            Some(k) => {
                let p = parts();
                [("new_common.rpf", common), ("new_platform.ttpf", ui), ("figure.bin", p.figure), ("colour.png", p.colour), ("normal.png", p.normal)].into_iter().for_each(|(n, b)| std::fs::write(k.join(n), b).unwrap())
            }
            None => std::fs::remove_dir_all(dir).unwrap(),
        }
    }
}
