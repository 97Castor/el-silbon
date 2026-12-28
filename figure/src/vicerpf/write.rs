//! Rebuilding archives with entries replaced or added.
//!
//! The executable holds only the decrypting direction of the TOC keys, so a rebuilt TOC is written in
//! the clear (header +0x2E = 0) and without chunk 1, which is what makes the game decrypt the rest of a
//! TOC (0x1408EC210). Entries left alone keep their stored bytes and column values; only their
//! location changes, and the arrays of the array columns (`rpf::array_field`) are copied as they are
//! with their offsets rewritten (and a `COL_BLOCKS` element's offset, which is from its value); an archive with a column that may point elsewhere into its TOC is
//! refused (`rpf::array_runs`). New contents are stored, unencrypted, in the form of the entry they
//! replace (`Form`). A replaced entry keeps every column but the cipher, the chunk table (written
//! anew) and the trailer digest (a function of the old contents; its hash is nowhere in the
//! executable, so the game never reads it). The column set stays the archive's own. Header +0x0C is
//! written as 0: it gives the length of a block after the last entry, encrypted under key 0x10000003
//! that the executable does not hold, and that block is not written. Header +0x28 is kept (it stays right while
//! the entry types are the same), and entries go in the order the game searches (`in_table_order`). The old
//! signature (chunk 6) is kept but no longer matches: the game loads the archive only with its
//! signature check off (github.com/0x000NULL/vicerpf-modloader).

use crate::exe::Exe;
use crate::rpf::{align, array_field, array_runs, block_kinds, block_with_list, chunk_word, rd16, rd32, rd64, Archive, Chunk, Header, RawValues, BLOCK_INTERIOR, BLOCK_LEN, BLOCK_MAP, COL_BOX, COL_CHUNKS, COL_CIPHER, COL_DIGEST, COL_EA2E, COL_HASH32, COL_LOC, COL_LOC_ALT, COL_LOC_RSC, COL_NAME, COL_NAMES, COL_BLOCKS, COL_PARENT, COL_TEXTURES};
use anyhow::{bail, ensure, Context, Result};
use rayon::prelude::*;
use std::collections::{HashMap, HashSet};
use std::io::Write;
use std::sync::atomic::{AtomicUsize, Ordering};

/// Sets the size words of a resource location (`COL_LOC_RSC`, its first 8 bytes) for new contents of
/// `size` bytes, and returns the virtual block's size. u32[0] & 0x7FFFFFF0 = virtual block bytes,
/// u32[1] & ~0xF = physical block bytes. Bit 31 and the low bits take one value per resource type (36
/// types, 1,153,560 resources; u32[1] & 0xF eight values) and stay, as the type does. The contents do
/// not say where the virtual block ends, so a resource with a physical block takes contents of its old
/// length only, unless `virt` says it: then what follows the virtual block is the physical block, of
/// any length, and both sizes are written (a sized resource file, VicePeds' `VRES`). One without a
/// physical block (text tables) takes any length as its virtual block.
pub fn resource_words(rsc: &mut [u8], size: u64, virt: Option<u64>) -> Result<u64> {
    ensure!(rsc.len() >= 8, "a resource location of {} bytes", rsc.len());
    let (w0, w1) = (rd32(rsc, 0), rd32(rsc, 4));
    let phys = (w1 & 0xFFFF_FFF0) as u64;
    let old = (w0 & 0x7FFF_FFF0) as u64 + phys;
    let v = match virt {
        Some(v) => {
            ensure!(v <= size, "a virtual block of {v} bytes in contents of {size}");
            v
        }
        None => {
            ensure!(phys == 0 || size == old, "a resource with a physical block takes contents of its old length ({old} bytes), not {size}: where its virtual block would end is not known");
            size - phys
        }
    };
    let p = size - v;
    ensure!(v % 16 == 0 && v > 0 && v <= 0x7FFF_FFF0, "a resource's virtual block is a multiple of 16 bytes, from 16 to 0x7FFFFFF0, not {v}");
    ensure!(p % 16 == 0 && p <= 0xFFFF_FFF0, "a resource's physical block is a multiple of 16 bytes, up to 0xFFFFFFF0, not {p}");
    rsc[..4].copy_from_slice(&((w0 & 0x8000_000F) | v as u32).to_le_bytes());
    rsc[4..8].copy_from_slice(&((w1 & 0xF) | p as u32).to_le_bytes());
    Ok(v)
}

/// New contents for the entry named `name` of type `ty` (replacing it, or added when there is none).
pub struct Change {
    pub name: u64,
    pub hash32: Option<u32>,
    pub ty: Option<u8>,
    pub bytes: Vec<u8>,
    /// store the chunks as they are, uncompressed (nested archives, mod live); a resource still gets
    /// its 16 zero bytes and its chunk table
    pub raw: bool,
    /// a resource's new virtual size, when the one who made `bytes` knows it (a converted form that grew
    /// the virtual block, or a sized resource file that gives both blocks): then a resource with a
    /// physical block takes another length, and the rest of `bytes` is its physical block, which may have
    /// another length too
    pub virt: Option<u64>,
}

const CHUNK: usize = 0x10000;

/// The zero bytes every resource of the game's archives has ahead of its chunks.
const LEAD: usize = 16;

/// How an entry's contents are stored. The game reads an entry by its kind, so new contents take the
/// form of the entry they replace: a resource stored as a file, or a sound given a chunk table, does
/// not load.
#[derive(Clone, Copy, PartialEq, Eq, Hash, Debug)]
enum Form {
    /// as they are, without a chunk table (sounds, nested archives)
    Plain,
    /// one raw deflate stream, without a chunk table (the 161 entries whose location has the deflate
    /// flag; never given to an added entry)
    Deflate,
    /// 64 KB chunks, zlib or stored (ordinary files), under descriptors of this format: 3, or 4 in the
    /// eight nested archives of levels.rpf whose every table is of format 4, where a file
    /// larger than 64 KB is refused
    Chunks(u8),
    /// 16 zero bytes, then a chunk per piece of each memory block, zlib or stored, under descriptors of
    /// this format: 2, or 4 in those eight archives. 0 is one stored whole after the 16 bytes, with no chunk table: the
    /// PS5's archives without a chunk column have those
    Resource(u8),
}

fn form_of(e: &crate::rpf::Entry, raw: &RawValues) -> Form {
    // The game reads an entry without a chunk table as one deflate stream when the byte after the type
    // byte of its location is 1 (0x1400F62E0); it is 1 on 161 entries and 0 on the other 1,254,878.
    let deflate = raw.iter().any(|(c, v)| *c == COL_LOC && v[6] == 1 || *c == COL_LOC_ALT && v[0xF] == 1);
    if raw.iter().any(|r| r.0 == COL_LOC_RSC) {
        Form::Resource(e.chunk_fmt)
    } else if e.chunk_fmt != 0 {
        Form::Chunks(e.chunk_fmt)
    } else if deflate {
        Form::Deflate
    } else {
        Form::Plain
    }
}

/// The chunks the game's archives store a resource block of `len` bytes in: pieces of `cap` bytes,
/// then the rest's whole 64 KiB part, then what remains ([262144, 4096] for 266,240 bytes). `cap` is
/// 32 MiB under format-2 tables and 8 MiB under format-4 ones; all 1,153,560 resources of 1.0.2.1 are
/// cut so (1,139,128 under format 2, 14,432 under format 4). The game builds a resource's memory from
/// the two size words of its location alone (0x144EFC910, 0x144EFCAA0): at most four blocks, of
/// virtual & 0x7FFF0000, virtual & 0xFFF0, physical & 0xFFFF0000 and physical & 0xFFF0 bytes. It pours
/// the chunks into them in table order and starts the next block when one is full (0x1428C97C0), so
/// the chunks must fill each block exactly, and none may cross the end of a block's 64 KiB part. Pieces
/// of `cap` bytes share one block.
fn block_chunks(mut len: usize, cap: usize, out: &mut Vec<usize>) {
    while len >= cap {
        out.push(cap);
        len -= cap;
    }
    for part in [len & !0xFFFF, len & 0xFFFF] {
        if part != 0 {
            out.push(part);
        }
    }
}

/// Refuses packed bytes that do not unpack (`from`) to `piece`, what went in: asked of all that is packed, before any of
/// it is written.
pub fn unpacks_to(mut from: impl std::io::Read, piece: &[u8]) -> Result<()> {
    /// what is still to come
    struct Left<'a>(&'a [u8]);
    impl Write for Left<'_> {
        fn write(&mut self, b: &[u8]) -> std::io::Result<usize> {
            self.0 = self.0.strip_prefix(b).ok_or_else(|| std::io::Error::other("other bytes"))?;
            Ok(b.len())
        }
        fn flush(&mut self) -> std::io::Result<()> {
            Ok(())
        }
    }
    let mut left = Left(piece);
    std::io::copy(&mut from, &mut left).context("packed bytes do not unpack to what went in")?;
    ensure!(left.0.is_empty(), "packed bytes unpack to {} bytes less than went in", left.0.len());
    Ok(())
}

fn zlib(piece: &[u8]) -> Result<Vec<u8>> {
    let mut z = flate2::write::ZlibEncoder::new(Vec::new(), flate2::Compression::best());
    z.write_all(piece)?;
    Ok(z.finish()?)
}

/// A chunk's codec and stored bytes: zlib (3) when `compress` and that is smaller, else the bytes as
/// they are (0), which is how the game's own archives choose for files and resources alike.
fn pack(piece: &[u8], compress: bool) -> Result<(u8, Vec<u8>)> {
    if compress {
        let z = zlib(piece)?;
        if z.len() < piece.len() {
            unpacks_to(flate2::read::ZlibDecoder::new(&z[..]), piece)?;
            return Ok((3, z));
        }
    }
    Ok((0, piece.to_vec()))
}

/// What `f` makes of each of `items`, in their order, up to four at a time. The first in that order that fails gives the
/// error, as one after the other would, and those after it that have not started are left.
fn side_by_side<T: Sync, R: Send>(items: &[T], f: impl Fn(usize, &T) -> Result<R> + Sync) -> Result<Vec<R>> {
    if items.len() < 2 {
        return items.iter().enumerate().map(|(k, t)| f(k, t)).collect();
    }
    let failed = AtomicUsize::new(usize::MAX);
    let work = || -> Vec<Option<Result<R>>> {
        let one = |(k, t)| {
            if k > failed.load(Ordering::Relaxed) {
                return None;
            }
            Some(f(k, t).inspect_err(|_| {
                failed.fetch_min(k, Ordering::Relaxed);
            }))
        };
        // one at a time to each thread: a piece can take seconds and the next one nothing
        items.par_iter().enumerate().with_max_len(1).map(one).collect()
    };
    // items inside an item stay on the same four
    let four = (rayon::current_num_threads() > 4).then(|| rayon::ThreadPoolBuilder::new().num_threads(4).build());
    let made = match four {
        Some(Ok(four)) => four.install(work),
        _ => work(),
    };
    made.into_iter().map(|r| r.context("left after a piece that failed")?).collect()
}

/// `pack` of each of `pieces`, given to `put` in order. At most 64 MB of them are held packed at a time (always one).
fn pack_all(pieces: &[&[u8]], compress: bool, mut put: impl FnMut(&[u8], u8, &[u8]) -> Result<()>) -> Result<()> {
    let mut rest = pieces;
    while !rest.is_empty() {
        let mut held = 0;
        // (stored as they are there is nothing to do side by side)
        let n = if compress { rest.iter().take_while(|p| { held += p.len(); held <= 64 << 20 }).count().max(1) } else { 1 };
        let (now, later) = rest.split_at(n);
        for (piece, (codec, data)) in now.iter().zip(side_by_side(now, |_, p| pack(p, compress))?) {
            put(piece, codec, &data)?;
        }
        rest = later;
    }
    Ok(())
}

/// Appends a chunk's stored bytes (padded to 16) to `out`, whose first `lead` bytes come before the
/// chunks, and its descriptor to `table`.
fn push_chunk(out: &mut Vec<u8>, lead: usize, table: &mut Vec<u64>, data: &[u8], size: usize, codec: u8, fmt: u8) -> Result<()> {
    let pad = align(data.len(), 16) - data.len();
    table.push(chunk_word(&Chunk { stored: data.len() as u32, pad: pad as u32, size: size as u32, codec }, fmt, (out.len() - lead) as u64)?);
    out.extend_from_slice(data);
    out.resize(out.len() + pad, 0);
    Ok(())
}

/// `bytes` as the game's archives hold an ordinary file: 64 KB chunks (`pack`) under descriptors of
/// format `fmt` (0x14550DB40). Without `compress` the stored bytes are the contents themselves, padded
/// to 16.
fn file_chunks(bytes: &[u8], fmt: u8, compress: bool) -> Result<(Vec<u8>, Vec<u64>)> {
    // shortcut: every file under a format-4 table in 1.0.2.1 (56 of them) is one chunk, so how the game
    // cuts a larger one there is not known; such a file is refused, not guessed at
    ensure!(fmt == 3 || bytes.len() <= CHUNK, "a file of {} bytes under a format-{fmt} chunk table: more than one chunk is not seen in the game's archives", bytes.len());
    let (mut out, mut table) = (Vec::new(), Vec::new());
    let pieces: Vec<&[u8]> = bytes.chunks(CHUNK).collect();
    pack_all(&pieces, compress, |piece, codec, data| push_chunk(&mut out, 0, &mut table, data, piece.len(), codec, fmt))?;
    Ok((out, table))
}

/// `bytes` (a resource whose virtual block is its first `virt` bytes) as the game's archives hold a
/// resource: 16 zero bytes, then one chunk (`pack`) per piece of each block (`block_chunks`), the
/// virtual block first, under descriptors of format `fmt` (2 or 4). Every resource of the game's
/// archives is stored so; the game's DirectStorage requests for a resource start 16 bytes into it, so
/// one stored without those bytes is read 16 bytes late. Without `compress` the contents follow the
/// 16 bytes as they are.
fn resource_chunks(bytes: &[u8], virt: usize, fmt: u8, compress: bool) -> Result<(Vec<u8>, Vec<u64>)> {
    ensure!(virt <= bytes.len(), "virtual block past the resource's end");
    let cap = match fmt {
        2 => 0x200_0000,
        4 => 0x80_0000,
        _ => bail!("a resource under a format-{fmt} chunk table"),
    };
    let mut sizes = Vec::new();
    block_chunks(virt, cap, &mut sizes);
    block_chunks(bytes.len() - virt, cap, &mut sizes);
    let (mut out, mut table, mut at) = (vec![0u8; LEAD], Vec::new(), 0);
    let mut pieces = Vec::new();
    for n in sizes {
        pieces.push(&bytes[at..at + n]);
        at += n;
    }
    pack_all(&pieces, compress, |piece, codec, data| push_chunk(&mut out, LEAD, &mut table, data, piece.len(), codec, fmt))?;
    Ok((out, table))
}

/// The stored bytes `Change::raw` gives contents: the contents as they are, padded to 16, after 16
/// zero bytes for a resource (`virt` > 0: the bytes of its virtual block, which like the physical
/// block is a multiple of 16). `mod live` writes them over the entry when a file changes.
pub fn raw_stored(bytes: &[u8], virt: u64) -> Result<Vec<u8>> {
    let lead = if virt > 0 { LEAD } else { 0 };
    ensure!(virt == 0 || virt as usize <= bytes.len() && virt % 16 == 0 && bytes.len() % 16 == 0, "a resource of {} bytes with a virtual block of {virt}", bytes.len());
    let mut b = vec![0u8; lead];
    b.extend_from_slice(bytes);
    b.resize(align(b.len(), 16), 0);
    Ok(b)
}

struct Item {
    raw: RawValues,
    /// the original entry's stored bytes (offset, length in the archive), or new stored bytes
    src: Result<(u64, u64), Vec<u8>>,
    size: u64,
    ty: Option<u8>,
    align: u64,
}

/// What the table of an archive says of a map (`.zmap`): the game reads it there before it opens the file.
#[derive(Clone, PartialEq, Debug)]
pub struct MapRow {
    /// the block of its boxes (`BLOCK_MAP`) and its list; not read when the archive has no column for it
    pub map: Vec<u8>,
    /// the block of the interior it places (`BLOCK_INTERIOR`) and its list: without it the game gives that interior no collision
    pub interior: Option<Vec<u8>>,
    /// the joaats of the type files it uses (`COL_EA2E`)
    pub types: Vec<u32>,
    /// the joaat of the map it belongs to (`COL_PARENT`)
    pub parent: u32,
}

/// Entries taken out of an archive, and entries given another name, by (name, type): a renamed entry keeps its
/// contents and its other columns, and takes the new 64-bit name and, where the archive has the column, the
/// joaat of the new name.
#[derive(Default, Clone)]
pub struct Edits {
    pub delete: Vec<(u64, Option<u8>)>,
    pub rename: Vec<((u64, Option<u8>), u64, Option<u32>)>,
    /// The texture lists (`COL_TEXTURES`) of entries, by the name and type they are written under: 64-bit hashes,
    /// in any order. Every other entry keeps its list.
    pub textures: Vec<((u64, Option<u8>), Vec<u64>)>,
    /// An added entry and the archive's own entry of the same type whose other columns it takes (a model's texture
    /// list and the four floats of 0xD07A10F04686160D).
    pub like: Vec<((u64, Option<u8>), (u64, Option<u8>))>,
    /// What the table says of added maps. It comes before what `like` gives for those columns.
    pub maps: Vec<((u64, Option<u8>), MapRow)>,
}

impl Edits {
}

fn plan_edits(exe: &Exe, a: &Archive, changes: Vec<Change>, edits: &Edits) -> Result<(Vec<u8>, Vec<Item>, Vec<u64>)> {
    // a key without a type is for the entry without one, or, where the name has none, for all of its entries
    let untyped: std::collections::HashSet<u64> = a.entries.iter().filter(|e| e.ty.is_none()).map(|e| e.name).collect();
    let hit = |k: &(u64, Option<u8>), e: &crate::rpf::Entry| k.0 == e.name && (k.1 == e.ty || (k.1.is_none() && !untyped.contains(&k.0)));
    for k in edits.delete.iter().chain(edits.rename.iter().map(|r| &r.0)) {
        ensure!(a.entries.iter().any(|e| hit(k, e)), "{}: entry {:016x} is not in it", a.label, k.0);
    }
    for new in edits.like.iter().map(|l| &l.0).chain(edits.maps.iter().map(|m| &m.0)) {
        ensure!(changes.iter().any(|c| (c.name, c.ty) == *new) && !a.entries.iter().any(|e| hit(new, e)), "{}: entry {:016x} is not an added one, so it has columns of its own", a.label, new.0);
    }
    for r in &edits.rename {
        ensure!(!a.entries.iter().any(|e| e.name == r.1) && !changes.iter().any(|c| c.name == r.1), "{}: entry {:016x} cannot take the name {:016x}: another entry has it", a.label, r.0 .0, r.1);
    }
    let mut taken = std::collections::HashSet::new();
    for e in &a.entries {
        if let Some(r) = edits.rename.iter().find(|r| hit(&r.0, e)) {
            ensure!(taken.insert((r.1, e.ty)), "{}: two entries cannot both take the name {:016x}", a.label, r.1);
        }
    }
    let (mut toc, raws) = a.raw_toc(exe)?;
    let mut runs = array_runs(&a.header, &toc).with_context(|| format!("{}: its table of contents cannot be rewritten", a.label))?;
    let has = |c: u64| a.columns.iter().any(|x| x.0 == c);
    ensure!(has(COL_NAME), "{}: no name column", a.label);
    if let Some(c) = a.columns.iter().find(|c| c.0 == COL_BOX && c.2 != 28) {
        ensure!(changes.iter().all(|c| c.ty != Some(TYPE_BOUNDS)), "{}: its box column has {} bytes an entry, not the game's 28, so no .zbn goes in", a.label, c.2);
    }

    // A change replaces the entry of its name and type: two entries of an archive may share a name hash
    // (6,705 entries share one with an earlier entry, none also its type). A change without a type (a
    // name without one of the executable's extensions) also replaces the entry of its name whose type
    // has no extension (types 64 to 115 when the executable's second table is not found), and that
    // entry keeps its type.
    let extless = |e: &crate::rpf::Entry| e.ty.is_some_and(|t| exe.ext(t).is_none());
    let changed: std::collections::HashSet<(u64, Option<u8>)> = changes.iter().map(|c| (c.name, c.ty)).collect();
    let mut by_name: HashMap<(u64, Option<u8>), Change> = changes.into_iter().map(|c| ((c.name, c.ty), c)).collect();
    let mut picked: Vec<Option<Change>> = a.entries.iter().map(|e| by_name.remove(&(e.name, e.ty))).collect();
    for (i, e) in a.entries.iter().enumerate() {
        if picked[i].is_none() && extless(e) {
            if let Some(mut c) = by_name.remove(&(e.name, None)) {
                let twin = a.entries.iter().enumerate().any(|(k, x)| k != i && x.name == e.name && picked[k].is_none() && extless(x));
                ensure!(!twin, "{}: entry {:016x}: two entries of this name have types without an extension, and which one is meant is not known", a.label, e.name);
                c.ty = e.ty;
                picked[i] = Some(c);
            }
        }
    }
    let starts: Vec<(u64, usize, usize)> = raws.iter().flatten().filter_map(|(c, v)| Some((*c, rd32(v, array_field(*c)?) as usize, array_len(*c, v)))).collect();
    let mut items = Vec::new();
    let mut likes = HashMap::new();
    for (new, old) in &edits.like {
        let i = a.entries.iter().position(|e| hit(old, e)).with_context(|| format!("{}: entry {:016x}, whose columns {:016x} takes, is not in it", a.label, old.0, new.0))?;
        ensure!(a.entries[i].ty == new.1, "{}: entry {:016x} takes the columns of an entry of another type", a.label, new.0);
        likes.insert(*new, (raws[i].clone(), form_of(&a.entries[i], &raws[i])));
    }
    // a resource location per type, from the archive's own entries: an added resource takes its flags,
    // which are one value per resource type
    let rsc_of: HashMap<Option<u8>, Vec<u8>> = a.entries.iter().zip(&raws).filter_map(|(e, r)| Some((e.ty, r.iter().find(|x| x.0 == COL_LOC_RSC)?.1.clone()))).collect();
    // how the archive stores each type (entries taken out count too: a new archive made from this one stores as it does): its first file form, else Resource when all are resources
    let mut typed: HashMap<Option<u8>, Form> = HashMap::new();
    // the first entry of each type stored without a chunk table, not a resource: an added one starts with as many zeros
    let mut whole: HashMap<Option<u8>, (&crate::rpf::Entry, Form)> = HashMap::new();
    let chunk4 = a.entries.iter().any(|e| e.chunk_fmt == 4);
    for ((e, mut raw), c) in a.entries.iter().zip(raws).zip(picked) {
        let align = (1u64 << e.offset.trailing_zeros().min(16)).max(16);
        let form = form_of(e, &raw);
        let f = typed.entry(e.ty).or_insert(form);
        if matches!(f, Form::Resource(_)) {
            *f = form;
        }
        if matches!(form, Form::Plain | Form::Deflate) {
            whole.entry(e.ty).or_insert((e, form));
        }
        if edits.delete.iter().any(|k| hit(k, e)) {
            ensure!(c.is_none(), "{}: entry {:016x} is both replaced and taken out", a.label, e.name);
            continue;
        }
        if let Some(r) = edits.rename.iter().find(|r| hit(&r.0, e)) {
            for v in raw.iter_mut() {
                match v.0 {
                    COL_NAME => v.1 = r.1.to_le_bytes().to_vec(),
                    COL_HASH32 => v.1 = r.2.context("a renamed entry's joaat is not known")?.to_le_bytes().to_vec(),
                    _ => {}
                }
            }
        }
        match c {
            None => items.push(Item { raw, src: Ok((e.offset, e.stored)), size: e.size, ty: e.ty, align }),
            Some(c) => {
                let form = collision_row(&mut raw, &c, form, chunk4, &has).with_context(|| format!("{}: entry {:016x}", a.label, e.name))?;
                ensure!(c.virt.is_none() || matches!(form, Form::Resource(_)), "{}: entry {:016x} is stored as an ordinary file, not as a resource: give the plain file, without an RSC8 or VRES header", a.label, e.name);
                let item = new_item(raw, c, form, &has, align).and_then(|it| behind_zeros(it, form, a, Some((e, form))));
                items.push(item.with_context(|| format!("{}: entry {:016x}", a.label, e.name))?)
            }
        }
    }
    let mut added: Vec<Change> = by_name.into_values().collect();
    added.sort_by_key(|c| (c.hash32.unwrap_or(0), c.name, c.ty));
    let chunked = Form::Chunks(if chunk4 { 4 } else { 3 });
    for c in added {
        let name = c.name;
        let bounds = c.ty == Some(TYPE_BOUNDS); // collision_row gives it its form and location
        let old = match edits.like.iter().find(|l| l.0 == (c.name, c.ty)) {
            Some(l) => a.entries.iter().find(|e| hit(&l.1, e)).zip(likes.get(&l.0).map(|x| x.1)),
            None => whole.get(&c.ty).copied(),
        };
        let like = likes.remove(&(c.name, c.ty));
        let ext = || c.ty.map_or("untyped".into(), |t| exe.ext(t).map_or(format!("type {t}"), |x| format!(".{x}")));
        let form = match typed.get(&c.ty) {
            _ if bounds => Form::Plain,
            // given as a resource and like one: stored as that one is, also where another of the type is a file
            _ if c.virt.is_some() && matches!(like, Some((_, Form::Resource(_)))) => like.as_ref().unwrap().1,
            _ if matches!(like, Some((_, Form::Plain | Form::Chunks(_)))) => like.as_ref().unwrap().1,
            // without a chunk column a file is stored whole, and so is a resource (below), as in a PS5 archive of .pkit files
            f if c.ty == Some(0) || !has(COL_CHUNKS) && !matches!(f, Some(Form::Resource(_))) => Form::Plain,
            // never a deflate stream: the game goes by the flag in the location, which is a new one here and has it 0
            _ if matches!(like, Some((_, Form::Deflate))) => chunked,
            // a resource takes the location of one of its type (its flags are one value per type), with the
            // sizes set from its contents: all of them for one with no physical block (text tables); one with a
            // physical block needs its blocks' split, which a sized or loose resource file gives (`virt`)
            Some(f @ Form::Resource(_)) if c.virt.is_some() || rsc_of.get(&c.ty).is_some_and(|t| rd32(t, 4) & 0xFFFF_FFF0 == 0) => *f,
            Some(Form::Resource(_)) => {
                bail!("{}: entry {name:016x} cannot be added as a whole file: every {} entry in it is a resource with a physical block, so give it as a loose resource (RSC8, as `cat --loose` writes it) or a sized resource file (VRES), which say where its virtual block ends", a.label, ext())
            }
            // never a deflate stream: the archive's own chunk table format instead
            Some(Form::Deflate) | None => chunked,
            Some(f) => *f,
        };
        // only a resource's location keeps where its virtual block ends
        ensure!(bounds || c.virt.is_none() || matches!(form, Form::Resource(_)), "{}: entry {name:016x} is given as a resource (RSC8 or VRES), but {}: add it to an archive that has {} resources, or give the plain file without the header", a.label, if like.is_some() { "the entry it is like is an ordinary file" } else { "the archive stores no entry of its type as one" }, ext());
        let mut raw: RawValues = vec![(COL_NAME, c.name.to_le_bytes().to_vec())];
        if let (true, Some(h32)) = (has(COL_HASH32), c.hash32) {
            raw.push((COL_HASH32, h32.to_le_bytes().to_vec()));
        }
        // a location record of the archive's own kind; its fields are filled in at layout
        let loc = if bounds {
            (COL_LOC_RSC, BOUNDS_LOC.to_vec())
        } else if matches!(form, Form::Resource(_)) {
            (COL_LOC_RSC, rsc_of[&c.ty].clone())
        } else if has(COL_LOC) { (COL_LOC, vec![0; 24]) } else if has(COL_LOC_ALT) { (COL_LOC_ALT, vec![0; 16]) } else { bail!("{}: entry {name:016x} cannot be added: the archive has only resource locations", a.label) };
        raw.push(loc);
        let own_row = edits.maps.iter().any(|m| m.0 == (c.name, c.ty));
        for v in like.into_iter().flat_map(|l| l.0) {
            if own_row && matches!(v.0, COL_BLOCKS | COL_EA2E | COL_PARENT) {
                continue; // `map_rows` gives it its own
            }
            // the 32-bit name hash is the entry's own: one named by its hash alone has none to give; so is a room's list of
            // its collision (`name_lists`)
            if !raw.iter().any(|r| r.0 == v.0) && !matches!(v.0, COL_HASH32 | COL_NAMES | COL_LOC | COL_LOC_ALT | COL_LOC_RSC) {
                raw.push(v);
            }
        }
        let form = collision_row(&mut raw, &c, form, chunk4, &has).with_context(|| format!("{}: entry {name:016x}", a.label))?;
        let item = new_item(raw, c, form, &has, 0x1000).and_then(|it| behind_zeros(it, form, a, old));
        items.push(item.with_context(|| format!("{}: entry {name:016x}", a.label))?);
    }
    in_table_order(exe, &mut items);
    let hashes = set_textures(a, &toc, &mut items, &edits.textures).with_context(|| format!("{}: a model's texture list", a.label))?;
    if hashes.is_some() {
        runs.retain(|r| r.0 != COL_TEXTURES); // written anew
    }
    if !edits.delete.is_empty() {
        let kinds = block_kinds(&a.header, &toc)?;
        drop_arrays(&mut toc, &kinds, &mut items, &mut runs, starts).with_context(|| a.label.clone())?;
    }
    // after `drop_arrays`: a new list is not in the old table yet
    name_lists(&mut items, &changed, &has).with_context(|| a.label.clone())?;
    if !edits.maps.is_empty() {
        map_rows(&block_kinds(&a.header, &toc)?, &mut items, &edits.maps, &has).with_context(|| a.label.clone())?;
    }
    let (toc_bytes, offsets) = lay_out(&toc, &a.header, &items, &runs, hashes.as_deref())?;
    Ok((toc_bytes, items, offsets))
}

/// How many bytes the array of an array column's value `v` has: `count >> 29` bytes an element, or where that is 0 the
/// size measured in the game's archives.
fn array_len(col: u64, v: &[u8]) -> usize {
    if col == crate::rpf::COL_EA2E {
        return rd32(v, 8) as usize * 4;
    }
    let n = rd32(v, 4);
    let size = match (n >> 29, col) { (0, 0x14BB_5EE5_D9F2_9CA6) => 8, (0, _) => 4, (s, _) => s };
    (n & 0x1FFF_FFFF) as usize * size as usize
}

/// Takes the arrays of entries taken out from the runs `lay_out` copies: the ones still used move up in `toc`, to a place
/// of the same alignment. Left in, they would be data no value points at, and the archive written could not be rebuilt
/// (`array_runs`). `starts` is every array of the archive (column, place, length); arrays that share bytes move as one.
/// The arrays of `COL_BLOCKS` have blocks in the run too, so each one still used is taken out of it and written as a new one,
/// each block with its list. `kinds` are the kinds of block of the archive (`block_kinds`).
fn drop_arrays(toc: &mut [u8], kinds: &[u64], items: &mut [Item], runs: &mut Vec<(u64, usize, usize)>, mut starts: Vec<(u64, usize, usize)>) -> Result<()> {
    if runs.iter().any(|r| r.0 == COL_BLOCKS) {
        // what the new ones may come to: a broken table can name the same bytes any number of times, and a good one
        // holds equal ones once
        let mut left = runs.iter().filter(|r| r.0 == COL_BLOCKS).map(|r| r.2 - r.1).sum::<usize>().saturating_mul(16).max(64 << 20);
        for it in items.iter_mut() {
            let Some(i) = it.raw.iter().position(|r| r.0 == COL_BLOCKS) else { continue };
            // the places of the array and of the value (`Archive::raw_toc`): the blocks are at offsets from the value
            let v = &it.raw[i].1;
            let (at, n, value) = (rd32(v, 0) as usize, rd32(v, 4) as usize, rd32(v, 8) as usize);
            let elements = toc.get(at..at + 12 * n).context("an array of blocks runs past the table")?;
            let mut blocks: Vec<(u32, &[u8])> = Vec::with_capacity(n);
            for e in elements.chunks_exact(12) {
                let (b, len) = (value + rd32(e, 4) as usize, rd32(e, 8) as usize);
                let kind = *kinds.get(rd32(e, 0) as usize).context("a block of a kind the table doesn't name")?;
                let b = block_with_list(toc, kind, b, len)?;
                left = left.checked_sub(12 + b.len()).context("the blocks of its entries are far more than its table holds")?;
                blocks.push((rd32(e, 0), b));
            }
            let v = blocks_value(&blocks);
            if n == 0 {
                it.raw.remove(i);
            } else {
                it.raw[i].1 = v;
            }
        }
        runs.retain(|r| r.0 != COL_BLOCKS);
    }
    starts.sort_unstable();
    runs.retain_mut(|(col, start, end)| {
        let k = array_field(*col).unwrap_or(0);
        let used: HashSet<usize> = items.iter().flat_map(|it| &it.raw).filter(|r| r.0 == *col).map(|r| rd32(&r.1, k) as usize).collect();
        // the arrays in groups that share bytes: where each group ends, and its arrays' places
        let mut groups: Vec<(usize, Vec<usize>)> = Vec::new();
        for &(_, s, len) in starts.iter().filter(|s| s.0 == *col) {
            match groups.last_mut() {
                Some((e, g)) if s < *e || g.last() == Some(&s) => {
                    *e = (*e).max(s + len);
                    g.push(s);
                }
                _ => groups.push((s + len, vec![s])),
            }
        }
        let old = toc[*start..*end].to_vec();
        let mut at = *start;
        let mut moved = HashMap::new();
        for (i, (_, g)) in groups.iter().enumerate() {
            // from the first one still used, as nothing may lie before a run's first array, up to the next group
            let Some(j) = g.iter().position(|s| used.contains(s)) else { continue };
            let s = g[j];
            let e = groups.get(i + 1).map_or(*end, |n| n.1[0]);
            let to = at + (s - at) % 16;
            toc[at..to].fill(0);
            toc[to..to + e - s].copy_from_slice(&old[s - *start..e - *start]);
            moved.extend(g[j..].iter().map(|x| (*x, to + x - s)));
            at = to + e - s;
        }
        for (_, v) in items.iter_mut().flat_map(|it| &mut it.raw).filter(|r| r.0 == *col) {
            let to = moved[&(rd32(v, k) as usize)] as u32;
            v[k..k + 4].copy_from_slice(&to.to_le_bytes());
        }
        *end = at;
        at > *start
    });
    Ok(())
}

/// Gives `items` the texture lists of `lists`. The lists are indices into chunk 4's sorted hashes, so new hashes move
/// the others' places: then every item's list is written anew, its elements after its value (as a chunk value has its
/// table), and the new chunk 4 comes back. None, and nothing changed, without lists.
fn set_textures(a: &Archive, toc: &[u8], items: &mut [Item], lists: &[((u64, Option<u8>), Vec<u64>)]) -> Result<Option<Vec<u64>>> {
    if lists.is_empty() {
        return Ok(None);
    }
    ensure!(a.columns.iter().any(|c| c.0 == COL_TEXTURES), "the archive has no column for them ({COL_TEXTURES:016x})");
    let old = crate::rpf::texture_hashes(&a.header, toc)?.context("the archive has no texture hashes (chunk 4)")?;
    let mut all: Vec<u64> = old.iter().chain(lists.iter().flat_map(|l| &l.1)).copied().collect();
    all.sort_unstable();
    all.dedup();
    // one byte an element up to 256 hashes, else two, as on every list of 1.0.2.1 (76,674 and 164,535)
    let w = if all.len() <= 256 { 1 } else { 2 };
    ensure!(all.len() <= 0x10000, "more than 65,536 textures");
    let mut left: Vec<_> = lists.iter().collect();
    for it in items {
        let name = it.raw.iter().find(|r| r.0 == COL_NAME).map_or(0, |r| rd64(&r.1, 0));
        let had = it.raw.iter().position(|r| r.0 == COL_TEXTURES).map(|i| it.raw.remove(i).1);
        let mut list = match left.iter().position(|l| l.0 == (name, it.ty)) {
            Some(i) => left.swap_remove(i).1.clone(),
            None => match had {
                Some(v) => crate::rpf::texture_indices(toc, &v)?.into_iter().map(|i| old.get(i).copied().context("an index past chunk 4")).collect::<Result<_>>()?,
                None => continue,
            },
        };
        list.sort_unstable();
        list.dedup();
        if list.is_empty() {
            continue; // no entry of 1.0.2.1 has an empty list
        }
        let mut v = vec![0u8; 4];
        v.extend((list.len() as u32 | (w as u32) << 29).to_le_bytes());
        for h in &list {
            v.extend(&(all.binary_search(h).unwrap() as u16).to_le_bytes()[..w]);
        }
        it.raw.push((COL_TEXTURES, v));
    }
    if let Some(l) = left.first() {
        bail!("entry {:016x} is not written, so it can't take one", l.0 .0);
    }
    Ok(Some(all))
}

/// The extensions, without the platform's letter, of the types whose entries never have a joaat: none of the
/// game's 4,373 archives gives one to an entry of these types, and every other entry has one.
const NO_JOAAT: [&str; 14] = ["ascd", "bdd", "bdr", "bft", "bn", "dd", "dr", "ft", "map", "nv", "sm", "sp", "td", "vert"];

/// Whether an entry of type `ty` is found by its 64-bit name alone and has no joaat (`NO_JOAAT`, and nested archives).
pub fn no_joaat(exe: &Exe, ty: Option<u8>) -> bool {
    ty == Some(0) || ty.and_then(|t| exe.ext(t)).is_some_and(|x| x.is_char_boundary(1) && NO_JOAAT.contains(&&x[1..]))
}

/// Puts `items` in the order the game searches: by joaat, those without one first and by their 64-bit name. It looks an
/// entry up with a binary search (0x14056EC70, 0x14056F130), so one out of its place isn't found.
fn in_table_order(exe: &Exe, items: &mut [Item]) {
    for i in items.iter_mut().filter(|i| no_joaat(exe, i.ty)) {
        i.raw.retain(|v| v.0 != COL_HASH32);
    }
    items.sort_by_key(|i| {
        let of = |c: u64| i.raw.iter().find(|v| v.0 == c).map(|v| &v.1[..]);
        match of(COL_HASH32).map_or(0, |b| rd32(b, 0)) {
            0 => (0, of(COL_NAME).map_or(0, |b| rd64(b, 0))),
            h => (h, 0),
        }
    });
}

/// Header and TOC for `items`, and where each goes: right after the TOC, each at its alignment.
fn lay_out(toc: &[u8], h: &Header, items: &[Item], runs: &[(u64, usize, usize)], hashes: Option<&[u64]>) -> Result<(Vec<u8>, Vec<u64>)> {
    let (ncol, ntr) = (h.columns() as usize, h.trailer_columns() as usize);
    let desc0 = align(0x40 + align(h.chunk_dir_len() as usize * 8, 16) + h.chunk_data_len() as usize, 16);
    // column descriptors as they are: hash, rows, offset, stride, flag u16, u32
    let cols: Vec<(u64, u16, u16, u32)> = (0..ncol).map(|j| { let o = desc0 + j * 24; (rd64(toc, o), rd16(toc, o + 16), rd16(toc, o + 18), rd32(toc, o + 20)) }).collect();
    // the TOC's size does not depend on the offsets: lay it out once with zeros, then for real
    let probe = serialize(toc, h, &cols, ncol - ntr, items, &vec![0; items.len()], runs, hashes)?;
    let mut at = align(probe.len(), 16) as u64;
    let mut offsets = vec![0u64; items.len()];
    let mut order: Vec<usize> = (0..items.len()).collect();
    order.sort_by_key(|&i| match &items[i].src { Ok((o, _)) => (0, *o), Err(_) => (1, i as u64) });
    for i in order {
        let n = stored_len(&items[i]);
        at = at.div_ceil(items[i].align) * items[i].align;
        // In the game's archives an entry is 4 KiB aligned (1,183,634 of 1,255,039) or lies wholly
        // inside one 4 KiB page (the other 71,405).
        if at % 0x1000 + n > 0x1000 {
            at = at.div_ceil(0x1000) * 0x1000;
        }
        offsets[i] = at;
        at += n;
    }
    Ok((serialize(toc, h, &cols, ncol - ntr, items, &offsets, runs, hashes)?, offsets))
}

/// Writes `a` with `changes` applied to `out`.
pub fn rebuild(exe: &Exe, a: &Archive, changes: Vec<Change>, out: &mut dyn Write) -> Result<()> {
    rebuild_edits(exe, a, changes, &Edits::default(), out)
}

/// `rebuild` with entries taken out or renamed.
pub fn rebuild_edits(exe: &Exe, a: &Archive, changes: Vec<Change>, edits: &Edits, out: &mut dyn Write) -> Result<()> {
    let (toc_bytes, items, offsets) = plan_edits(exe, a, changes, edits)?;
    out.write_all(&toc_bytes)?;
    let mut pos = toc_bytes.len() as u64;
    let mut order: Vec<usize> = (0..items.len()).collect();
    order.sort_by_key(|&i| offsets[i]);
    for i in order {
        ensure!(offsets[i] >= pos, "layout error: entry at 0x{:X} before 0x{pos:X}", offsets[i]);
        out.write_all(&vec![0u8; (offsets[i] - pos) as usize])?;
        match &items[i].src {
            Ok((off, len)) => copy(a, *off, off + len, out)?,
            Err(bytes) => out.write_all(bytes)?,
        }
        pos = offsets[i] + stored_len(&items[i]);
    }
    Ok(())
}

/// The bytes `from` to `to` of `a`, from the file its table was read from.
fn copy(a: &Archive, from: u64, to: u64, out: &mut dyn Write) -> Result<()> {
    let mut at = from;
    while at < to {
        let n = (to - at).min(1 << 22) as usize;
        out.write_all(&a.src.read_at(a.base + at, n)?)?;
        at += n as u64;
    }
    Ok(())
}

fn stored_len(it: &Item) -> u64 {
    match &it.src { Ok((_, n)) => *n, Err(b) => b.len() as u64 }
}

/// The resource type of collision (`.zbn`).
const TYPE_BOUNDS: u8 = 6;
/// The resource type of a data file (`.zmt`): among others the mesh that says which room of an interior a point is in.
const TYPE_DATA: u8 = 11;
/// Its resource location without sizes and offset: the flag bits, no physical block and the type, as on all of the
/// game's.
const BOUNDS_LOC: [u8; 20] = [2, 0, 0, 0, 0xF, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, TYPE_BOUNDS, 0, 0, 0];

/// The box the table of contents gives a collision resource (`COL_BOX`), from its contents `b`: the root shape's
/// minimum (+0x30) and maximum (+0x20) rounded to 6 decimals, then `kind`, how far away it is streamed in. Without
/// one (a new entry) the children's type flags tell it, as in all 92,199 of the game's: 1 when each is 2 (`hi@`
/// files), 2 when each is 0x800000000000 (low poly area code files), else 0.
pub fn zbn_box(b: &[u8], kind: Option<u8>) -> Result<[u8; 28]> {
    ensure!(!b.starts_with(b"RSC8"), "it still has its 16-byte RSC8 header: take that off first");
    ensure!(b.len() >= 0xA0, "not a collision resource: {} bytes", b.len());
    ensure!(b[0x10] == 6, "not a collision resource: its root shape is of kind {}, not 6 as in all of the game's", b[0x10]);
    let mut out = [0u8; 28];
    // the game's went through text ("%.6f"): so do these, and all 92,199 come out as they are
    for (o, at) in [0x30, 0x34, 0x38, 0x20, 0x24, 0x28].into_iter().enumerate() {
        let v: f32 = format!("{:.6}", f32::from_bits(rd32(b, at))).parse()?;
        out[4 * o..4 * o + 4].copy_from_slice(&v.to_le_bytes());
    }
    let f = |o: usize| f32::from_bits(rd32(&out, o));
    ensure!((0..3).all(|i| f(4 * i).is_finite() && f(12 + 4 * i).is_finite() && f(4 * i) <= f(12 + 4 * i)), "a collision resource whose root shape has no usable box (+0x20, +0x30)");
    let every = |ty: u64| {
        let (p, n) = (rd64(b, 0x88), rd16(b, 0x98) as usize);
        let at = (p & 0x0FFF_FFFF) as usize;
        p >> 28 == 5 && n > 0 && at + 16 * n <= b.len() && (0..n).all(|i| rd64(b, at + 16 * i) == ty)
    };
    out[24] = kind.unwrap_or_else(|| if every(2) { 1 } else if every(0x8000_0000_0000) { 2 } else { 0 });
    Ok(out)
}

/// Puts in the row `raw` of a new or replaced collision resource what the game loads it by, and returns the form to
/// store it in: the box of its new contents (a replaced one keeps its kind), and a resource location also where the
/// archive has no `.zbn` yet or has this one as a file. An archive without the columns for them is refused. Any other
/// type keeps its row and `form`.
fn collision_row(raw: &mut RawValues, c: &Change, form: Form, chunk4: bool, has: &dyn Fn(u64) -> bool) -> Result<Form> {
    if c.ty != Some(TYPE_BOUNDS) {
        return Ok(form);
    }
    for (col, what) in [(COL_BOX, "box"), (COL_LOC_RSC, "resource location"), (COL_CHUNKS, "chunk")] {
        ensure!(has(col), "the archive's table has no {what} column (0x{col:016X}), which the game loads collision by: put the .zbn in an archive that has .zbn files");
    }
    let old = raw.iter().find(|v| v.0 == COL_BOX).and_then(|v| v.1.get(24).copied());
    let new = zbn_box(&c.bytes, old)?;
    raw.retain(|v| v.0 != COL_BOX);
    raw.push((COL_BOX, new.to_vec()));
    if matches!(form, Form::Resource(_)) {
        return Ok(form);
    }
    raw.retain(|v| !matches!(v.0, COL_LOC | COL_LOC_ALT | COL_LOC_RSC));
    raw.push((COL_LOC_RSC, BOUNDS_LOC.to_vec()));
    Ok(Form::Resource(if chunk4 { 4 } else { 2 }))
}

/// Gives the mesh of a room (`.zmt`) the list of the collision files that belong to it, where it has none and either of
/// the two is new or replaced: the `.zbn` of the same name. The game takes an interior's collision from that list, and
/// all 1,358 of its own hold the mesh's own name (1,198 also `hi@` and that name, which can't be told from the hash of a
/// name, so it isn't added). A list that is there stays as it is.
fn name_lists(items: &mut [Item], changed: &std::collections::HashSet<(u64, Option<u8>)>, has: &dyn Fn(u64) -> bool) -> Result<()> {
    let name = |i: &Item| i.raw.iter().find(|v| v.0 == COL_NAME).map(|v| rd64(&v.1, 0));
    let bounds: std::collections::HashSet<u64> = items.iter().filter(|i| i.ty == Some(TYPE_BOUNDS)).filter_map(name).collect();
    for i in items.iter_mut().filter(|i| i.ty == Some(TYPE_DATA) && !i.raw.iter().any(|v| v.0 == COL_NAMES)) {
        let Some(n) = name(i).filter(|n| bounds.contains(n)) else { continue };
        if !changed.contains(&(n, i.ty)) && !changed.contains(&(n, Some(TYPE_BOUNDS))) {
            continue;
        }
        ensure!(has(COL_NAMES), "entry {n:016x}: the archive's table has no column for the collision of a room (0x{COL_NAMES:016X}): put the .zmt and its .zbn in an archive that has rooms");
        // where the list goes (`section`) and how many names, then the names
        i.raw.push((COL_NAMES, [&[0, 0, 0, 0, 1, 0, 0, 0][..], &n.to_le_bytes()].concat()));
    }
    Ok(())
}

/// A `COL_BLOCKS` value that comes with its array: the offset (`section` sets it) and count, then the elements, whose
/// offsets are from the array's start here, and the blocks. A list after a block is not in its element's length.
fn blocks_value(blocks: &[(u32, &[u8])]) -> Vec<u8> {
    let mut v = [[0; 4], (blocks.len() as u32).to_le_bytes()].concat();
    let mut at = align(12 * blocks.len(), 8);
    for (key, b) in blocks {
        v.extend([*key, at as u32, b.len().min(BLOCK_LEN) as u32].map(u32::to_le_bytes).concat());
        at = align(at + b.len(), 8);
    }
    for (_, b) in blocks {
        v.resize(align(v.len(), 8), 0);
        v.extend_from_slice(b);
    }
    v
}

/// Gives the added maps of `maps` what the table says of them, in the columns the archive has. `kinds` are the kinds of
/// block its chunk 11 names. Without a map's boxes in the table the game takes them from the file; without the block of
/// a placed interior it gives the interior no collision, so such a map is refused.
fn map_rows(kinds: &[u64], items: &mut [Item], maps: &[((u64, Option<u8>), MapRow)], has: &dyn Fn(u64) -> bool) -> Result<()> {
    for ((name, ty), m) in maps {
        let is = |i: &Item| i.ty == *ty && i.raw.iter().any(|v| v.0 == COL_NAME && rd64(&v.1, 0) == *name);
        let raw = &mut items.iter_mut().find(|i| is(i)).with_context(|| format!("entry {name:016x} is not written, so the table can't describe it"))?.raw;
        let mut blocks: Vec<(u32, &[u8])> = Vec::new();
        for (kind, b) in [(BLOCK_MAP, Some(&m.map)), (BLOCK_INTERIOR, m.interior.as_ref())] {
            let key = kinds.iter().position(|k| *k == kind).filter(|_| has(COL_BLOCKS));
            match (b, key) {
                (Some(b), Some(k)) => blocks.push((k as u32, b)),
                (Some(_), None) if kind == BLOCK_INTERIOR => bail!("entry {name:016x} places an interior, and the archive's table has no place for one, which the game takes its collision by: put the .zmap in an archive that has maps with interiors"),
                _ => {}
            }
        }
        blocks.sort_by_key(|b| b.0); // the game looks a key up with a binary search
        let mut put = |col: u64, v: Vec<u8>| {
            raw.retain(|r| r.0 != col);
            raw.push((col, v));
        };
        if !blocks.is_empty() {
            put(COL_BLOCKS, blocks_value(&blocks));
        }
        if has(COL_EA2E) && !m.types.is_empty() {
            let head = [m.interior.is_some() as u32, 0, m.types.len() as u32];
            put(COL_EA2E, head.iter().chain(&m.types).flat_map(|v| v.to_le_bytes()).collect());
        }
        if has(COL_PARENT) {
            put(COL_PARENT, m.parent.to_le_bytes().to_vec());
        }
    }
    Ok(())
}

/// Whether the value `r` of the array column `col` comes with its array, after its own `stride` bytes (`name_lists`,
/// `map_rows`, `drop_arrays`). One from the old table doesn't, and a `COL_BLOCKS` one has the place it was at there
/// (`Archive::raw_toc`), 4 bytes.
fn own_array(col: u64, stride: usize, r: &[u8]) -> bool {
    match col {
        COL_NAMES | COL_EA2E => r.len() > stride,
        COL_BLOCKS => r.len() > stride + 4,
        _ => false,
    }
}

/// An entry with new contents, stored in `form` (the form of the entry they replace): its values with
/// the cipher and the trailer digest dropped and the chunk table replaced. `Change::raw` asks for no
/// compression: every chunk stored as it is.
fn new_item(mut raw: RawValues, c: Change, form: Form, has: &dyn Fn(u64) -> bool, alignment: u64) -> Result<Item> {
    let size = c.bytes.len() as u64;
    // the cipher (new contents are not encrypted), the chunk table (written below) and the digest (of
    // the old contents) go; every other column stays, e.g. 0x90456C0FBC4D5746, which the game reads at
    // 0x141DEF294 and files the entry under
    raw.retain(|(col, _)| !matches!(*col, COL_CIPHER | COL_CHUNKS | COL_DIGEST));
    let mut table = None;
    let stored = match form {
        Form::Resource(fmt) => {
            let r = raw.iter_mut().find(|r| r.0 == COL_LOC_RSC).context("a resource without a resource location")?;
            let virt = resource_words(&mut r.1, size, c.virt)?;
            if fmt == 0 {
                raw_stored(&c.bytes, virt)?
            } else {
                ensure!(has(COL_CHUNKS), "a resource in an archive without a chunk column");
                let (data, t) = resource_chunks(&c.bytes, virt as usize, fmt, !c.raw)?;
                table = Some((t, fmt));
                data
            }
        }
        Form::Chunks(fmt) if has(COL_CHUNKS) => {
            let (data, t) = file_chunks(&c.bytes, fmt, !c.raw)?;
            table = Some((t, fmt));
            data
        }
        Form::Deflate => {
            ensure!(!c.raw, "an entry stored as a deflate stream cannot be stored uncompressed");
            let mut z = flate2::write::DeflateEncoder::new(Vec::new(), flate2::Compression::best());
            z.write_all(&c.bytes)?;
            let mut z = z.finish()?;
            unpacks_to(flate2::read::DeflateDecoder::new(&z[..]), &c.bytes)?;
            // the game goes by the location's deflate flag, kept from the entry replaced; vicerpf's
            // reader by the size exceeding the stored bytes (rpf.rs)
            ensure!(align(z.len(), 16) < c.bytes.len(), "contents that deflate does not shrink cannot replace a deflate-stored entry");
            z.resize(align(z.len(), 16), 0);
            z
        }
        Form::Plain | Form::Chunks(_) => {
            let mut b = c.bytes;
            b.resize(align(b.len(), 16), 0);
            b
        }
    };
    if let Some((t, fmt)) = table {
        let mut v = vec![0u8; 8];
        v[4..6].copy_from_slice(&(t.len() as u16).to_le_bytes());
        v[6] = 8; // as in every 1.0.2.1 archive
        v[7] = fmt;
        for d in t {
            v.extend_from_slice(&d.to_le_bytes());
        }
        raw.push((COL_CHUNKS, v));
    }
    Ok(Item { raw, src: Err(stored), size, ty: c.ty, align: alignment })
}

/// `it`, stored in `form`, behind as many zero bytes as the entry `old` starts with (the one it replaces, or one the archive
/// has): the PS5's entries without a chunk table start with 16, the Xbox build's with none. A resource has its own.
fn behind_zeros(mut it: Item, form: Form, a: &Archive, old: Option<(&crate::rpf::Entry, Form)>) -> Result<Item> {
    let lead = match old {
        // one stored as it is shows them in its sizes
        Some((e, Form::Plain)) if e.stored < e.size + LEAD as u64 => 0,
        Some((e, Form::Plain | Form::Deflate)) if matches!(form, Form::Plain | Form::Deflate) => crate::rpf::lead(e, &a.read_raw(e)?)?,
        _ => 0,
    };
    if let (Err(stored), true) = (&mut it.src, lead > 0) {
        stored.splice(0..0, vec![0; lead]);
        ensure!(form != Form::Deflate || (stored.len() as u64) < it.size, "contents that deflate does not shrink cannot replace a deflate-stored entry");
    }
    Ok(it)
}

/// The rows of columns `js`, whose values start at `base` in the TOC, then their out-of-line data in
/// column order (as the game's archives have it): each chunk value's table, and each array column's
/// run of arrays copied from the old TOC `toc` (`runs`) to an address of the same alignment mod 16, the
/// rows' offsets rewritten. Element sizes are not needed. A new array comes with its value, after the value's own
/// bytes (`own_array`), and goes behind the run.
fn section(toc: &[u8], cols: &[(u64, u16, u16, u32)], rows: &[Vec<Vec<u8>>], js: std::ops::Range<usize>, base: usize, runs: &[(u64, usize, usize)], offs: &mut [u32]) -> Result<Vec<u8>> {
    let mut vals = Vec::new();
    let mut at = vec![Vec::new(); cols.len()]; // where each row went
    for j in js.clone() {
        vals.resize(align(vals.len(), 8), 0);
        offs[j] = vals.len() as u32;
        for r in &rows[j] {
            at[j].push(vals.len());
            vals.extend_from_slice(&r[..cols[j].1 as usize]);
        }
    }
    for j in js {
        if cols[j].0 == COL_CHUNKS {
            for (r, &a) in rows[j].iter().zip(&at[j]) {
                vals.resize(align(vals.len(), 8), 0);
                let rel = (vals.len() - a) as u32;
                vals[a..a + 4].copy_from_slice(&rel.to_le_bytes());
                vals.extend_from_slice(&r[cols[j].1 as usize..]);
            }
        } else if cols[j].0 == COL_TEXTURES && !runs.iter().any(|r| r.0 == COL_TEXTURES) {
            vals.resize(align(vals.len(), 8), 0);
            for (r, &a) in rows[j].iter().zip(&at[j]) {
                let rel = (vals.len() - a) as u32;
                vals[a..a + 4].copy_from_slice(&rel.to_le_bytes());
                vals.extend_from_slice(&r[cols[j].1 as usize..]);
            }
        } else if let Some(k) = array_field(cols[j].0) {
            let stride = cols[j].1 as usize;
            let own = |r: &[u8]| own_array(cols[j].0, stride, r);
            let run = runs.iter().find(|r| r.0 == cols[j].0);
            if run.is_none() && !rows[j].iter().any(|r| own(r)) {
                continue;
            }
            let (start, end) = run.map_or((0, 0), |r| (r.1, r.2));
            vals.resize(vals.len() + (start + 16 - (base + vals.len()) % 16) % 16, 0);
            let new = vals.len();
            vals.extend_from_slice(&toc[start..end]);
            // a row holds where its array starts in the old TOC (Archive::raw_toc)
            for (r, &a) in rows[j].iter().zip(&at[j]) {
                if own(r) {
                    vals.resize(align(base + vals.len(), 8) - base, 0);
                    let rel = (vals.len() - a) as u32;
                    vals[a + k..a + k + 4].copy_from_slice(&rel.to_le_bytes());
                    let new = vals.len();
                    vals.extend_from_slice(&r[stride..]);
                    if cols[j].0 == COL_BLOCKS {
                        // from the array's start to from the value
                        for e in (new..new + 12 * rd32(r, 4) as usize).step_by(12) {
                            let b = rd32(&vals, e + 4) + rel;
                            vals[e + 4..e + 8].copy_from_slice(&b.to_le_bytes());
                        }
                    }
                    continue;
                }
                let t = (rd32(r, k) as usize).checked_sub(start).filter(|&t| t <= end - start).context("an array outside its run")?;
                let rel = (new + t - a) as u32;
                vals[a + k..a + k + 4].copy_from_slice(&rel.to_le_bytes());
                if cols[j].0 == COL_BLOCKS {
                    // the elements' offsets are from the value's address too: they move as its own did
                    let shift = rel.wrapping_sub(rd32(r, 0).wrapping_sub(rd32(r, 8)));
                    for e in (new + t..new + t + 12 * rd32(r, 4) as usize).step_by(12) {
                        let b = rd32(&vals, e + 4).wrapping_add(shift);
                        vals[e + 4..e + 8].copy_from_slice(&b.to_le_bytes());
                    }
                }
            }
        }
    }
    Ok(vals)
}

/// Header and TOC for `items` at `offsets`, laid out as 0x14087AFF0 reads it.
fn serialize(toc: &[u8], h: &Header, cols: &[(u64, u16, u16, u32)], nmain: usize, items: &[Item], offsets: &[u64], runs: &[(u64, usize, usize)], hashes: Option<&[u64]>) -> Result<Vec<u8>> {
    let ncol = cols.len();
    let count = items.len();
    // chunks of section B, all but 1 (the key of an encrypted TOC)
    let n0 = h.chunk_dir_len() as usize;
    let b0 = 0x40 + align(n0 * 8, 16);
    let dir: Vec<(u16, usize)> = (0..n0).map(|i| (rd16(toc, 0x40 + i * 8), rd32(toc, 0x40 + i * 8 + 4) as usize)).collect();
    let mut kept: Vec<(u16, Vec<u8>)> = Vec::new();
    for &(id, off) in &dir {
        let end = dir.iter().map(|d| d.1).filter(|&o| o > off).min().unwrap_or(h.chunk_data_len() as usize);
        if id != 1 {
            kept.push((id, toc[b0 + off..b0 + end].to_vec()));
        }
    }
    // chunk 4, { u32 count, u32 2, u64[count] }: the texture hashes, with new ones in their place
    if let (Some(h), Some(c4)) = (hashes, kept.iter_mut().find(|c| c.0 == 4)) {
        c4.1.truncate(8);
        c4.1[..4].copy_from_slice(&(h.len() as u32).to_le_bytes());
        c4.1.extend(h.iter().flat_map(|h| h.to_le_bytes()));
    }
    // chunk 9 lists the types of the archive's entries (0xFF: none): { u8 count, u8 types[count] }
    if let Some(c9) = kept.iter_mut().find(|c| c.0 == 9) {
        let mut types: Vec<u8> = items.iter().map(|it| it.ty.unwrap_or(0xFF)).collect();
        types.sort_unstable();
        types.dedup();
        let mut v = vec![types.len() as u8];
        v.extend(&types);
        v.resize(c9.1.len().max(align(v.len(), 8)), 0);
        c9.1 = v;
    }
    let mut b = Vec::new();
    let mut a_dir = Vec::new();
    for (id, data) in &kept {
        a_dir.extend_from_slice(&id.to_le_bytes());
        a_dir.extend_from_slice(&[0, 0]);
        a_dir.extend_from_slice(&(b.len() as u32).to_le_bytes());
        b.extend_from_slice(data);
        b.resize(align(b.len(), 8), 0);
    }
    b.resize(align(b.len(), 16), 0);

    // column values per item, with locations filled in
    let mut values: Vec<Vec<Option<Vec<u8>>>> = vec![vec![None; count]; ncol];
    for (i, it) in items.iter().enumerate() {
        for (col, v) in &it.raw {
            let Some(j) = cols.iter().position(|c| c.0 == *col) else { continue };
            let mut v = v.clone();
            let (off, stored, size, ty) = (offsets[i], stored_len(it), it.size, it.ty.unwrap_or(0xFF));
            // a location holds both in 16-byte units: 40 bits of them, 32 in the two other columns
            let bits = match *col { COL_LOC => 40, COL_LOC_ALT | COL_LOC_RSC => 32, _ => 60 };
            ensure!(off >> 4 < 1 << bits && stored >> 4 < 1 << bits, "an entry of 0x{stored:X} bytes at 0x{off:X} does not fit the archive: its locations reach 0x{:X}", 1u64 << (bits + 4).min(63));
            match *col {
                COL_LOC => {
                    let w0 = (rd64(&v, 0) & !0xFF_FFFF_FFFF & !(0xFF << 40)) | (off >> 4) | (ty as u64) << 40;
                    let w1 = (rd64(&v, 8) & !0xFF_FFFF_FFFF) | (stored >> 4);
                    let w2 = (rd64(&v, 16) & !0xFFF_FFFF_FFFF) | size;
                    v[..8].copy_from_slice(&w0.to_le_bytes());
                    v[8..16].copy_from_slice(&w1.to_le_bytes());
                    v[16..24].copy_from_slice(&w2.to_le_bytes());
                }
                COL_LOC_ALT => {
                    v[..4].copy_from_slice(&((stored >> 4) as u32).to_le_bytes());
                    v[4..8].copy_from_slice(&((off >> 4) as u32).to_le_bytes());
                    let w = (rd64(&v, 8) & !0xFFFF_FFFF_FFFF & !(0xFF << 48)) | size | (ty as u64) << 48;
                    v[8..16].copy_from_slice(&w.to_le_bytes());
                }
                COL_LOC_RSC => {
                    v[8..12].copy_from_slice(&((stored >> 4) as u32).to_le_bytes());
                    v[12..16].copy_from_slice(&((off >> 4) as u32).to_le_bytes());
                }
                _ => {}
            }
            values[j][i] = Some(v);
        }
    }
    // dictionaries: equal values share a row; chunk values (each points at its own table) and locations
    // (so the layout does not depend on the offsets) never do
    let mut rows: Vec<Vec<Vec<u8>>> = vec![Vec::new(); ncol];
    let mut index: Vec<Vec<Option<usize>>> = vec![vec![None; count]; ncol];
    for j in 0..ncol {
        let stride = cols[j].1 as usize;
        let mut seen: HashMap<Vec<u8>, usize> = HashMap::new();
        for i in 0..count {
            if let Some(v) = &values[j][i] {
                // a value with a new array has the elements after it, and its offset is not set yet
                let key = if cols[j].0 == COL_TEXTURES || own_array(cols[j].0, stride, v) { v.clone() } else { v[..stride].to_vec() };
                let unique = matches!(cols[j].0, COL_CHUNKS | COL_LOC | COL_LOC_ALT | COL_LOC_RSC);
                let r = if unique { None } else { seen.get(&key).copied() };
                let r = r.unwrap_or_else(|| { rows[j].push(v.clone()); seen.insert(key, rows[j].len() - 1); rows[j].len() - 1 });
                index[j][i] = Some(r);
            }
        }
    }
    let max_rows = rows.iter().map(Vec::len).max().unwrap_or(0);
    let w: usize = if max_rows < 0xFF { 1 } else if max_rows < 0xFFFF { 2 } else { 4 };
    let null = if w == 4 { u32::MAX as usize } else { (1 << (8 * w)) - 1 };

    let desc = align(0x40 + a_dir.len().div_ceil(16) * 16 + b.len(), 16);
    let idx = align(desc + ncol * 24, w);
    let data = align(idx + nmain * count * w, 8);
    let mut offs = vec![0u32; ncol];
    let vals = section(toc, cols, &rows, 0..nmain, data, runs, &mut offs)?;
    let end = align(data + vals.len(), 16);
    let tidx = align(end, w);
    let tdata = align(tidx + (ncol - nmain) * count * w, 8);
    let tvals = section(toc, cols, &rows, nmain..ncol, tdata, runs, &mut offs)?;
    let size = align(tdata + tvals.len(), 16);

    let mut t = vec![0u8; size];
    t[..0x40].copy_from_slice(&h.raw);
    t[4..8].copy_from_slice(&(size as u32).to_le_bytes());
    t[8..12].copy_from_slice(&(end as u32).to_le_bytes());
    t[0x0C..0x10].fill(0); // the block it gives the length of is not written
    t[0x1A..0x1C].copy_from_slice(&(kept.len() as u16).to_le_bytes());
    t[0x1C..0x20].copy_from_slice(&(b.len() as u32).to_le_bytes());
    t[0x24..0x28].copy_from_slice(&(count as u32).to_le_bytes());
    t[0x2C] = w as u8;
    t[0x2E] = 0; // TOC in the clear
    t[0x40..0x40 + a_dir.len()].copy_from_slice(&a_dir);
    let bstart = 0x40 + a_dir.len().div_ceil(16) * 16;
    t[bstart..bstart + b.len()].copy_from_slice(&b);
    for (j, c) in cols.iter().enumerate() {
        let o = desc + j * 24;
        t[o..o + 8].copy_from_slice(&c.0.to_le_bytes());
        t[o + 8..o + 12].copy_from_slice(&(rows[j].len() as u32).to_le_bytes());
        t[o + 12..o + 16].copy_from_slice(&offs[j].to_le_bytes());
        t[o + 16..o + 18].copy_from_slice(&c.1.to_le_bytes());
        t[o + 18..o + 20].copy_from_slice(&c.2.to_le_bytes());
        t[o + 20..o + 24].copy_from_slice(&c.3.to_le_bytes());
    }
    let put = |t: &mut [u8], at: usize, v: usize| match w {
        1 => t[at] = v as u8,
        2 => t[at..at + 2].copy_from_slice(&(v as u16).to_le_bytes()),
        _ => t[at..at + 4].copy_from_slice(&(v as u32).to_le_bytes()),
    };
    for i in 0..count {
        for j in 0..ncol {
            let (base, nc, jj) = if j < nmain { (idx, nmain, j) } else { (tidx, ncol - nmain, j - nmain) };
            put(&mut t, base + (i * nc + jj) * w, index[j][i].unwrap_or(null));
        }
    }
    t[data..data + vals.len()].copy_from_slice(&vals);
    t[tdata..tdata + tvals.len()].copy_from_slice(&tvals);
    Ok(t)
}

/// What `name` (as shown: with its type's extension, or a full name) is in `a`: its hash, type and joaat.
pub fn naming(exe: &Exe, name: &str) -> (u64, Option<u8>, Option<u32>) {
    let lower = name.to_ascii_lowercase().replace('\\', "/");
    if let Some((stem, ext)) = lower.rsplit_once('.') {
        if let Some(ty) = (0..=255u8).find(|&t| exe.ext(t) == Some(ext)) {
            return (crate::hash::name64(stem), Some(ty), Some(crate::hash::joaat(stem)));
        }
    }
    (crate::hash::name64(&lower), None, Some(crate::hash::joaat(&lower)))
}

/// A plaintext archive file with columns `cols` (hash, stride; sorted) and no entries: a start for
/// `rebuild` (tests).
#[cfg(test)]
pub fn empty_archive(path: &std::path::Path, cols: &[(u64, u16)]) {
    let size = align(0x40 + cols.len() * 24, 16);
    let mut b = vec![0u8; size];
    b[..4].copy_from_slice(b"9FPR");
    b[4..8].copy_from_slice(&(size as u32).to_le_bytes());
    b[8..12].copy_from_slice(&(size as u32).to_le_bytes());
    b[0x19] = crate::platform::XBOX_SERIES.letter;
    b[0x20..0x22].copy_from_slice(&(cols.len() as u16).to_le_bytes());
    b[0x2C] = 1;
    b[0x2D] = 0x0F;
    for (j, (h, stride)) in cols.iter().enumerate() {
        b[0x40 + j * 24..0x48 + j * 24].copy_from_slice(&h.to_le_bytes());
        b[0x50 + j * 24..0x52 + j * 24].copy_from_slice(&stride.to_le_bytes());
    }
    std::fs::write(path, b).unwrap();
}

/// An archive with columns `cols`, one texture hash (chunk 4) and one entry, `name` of type `ty`, stored as a
/// resource whose virtual block is the first `virt` of `bytes` (tests).
#[cfg(test)]
pub fn resource_archive(path: &std::path::Path, cols: &[(u64, u16)], name: u64, ty: u8, virt: u32, bytes: &[u8]) {
    let mut b = vec![0u8; 0x40];
    b[..4].copy_from_slice(b"9FPR");
    b[0x19] = crate::platform::XBOX_SERIES.letter;
    b[0x1A] = 1;
    b[0x1C] = 16;
    b[0x20] = cols.len() as u8;
    (b[0x2C], b[0x2D]) = (1, 0x0F);
    b.extend([4u8, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0]);
    b.extend([1u32.to_le_bytes(), 1u32.to_le_bytes()].concat());
    b.extend(10u64.to_le_bytes());
    b.resize(align(b.len(), 16), 0);
    for (h, stride) in cols {
        b.extend(h.to_le_bytes());
        b.extend([0u8; 8]);
        b.extend(stride.to_le_bytes());
        b.extend([0u8; 6]);
    }
    let size = b.len() as u32;
    b[4..8].copy_from_slice(&size.to_le_bytes());
    b[8..12].copy_from_slice(&size.to_le_bytes());
    let mut l = vec![0u8; 20];
    l[..4].copy_from_slice(&virt.to_le_bytes());
    l[4..8].copy_from_slice(&(bytes.len() as u32 - virt).to_le_bytes());
    l[0x10] = ty;
    let c = Change { virt: None, name, hash32: None, ty: Some(ty), bytes: bytes.to_vec(), raw: false };
    let it = new_item(vec![(COL_NAME, name.to_le_bytes().to_vec()), (COL_LOC_RSC, l)], c, Form::Resource(2), &|c| c == COL_CHUNKS, 16).unwrap();
    let h = Header { raw: b[..0x40].try_into().unwrap() };
    let runs = array_runs(&h, &b).unwrap();
    let (mut f, offs) = lay_out(&b, &h, std::slice::from_ref(&it), &runs, None).unwrap();
    let Err(d) = &it.src else { unreachable!() };
    f.resize(offs[0] as usize, 0);
    f.extend(d);
    std::fs::write(path, f).unwrap();
}
