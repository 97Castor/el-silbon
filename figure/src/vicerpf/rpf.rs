//! RPF9 archives (magic "9FPR"): header, encrypted column-store TOC, entries. See docs/FORMAT.md.

use crate::crypto;
use crate::exe::{Exe, MAGIC_DEC, MAGIC_ENC};
use crate::platform::Platform;
use anyhow::{bail, ensure, Context, Result};
use std::io::Read;
use std::path::{Path, PathBuf};
use std::sync::Arc;

/// Where an archive's bytes come from: a file, or anything else that can read a range,
/// such as a browser's `File` (the web build).
pub trait Source: Send + Sync {
    /// `len` bytes at `off`.
    fn read_at(&self, off: u64, len: usize) -> Result<Vec<u8>>;
}

/// A file on disk, opened once: a package is read in many small pieces, and opening the file for each cost more
/// than reading it. An archive and the ones nested in it share the handle, so all of what they read is of one file,
/// also when another takes its name meanwhile; opening the archive again reads that one. Positioned reads, not a
/// memory map: a map kept every page read in the process's working set, 40 GB within seconds of `verify --data`
/// over the PS5 files, where read pages stay in the system's file cache.
#[cfg(not(target_arch = "wasm32"))]
pub struct FileSource {
    path: PathBuf,
    file: std::fs::File,
    len: u64,
}

#[cfg(not(target_arch = "wasm32"))]
impl FileSource {
    pub fn open(path: &Path) -> Result<FileSource> {
        let opening = || format!("opening {}", path.display());
        let file = std::fs::File::open(path).with_context(opening)?;
        let len = file.metadata().with_context(opening)?.len();
        Ok(FileSource { path: path.to_path_buf(), file, len })
    }
}

#[cfg(not(target_arch = "wasm32"))]
impl Source for FileSource {
    fn read_at(&self, off: u64, len: usize) -> Result<Vec<u8>> {
        let end = off.checked_add(len as u64).context("range overflow")?;
        ensure!(end <= self.len, "0x{off:X}+0x{len:X} is past the end of {}", self.path.display());
        let mut b = vec![0u8; len];
        read_exact_at(&self.file, &mut b, off).with_context(|| format!("reading 0x{off:X}+0x{len:X} of {}", self.path.display()))?;
        Ok(b)
    }
}

#[cfg(unix)]
fn read_exact_at(f: &std::fs::File, b: &mut [u8], off: u64) -> std::io::Result<()> {
    std::os::unix::fs::FileExt::read_exact_at(f, b, off)
}

#[cfg(windows)]
fn read_exact_at(f: &std::fs::File, mut b: &mut [u8], mut off: u64) -> std::io::Result<()> {
    // seek_read takes the offset with each call, so threads can share the handle
    while !b.is_empty() {
        match std::os::windows::fs::FileExt::seek_read(f, b, off)? {
            0 => return Err(std::io::ErrorKind::UnexpectedEof.into()),
            n => {
                b = &mut b[n..];
                off += n as u64;
            }
        }
    }
    Ok(())
}

pub const COL_CIPHER: u64 = 0x2860_30A3_58A7_89FB;
pub const COL_LOC: u64 = 0x33F7_0DFA_F2C5_0989;
pub const COL_LOC_RSC: u64 = 0xBA18_0AFB_232D_1B4B;
pub const COL_LOC_ALT: u64 = 0x4EAA_16DD_8299_95BC;
pub const COL_NAME: u64 = 0x73BC_B72D_CE74_F11F;
pub const COL_HASH32: u64 = 0xB707_6B62_45D3_5FB5;
pub const COL_CHUNKS: u64 = 0xE0C1_2D7A_5D48_84C5;
pub const COL_DIGEST: u64 = 0xB6F5_BDB2_C66D_A2E9; // trailer column: u64 per entry
/// Columns whose value is { u32 offset of an array from the value's own address, u32 count }, the
/// arrays lying after the rows of the value's section (main or trailer). They are in 1,519 of the
/// 4,373 archives (378,069 entries, all nested). The game reads 0x97C27D974803FFEC at 0x1404657B0
/// (value address + [value], count = [value + 4] & 0x1FFFFFFF); its arrays are indices into TOC
/// chunk 4, of `[value + 4] >> 29` bytes (2 in 118,639 values, 1 in 16,285). Measured element sizes of
/// the others, whose top count bits are 0: 8 bytes for 0x14BB5E, 4 for the rest.
pub const ARRAY_COLUMNS: [u64; 6] =
    [COL_NAMES, 0x14DC_DA11_3546_FB3E, 0x2455_5172_AC4A_2929, COL_TEXTURES, 0xD07A_10F0_4686_160D, 0xF87F_70B4_5142_A585];
/// The collision files of a room, on the entry of its mesh (`.zmt`): the 64-bit hashes of their names (read at
/// 0x143E5C570). `write::name_lists` writes it.
pub const COL_NAMES: u64 = 0x14BB_5EE5_D9F2_9CA6;
/// The one of them that lists a model's textures, as indices into TOC chunk 4's sorted 64-bit hashes.
pub const COL_TEXTURES: u64 = 0x97C2_7D97_4803_FFEC;
/// The box of a collision resource (`.zbn`), which the game streams it by: { f32 min xyz, f32 max xyz, u8 kind, 3 zero
/// bytes } (read at 0x143E5CA90). `write::zbn_box` works it out.
pub const COL_BOX: u64 = 0x354D_34A2_F990_40D1;
/// Columns whose values hold nothing that points into the TOC: the tag 0x90456C0FBC4D5746 (read at
/// 0x141DEF294), 0x354D34A2F99040D1 and `COL_PARENT`, no u32 field of which resolves into the out-of-line
/// area in any of their 92,120 and 2,749 rows; 0x658E1EF6E7B629CA and
/// 0x938FA71DA04CF30D (80 and 96 bytes), whose hashes are nowhere in the executable, so the game does
/// not read them.
const INLINE_COLUMNS: [u64; 5] = [0x9045_6C0F_BC4D_5746, COL_BOX, COL_PARENT, 0x658E_1EF6_E7B6_29CA, 0x938F_A71D_A04C_F30D];
/// The trailer columns of the map metadata archives that point into the TOC as the array columns do.
/// 0x2B551F38BCA38F34: { u32 offset of an array of u32 from the value's address, u32 count }; its hash
/// is nowhere in the executable, so the game does not read it. 0xEA2E64902A50E4B8: { u32, u32 offset
/// of an array from the value's address, u32 count } (read at 0x1423D1975): the joaats of the type files
/// (`.ztyp`) a map uses, the first u32 1 on a map with a placed interior. The game takes 31 at most.
pub const COL_HASHES: u64 = 0x2B55_1F38_BCA3_8F34;
pub const COL_EA2E: u64 = 0xEA2E_6490_2A50_E4B8;
/// { u32 offset of an array from the value's address, u32 count }, the elements 12 bytes { u16 key,
/// u16, u32 offset of a block of data from the VALUE's address, u32 length }: 0x1428CFDB0 gets the
/// value (0x145568B20), finds the element of a key (0x1455B27C0, a binary search on the u16) and takes
/// the block at value + [element + 4], [element + 8] bytes. So the elements' offsets move with the value.
pub const COL_BLOCKS: u64 = 0x5A9C_2ED4_8D5E_0959;
/// The joaat of the name of the map a `.zmap` belongs to (its field 0x6C0F9C8C).
pub const COL_PARENT: u64 = 0xEACD_FB5A_68C9_9445;
/// The two kinds of block the game reads from `COL_BLOCKS`: the boxes of a map, and the placed interior of a map that
/// has one. A block's key is the place of its kind in TOC chunk 11 (`block_kinds`).
pub const BLOCK_MAP: u64 = 0xF07B_5F18_20EA_0B48;
pub const BLOCK_INTERIOR: u64 = 0x44C9_F77A_D468_5466;
/// The length a `COL_BLOCKS` element has for either kind. The list of 8-byte values a block may have follows it and is not
/// in the length: so in all 120,129 blocks of 1.0.2.1.
pub const BLOCK_LEN: usize = 0x68;

/// Where a column's value holds the offset of its out-of-line array from the value's own address: +0
/// for the array columns, `COL_HASHES` and `COL_BLOCKS`, +4 for `COL_EA2E`.
pub fn array_field(col: u64) -> Option<usize> {
    if ARRAY_COLUMNS.contains(&col) || col == COL_HASHES || col == COL_BLOCKS {
        Some(0)
    } else {
        (col == COL_EA2E).then_some(4)
    }
}

#[derive(Clone, Debug)]
pub struct Cipher {
    pub key: u32,
    pub iv: [u8; 16],
    /// head, enc, skip, tail: see crypto::stripes
    pub stripes: [u64; 4],
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Chunk {
    pub stored: u32,
    pub pad: u32,
    pub size: u32,
    pub codec: u8,
}

#[derive(Clone, Debug)]
pub struct Entry {
    pub name: u64,
    /// joaat of the same name (resources and typed files; see crate::hash)
    pub hash32: Option<u32>,
    /// file type: an index into the executable's extension table (0 = nested archive)
    pub ty: Option<u8>,
    pub offset: u64,
    pub stored: u64,
    pub size: u64,
    pub cipher: Option<Cipher>,
    pub chunks: Vec<Chunk>, // empty: stored as is
    /// the chunk table's descriptor format (2, 3 or 4; 0 without a table)
    pub chunk_fmt: u8,
    /// trailer column 0xB6F5BDB2C66DA2E9
    pub digest: Option<u64>,
    /// Resources: bytes of the virtual block, which the physical block (pixels, vertices) follows in
    /// the decoded entry. 0 for other entries.
    pub virt: u64,
}

pub struct Header {
    pub raw: [u8; 0x40],
}

impl Header {
    fn u16(&self, o: usize) -> u16 {
        u16::from_le_bytes([self.raw[o], self.raw[o + 1]])
    }
    fn u32(&self, o: usize) -> u32 {
        u32::from_le_bytes(self.raw[o..o + 4].try_into().unwrap())
    }
    pub fn toc_size(&self) -> u32 { self.u32(4) }
    pub fn toc_end(&self) -> u32 { self.u32(8) }
    pub fn chunk_dir_len(&self) -> u16 { self.u16(0x1A) }
    pub fn chunk_data_len(&self) -> u32 { self.u32(0x1C) }
    pub fn columns(&self) -> u16 { self.u16(0x20) }
    pub fn trailer_columns(&self) -> u16 { self.u16(0x22) }
    pub fn entries(&self) -> u32 { self.u32(0x24) }
    pub fn index_width(&self) -> u8 { self.raw[0x2C] }
    pub fn crypt(&self) -> u8 { self.raw[0x2E] }
    pub fn digest_len(&self) -> u32 { self.u32(0x30) }
}

pub struct Archive {
    pub path: PathBuf,   // the file the bytes live in (empty for other sources)
    pub src: Arc<dyn Source>,
    pub base: u64,       // where this archive starts in it (nested archives)
    pub label: String,   // shown path, e.g. levels.rpf/0123456789abcdef.rpf
    pub header: Header,
    pub entries: Vec<Entry>,
    pub columns: Vec<(u64, u32, u16)>, // hash, distinct values, stride
    pub len: u64,                      // bytes the archive spans (the file, or the parent's entry)
    /// TOC chunks (section B) by id, decrypted: 1 = key of the rest, 6 = signature, ...
    pub toc_chunks: Vec<(u16, Vec<u8>)>,
    /// The platform named by header byte +0x19.
    pub platform: &'static Platform,
    /// How many archives this one is in.
    pub(crate) depth: usize,
}

/// The most archives in one another, the one on disk included. The game's go far less deep; a damaged one could go on
/// without end.
const DEEPEST: usize = 16;

pub fn rd16(b: &[u8], o: usize) -> u16 { u16::from_le_bytes([b[o], b[o + 1]]) }
pub fn rd32(b: &[u8], o: usize) -> u32 { u32::from_le_bytes(b[o..o + 4].try_into().unwrap()) }
pub fn rd64(b: &[u8], o: usize) -> u64 { u64::from_le_bytes(b[o..o + 8].try_into().unwrap()) }
pub fn align(x: usize, a: usize) -> usize { x.div_ceil(a) * a }

/// One chunk descriptor (0x14550DB40), by the chunk table's format byte.
pub fn chunk_desc(d: u64, fmt: u8) -> Result<Chunk> {
    let (lo, hi, top) = (d as u32, (d >> 32) as u32, (d >> 56) as u8);
    Ok(match fmt {
        2 => {
            let (pad, total) = ((hi >> 26) & 0xF, ((d >> 28) as u32) & 0xFFF_FFF0);
            Chunk { stored: total - pad, pad, size: (lo & 0xFF_FFFF) << 4, codec: top >> 6 }
        }
        3 => {
            let stored = 0x10000 - ((d >> 16) as u32 & 0xFFFF);
            Chunk { stored, pad: (d >> 16) as u32 & 0xF, size: 0x10000 - (lo & 0xFFFF), codec: (top >> 4) & 3 }
        }
        4 => {
            let (pad, total) = ((hi >> 20) & 0xF, ((d >> 24) as u32) & 0xFFF_FFF0);
            Chunk { stored: total - pad, pad, size: lo & 0xFFF_FFFF, codec: top & 3 }
        }
        _ => bail!("unknown chunk table format {fmt}"),
    })
}

/// The descriptor of `c` in a chunk table of format `fmt`: what `chunk_desc` reads back as `c`. `at`
/// is where the chunk starts among the entry's chunks (the stored and padding bytes of those before
/// it), which format 3 records (in units of 16, from bit 32).
pub fn chunk_word(c: &Chunk, fmt: u8, at: u64) -> Result<u64> {
    let (stored, pad, size, codec) = (c.stored as u64, c.pad as u64, c.size as u64, c.codec as u64);
    let total = stored + pad;
    ensure!(stored > 0 && pad < 16 && total % 16 == 0 && codec < 4, "a chunk of {stored} stored bytes padded by {pad}, codec {codec}");
    Ok(match fmt {
        2 => {
            ensure!(size % 16 == 0 && size < 1 << 28 && total < 1 << 28, "format 2 cannot hold a chunk of {size} bytes ({total} stored)");
            codec << 62 | pad << 58 | (total >> 4) << 32 | size >> 4
        }
        3 => {
            ensure!((1..=0x10000).contains(&size) && stored <= 0x10000, "format 3 cannot hold a chunk of {size} bytes ({stored} stored)");
            ensure!(at % 16 == 0 && at >> 4 < 1 << 28, "format 3 cannot hold a chunk at +{at}");
            codec << 60 | (at >> 4) << 32 | ((0x10000 - stored) & 0xFFFF) << 16 | ((0x10000 - size) & 0xFFFF)
        }
        4 => {
            ensure!(size < 1 << 28 && total < 1 << 28, "format 4 cannot hold a chunk of {size} bytes ({total} stored)");
            codec << 56 | pad << 52 | (total >> 4) << 28 | size
        }
        _ => bail!("unknown chunk table format {fmt}"),
    })
}

/// The zero lead of a stored entry of `size` bytes whose stored `data` is longer: at most its excess, in whole 16s.
fn stored_lead(data: &[u8], size: u64) -> usize {
    zero_lead(data).min(data.len().saturating_sub(size as usize) & !15)
}

/// The whole 16-byte blocks of zeros `data` starts with: an unchunked deflate entry's lead (no deflate stream starts
/// with 16 zeros).
fn zero_lead(data: &[u8]) -> usize {
    let mut pos = 0;
    while data.get(pos..pos + 16).is_some_and(|b| b.iter().all(|&x| x == 0)) {
        pos += 16;
    }
    pos
}

/// How many zero bytes come before the contents of `e` in its stored bytes `data`; the cipher's stripes and counter
/// start after them.
pub(crate) fn lead(e: &Entry, data: &[u8]) -> Result<usize> {
    // Some entries carry zero bytes ahead of their chunks (16 in those seen): the chunks end the stored data.
    if !e.chunks.is_empty() {
        let chunked: usize = e.chunks.iter().map(|c| c.stored as usize + c.pad as usize).sum();
        return data.len().checked_sub(chunked).context("chunks larger than the stored data");
    }
    // An unchunked deflate entry may lead with zero bytes too (16 on PS5: 598,184 of them in 01.002.001; none on
    // Xbox): a deflate stream can't start with 16 zeros (a stored block whose length and its complement are both
    // 0), so whole zero blocks at the start are the lead.
    if e.size > e.stored {
        return Ok(zero_lead(data));
    }
    // A stored (not deflated) entry leads with them too on PS5: it shows as 16 or more stored bytes past the
    // size, where padding to 16 leaves fewer. The lead can't be longer than that excess.
    Ok(if e.stored - e.size >= 16 { stored_lead(data, e.size) } else { 0 })
}

impl Archive {
    #[cfg(not(target_arch = "wasm32"))]
    pub fn open(exe: &Exe, path: &Path) -> Result<Archive> {
        let label = path.file_name().map(|n| n.to_string_lossy().into_owned()).unwrap_or_default();
        let src = FileSource::open(path)?;
        let len = src.len;
        Archive::open_source(exe, Arc::new(src), path, 0, len, label)
    }

    /// The archive at `base` (`len` bytes) of `src`; `path` names the file, if it is one.
    pub fn open_source(exe: &Exe, src: Arc<dyn Source>, path: &Path, base: u64, len: u64, label: String) -> Result<Archive> {
        let raw: [u8; 0x40] = src.read_at(base, 0x40).with_context(|| format!("reading the header of {label}"))?.try_into().map_err(|_| anyhow::anyhow!("short header"))?;
        ensure!(&raw[..4] == b"9FPR", "{label} is not an RPF9 archive");
        // The u16 0x7A00 in all 4,373 archives of Xbox Series 1.0.2.1; 'z' (0x7A), byte +0x19, is the first
        // letter of that executable's resource extensions. That it names the platform is vicerpf's reading: a
        // search of the executable for a compare of it with 0x7A found none, and no archive of another
        // platform was seen (docs/FORMAT.md, Platforms).
        let platform = crate::platform::by_letter(raw[0x19]).with_context(|| format!("{label}: header byte +0x19"))?;
        ensure!(raw[0x18] == 0, "{label}: header +0x18 is 0x{:02X}{:02X}, not 0x{:02X}00 as in every {} archive seen", raw[0x19], raw[0x18], raw[0x19], platform.name);
        ensure!(std::ptr::eq(platform, exe.platform), "{label} is an archive for {}, the executable is for {}", platform.name, exe.platform.name);
        let header = Header { raw };
        let size = header.toc_size() as usize;
        ensure!((0x40..1 << 28).contains(&size), "{label}: implausible TOC size 0x{size:X}");
        let mut buf = src.read_at(base, size).with_context(|| format!("reading the TOC of {label}"))?;
        decrypt_toc(exe, &header, &mut buf).with_context(|| format!("decrypting the TOC of {label}"))?;
        let (entries, columns, _) = parse_toc(&header, &buf, false).with_context(|| format!("parsing the TOC of {label}"))?;
        let toc_chunks = toc_chunks(&header, &buf);
        Ok(Archive { path: path.to_path_buf(), src, base, label, header, entries, columns, len, toc_chunks, platform, depth: 0 })
    }

    /// The header and decrypted TOC, read again, and each entry's column values as stored (by column
    /// hash, the chunk column's value followed by its chunk table): what a rebuild starts from. The
    /// value of an array column (`array_field`) has its offset replaced by where its array starts
    /// in the TOC, so that it does not depend on where the value lies (a `COL_BLOCKS` value is followed
    /// by where it lay).
    pub fn raw_toc(&self, exe: &Exe) -> Result<(Vec<u8>, Vec<RawValues>)> {
        let mut buf = self.src.read_at(self.base, self.header.toc_size() as usize)?;
        decrypt_toc(exe, &self.header, &mut buf)?;
        let (_, _, raw) = parse_toc(&self.header, &buf, true)?;
        Ok((buf, raw))
    }

    /// Each entry's texture list (`COL_TEXTURES`): the hashes of the textures the game makes ready for a model's far
    /// levels. None for an entry without one.
    pub fn texture_lists(&self, exe: &Exe) -> Result<Vec<Option<Vec<u64>>>> {
        let (toc, raws) = self.raw_toc(exe)?;
        let hashes = texture_hashes(&self.header, &toc)?.unwrap_or_default();
        raws.iter()
            .map(|r| r.iter().find(|v| v.0 == COL_TEXTURES).map(|v| texture_indices(&toc, &v.1)?.into_iter().map(|i| hashes.get(i).copied().context("a texture index past chunk 4")).collect()).transpose())
            .collect()
    }

    /// The entry's bytes as stored.
    pub fn read_raw(&self, e: &Entry) -> Result<Vec<u8>> {
        // before a source makes room for that many bytes
        ensure!(e.offset.checked_add(e.stored).is_some_and(|end| end <= self.len), "{:016x}: its 0x{:X} bytes at 0x{:X} run past the archive (0x{:X})", e.name, e.stored, e.offset, self.len);
        self.src.read_at(self.base + e.offset, e.stored as usize).with_context(|| format!("reading {:016x}", e.name))
    }

    /// The entry's bytes: decrypted and decompressed.
    pub fn read(&self, exe: &Exe, e: &Entry) -> Result<Vec<u8>> {
        let mut data = self.read_raw(e)?;
        let mut pos = lead(e, &data)?;
        if let Some(c) = &e.cipher {
            let key = exe.key(c.key, MAGIC_ENC)?;
            if let Some(first) = e.chunks.first().filter(|c| c.codec == 3) {
                // the first encrypted zlib entry settles which tables encrypt
                let span = pos..pos + first.stored as usize;
                exe.settle_enc(|t| {
                    let mut d = data[span.clone()].to_vec();
                    crypto::ctr_stripes(t, key, &c.iv, &mut d, c.stripes);
                    std::io::copy(&mut flate2::read::ZlibDecoder::new(&d[..]), &mut std::io::sink()).is_ok()
                });
            }
            crypto::ctr_stripes(exe.enc(), key, &c.iv, &mut data[pos..], c.stripes);
        }
        if e.chunks.is_empty() {
            if e.size > e.stored {
                // One raw deflate stream. The game tells these by the byte after the type byte of the
                // location (0x1400F62E0), which is 1 on exactly the 161 entries whose size exceeds their
                // stored bytes; the Entry does not carry that byte, so the size tells them here.
                ensure!(e.size <= inflated_at_most(e.stored), "deflate entry of {} bytes says it holds {}, more than deflate can", e.stored, e.size);
                let mut out = room(e.size)?;
                flate2::read::DeflateDecoder::new(&data[pos..]).take(e.size + 1).read_to_end(&mut out).context("deflate entry")?;
                ensure!(out.len() as u64 == e.size, "deflate entry inflated to {} bytes, not {}", out.len(), e.size);
                return Ok(out);
            }
            data.drain(..pos);
            data.truncate(e.size as usize); // stored sizes are padded to 16
            return Ok(data);
        }
        // what the chunks can hold, whatever sizes the table gives them
        let mut out = room(e.chunks.iter().map(|c| (c.size as u64).min(if c.codec == 3 { inflated_at_most(c.stored as u64) } else { c.stored as u64 })).sum())?;
        for c in &e.chunks {
            let piece = data.get(pos..pos + c.stored as usize).context("chunk past the stored data")?;
            match c.codec {
                0 => out.extend_from_slice(&piece[..(c.size as usize).min(piece.len())]),
                3 => {
                    let before = out.len();
                    flate2::read::ZlibDecoder::new(piece).take(c.size as u64 + 1).read_to_end(&mut out).with_context(|| {
                        format!("zlib chunk at +{pos} ({} -> {} bytes)", c.stored, c.size)
                    })?;
                    ensure!(out.len() - before == c.size as usize, "zlib chunk inflated to another size");
                }
                // shortcut: other codecs (seen as BCPack-style texture chunks) are kept as stored; decode them once identified.
                _ => bail!("chunk codec {} is not supported yet", c.codec),
            }
            pos += c.stored as usize + c.pad as usize;
        }
        ensure!(out.len() as u64 == e.size, "decodes to {} bytes, not {}", out.len(), e.size);
        Ok(out)
    }

    /// A nested archive stored in `e`, opened in place and shown as `label/name`.
    pub fn nested(&self, exe: &Exe, e: &Entry, name: &str) -> Result<Archive> {
        ensure!(e.cipher.is_none() && e.chunks.is_empty(), "nested archive {:016x} is encrypted or compressed", e.name);
        ensure!(e.offset >= self.header.toc_size() as u64, "nested archive {:016x} starts in the table of the archive it is in", e.name);
        ensure!(self.depth + 1 < DEEPEST, "nested archive {:016x}: more than {DEEPEST} archives in one another", e.name);
        let inner = Archive::open_source(exe, self.src.clone(), &self.path, self.base + e.offset, e.stored, format!("{}/{name}", self.label))?;
        Ok(Archive { depth: self.depth + 1, ..inner })
    }

}

/// The most bytes a deflate stream of `stored` bytes can hold: deflate packs at most 1032 to 1.
fn inflated_at_most(stored: u64) -> u64 {
    stored.saturating_mul(1032).saturating_add(64)
}

/// An empty Vec with room for `n` bytes, an error where that much memory is not to be had.
fn room(n: u64) -> Result<Vec<u8>> {
    let mut v = Vec::new();
    v.try_reserve_exact(usize::try_from(n)?).with_context(|| format!("no memory for {n} bytes"))?;
    Ok(v)
}

/// The chunks of section B: each runs from its offset to the next one's (or the end of B).
fn toc_chunks(h: &Header, buf: &[u8]) -> Vec<(u16, Vec<u8>)> {
    let n = h.chunk_dir_len() as usize;
    let b = 0x40 + align(n * 8, 16);
    let b_len = h.chunk_data_len() as usize;
    let dir: Vec<(u16, usize)> = (0..n).map(|i| (rd16(buf, 0x40 + i * 8), rd32(buf, 0x40 + i * 8 + 4) as usize)).collect();
    dir.iter()
        .filter_map(|&(id, off)| {
            let end = dir.iter().map(|d| d.1).filter(|&o| o > off).min().unwrap_or(b_len);
            buf.get(b + off..b + end.min(b_len)).map(|c| (id, c.to_vec()))
        })
        .collect()
}

fn decrypt_toc(exe: &Exe, h: &Header, buf: &mut [u8]) -> Result<()> {
    decrypt_toc_streams(exe, h, buf, true)
}

/// `rest` false: only the first stream (header to section B), as the game holds the TOC when it checks
/// the signature.
fn decrypt_toc_streams(exe: &Exe, h: &Header, buf: &mut [u8], rest: bool) -> Result<()> {
    let crypt = h.crypt();
    if crypt == 0 {
        return Ok(());
    }
    // 0x140A34890: header +0x2E >> 1 picks the key and fixed IV (0x140A349A0), bit 0 set = the A and B
    // spans as one stream
    let key = match crypt >> 1 {
        4 => 0x1000_0001,
        // the PS5's archives (its eboot.bin's key table has 0x10000005, as ViceViewerVI's notes say)
        3 => 0x1000_0005,
        1 => 1,
        other => bail!("TOC cipher type {other} is not known"),
    };
    ensure!(crypt & 1 == 1, "TOC cipher mode {} is not known", crypt & 1);
    ensure!(buf.len() >= 0x50, "TOC too short");
    let k = exe.key(key, MAGIC_DEC)?;
    let iv = &exe.toc_iv(crypt >> 1, k, buf[0x40..0x50].try_into().unwrap())?;
    let a_end = 0x40 + align(h.chunk_dir_len() as usize * 8, 16);
    let ab_end = (a_end + h.chunk_data_len() as usize).checked_sub(h.digest_len() as usize).context("TOC spans out of range")?;
    let end = h.toc_end() as usize;
    ensure!(a_end <= ab_end && ab_end <= end && end <= buf.len() && (ab_end - 0x40) % 16 == 0, "TOC spans out of range");
    crypto::cbc_decrypt(exe.dec(), k, iv, &mut buf[0x40..ab_end]);
    if !rest {
        return Ok(());
    }
    // chunk 1 = { u32 key, u16 alg, iv[16] } for the rest of the TOC (0x1406BD040)
    let n = h.chunk_dir_len() as usize;
    if let Some(i) = (0..n).find(|i| rd16(buf, 0x40 + i * 8) == 1) {
        let at = a_end + rd32(buf, 0x40 + i * 8 + 4) as usize;
        let c = buf.get(at..at + 22).context("the TOC's key chunk is out of range")?;
        let (key, iv) = (rd32(c, 0), <[u8; 16]>::try_from(&c[6..22]).unwrap());
        ensure!((end - ab_end) % 16 == 0 && (buf.len() - end) % 16 == 0, "TOC rest is not whole blocks");
        crypto::cbc_decrypt(exe.dec(), exe.key(key, MAGIC_DEC)?, &iv, &mut buf[ab_end..end]);
        // the trailer is a second stream with the same key and IV (0x1408EC360)
        crypto::cbc_decrypt(exe.dec(), exe.key(key, MAGIC_DEC)?, &iv, &mut buf[end..]);
    }
    Ok(())
}

type Columns = Vec<(u64, u32, u16)>;
/// One entry's values: (column hash, bytes).
pub type RawValues = Vec<(u64, Vec<u8>)>;

/// Where the column descriptors, main indices, main values, trailer indices and trailer values start:
/// the layout 0x14087AFF0 computes.
fn sections(h: &Header) -> Result<(usize, usize, usize, usize, usize)> {
    let (ncol, ntr, count, w) = (h.columns() as usize, h.trailer_columns() as usize, h.entries() as usize, h.index_width() as usize);
    ensure!(matches!(w, 1 | 2 | 4) && ntr <= ncol, "unexpected column layout");
    // shortcut: only the 16-byte section alignment every 1.0.2.1 archive uses (header +0x2D bit 0)
    ensure!(h.raw[0x2D] & 1 == 1, "section alignment flag 0 is not supported");
    let desc = align(0x40 + align(h.chunk_dir_len() as usize * 8, 16) + h.chunk_data_len() as usize, 16);
    let idx = align(desc + ncol * 24, w);
    let data = align(idx + (ncol - ntr) * count * w, 8);
    let tidx = align(h.toc_end() as usize, w);
    Ok((desc, idx, data, tidx, align(tidx + ntr * count * w, 8)))
}

/// The hashes of TOC chunk 4, { u32 count, u32 2, u64[count] } sorted; None in an archive without it.
pub fn texture_hashes(h: &Header, toc: &[u8]) -> Result<Option<Vec<u64>>> {
    let n = h.chunk_dir_len() as usize;
    let Some(i) = (0..n).find(|i| rd16(toc, 0x40 + i * 8) == 4) else { return Ok(None) };
    let o = 0x40 + align(n * 8, 16) + rd32(toc, 0x44 + i * 8) as usize;
    let end = h.toc_end() as usize;
    ensure!(o + 8 <= end && end <= toc.len(), "chunk 4 out of range");
    let count = rd32(toc, o) as usize;
    ensure!(o + 8 + count * 8 <= end, "chunk 4 runs past the table");
    Ok(Some((0..count).map(|k| rd64(toc, o + 8 + k * 8)).collect()))
}

/// The kinds of block in `COL_BLOCKS`, from TOC chunk 11, in the order of their keys: { u32 kinds, u32 fields, u32 0 },
/// then 24 bytes a kind { u64 hash, u16 size, .. }. Empty in an archive without the chunk.
pub fn block_kinds(h: &Header, toc: &[u8]) -> Result<Vec<u64>> {
    let Some((_, c)) = toc_chunks(h, toc).into_iter().find(|c| c.0 == 11) else { return Ok(Vec::new()) };
    ensure!(c.len() >= 12, "chunk 11 has only {} bytes", c.len());
    let n = rd32(&c, 0) as usize;
    ensure!(n <= (c.len() - 12) / 24, "chunk 11 runs past its end");
    Ok((0..n).map(|k| rd64(&c, 12 + 24 * k)).collect())
}

/// The block of `len` bytes at `at` in `toc`, of a kind the game reads, with the list that follows it.
pub fn block_with_list(toc: &[u8], kind: u64, at: usize, len: usize) -> Result<&[u8]> {
    // where the block has its list's offset from itself, and the count after it
    let field = match kind {
        BLOCK_MAP => 0x1C,
        BLOCK_INTERIOR => 0x44,
        _ => bail!("a block of the kind {kind:016x}, which is not known"),
    };
    let b = at.checked_add(len).and_then(|e| toc.get(at..e)).context("a block runs past the table")?;
    ensure!(len >= field + 8, "a block of only {len} bytes");
    let (list, n) = (rd32(b, field) as usize, rd32(b, field + 4) as usize);
    let len = if n == 0 { len } else { len.max(list + 8 * n) };
    toc[at..].get(..len).context("the list of a block runs past the table")
}

/// The indices of a `COL_TEXTURES` value as `Archive::raw_toc` gives it (its array's place in `toc` in the first
/// field): count and element size in the second, as the game reads them (0x1404657B0).
pub fn texture_indices(toc: &[u8], v: &[u8]) -> Result<Vec<usize>> {
    let (o, n, w) = (rd32(v, 0) as usize, (rd32(v, 4) & 0x1FFF_FFFF) as usize, (rd32(v, 4) >> 29) as usize);
    ensure!(matches!(w, 1 | 2 | 4), "a texture list of {w}-byte elements");
    let b = toc.get(o..o + n * w).context("a texture list past the table")?;
    Ok(b.chunks_exact(w).map(|e| e.iter().rev().fold(0, |x, &y| x << 8 | y as usize)).collect())
}

/// Where each array column's arrays lie in a decrypted TOC: (column, start, end). In every archive of
/// 1.0.2.1 (4,373), each section's rows are followed by zeros (0 or 8 bytes), then per column with
/// out-of-line data (the chunk column and those of `array_field`) one run holding all its targets, the
/// runs in column order; a run ends where the next starts, the last at the section's end. A
/// `COL_BLOCKS` element's block lies in its column's run, and no two of its values share an array. An
/// archive with a column of no known kind (neither these nor `INLINE_COLUMNS`) is refused, since what it
/// may point at cannot be moved.
pub fn array_runs(h: &Header, buf: &[u8]) -> Result<Vec<(u64, usize, usize)>> {
    let (desc, _, data, _, tdata) = sections(h)?;
    let (ncol, nmain) = (h.columns() as usize, (h.columns() - h.trailer_columns()) as usize);
    ensure!(desc + ncol * 24 <= buf.len() && h.toc_end() as usize <= buf.len(), "TOC sections out of range");
    for col in (0..ncol).map(|j| rd64(buf, desc + j * 24)) {
        let known = [COL_CIPHER, COL_LOC, COL_LOC_RSC, COL_LOC_ALT, COL_NAME, COL_HASH32, COL_CHUNKS, COL_DIGEST].contains(&col);
        ensure!(known || array_field(col).is_some() || INLINE_COLUMNS.contains(&col), "column {col:016X} is not known to hold no pointer into the table");
    }
    let mut runs = Vec::new();
    for (name, js, base, area_end) in [("main", 0..nmain, data, h.toc_end() as usize), ("trailer", nmain..ncol, tdata, buf.len())] {
        let mut rows_end = base;
        // (column, target, bytes known to be there: a chunk table's, a COL_BLOCKS array's)
        let mut targets = Vec::new();
        // COL_BLOCKS: each block, (value address + offset, length)
        let mut blocks = Vec::new();
        for j in js {
            let o = desc + j * 24;
            let (col, rows, at, stride) = (rd64(buf, o), rd32(buf, o + 8) as usize, base + rd32(buf, o + 12) as usize, rd16(buf, o + 16) as usize);
            rows_end = rows_end.max(at + rows * stride);
            ensure!(rows_end <= area_end, "the {name} rows run past their section");
            if let Some(k) = (col == COL_CHUNKS).then_some(0).or(array_field(col)) {
                ensure!(stride == 8 + k, "column {col:016X} of stride {stride}");
                for r in (at..at + rows * stride).step_by(stride) {
                    let t = r + rd32(buf, r + k) as usize;
                    let len = match col {
                        COL_CHUNKS => rd16(buf, r + 4) as usize * 8,
                        COL_BLOCKS => {
                            let n = rd32(buf, r + 4) as usize;
                            ensure!(t + 12 * n <= area_end, "column {col:016X}: an array past the {name} section");
                            blocks.extend((t..t + 12 * n).step_by(12).map(|e| (r + rd32(buf, e + 4) as usize, rd32(buf, e + 8) as usize)));
                            12 * n
                        }
                        _ => 0,
                    };
                    targets.push((col, t, len));
                }
            }
        }
        let mut starts: Vec<(usize, u64)> = Vec::new();
        for &(col, t, _) in &targets {
            match starts.iter_mut().find(|s| s.1 == col) {
                Some(s) => s.0 = s.0.min(t),
                None => starts.push((t, col)),
            }
        }
        starts.sort_unstable();
        let first = starts.first().map_or(area_end, |s| s.0);
        let stray = buf.get(rows_end..first).map_or(true, |b| b.iter().any(|&x| x != 0));
        ensure!(!stray, "out-of-line data after the {name} rows that no known column points at");
        for (k, &(start, col)) in starts.iter().enumerate() {
            let end = starts.get(k + 1).map_or(area_end, |s| s.0);
            let mine: Vec<(usize, usize)> = targets.iter().filter(|t| t.0 == col).map(|t| (t.1, t.2)).collect();
            ensure!(mine.iter().all(|&(t, len)| t + len <= end), "column {col:016X}: an array outside its run");
            if col == COL_BLOCKS {
                // a rebuild moves each block with its value's run and shifts the elements' offsets
                let mut ts: Vec<usize> = mine.iter().map(|m| m.0).collect();
                ts.sort_unstable();
                ensure!(ts.windows(2).all(|w| w[0] != w[1]), "column {col:016X}: two values share an array");
                ensure!(blocks.iter().all(|&(b, n)| b >= start && b + n <= end), "column {col:016X}: a block outside its run");
            }
            if col == COL_CHUNKS {
                // chunk tables are written anew, so nothing else may lie among them
                let mut seen = vec![false; end - start];
                for (t, len) in mine {
                    seen[t - start..t - start + len].fill(true);
                }
                ensure!(buf[start..end].iter().zip(&seen).all(|(&b, &s)| s || b == 0), "out-of-line data among the chunk tables");
            } else {
                runs.push((col, start, end));
            }
        }
    }
    Ok(runs)
}

pub(crate) fn parse_toc(h: &Header, buf: &[u8], keep_raw: bool) -> Result<(Vec<Entry>, Columns, Vec<RawValues>)> {
    let (ncol, ntr, count, w) = (h.columns() as usize, h.trailer_columns() as usize, h.entries() as usize, h.index_width() as usize);
    let (desc, idx, data, tidx, tdata) = sections(h)?;
    let nmain = ncol - ntr;
    let end = h.toc_end() as usize;
    ensure!(tdata <= buf.len() && data <= end, "TOC sections out of range");
    let cols: Vec<(u64, u32, u32, u16)> =
        (0..ncol).map(|j| { let o = desc + j * 24; (rd64(buf, o), rd32(buf, o + 8), rd32(buf, o + 12), rd16(buf, o + 16)) }).collect();
    ensure!(ncol > 0 || count == 0, "{count} entries and no columns");
    for c in &cols {
        let least = match c.0 {
            COL_LOC => 24,
            COL_LOC_RSC => 0x11,
            COL_LOC_ALT => 0xF,
            COL_NAME | COL_DIGEST | COL_CHUNKS => 8,
            COL_HASH32 => 4,
            COL_CIPHER => 0x38,
            x => array_field(x).map_or(0, |k| k + 4),
        };
        ensure!(c.3 >= least as u16, "column {:016x} has values of {} bytes, not {least}", c.0, c.3);
    }
    let find = |hash: u64| cols.iter().position(|c| c.0 == hash);
    let null = if w == 4 { u32::MAX as usize } else { (1usize << (8 * w)) - 1 };
    // where entry e's value of column j lives (0x140038300), None when absent
    let value = |e: usize, j: usize| -> Option<usize> {
        let (ib, vb, nc, jj) = if j < nmain { (idx, data, nmain, j) } else { (tidx, tdata, ntr, j - nmain) };
        let o = ib + (e * nc + jj) * w;
        let i = match w { 1 => buf[o] as usize, 2 => rd16(buf, o) as usize, _ => rd32(buf, o) as usize };
        let at = vb + cols[j].2 as usize + i * cols[j].3 as usize;
        (i != null && at + cols[j].3 as usize <= buf.len()).then_some(at)
    };
    let (name, hash32, cipher, chunks) = (find(COL_NAME), find(COL_HASH32), find(COL_CIPHER), find(COL_CHUNKS));
    let (loc, rsc, alt, digest) = (find(COL_LOC), find(COL_LOC_RSC), find(COL_LOC_ALT), find(COL_DIGEST));
    let mut entries = Vec::with_capacity(count);
    let mut raws = Vec::new();
    for e in 0..count {
        let get = |c: Option<usize>| c.and_then(|j| value(e, j));
        if keep_raw {
            raws.push(
                (0..ncol)
                    .filter_map(|j| {
                        let o = value(e, j)?;
                        let mut v = buf[o..o + cols[j].3 as usize].to_vec();
                        if cols[j].0 == COL_CHUNKS {
                            let (rel, n) = (rd32(buf, o) as usize, rd16(buf, o + 4) as usize);
                            v.extend_from_slice(buf.get(o + rel..o + rel + n * 8)?);
                        } else if let Some(k) = array_field(cols[j].0) {
                            v[k..k + 4].copy_from_slice(&(o as u32).wrapping_add(rd32(buf, o + k)).to_le_bytes());
                            if cols[j].0 == COL_BLOCKS {
                                // where the value was: its elements' offsets are from there
                                v.extend_from_slice(&(o as u32).to_le_bytes());
                            }
                        }
                        Some((cols[j].0, v))
                    })
                    .collect(),
            );
        }
        // location: 0x1400C6950 (offset), 0x141330AD0 (stored), 0x141331670 (size); type byte: 0x14056ED70
        let mut virt = 0;
        let (offset, stored, size, ty) = if let Some(o) = get(rsc) {
            virt = (rd32(buf, o) & 0x7FFF_FFF0) as u64;
            ((rd32(buf, o + 12) as u64) << 4, (rd32(buf, o + 8) as u64) << 4,
             (rd32(buf, o + 4) & 0xFFFF_FFF0) as u64 + virt, buf[o + 0x10])
        } else if let Some(o) = get(loc) {
            ((rd64(buf, o) & 0xFF_FFFF_FFFF) << 4, (rd64(buf, o + 8) & 0xFF_FFFF_FFFF) << 4, rd64(buf, o + 16) & 0xFFF_FFFF_FFFF, buf[o + 5])
        } else if let Some(o) = get(alt) {
            ((rd32(buf, o + 4) as u64) << 4, (rd32(buf, o) as u64) << 4, rd64(buf, o + 8) & 0xFFFF_FFFF_FFFF, buf[o + 0xE])
        } else {
            bail!("entry {e} has no location");
        };
        let cipher = match get(cipher) {
            Some(o) => {
                let (key, alg) = (rd32(buf, o), rd16(buf, o + 4));
                ensure!(alg == 0x11, "entry {e}: file cipher alg 0x{alg:X} is not known");
                Some(Cipher { key, iv: buf[o + 6..o + 22].try_into().unwrap(), stripes: std::array::from_fn(|i| rd64(buf, o + 0x18 + i * 8)) })
            }
            None => None,
        };
        let (chunks, chunk_fmt) = match get(chunks) {
            Some(o) => {
                let (rel, n, fmt) = (rd32(buf, o) as usize, rd16(buf, o + 4) as usize, buf[o + 7]);
                let t = o + rel;
                ensure!(t + n * 8 <= buf.len(), "entry {e}: chunk table out of range");
                ((0..n).map(|k| chunk_desc(rd64(buf, t + k * 8), fmt)).collect::<Result<_>>()?, fmt)
            }
            None => (Vec::new(), 0),
        };
        entries.push(Entry {
            name: get(name).map(|o| rd64(buf, o)).unwrap_or(e as u64),
            hash32: get(hash32).map(|o| rd32(buf, o)),
            ty: (ty != 0xFF).then_some(ty),
            offset,
            stored,
            size,
            cipher,
            chunks,
            chunk_fmt,
            digest: get(digest).map(|o| rd64(buf, o)),
            virt,
        });
    }
    Ok((entries, cols.iter().map(|c| (c.0, c.1, c.3)).collect(), raws))
}
