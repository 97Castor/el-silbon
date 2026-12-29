//! The game's list files (`.zmt`) and a ped's kits (`.zkit`), as far as one new ped has to be named in them.
//! From vicerpf 0.17.0, src/newped.rs (Copyright (c) 2026 Ethan Aldrich, MIT, see NOTICE.md), less what was not needed.
use crate::hash::{joaat, name64};
use crate::{psin::Dict, pso};
use anyhow::{bail, ensure, Context, Result};
use std::collections::HashSet;

/// The new names of the ped.
pub struct Names {
    pub piece: String,
    pub picture: String,
}

/// The joaat hash in the child `tag` of a kit's record, written as 0x and hex digits or as the name itself.
fn kit_hash(n: roxmltree::Node, tag: &str) -> Option<u32> {
    let t = n.children().find(|c| c.has_tag_name(tag))?.text()?;
    t.strip_prefix("0x").map_or(Some(joaat(t)), |h| u32::from_str_radix(h, 16).ok())
}

/// Two rows every ped can use, whose pictures are one colour: a flat bump picture, and a mask that is rough all over and
/// takes no light away. A body with no mask at all is drawn black where the sun does not reach it.
pub const FLAT_MASK: u64 = 0x35F3_47B6_9EB6_AC27;

/// The bytes of a ped's record, and of a place and a row in the table of outfits.
const RECORD: usize = 0x180;

const PLACE: usize = 24;

const ROW: usize = 0x20;

fn r32(d: &[u8], at: usize) -> Result<u32> {
    Ok(u32::from_le_bytes(d.get(at..at + 4).context("a value past the end of the file")?.try_into()?))
}

fn r64(d: &[u8], at: usize) -> Result<u64> {
    Ok(u64::from_le_bytes(d.get(at..at + 8).context("a value past the end of the file")?.try_into()?))
}

pub fn put(d: &mut [u8], at: usize, b: &[u8]) {
    d[at..at + b.len()].copy_from_slice(b);
}

/// The blocks of a PSIN file: type, offset and length. The table is 16 bytes a block from +8 (type, length, 8 bytes
/// 0xAA), then the blocks, each on 16 bytes.
struct Blocks(Vec<(u32, usize, usize)>);

impl Blocks {
    fn of(d: &[u8]) -> Result<Blocks> {
        ensure!(d.get(..4) == Some(b"PSIN"), "not a PSIN file");
        let end = u32::from_be_bytes(d.get(4..8).context("cut off")?.try_into()?) as usize;
        ensure!(end <= d.len(), "cut off");
        let mut list = Vec::new();
        while let Some(h) = d[..end].get(8 + 16 * list.len()..24 + 16 * list.len()).filter(|h| h[8..] == [0xAA; 8]) {
            list.push((r32(h, 0)?, 0, r32(h, 4)? as usize));
        }
        let mut at = (8 + 16 * list.len()).next_multiple_of(16);
        for b in &mut list {
            b.1 = at;
            at = at.checked_add(b.2).filter(|&e| e <= end).context("a block past the end of the file")?.next_multiple_of(16);
        }
        Ok(Blocks(list))
    }

    /// The offset of the `len` bytes a reference points at: the block's number from 1 in the low 20 bits, then the
    /// offset in it.
    fn at(&self, r: u64, len: usize) -> Result<usize> {
        let b = ((r & 0xF_FFFF) as usize).checked_sub(1).and_then(|n| self.0.get(n)).context("a reference to a block the file does not have")?;
        let o = (r >> 20) as usize;
        ensure!(o.checked_add(len).is_some_and(|e| e <= b.2), "a reference past the end of its block");
        Ok(b.1 + o)
    }

    /// The only block of the type `ty`: its number from 0.
    fn only(&self, ty: u32) -> Result<usize> {
        let mut of = (0..self.0.len()).filter(|&i| self.0[i].0 == ty);
        match (of.next(), of.next()) {
            (Some(i), None) => Ok(i),
            _ => bail!("the file does not have one block of the type 0x{ty:08X}"),
        }
    }
}

/// Puts `bytes` at `at` in the block `n`, the last one, and drops `cut` bytes there. The lengths in the header follow.
fn splice(d: &mut Vec<u8>, blocks: &Blocks, n: usize, at: usize, cut: usize, bytes: &[u8]) -> Result<()> {
    let (_, start, len) = blocks.0[n];
    ensure!(n + 1 == blocks.0.len(), "the block to change is not the last one");
    let end = u32::from_be_bytes(d[4..8].try_into()?) as usize;
    ensure!(start + len == end, "the last block does not end where the file's data ends");
    let len = len - cut + bytes.len();
    ensure!(len.is_multiple_of(16), "a block of {len} bytes");
    d.splice(at..at + cut, bytes.iter().copied());
    put(d, 8 + 16 * n + 4, &u32::try_from(len)?.to_le_bytes());
    put(d, 4, &u32::try_from(start + len)?.to_be_bytes());
    Ok(())
}

/// The records of a ped list (`metapeds.zmt`): where the block starts and how many it has.
fn records(d: &[u8]) -> Result<(Blocks, usize, usize, usize)> {
    let b = Blocks::of(d)?;
    let n = b.only(0xEB66_D086)?;
    let (_, at, len) = b.0[n];
    ensure!(len.is_multiple_of(RECORD), "a ped list of another make");
    Ok((b, n, at, len / RECORD))
}

/// The record of the ped `name` in a ped list.
pub fn record<'a>(d: &'a [u8], name: &str) -> Result<Option<&'a [u8]>> {
    let (_, _, at, n) = records(d)?;
    Ok(d[at..at + n * RECORD].chunks_exact(RECORD).find(|r| r[..8] == name64(name).to_le_bytes()))
}

/// The donor's record as the ped `name`'s: its name64 and its joaat, twice, then the donor's fields.
pub fn renamed(record: &[u8], donor: &str, name: &str) -> Result<Vec<u8>> {
    let (old, new) = (joaat(donor).to_le_bytes(), joaat(name).to_le_bytes());
    ensure!(record[8..12] == old && record[12..16] == old, "the record of {donor} does not start with its name");
    let mut r = record.to_vec();
    put(&mut r, 0, &name64(name).to_le_bytes());
    put(&mut r, 8, &new);
    put(&mut r, 12, &new);
    Ok(r)
}

/// The ped list `d` with `record` as its last one; with `alone` as its only one.
pub fn listed(d: &[u8], record: &[u8], alone: bool) -> Result<Vec<u8>> {
    let (b, n, at, count) = records(d)?;
    let kept = if alone { 0 } else { count };
    let mut out = d.to_vec();
    splice(&mut out, &b, n, at + kept * RECORD, (count - kept) * RECORD, record)?;
    // the array in the root: a reference, then its count and its room
    let root = b.0.first().context("no root")?.1;
    ensure!(b.at(r64(d, root)?, 0)? == at && d.get(root + 8..root + 12) == Some(&[u16::try_from(count)?.to_le_bytes(); 2].concat()[..]), "a ped list of another make");
    put(&mut out, root + 8, &[u16::try_from(kept + 1)?.to_le_bytes(); 2].concat());
    pso::checksum(&mut out);
    Ok(out)
}

/// The table of outfits (`kitped_definitions.zmt`): places of 24 bytes (key, 0, the count twice, a reference to the
/// rows), a power of two of them. A key's place is its low bits, or the next free one.
pub struct Outfits {
    blocks: Blocks,
    places: usize,
    mask: usize,
    /// The block of the head: how many places, how many used.
    head: usize,
}

impl Outfits {
    pub fn of(d: &[u8]) -> Result<Outfits> {
        let blocks = Blocks::of(d)?;
        let (table, head) = (blocks.0[blocks.only(0x100)?], blocks.0[blocks.only(0x890A_CA98)?]);
        let n = r32(d, head.1)? as usize;
        ensure!(n.is_power_of_two() && n * PLACE == table.2, "a table of outfits of another make");
        Ok(Outfits { blocks, places: table.1, mask: n - 1, head: head.1 })
    }

    /// The place of `key`, or the free one it would go to.
    fn place(&self, d: &[u8], key: u32) -> Result<(usize, bool)> {
        for i in 0..=self.mask {
            let at = self.places + ((key as usize + i) & self.mask) * PLACE;
            match r32(d, at)? {
                0 => return Ok((at, false)),
                k if k == key => return Ok((at, true)),
                _ => {}
            }
        }
        bail!("the table of outfits is full")
    }

    /// The rows of `key`.
    pub fn rows<'a>(&self, d: &'a [u8], key: u32) -> Result<Option<&'a [u8]>> {
        let (at, there) = self.place(d, key)?;
        if !there {
            return Ok(None);
        }
        let n = r32(d, at + 8)? as usize * ROW;
        let o = self.blocks.at(r64(d, at + 16)?, n)?;
        Ok(Some(&d[o..o + n]))
    }
}

/// The table of outfits `d` with `rows` as those of the new key `key`.
pub fn dressed(d: &[u8], key: u32, rows: &[u8]) -> Result<Vec<u8>> {
    let t = Outfits::of(d)?;
    let (at, there) = t.place(d, key)?;
    ensure!(!there, "the table of outfits already has 0x{key:08X}");
    let last = t.blocks.0.len() - 1;
    let (ty, start, len) = t.blocks.0[last];
    ensure!(ty == 0xA5EA_6310, "the last block of the table of outfits is not of its rows");
    ensure!(len + rows.len() <= 0x10_0000, "the last block of the table of outfits is full");
    let used = r32(d, t.head + 4)?;
    // the game's own table is 2/3 full; it looks from place to place, so some have to stay free
    ensure!((used as usize + 1) * 8 <= (t.mask + 1) * 7, "the table of outfits is full");
    let mut out = d.to_vec();
    let n = u32::try_from(rows.len() / ROW)?;
    put(&mut out, at, &[key, 0, n, n].map(u32::to_le_bytes).concat());
    put(&mut out, at + 16, &((len as u64) << 20 | (last as u64 + 1)).to_le_bytes());
    put(&mut out, t.head + 4, &(used + 1).to_le_bytes());
    splice(&mut out, &t.blocks, last, start + len, 0, rows)?;
    pso::checksum(&mut out);
    Ok(out)
}

/// A table of a list of assets (METAPED_ASSETS): groups of 16 tag bytes (0x80 is a free one) and 16 rows. A key's
/// group is by its bits from 7 on, its tag the low 7; when the group is full it goes to another.
struct Rows {
    /// Where the table's groups and count are in the root.
    root: usize,
    at: usize,
    groups: usize,
    size: usize,
}

/// The tables of a list of assets: the pieces, then the colour, normal and mask pictures. A fifth is not known.
fn assets(d: &[u8]) -> Result<Vec<Rows>> {
    let b = Blocks::of(d)?;
    let root = b.0[b.only(0x1EDE_E47E)?].1;
    let mut out = Vec::new();
    for (i, size) in [0x40, 0x60, 0x60, 0x60].into_iter().enumerate() {
        let root = root + 16 * i;
        let groups = r32(d, root)? as usize;
        ensure!(groups == 0 || groups.is_power_of_two(), "a list of assets of another make");
        let at = if groups == 0 { 0 } else { b.at(r64(d, root + 8)?, groups.checked_mul(16 + 16 * size).context("too many groups")?)? };
        out.push(Rows { root, at, groups, size });
    }
    Ok(out)
}

impl Rows {
    /// Every row: where its tag is and where it is.
    fn all(&self) -> impl Iterator<Item = (usize, usize)> + '_ {
        (0..self.groups * 16).map(|i| {
            let g = self.at + i / 16 * (16 + 16 * self.size);
            (g + i % 16, g + 16 + i % 16 * self.size)
        })
    }

    fn find(&self, d: &[u8], key: u64) -> Option<usize> {
        self.all().find(|&(t, r)| d[t] < 0x80 && d[r..r + 8] == key.to_le_bytes()).map(|x| x.1)
    }
}

/// The list of assets `d` with nothing but the row of `old` in the table `table`, once for each of the names `new`.
/// `change` is given the row and the number of its new name: every name in it is for `change`.
pub fn own_assets(d: &[u8], table: usize, old: u64, new: &[u64], change: impl Fn(&mut [u8], usize) -> Result<()>) -> Result<Option<Vec<u8>>> {
    let tables = assets(d)?;
    let t = &tables[table];
    let Some(at) = t.find(d, old) else { return Ok(None) };
    let mut out = d.to_vec();
    for t in &tables {
        for (tag, r) in t.all() {
            out[tag] = 0x80;
            out[r..r + t.size].fill(0);
        }
        put(&mut out, t.root + 4, &0u32.to_le_bytes());
    }
    for (i, &name) in new.iter().enumerate() {
        let mut row = d[at..at + t.size].to_vec();
        change(&mut row, i)?;
        ensure!(row[..8] == name.to_le_bytes(), "the row does not have its new name");
        add_row(&mut out, t, name, &row)?;
    }
    pso::checksum(&mut out);
    Ok(Some(out))
}

/// Puts `row`, that of the key `new`, in the table `t` of `d`, in the first free place of its group.
fn add_row(d: &mut [u8], t: &Rows, new: u64, row: &[u8]) -> Result<()> {
    let g = t.at + ((new >> 7) as usize & (t.groups - 1)) * (16 + 16 * t.size);
    let i = (0..16).find(|&i| d[g + i] == 0x80).context("a group of the list of assets is full")?;
    d[g + i] = (new & 0x7F) as u8;
    put(d, g + 16 + i * t.size, row);
    let rows = r32(d, t.root + 4)? + 1;
    put(d, t.root + 4, &rows.to_le_bytes());
    Ok(())
}

/// Gives `d`, which `own_assets` made of the list `stock`, a row for the bump picture `new` too. The game's rows of those
/// are all the same but for their key, so it is the first one of `stock` with its key changed.
pub fn with_bumps(d: &mut [u8], stock: &[u8], new: u64) -> Result<()> {
    let t = &assets(stock)?[2];
    let at = t.all().find(|&(tag, _)| stock[tag] < 0x80).context("the list of pictures has none of bumps")?.1;
    let old = &stock[at..at + t.size];
    let (row, times) = swapped(old, &[(old[..8].to_vec(), new.to_le_bytes().to_vec())]);
    ensure!(times == [2], "the row of a picture of bumps is of another make");
    add_row(d, t, new, &row)?;
    pso::checksum(d);
    Ok(())
}

/// Every `from` in `d` as the `to` beside it, in one pass, so nothing new is changed again. Gives how often each was there.
pub fn swapped(d: &[u8], pairs: &[(Vec<u8>, Vec<u8>)]) -> (Vec<u8>, Vec<usize>) {
    let (mut out, mut times, mut i) = (d.to_vec(), vec![0; pairs.len()], 0);
    while i < d.len() {
        match pairs.iter().position(|(f, _)| d[i..].starts_with(f)) {
            Some(p) => {
                put(&mut out, i, &pairs[p].1);
                times[p] += 1;
                i += pairs[p].0.len();
            }
            None => i += 1,
        }
    }
    (out, times)
}

fn hex(b: &[u8]) -> String {
    b.iter().map(|b| format!("{b:02x}")).collect()
}

/// The names in a ped's kits (`.zkit`, as its XML).
#[derive(Debug, Default, PartialEq)]
pub struct Kits {
    /// The joaat of each kit, and of each outfit made of them.
    pub kits: Vec<u32>,
    pub outfits: Vec<u32>,
    /// The name64 of each piece, and of the pictures on them.
    pub pieces: Vec<u64>,
    pub colours: Vec<u64>,
    pub normals: Vec<u64>,
    pub masks: Vec<u64>,
}

impl Kits {
    pub fn of(xml: &str) -> Result<Kits> {
        let doc = roxmltree::Document::parse(xml).context("the kit's XML")?;
        let keys = |ty: &str| {
            let mut out = Vec::new();
            for k in doc.descendants().filter(|n| n.attribute("type") == Some(ty)).filter_map(|n| kit_hash(n, "_0x65121749")) {
                if k != 0 && !out.contains(&k) {
                    out.push(k);
                }
            }
            out
        };
        let names = |tag: &str| {
            let mut out = Vec::new();
            for t in doc.descendants().filter(|n| n.has_tag_name(tag)).filter_map(|n| n.text()) {
                // the 8 bytes as they are in the file
                if let Some(v) = u64::from_str_radix(t, 16).ok().filter(|_| t.len() == 16).map(u64::swap_bytes).filter(|&v| v != 0 && !out.contains(&v)) {
                    out.push(v);
                }
            }
            out
        };
        Ok(Kits { kits: keys("_0xF795E8BA"), outfits: keys("_0xA9D57751"), pieces: names("_0x41ACF8EB"), colours: names("_0xEAD733FC"), normals: names("_0xD689B17F"), masks: names("_0x9D1000D8") })
    }
}

/// A ped's kits `d` with names of their own. `look`: the pieces are not the donor's, so its bump and mask pictures,
/// which are painted for its own body, make way for this picture of bumps and this mask. Gives the kits and the pairs
/// of keys that changed.
#[allow(clippy::type_complexity)]
pub fn own_kits(d: &[u8], k: &Kits, name: &str, names: &Names, look: Option<[u64; 2]>) -> Result<(Vec<u8>, Vec<(Vec<u8>, Vec<u8>)>)> {
    let mut keys: Vec<(u32, u32)> = k.kits.iter().enumerate().map(|(i, &o)| (o, joaat(&format!("{name}_kit_{i}")))).collect();
    keys.extend(k.outfits.iter().enumerate().map(|(i, &o)| (o, joaat(&format!("{name}_outfit_{i}")))));
    let distinct: HashSet<u32> = keys.iter().flat_map(|k| [k.0, k.1]).collect();
    ensure!(distinct.len() == 2 * keys.len(), "two of the kits' names have one hash: use another name than {name}");
    let mut long: Vec<(u64, u64)> = vec![(k.pieces[0], name64(&names.piece))];
    long.extend(k.colours.iter().map(|&c| (c, name64(&names.picture))));
    if let Some([bumps, mask]) = look {
        long.extend(k.normals.iter().map(|&p| (p, bumps)).chain(k.masks.iter().map(|&p| (p, mask))));
    }
    let keys: Vec<(Vec<u8>, Vec<u8>)> = keys.iter().map(|k| (k.0.to_le_bytes().to_vec(), k.1.to_le_bytes().to_vec())).collect();
    let all: Vec<_> = long.iter().map(|k| (k.0.to_le_bytes().to_vec(), k.1.to_le_bytes().to_vec())).chain(keys.iter().cloned()).collect();
    let (out, times) = swapped(d, &all);
    ensure!(times.iter().all(|&n| n > 0), "a name of the kits is not in their file as it is");
    Ok((out, keys))
}

/// The XML of kits with the names changed as `own_kits` changes them, to check its result against.
pub fn kits_xml(xml: &str, old: &[u8], new: &[u8], k: &Kits, name: &str, names: &Names, look: Option<[u64; 2]>) -> Result<bool> {
    let mut want = xml.to_string();
    for (i, o) in k.kits.iter().enumerate() {
        want = want.replace(&format!("0x{o:08X}<"), &format!("0x{:08X}<", joaat(&format!("{name}_kit_{i}"))));
    }
    for (i, o) in k.outfits.iter().enumerate() {
        want = want.replace(&format!("0x{o:08X}<"), &format!("0x{:08X}<", joaat(&format!("{name}_outfit_{i}"))));
    }
    let mut text = |o: u64, n: u64| want = want.replace(&hex(&o.to_le_bytes()), &hex(&n.to_le_bytes()));
    text(k.pieces[0], name64(&names.piece));
    k.colours.iter().for_each(|&c| text(c, name64(&names.picture)));
    if let Some([bumps, mask]) = look {
        k.normals.iter().for_each(|&p| text(p, bumps));
        k.masks.iter().for_each(|&p| text(p, mask));
    }
    ensure!(old.len() == new.len(), "the kits changed their length");
    let got = pso::to_xml(new, new.len() as u64, &Dict(&|_| None))?.context("the kits are not PSO data")?;
    Ok(got == want)
}

/// The piece `d` of `old` as one of `new`: the joaat of its name, its name in text, and the picture it is painted with.
pub fn own_piece(d: &[u8], old: &str, new: &str, pictures: &[u64], picture: u64) -> Result<(Vec<u8>, u64)> {
    let (was, text) = (format!("{old}.#dr\0"), format!("{new}.#dr"));
    ensure!(text.len() < was.len(), "the name {new} is longer than {old}: use a shorter one");
    let mut to = text.into_bytes();
    to.resize(was.len(), 0);
    // the hash array of a dictionary of drawables, at +0x20
    let at = (r64(d, 0x20)? & 0xFFF_FFFF) as usize;
    ensure!(r32(d, at)? == joaat(old), "the piece is not {old}: a body has to keep the name of the piece it was made with");
    let painted: Vec<u64> = pictures.iter().copied().filter(|p| d.windows(8).any(|w| w == p.to_le_bytes())).collect();
    let [from] = painted[..] else { bail!("{old} names {} of the pictures of its ped, not one", painted.len()) };
    let (mut out, times) = swapped(d, &[(from.to_le_bytes().to_vec(), picture.to_le_bytes().to_vec()), (was.into_bytes(), to)]);
    ensure!(times == [1, 1], "{old} has its picture {} times and its name {} times, not once", times[0], times[1]);
    put(&mut out, at, &joaat(new).to_le_bytes());
    Ok((out, from))
}

/// The outfits `rows` of `dress` with the new keys of its kits.
pub fn own_rows(rows: &[u8], keys: &[(Vec<u8>, Vec<u8>)], dress: &str) -> Result<Vec<u8>> {
    ensure!(rows.chunks_exact(ROW).all(|r| keys.iter().any(|k| r[4..8] == k.0[..])), "an outfit of {dress} is made of a kit that is not in its kits: use another donor");
    Ok(swapped(rows, keys).0)
}

#[cfg(test)]
pub(crate) mod tests {
    use super::*;

    /// A PSIN file of these blocks, with a checksum at its end.
    pub(crate) fn psin(blocks: &[(u32, Vec<u8>)]) -> Vec<u8> {
        let mut d = b"PSIN\0\0\0\0".to_vec();
        for (ty, b) in blocks {
            d.extend(ty.to_le_bytes());
            d.extend((b.len() as u32).to_le_bytes());
            d.extend([0xAA; 8]);
        }
        for (_, b) in blocks {
            d.resize(d.len().next_multiple_of(16), 0);
            d.extend(b);
        }
        let end = d.len() as u32;
        put(&mut d, 4, &end.to_be_bytes());
        d.extend(b"PSCHabcdefghijkl");
        d.extend(b"CHKS\0\0\0\x14\0\0\0\0\0\0\0\0\x79\x70\0\0");
        pso::checksum(&mut d);
        d
    }

    fn sealed(d: &[u8]) -> bool {
        let mut s = d.to_vec();
        pso::checksum(&mut s);
        s == d
    }

    pub(crate) fn peds(names: &[&str]) -> Vec<u8> {
        let n = (names.len() as u16).to_le_bytes();
        let root = [&2u64.to_le_bytes()[..], &n, &n, &[0; 4]].concat();
        let list = names.iter().flat_map(|n| [&name64(n).to_le_bytes()[..], &joaat(n).to_le_bytes(), &joaat(n).to_le_bytes(), &[n.len() as u8; RECORD - 16]].concat()).collect();
        psin(&[(0xDD77_771E, root), (0xEB66_D086, list)])
    }

    #[test]
    fn a_ped_list_gets_the_new_ped() {
        let stock = peds(&["one", "three", "fifteen"]);
        let r = renamed(record(&stock, "three").unwrap().unwrap(), "three", "mine").unwrap();
        let alone = listed(&stock, &r, true).unwrap();
        // the same file as one written with that ped alone, but for its other fields
        let mut want = peds(&["mine"]);
        let at = records(&want).unwrap().2;
        want[at + 16..at + RECORD].fill(5);
        pso::checksum(&mut want);
        assert_eq!(alone, want);
        let r = renamed(record(&stock, "one").unwrap().unwrap(), "one", "two").unwrap();
        let both = listed(&alone, &r, false).unwrap();
        assert!(sealed(&both));
        assert_eq!(records(&both).unwrap().3, 2);
        assert!(record(&both, "mine").unwrap().is_some() && record(&both, "two").unwrap().is_some() && record(&both, "one").unwrap().is_none());
        assert!(renamed(record(&stock, "one").unwrap().unwrap(), "three", "x").is_err());
    }

    /// A table of 8 places with `keys`, each with one row of its number.
    pub(crate) fn outfits(keys: &[u32]) -> Vec<u8> {
        let (mut places, mut rows) = (vec![0u8; 8 * PLACE], Vec::new());
        for (i, k) in keys.iter().enumerate() {
            let at = (0..8).map(|s| ((*k as usize + s) & 7) * PLACE).find(|&a| places[a..a + 4] == [0; 4]).unwrap();
            put(&mut places, at, &[*k, 0, 1, 1].map(u32::to_le_bytes).concat());
            put(&mut places, at + 16, &((rows.len() as u64) << 20 | 3).to_le_bytes());
            rows.extend([i as u8 + 1; ROW]);
        }
        let head = [&8u32.to_le_bytes()[..], &(keys.len() as u32).to_le_bytes(), &1u64.to_le_bytes()].concat();
        psin(&[(0x100, places), (0x890A_CA98, head), (0xA5EA_6310, rows)])
    }

    #[test]
    fn the_table_of_outfits_gets_the_new_peds_rows() {
        // 0x11 and 0x19 share a place with 0x21, so it goes to the third one
        let stock = outfits(&[0x11, 0x19, 0x14]);
        let new = dressed(&stock, 0x21, &[9; 2 * ROW]).unwrap();
        assert!(sealed(&new));
        let t = Outfits::of(&new).unwrap();
        assert_eq!(t.rows(&new, 0x21).unwrap().unwrap(), [9; 2 * ROW]);
        for (i, k) in [0x11, 0x19, 0x14].into_iter().enumerate() {
            assert_eq!(t.rows(&new, k).unwrap().unwrap(), [i as u8 + 1; ROW]);
        }
        assert_eq!(r32(&new, t.head + 4).unwrap(), 4);
        assert!(t.rows(&new, 0x22).unwrap().is_none());
        assert!(dressed(&new, 0x21, &[9; ROW]).is_err());
        let full = [0x31, 0x32, 0x33].iter().fold(new, |d, &k| dressed(&d, k, &[1; ROW]).unwrap());
        assert!(dressed(&full, 0x34, &[1; ROW]).unwrap_err().to_string().contains("full"));
    }

    /// A list of assets whose table `table` has these rows, in two groups; the others are empty.
    fn asset_list(table: usize, size: usize, keys: &[u64]) -> Vec<u8> {
        let group = 16 + 16 * size;
        let mut rows = vec![0u8; 2 * group];
        rows[..16].fill(0x80);
        rows[group..group + 16].fill(0x80);
        for k in keys {
            let g = (k >> 7) as usize % 2 * group;
            let s = (0..16).find(|s| rows[g + s] == 0x80).unwrap();
            rows[g + s] = (k & 0x7F) as u8;
            put(&mut rows, g + 16 + s * size, &k.to_le_bytes());
            put(&mut rows, g + 16 + s * size + 32, &k.to_le_bytes());
        }
        let mut root = vec![0u8; 80];
        put(&mut root, 16 * table, &[2, keys.len() as u32].map(u32::to_le_bytes).concat());
        put(&mut root, 16 * table + 8, &1u64.to_le_bytes());
        psin(&[(0x101, rows), (0x1EDE_E47E, root)])
    }

    #[test]
    fn a_list_of_assets_keeps_the_new_rows() {
        for (table, size) in [(0, 0x40), (1, 0x60)] {
            let stock = asset_list(table, size, &[0x1001, 0x1002, 0x1081]);
            // two of the three are in one group
            let names = [0x2093u64, 0x2113, 0x21A4];
            let rename = |row: &mut [u8], i: usize| {
                let (new, times) = swapped(row, &[(0x1002u64.to_le_bytes().to_vec(), names[i].to_le_bytes().to_vec())]);
                assert_eq!(times, [2]);
                put(row, 0, &new);
                Ok(())
            };
            assert_eq!(own_assets(&stock, table, 0x1002, &names[..1], rename).unwrap().unwrap(), asset_list(table, size, &names[..1]));
            assert_eq!(own_assets(&stock, table, 0x1002, &names, rename).unwrap().unwrap(), asset_list(table, size, &names));
            assert!(own_assets(&stock, table, 0x1003, &names, rename).unwrap().is_none());
            assert!(own_assets(&stock, table, 0x1002, &[0x2094], rename).is_err());
        }
    }

    #[test]
    fn a_picture_of_bumps_gets_a_row_like_the_games() {
        let stock = asset_list(2, 0x60, &[0x1001, 0x1002, 0x1081]);
        let mut d = asset_list(2, 0x60, &[]);
        with_bumps(&mut d, &stock, 0x2093).unwrap();
        assert_eq!(d, asset_list(2, 0x60, &[0x2093]));
        assert!(with_bumps(&mut d, &asset_list(1, 0x60, &[0x1001]), 0x2093).unwrap_err().to_string().contains("none of bumps"));
    }

    #[test]
    fn kits_get_names_of_their_own() {
        let xml = "<x><Item><value type=\"_0xF795E8BA\"><_0x65121749>0x00000011</_0x65121749><_0x41ACF8EB hex=\"1\">0100000000000000</_0x41ACF8EB><_0xEAD733FC hex=\"1\">0200000000000000</_0xEAD733FC><_0xD689B17F hex=\"1\">0300000000000000</_0xD689B17F><_0x9D1000D8 hex=\"1\">0000000000000000</_0x9D1000D8></value></Item>\
            <Item><value type=\"_0xA9D57751\"><_0x65121749>0x00000022</_0x65121749></value></Item></x>";
        let k = Kits::of(xml).unwrap();
        assert_eq!(k, Kits { kits: vec![0x11], outfits: vec![0x22], pieces: vec![1], colours: vec![2], normals: vec![3], masks: vec![] });
        let names = Names { piece: "mine_body_full".into(), picture: "mine_colour".into() };
        let k = Kits { kits: vec![0x1111_1111], outfits: vec![0x2222_2222], pieces: vec![0x33; 1], colours: vec![0x44], normals: vec![0x55], masks: vec![0x66] };
        let d = [&[0xFF; 4][..], &0x1111_1111u32.to_le_bytes(), &0x2222_2222u32.to_le_bytes(), &0x33u64.to_le_bytes(), &0x44u64.to_le_bytes(), &0x55u64.to_le_bytes(), &0x66u64.to_le_bytes()].concat();
        let want = |normal: u64, mask: u64| [&[0xFF; 4][..], &joaat("mine_kit_0").to_le_bytes(), &joaat("mine_outfit_0").to_le_bytes(), &name64("mine_body_full").to_le_bytes(), &name64(&names.picture).to_le_bytes(), &normal.to_le_bytes(), &mask.to_le_bytes()].concat();
        assert_eq!(own_kits(&d, &k, "mine", &names, Some([0x99, FLAT_MASK])).unwrap().0, want(0x99, FLAT_MASK));
        assert_eq!(own_kits(&d, &k, "mine", &names, None).unwrap().0, want(0x55, 0x66));
        assert!(own_kits(&d[..12], &k, "mine", &names, None).is_err());
    }

    #[test]
    fn a_piece_gets_its_new_name() {
        let old = "cs_someone_fullbody_ws00_full";
        let piece = |name: &str, picture: u64| {
            let mut d = vec![0u8; 0x100];
            put(&mut d, 0x20, &0x5000_0040u64.to_le_bytes());
            put(&mut d, 0x40, &joaat(name).to_le_bytes());
            put(&mut d, 0x50, &picture.to_le_bytes());
            put(&mut d, 0x60, format!("{name}.#dr").as_bytes());
            d
        };
        assert_eq!(own_piece(&piece(old, 0x77), old, "mine_body_full", &[0x66, 0x77], 0x88).unwrap(), (piece("mine_body_full", 0x88), 0x77));
        let err = |d: &[u8], new: &str| own_piece(d, old, new, &[0x66, 0x77], 0x88).unwrap_err().to_string();
        assert!(err(&piece("other", 0x77), "mine_body_full").contains("the piece is not"));
        assert!(err(&piece(old, 0x99), "mine_body_full").contains("names 0 of the pictures"));
        assert!(err(&piece(old, 0x77), "a_name_that_is_longer_than_the_donors_piece").contains("shorter"));
        assert!(err(&[0; 0x24], "mine_body_full").contains("past the end"));
    }
}
