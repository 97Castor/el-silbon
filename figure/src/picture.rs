//! Our two pictures in the form of two of the game's own: the same size, format, tiling and pieces, read from the
//! player's texture store. Only that store's tables are read. The layout of a store is in vicerpf's docs/FORMAT.md
//! ("Texture stores"), the tiling in vicerpf/platform.rs.
use crate::platform::{Place, XBOX_SERIES};
use crate::store::Image;
use anyhow::{bail, ensure, Context, Result};
use block_compression::{encode::compress_rgba8, BC7Settings, CompressionVariant as Bc};
use rayon::prelude::*;
use std::io::{Read, Seek, SeekFrom, Write};
use std::path::Path;

/// How the game stores one of its pictures.
pub struct Form {
    pub desc: [u32; 4],
    /// Where each of its stored pieces starts in the bytes of all its levels.
    starts: Vec<u64>,
}

/// An opaque picture: RGBA, 8 bits each.
#[derive(Clone)]
pub struct Pixels {
    pub width: usize,
    pub height: usize,
    pub px: Vec<u8>,
}

fn vstart(word: u64) -> u64 {
    (word >> 18) & 0x3_FFFF_F000
}

/// The form of the picture `name` in the store at `path`, or None when it is not there.
pub fn form(path: &Path, name: u64) -> Result<Option<Form>> {
    let mut f = std::fs::File::open(path)?;
    let mut read = |at: u64, len: usize| -> Result<Vec<u8>> {
        f.seek(SeekFrom::Start(at))?;
        let mut b = vec![0; len];
        f.read_exact(&mut b).context("the texture store is cut short")?;
        Ok(b)
    };
    let word = |b: &[u8], o: usize| u32::from_le_bytes(b[o..o + 4].try_into().unwrap());
    let head = read(0, 16)?;
    ensure!(head.starts_with(b"RDS5"), "not a texture store of the kind expected");
    let words: Vec<u64> = read(16, 8 * word(&head, 4) as usize)?.chunks_exact(8).map(|b| u64::from_le_bytes(b.try_into().unwrap())).collect();
    let at = (words.first().context("a texture store without pieces")? & 0xFFFF_FFFF) << 8;
    let index = read(at, 16)?;
    ensure!(index.starts_with(b"ETPF"), "the texture store has no index");
    let count = word(&index, 8) as usize;
    let table = read(at + 16, 24 * count)?;
    let Some(i) = table[16 * count..].chunks_exact(8).position(|b| b == name.to_le_bytes()) else { return Ok(None) };
    let desc = [0, 4, 8, 12].map(|o| word(&table, 16 * i + o));
    let (_, _, total) = layout(&desc)?;
    let from = ((desc[2] & 0x1F_FFFF) as u64) << 12;
    let starts: Vec<u64> = words[1..].iter().map(|&w| vstart(w)).filter(|v| (from..from + total).contains(v)).map(|v| v - from).collect();
    ensure!(starts.first() == Some(&0) && words[1..].iter().any(|&w| vstart(w) == from + total), "the pieces of the game's own picture are not as expected");
    Ok(Some(Form { desc, starts }))
}

/// Where the levels of the picture described by `desc` go: their places, the tile's pattern and the bytes of them all.
fn layout(desc: &[u32; 4]) -> Result<(Vec<Place>, &'static str, u64)> {
    let [d0, d1, ..] = *desc;
    let pf = XBOX_SERIES.stores;
    let format = (pf.format)(((d1 & 0x3FF) >> 3) as u8);
    ensure!((d1 >> 10) & 0x7FF == 0, "the game's own picture is several in one");
    let bytes = format.bytes.with_context(|| format!("the game's own picture is of the format {}, which is not known here", format.dxgi))?;
    let tiling = (pf.tiling)(((d1 >> 24) & 0xF) as u8).context("the game's own picture is tiled in a way not known here")?;
    let pat = (tiling.pattern)(bytes, format.block).context("no tile pattern for the game's own picture")?;
    let (places, total) = (tiling.mips)(pat, bytes as u64, if format.block { 4 } else { 1 }, (d0 & 0x3FFF) + 1, ((d0 >> 14) & 0x3FFF) + 1, (d0 >> 28) + (d1 & 7)).context("the levels of the game's own picture are not as expected")?;
    Ok((places, pat, total))
}

pub fn read_png(bytes: &[u8]) -> Result<Pixels> {
    let mut dec = png::Decoder::new(std::io::Cursor::new(bytes));
    dec.set_transformations(png::Transformations::EXPAND | png::Transformations::STRIP_16);
    let mut r = dec.read_info()?;
    let mut buf = vec![0; r.output_buffer_size().context("the picture is too large")?];
    let info = r.next_frame(&mut buf)?;
    let px = match info.color_type {
        png::ColorType::Rgb => buf[..info.buffer_size()].chunks_exact(3).flat_map(|p| [p[0], p[1], p[2], 255]).collect(),
        c => bail!("the picture is {c:?}, not RGB"),
    };
    Ok(Pixels { width: info.width as usize, height: info.height as usize, px })
}

/// Half the size, each pixel the average of four.
fn half(p: &Pixels) -> Pixels {
    let (w, h) = ((p.width / 2).max(1), (p.height / 2).max(1));
    let mut px = vec![0; w * h * 4];
    px.par_chunks_exact_mut(w * 4).enumerate().for_each(|(y, row)| {
        for x in 0..w {
            for c in 0..4 {
                let at = |dx: usize, dy: usize| p.px[((2 * y + dy).min(p.height - 1) * p.width + (2 * x + dx).min(p.width - 1)) * 4 + c] as u32;
                row[x * 4 + c] = ((at(0, 0) + at(1, 0) + at(0, 1) + at(1, 1) + 2) / 4) as u8;
            }
        }
    });
    Pixels { width: w, height: h, px }
}

/// The picture in the format `dxgi`: its blocks (or pixels), row by row.
fn encode(dxgi: u32, p: &Pixels) -> Result<Vec<u8>> {
    let bc = match dxgi {
        27..=32 => return Ok(p.px.clone()),
        87..=93 => return Ok(p.px.chunks_exact(4).flat_map(|c| [c[2], c[1], c[0], c[3]]).collect()),
        70..=72 => Bc::BC1,
        76..=78 => Bc::BC3,
        79..=80 => Bc::BC4,
        82..=83 => Bc::BC5,
        97..=99 => Bc::BC7(BC7Settings::opaque_fast()),
        d => bail!("the game's own picture is of the format {d}, which cannot be written here"),
    };
    let (w, h) = (p.width.next_multiple_of(4), p.height.next_multiple_of(4));
    let px: Vec<u8> = (0..w * h).flat_map(|i| {
        let o = ((i / w).min(p.height - 1) * p.width + (i % w).min(p.width - 1)) * 4;
        p.px[o..o + 4].iter().copied()
    }).collect();
    let mut out = vec![0; bc.blocks_byte_size(w as u32, h as u32)];
    let strip = bc.blocks_byte_size(w as u32, 16);
    out.par_chunks_mut(strip).zip(px.par_chunks(w * 4 * 16)).for_each(|(o, p)| compress_rgba8(bc, p, o, w as u32, (p.len() / (w * 4)) as u32, w as u32 * 4));
    Ok(out)
}

/// Puts a level's elements, row by row in `elems`, where the tiles of `p` have them in `stored`.
fn tile(stored: &mut [u8], p: &Place, pat: &str, size: usize, elems: &[u8]) {
    let (w, h, ox, oy) = (p.w as usize, p.h as usize, p.ox as usize, p.oy as usize);
    let xs = pat.bytes().filter(|&c| c == b'x').count();
    let (tw, th) = (1usize << xs, 1usize << (pat.len() - xs));
    let across = (p.pw as usize).div_ceil(tw);
    let places: Vec<(usize, usize)> = (0..1usize << pat.len()).map(|i| {
        let (mut x, mut y, mut nx, mut ny) = (0, 0, 0, 0);
        for (bit, c) in pat.bytes().enumerate() {
            let on = i >> bit & 1;
            if c == b'x' { x |= on << nx; nx += 1 } else { y |= on << ny; ny += 1 }
        }
        (x, y)
    }).collect();
    for (i, to) in stored.chunks_exact_mut(size).enumerate() {
        let (k, (lx, ly)) = (i / places.len(), places[i % places.len()]);
        let (x, y) = (k % across * tw + lx, k / across * th + ly);
        if (ox..ox + w).contains(&x) && (oy..oy + h).contains(&y) {
            let from = ((y - oy) * w + x - ox) * size;
            to.copy_from_slice(&elems[from..from + size]);
        }
    }
}

/// The picture as the game would store it in the place of the one that has this form.
pub fn pack(form: &Form, picture: &Pixels) -> Result<Image> {
    let (places, pat, total) = layout(&form.desc)?;
    let (w, h) = ((form.desc[0] & 0x3FFF) as usize + 1, ((form.desc[0] >> 14) & 0x3FFF) as usize + 1);
    let mut level = picture.clone();
    while level.width > w && level.height > h {
        level = half(&level);
    }
    ensure!((level.width, level.height) == (w, h), "the game's own picture is {w} x {h}, which ours cannot be made into");
    let dxgi = (form.desc[1] & 0x3FF) >> 3;
    let size = (XBOX_SERIES.stores.format)(dxgi as u8).bytes.context("no size")?;
    let mut stored = vec![0; total as usize];
    for (i, p) in places.iter().enumerate() {
        if i > 0 {
            level = half(&level);
        }
        let elems = encode(dxgi, &level)?;
        ensure!(elems.len() == (p.w * p.h) as usize * size, "level {i} came out as {} bytes", elems.len());
        tile(&mut stored[p.off as usize..(p.off + p.len) as usize], p, pat, size, &elems);
    }
    let ends = form.starts[1..].iter().copied().chain([total]);
    let packed: Vec<Vec<u8>> = form.starts.iter().copied().zip(ends).collect::<Vec<_>>().into_par_iter().map(|(a, b)| {
        let mut z = flate2::write::ZlibEncoder::new(Vec::new(), flate2::Compression::best());
        z.write_all(&stored[a as usize..b as usize])?;
        Ok(z.finish()?)
    }).collect::<Result<_>>()?;
    let (mut chunks, mut data) = (Vec::new(), Vec::new());
    for (start, z) in form.starts.iter().zip(packed) {
        let pad = z.len().next_multiple_of(256) - z.len();
        chunks.push([start >> 12, data.len() as u64, 8, pad as u64]);
        data.extend(z);
        data.resize(data.len() + pad, 0);
    }
    Ok(Image { desc: form.desc, pages: total >> 12, chunks, data })
}

/// The average colour.
pub fn average(p: &Pixels) -> [u8; 3] {
    [0, 1, 2].map(|c| (p.px.chunks_exact(4).map(|p| p[c] as u64).sum::<u64>() / (p.px.len() as u64 / 4)) as u8)
}

#[cfg(test)]
pub(crate) mod tests {
    use super::*;

    /// Where the pieces of a picture start when its three largest levels have one each, and the bytes of them all.
    pub(crate) fn pieces(desc: &[u32; 4]) -> (Vec<u64>, u64) {
        let (places, _, total) = layout(desc).unwrap();
        ([0].into_iter().chain((0..3).rev().map(|i| places[i].off)).collect(), total)
    }

    #[test]
    fn a_tiled_level_has_every_pixel_once() {
        // pixels of 4 bytes, 100 x 70, in tiles of 32 x 32: each is where the pattern puts it
        let desc = [99 | 69 << 14 | 1 << 28, 28 << 3 | 1 << 24, 0, 0];
        let (places, pat, total) = layout(&desc).unwrap();
        let elems: Vec<u8> = (0..7000u32).flat_map(|i| (i + 1).to_le_bytes()).collect();
        let mut stored = vec![0; total as usize];
        tile(&mut stored, &places[0], pat, 4, &elems);
        let at = |x: usize, y: usize| {
            let (mut place, mut nx, mut ny) = (0, 0, 0);
            for (bit, c) in pat.bytes().enumerate() {
                if c == b'x' { place |= (x >> nx & 1) << bit; nx += 1 } else { place |= (y >> ny & 1) << bit; ny += 1 }
            }
            let (tw, th) = (1 << nx, 1 << ny);
            let o = 4 * (((y / th) * 100usize.div_ceil(tw) + x / tw) * tw * th + place);
            u32::from_le_bytes(stored[o..o + 4].try_into().unwrap())
        };
        assert!((0..70).all(|y| (0..100).all(|x| at(x, y) == (y * 100 + x) as u32 + 1)));
        assert_eq!(stored.chunks_exact(4).filter(|c| c.iter().any(|&b| b != 0)).count(), 7000);
    }

    #[test]
    fn a_picture_of_another_shape_is_refused() {
        let form = Form { desc: [255 | 255 << 14 | 6 << 28, 3 | 99 << 3 | 1 << 24, 0, 0], starts: vec![0] };
        let p = |width, height| Pixels { width, height, px: vec![9; width * height * 4] };
        assert!(pack(&form, &p(512, 256)).is_err() && pack(&form, &p(128, 128)).is_err());
        assert_eq!(pack(&form, &p(512, 512)).unwrap().pages, 0x16);
    }
}
