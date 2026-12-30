//! ElSilbon.dll puts El Silbon into GTA VI when it starts, out of the player's own game files.
//! The parts below vicerpf/ are from vicerpf 0.17.0 (MIT, see NOTICE.md), less what is not used here.
#![allow(non_snake_case)] // the name of the DLL
#[path = "vicerpf/carwrite.rs"]
#[allow(dead_code)]
mod carwrite;
#[path = "vicerpf/crypto.rs"]
#[allow(dead_code)]
mod crypto;
#[path = "vicerpf/exe.rs"]
#[allow(dead_code)]
mod exe;
#[path = "vicerpf/hash.rs"]
#[allow(dead_code)]
mod hash;
#[path = "vicerpf/model.rs"]
#[allow(dead_code)]
mod model;
#[path = "vicerpf/modeledit.rs"]
#[allow(dead_code)]
mod modeledit;
#[path = "vicerpf/pedwrite.rs"]
#[allow(dead_code)]
mod pedwrite;
#[path = "vicerpf/platform.rs"]
#[allow(dead_code)]
mod platform;
#[path = "vicerpf/psin.rs"]
#[allow(dead_code)]
mod psin;
#[path = "vicerpf/pso.rs"]
#[allow(dead_code)]
mod pso;
#[path = "vicerpf/rpf.rs"]
#[allow(dead_code)]
mod rpf;
#[path = "vicerpf/write.rs"]
#[allow(dead_code)]
mod write;

pub mod assemble;
mod figure;
mod hook;
mod lists;
mod picture;
mod report;
mod session;
mod skeleton;
mod store;

use std::ffi::{c_char, c_void, CStr, OsString};
use std::os::windows::ffi::OsStringExt;
use windows_sys::Win32::Foundation::HMODULE;
use windows_sys::Win32::System::LibraryLoader::GetModuleFileNameW;
use windows_sys::Win32::System::SystemServices::DLL_PROCESS_ATTACH;

#[no_mangle]
extern "system" fn DllMain(dll: HMODULE, reason: u32, _: *mut c_void) -> i32 {
    if reason == DLL_PROCESS_ATTACH {
        let mut path = [0u16; 4096];
        let len = unsafe { GetModuleFileNameW(dll, path.as_mut_ptr(), path.len() as u32) } as usize;
        // a mod that cannot start must not keep the game from starting
        let _ = std::panic::catch_unwind(|| session::start(OsString::from_wide(&path[..len]).as_ref()));
    }
    1
}

/// For ElSilbon.asi: 1 when the figure is in the game in this session, 0 when it is not.
#[no_mangle]
extern "C" fn ElSilbon_Figure() -> i32 {
    session::figure() as i32
}

/// From ElSilbon.asi: 1 when the world runs, or he has been in it for a while; 0 right before he is put in it.
#[no_mangle]
extern "C" fn ElSilbon_Went(well: i32) {
    session::went(well != 0)
}

/// From ElSilbon.asi: with null, 1 when there is an address for performance data, else 0. Else what to send there, once the player agreed.
#[no_mangle]
extern "C" fn ElSilbon_Report(json: *const c_char) -> i32 {
    report::report((!json.is_null()).then(|| unsafe { CStr::from_ptr(json) }.to_string_lossy().into_owned()))
}
