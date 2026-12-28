//! Gives the game our two files when it opens its own by name. Everything else goes through untouched, and so do these two
//! whenever something is not right: then the game starts as it would without the mod.
use crate::session;
use anyhow::{bail, ensure, Result};
use minhook::MinHook;
use std::cell::Cell;
use std::ffi::c_void;
use std::sync::OnceLock;
use windows_sys::core::PCWSTR;
use windows_sys::Win32::Foundation::{GENERIC_ALL, GENERIC_WRITE, HANDLE, INVALID_HANDLE_VALUE};
use windows_sys::Win32::Security::SECURITY_ATTRIBUTES;
use windows_sys::Win32::Storage::FileSystem::{CREATEFILE2_EXTENDED_PARAMETERS, DELETE, FILE_APPEND_DATA, FILE_WRITE_DATA};
use windows_sys::Win32::System::Diagnostics::Debug::FlushInstructionCache;
use windows_sys::Win32::System::LibraryLoader::{GetModuleHandleW, GetProcAddress};
use windows_sys::Win32::System::Memory::{VirtualProtect, VirtualQuery, MEMORY_BASIC_INFORMATION, MEM_COMMIT, PAGE_EXECUTE_READ, PAGE_EXECUTE_READWRITE, PAGE_EXECUTE_WRITECOPY};
use windows_sys::Win32::System::Threading::GetCurrentProcess;

type CreateFileW = unsafe extern "system" fn(PCWSTR, u32, u32, *const SECURITY_ATTRIBUTES, u32, u32, HANDLE) -> HANDLE;
type CreateFile2 = unsafe extern "system" fn(PCWSTR, u32, u32, u32, *const CREATEFILE2_EXTENDED_PARAMETERS) -> HANDLE;
type GetFileAttributesExW = unsafe extern "system" fn(PCWSTR, i32, *mut c_void) -> i32;

static CREATE: OnceLock<CreateFileW> = OnceLock::new();
static CREATE2: OnceLock<CreateFile2> = OnceLock::new();
static ATTRIBUTES: OnceLock<GetFileAttributesExW> = OnceLock::new();

thread_local!(static OURS: Cell<bool> = const { Cell::new(false) });

/// Runs `f` with the files it opens on this thread left alone.
pub fn untouched<T>(f: impl FnOnce() -> T) -> T {
    let before = OURS.replace(true);
    let out = f();
    OURS.set(before);
    out
}

/// The path of our file for the one the game asks for, when it is one of the two.
unsafe fn ours(path: PCWSTR) -> Option<PCWSTR> {
    if path.is_null() || OURS.get() {
        return None;
    }
    let len = (0..32_768).find(|&i| *path.add(i) == 0)?;
    let path = std::slice::from_raw_parts(path, len);
    // most files are told apart by their last letters, before anything slower
    let which = ["common.rpf", "platform.ttpf"].iter().position(|end| {
        len > end.len() && path[len - end.len()..].iter().zip(end.bytes()).all(|(&a, b)| a < 128 && (a as u8).to_ascii_lowercase() == b)
    })?;
    untouched(|| std::panic::catch_unwind(|| session::instead(which, path)).ok().flatten()).map(<[u16]>::as_ptr)
}

unsafe extern "system" fn create(path: PCWSTR, access: u32, share: u32, security: *const SECURITY_ATTRIBUTES, how: u32, flags: u32, template: HANDLE) -> HANDLE {
    let Some(real) = CREATE.get() else { return INVALID_HANDLE_VALUE };
    if access & (GENERIC_WRITE | GENERIC_ALL | FILE_WRITE_DATA | FILE_APPEND_DATA | DELETE) == 0 {
        if let Some(own) = ours(path) {
            let h = real(own, access, share, security, how, flags, template);
            if h != INVALID_HANDLE_VALUE {
                return h;
            }
        }
    }
    real(path, access, share, security, how, flags, template)
}

unsafe extern "system" fn create2(path: PCWSTR, access: u32, share: u32, how: u32, more: *const CREATEFILE2_EXTENDED_PARAMETERS) -> HANDLE {
    let Some(real) = CREATE2.get() else { return INVALID_HANDLE_VALUE };
    if access & (GENERIC_WRITE | GENERIC_ALL | FILE_WRITE_DATA | FILE_APPEND_DATA | DELETE) == 0 {
        if let Some(own) = ours(path) {
            let h = real(own, access, share, how, more);
            if h != INVALID_HANDLE_VALUE {
                return h;
            }
        }
    }
    real(path, access, share, how, more)
}

unsafe extern "system" fn attributes(path: PCWSTR, level: i32, out: *mut c_void) -> i32 {
    let Some(real) = ATTRIBUTES.get() else { return 0 };
    match ours(path) {
        Some(own) if real(own, level, out) != 0 => 1,
        _ => real(path, level, out),
    }
}

pub fn wide(s: &str) -> Vec<u16> {
    s.encode_utf16().chain([0]).collect()
}

/// Hooks the three functions the launcher opens the game's files through.
pub fn install() -> Result<()> {
    unsafe {
        let base = GetModuleHandleW(wide("KERNELBASE.dll").as_ptr());
        ensure!(!base.is_null(), "KERNELBASE is not there");
        let hook = |name: &'static [u8], own: *mut c_void| -> Result<(*mut c_void, *mut c_void)> {
            let Some(at) = GetProcAddress(base, name.as_ptr()) else { bail!("{} is not there", String::from_utf8_lossy(name)) };
            let at = at as *mut c_void;
            let real = MinHook::create_hook(at, own).map_err(|e| anyhow::anyhow!("hooking {}: {e:?}", String::from_utf8_lossy(name)))?;
            Ok((at, real))
        };
        let a = hook(b"CreateFileW\0", create as *mut c_void)?;
        let b = hook(b"CreateFile2\0", create2 as *mut c_void)?;
        let c = hook(b"GetFileAttributesExW\0", attributes as *mut c_void)?;
        let _ = CREATE.set(std::mem::transmute::<*mut c_void, CreateFileW>(a.1));
        let _ = CREATE2.set(std::mem::transmute::<*mut c_void, CreateFile2>(b.1));
        let _ = ATTRIBUTES.set(std::mem::transmute::<*mut c_void, GetFileAttributesExW>(c.1));
        for at in [a.0, b.0, c.0] {
            MinHook::enable_hook(at).map_err(|e| anyhow::anyhow!("switching a hook on: {e:?}"))?;
        }
    }
    Ok(())
}

/// Where the game decides whether an archive's signature is looked at, from `mov al,[rdx+8]; test al,1; sete dl; jmp`. An
/// archive that was put together anew has none that fits, so `sete dl` becomes `xor dl,dl; nop`, as vicerpf's loader does it.
const CHECK: [u8; 9] = [0x8A, 0x42, 0x08, 0xA8, 0x01, 0x0F, 0x94, 0xC2, 0xE9];
const OFF: [u8; 9] = [0x8A, 0x42, 0x08, 0xA8, 0x01, 0x30, 0xD2, 0x90, 0xE9];

/// Lets the game open archives that were put together anew. Says how it went.
pub fn accept_rebuilt() -> Result<&'static str> {
    let mut regions = Vec::new();
    let mut at = 0usize;
    unsafe {
        let mut m: MEMORY_BASIC_INFORMATION = std::mem::zeroed();
        while VirtualQuery(at as *const c_void, &mut m, size_of::<MEMORY_BASIC_INFORMATION>()) != 0 {
            if m.State == MEM_COMMIT && [PAGE_EXECUTE_READ, PAGE_EXECUTE_READWRITE, PAGE_EXECUTE_WRITECOPY].contains(&m.Protect) {
                regions.push((m.RegionSize, m.BaseAddress as usize));
            }
            at = m.BaseAddress as usize + m.RegionSize;
        }
    }
    // the game's own code is by far the largest there is
    regions.sort_by(|a, b| b.cmp(a));
    for (size, base) in regions {
        let code = unsafe { std::slice::from_raw_parts(base as *const u8, size) };
        let mut hits = code.windows(CHECK.len()).enumerate().filter(|(_, w)| w[0] == CHECK[0] && w[1..5] == CHECK[1..5] && (*w == CHECK || *w == OFF));
        let Some((i, found)) = hits.next() else { continue };
        ensure!(hits.next().is_none(), "the game looks at signatures in more than one place");
        if found == OFF {
            return Ok("signatures were off already");
        }
        unsafe {
            let (at, mut old) = ((base + i + 5) as *mut c_void, 0);
            ensure!(VirtualProtect(at, 3, PAGE_EXECUTE_READWRITE, &mut old) != 0, "the game's code cannot be changed");
            std::ptr::copy_nonoverlapping(OFF[5..8].as_ptr(), at as *mut u8, 3);
            VirtualProtect(at, 3, old, &mut old);
            FlushInstructionCache(GetCurrentProcess(), at, 3);
        }
        return Ok("signatures are off for this session");
    }
    bail!("the place where the game looks at signatures was not found: this is another version of the game or launcher")
}
