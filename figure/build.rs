//! Gives ElSilbon.dll a name plate, which Windows shows under Properties, Details: a VERSIONINFO resource, written by hand.
use std::{env, fs, path::Path};

fn wide(text: &str) -> Vec<u8> {
    text.encode_utf16().chain([0]).flat_map(u16::to_le_bytes).collect()
}

fn pad(b: &mut Vec<u8>) {
    b.resize(b.len().next_multiple_of(4), 0);
}

/// Everything in a VERSIONINFO is one of these: its length, its value's length, text or not, its name, its value, its parts.
fn part(name: &str, value: &[u8], text: bool, parts: &[Vec<u8>]) -> Vec<u8> {
    let mut b = vec![0; 6];
    b.extend(wide(name));
    pad(&mut b);
    b.extend(value);
    for p in parts {
        pad(&mut b);
        b.extend(p);
    }
    let sizes = [b.len(), if text { value.len() / 2 } else { value.len() }, usize::from(text)];
    for (i, n) in sizes.into_iter().enumerate() {
        b[2 * i..2 * i + 2].copy_from_slice(&(n as u16).to_le_bytes());
    }
    b
}

fn main() {
    println!("cargo:rerun-if-changed=build.rs");
    let version = env::var("CARGO_PKG_VERSION").unwrap();
    let n: Vec<u32> = version.split('.').map(|v| v.parse().unwrap()).collect();
    let (high, low) = (n[0] << 16 | n[1], n[2] << 16);
    // signature, its version, file version, product version, flags' mask, flags, Windows, a DLL, and nothing more
    let fixed: Vec<u8> = [0xFEEF_04BD, 0x1_0000, high, low, high, low, 0x3F, 0, 0x4_0004, 2, 0, 0, 0].into_iter().flat_map(u32::to_le_bytes).collect();
    let words = [
        ("CompanyName", "97Castor"),
        ("FileDescription", "Puts El Silbon into the player's own copy of the game"),
        ("FileVersion", &version),
        ("LegalCopyright", "MIT licence, https://github.com/97Castor/el-silbon"),
        ("OriginalFilename", "ElSilbon.dll"),
        ("ProductName", "El Silbon"),
        ("ProductVersion", &version),
    ];
    let words: Vec<_> = words.iter().map(|(name, text)| part(name, &wide(text), true, &[])).collect();
    let info = part("VS_VERSION_INFO", &fixed, false, &[
        part("StringFileInfo", &[], true, &[part("040904B0", &[], true, &words)]),
        part("VarFileInfo", &[], true, &[part("Translation", &[0x09, 0x04, 0xB0, 0x04], false, &[])]),
    ]);
    // a .res file: an empty entry, then the one of type 16 (VERSION), number 1, in US English
    let entry = |size: usize, kind: u16, number: u16, language: u16| -> Vec<u8> {
        let mut b: Vec<u8> = [size as u32, 32].into_iter().flat_map(u32::to_le_bytes).collect();
        b.extend([0xFFFF, kind, 0xFFFF, number, 0, 0, 0x30, language, 0, 0, 0, 0].into_iter().flat_map(u16::to_le_bytes));
        b
    };
    let mut res = [entry(0, 0, 0, 0), entry(info.len(), 16, 1, 0x409), info].concat();
    pad(&mut res);
    let path = Path::new(&env::var("OUT_DIR").unwrap()).join("version.res");
    fs::write(&path, res).unwrap();
    if env::var("CARGO_CFG_TARGET_ENV").as_deref() == Ok("msvc") {
        println!("cargo:rustc-link-arg-cdylib={}", path.display());
    }
}
