//! One start of the game: finds it, puts our two files together when they are not there yet (the first start, a new version
//! of the game or the mod), and says which files the game gets. Whatever goes wrong, it gets its own.
use crate::assemble::{self, Parts, COMMON, EXE, STORE};
use crate::hook::{self, untouched};
use anyhow::{bail, Context, Result};
use std::ffi::OsString;
use std::fmt::Write as _;
use std::io::Write as _;
use std::os::windows::ffi::{OsStrExt, OsStringExt};
use std::path::{Path, PathBuf};
use std::sync::{Condvar, Mutex, OnceLock};
use std::time::{Duration, Instant};
use windows_sys::Win32::System::SystemInformation::GetLocalTime;

/// The game ends itself when it stands still for 30 s, so it is not kept waiting for longer than this.
const LONGEST: Duration = Duration::from_secs(20);
/// Starts in a row that did not get as far as the world before he is left out.
const STARTS: u32 = 2;

struct Session {
    /// `ElSilbon` beside the DLL, and the mods folder it is in.
    folder: PathBuf,
    mods: PathBuf,
    game: OnceLock<PathBuf>,
    /// Whether our files are ready; None while they are being put together.
    ready: Mutex<Option<bool>>,
    changed: Condvar,
    /// Whether the game gets them in this session, settled when it first asks for one of its own.
    given: OnceLock<bool>,
    ours: [Vec<u16>; 2],
}

static SESSION: OnceLock<Session> = OnceLock::new();

impl Session {
    fn file(&self, name: &str) -> PathBuf {
        self.folder.join("ready").join(name)
    }
    fn starts(&self) -> u32 {
        std::fs::read_to_string(self.file("starts.txt")).ok().and_then(|t| t.trim().parse().ok()).unwrap_or(0)
    }
    fn set_starts(&self, n: u32) {
        if let Err(e) = std::fs::create_dir_all(self.folder.join("ready")).and_then(|_| std::fs::write(self.file("starts.txt"), n.to_string())) {
            log(&format!("starts.txt cannot be written: {e}"));
        }
    }
    fn settle(&self, ok: bool) {
        *self.ready.lock().unwrap_or_else(|e| e.into_inner()) = Some(ok);
        self.changed.notify_all();
    }
}

/// `ElSilbon` beside the DLL.
pub fn folder() -> Option<&'static Path> {
    SESSION.get().map(|s| s.folder.as_path())
}

/// Adds a line to ElSilbon\log.txt.
pub fn log(text: &str) {
    let Some(s) = SESSION.get() else { return };
    let t = unsafe {
        let mut t = std::mem::zeroed();
        GetLocalTime(&mut t);
        t
    };
    let line = format!("{:04}-{:02}-{:02} {:02}:{:02}:{:02}  {text}\r\n", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    let _ = std::fs::OpenOptions::new().create(true).append(true).open(s.folder.join("log.txt")).and_then(|mut f| f.write_all(line.as_bytes()));
}

fn is_game(p: &Path) -> bool {
    p.is_absolute() && p.join(EXE).is_file() && p.join(COMMON).is_file()
}

/// The game's folder: what the launcher says, what the player wrote in ElSilbon\game.txt, or what the command line names.
fn find_game(folder: &Path) -> Option<PathBuf> {
    let said = std::env::var_os("CLANCY_GAME_DIR").map(PathBuf::from);
    let written = std::fs::read_to_string(folder.join("game.txt")).ok().map(|t| PathBuf::from(t.trim().trim_matches('"')));
    let named = std::env::args_os().flat_map(|a| {
        let a = a.to_string_lossy().into_owned();
        let a = a.split_once('=').filter(|(k, _)| k.starts_with("--")).map_or(a.clone(), |x| x.1.to_string());
        Path::new(&a).ancestors().take(3).map(Path::to_path_buf).collect::<Vec<_>>()
    });
    said.into_iter().chain(written).chain(named).chain(std::env::current_dir().ok()).find(|p| is_game(p))
}

/// The DLL is loaded, as `dll`. The game's own code does not run yet.
pub fn start(dll: &Path) {
    let Some(mods) = dll.parent() else { return };
    let folder = mods.join("ElSilbon");
    let path = |name: &str| folder.join("ready").join(name).as_os_str().encode_wide().chain([0]).collect();
    let s = Session { ours: [path("common.rpf"), path("platform.ttpf")], mods: mods.into(), folder: folder.clone(), game: OnceLock::new(), ready: Mutex::new(None), changed: Condvar::new(), given: OnceLock::new() };
    let Ok(()) = SESSION.set(s) else { return };
    let Some(s) = SESSION.get() else { return };
    if std::fs::metadata(folder.join("log.txt")).is_ok_and(|m| m.len() > 200_000) {
        let _ = std::fs::remove_file(folder.join("log.txt"));
    }
    log(&format!("---- El Silbon {} ----", env!("CARGO_PKG_VERSION")));
    if let Err(e) = hook::install() {
        log(&format!("the figure is left out: {e:#}"));
        return s.settle(false);
    }
    // looking for the game asks for its files too, and here nothing may wait: the thread that puts him together cannot run yet
    match untouched(|| find_game(&folder)) {
        Some(game) => begin(s, game),
        None => log("the launcher does not say where the game is: waiting for it to open its files"),
    }
}

fn begin(s: &'static Session, game: PathBuf) {
    if s.game.set(game).is_err() {
        return;
    }
    let work = move || {
        let done = untouched(|| std::panic::catch_unwind(|| prepare(s)));
        let done = done.unwrap_or_else(|p| {
            let why = p.downcast_ref::<String>().cloned().or(p.downcast_ref::<&str>().map(|s| s.to_string()));
            bail!("it stopped at: {}", why.unwrap_or_default())
        });
        if let Err(e) = &done {
            log(&format!("the figure is left out: {e:#}"));
        }
        s.settle(done.is_ok());
    };
    if std::thread::Builder::new().name("ElSilbon".into()).spawn(work).is_err() {
        s.settle(false);
    }
}

/// A file's size and time, which tell it from another one.
fn mark(p: &Path) -> String {
    let Ok(m) = std::fs::metadata(p) else { return "none".into() };
    let t = m.modified().ok().and_then(|t| t.duration_since(std::time::UNIX_EPOCH).ok()).map_or(0, |d| d.as_nanos());
    format!("{} {t}", m.len())
}

/// Puts our two files together, unless they are there from before.
fn prepare(s: &Session) -> Result<()> {
    let game = s.game.get().context("no game")?;
    // another mod's file in mods\rpf takes the place of the game's: then ours is made of that one
    let under = [COMMON, STORE].map(|f| Some(s.mods.join("rpf").join(f)).filter(|p| p.is_file()).unwrap_or_else(|| game.join(f)));
    let part = |f: &str| s.folder.join(f);
    let from = || {
        let mut t = format!("{}\n", env!("CARGO_PKG_VERSION"));
        for p in [game.join(EXE), game.join("packs.rpf"), under[0].clone(), under[1].clone(), part("figure.bin"), part("colour.png"), part("normal.png")] {
            let _ = writeln!(t, "{}", mark(&p));
        }
        t
    };
    let made = || format!("{}{} {}", from(), mark(&s.file("common.rpf")), mark(&s.file("platform.ttpf")));
    if std::fs::read_to_string(s.file("made.txt")).is_ok_and(|t| t == made()) {
        let n = s.starts();
        if n >= STARTS {
            bail!("the last {n} starts with him did not get as far as the world, so the game starts without him. Delete the folder ElSilbon\\ready to try again");
        }
        log("the figure is there from before");
        return Ok(());
    }
    log(&format!("putting the figure together from the game in {}", game.display()));
    let begun = Instant::now();
    let read = |p: PathBuf| std::fs::read(&p).with_context(|| format!("reading {}", p.display()));
    let parts = Parts { figure: read(part("figure.bin"))?, colour: read(part("colour.png"))?, normal: read(part("normal.png"))? };
    let say = |t: &str| log(&format!("  {:.1} s  {t}", begun.elapsed().as_secs_f32()));
    let (common, ui) = assemble::build(game, read(under[0].clone())?, &read(under[1].clone())?, &parts, &say)?;
    std::fs::create_dir_all(s.folder.join("ready"))?;
    let _ = std::fs::remove_file(s.file("made.txt"));
    for (name, bytes) in [("common.rpf", common), ("platform.ttpf", ui)] {
        std::fs::write(s.file(name), bytes).with_context(|| format!("writing ElSilbon\\ready\\{name}"))?;
    }
    std::fs::write(s.file("made.txt"), made())?;
    s.set_starts(0);
    say("the figure is ready");
    Ok(())
}

/// Our file for the one at `path`, which has the name of the game's file number `which`. None: the game gets its own.
pub fn instead(which: usize, path: &[u16]) -> Option<&'static [u16]> {
    let s = SESSION.get()?;
    if s.given.get() == Some(&false) {
        return None;
    }
    let rel = [COMMON, STORE][which];
    let asked = std::fs::canonicalize(OsString::from_wide(path)).ok()?;
    if s.game.get().is_none() {
        // the file is in the game's folder: so it is found out where that is
        let game = asked.ancestors().nth(rel.split('/').count()).filter(|p| is_game(p))?;
        begin(s, game.to_path_buf());
    }
    let places = [s.game.get()?.join(rel), s.mods.join("rpf").join(rel)];
    if !places.iter().any(|p| std::fs::canonicalize(p).is_ok_and(|p| p == asked)) {
        return None;
    }
    s.given.get_or_init(|| settle(s)).then(|| &s.ours[which][..])
}

/// Whether the game gets our files in this session. It waits here while they are put together for the first time.
fn settle(s: &Session) -> bool {
    let guard = s.ready.lock().unwrap_or_else(|e| e.into_inner());
    let (ready, _) = s.changed.wait_timeout_while(guard, LONGEST, |r| r.is_none()).unwrap_or_else(|e| e.into_inner());
    match *ready {
        Some(true) => {}
        Some(false) => return false,
        None => {
            log("the figure is not ready yet: the game starts without it this time, and with it the next time");
            return false;
        }
    }
    drop(ready);
    match hook::accept_rebuilt() {
        Ok(how) => {
            s.set_starts(s.starts() + 1);
            log(&format!("the game gets the figure ({how})"));
            true
        }
        Err(e) => {
            log(&format!("the figure is left out: {e:#}"));
            false
        }
    }
}

/// Whether the figure is in the game in this session.
pub fn figure() -> bool {
    SESSION.get().is_some_and(|s| s.given.get() == Some(&true))
}

/// What the hunt says of how it goes: the world runs, or he has been there for a while without harm (`well`), or he is
/// about to be put in the world. Should the game stop then, the next start is without the figure.
pub fn went(well: bool) {
    if let Some(s) = SESSION.get().filter(|_| figure()) {
        s.set_starts(if well { 0 } else { STARTS });
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::assemble::minigame;
    use std::process::Command;

    // the place in the game's code where it looks at an archive's signature, once in this program too
    std::arch::global_asm!(".text", ".byte 0x8A, 0x42, 0x08, 0xA8, 0x01, 0x0F, 0x94, 0xC2, 0xE9, 0, 0, 0, 0");

    /// What the game is in `starts_of_the_game`: a program with the DLL's code in it that opens the two files.
    #[test]
    #[ignore = "started by starts_of_the_game"]
    fn game() {
        let Some(dir) = std::env::var_os("ELSILBON_TEST").map(PathBuf::from) else { return };
        start(&dir.join("mods").join("ElSilbon.dll"));
        assert!(SESSION.get().unwrap().given.get().is_none(), "the start itself asked for the game's files");
        let (common, other) = (dir.join("game").join(COMMON), dir.join("game").join("packs.rpf"));
        let size = |p: &Path| std::fs::read(p).unwrap().len();
        // the way the launcher asks whether a file is there
        let mut seen: windows_sys::Win32::Storage::FileSystem::WIN32_FILE_ATTRIBUTE_DATA = unsafe { std::mem::zeroed() };
        let name = hook::wide(&common.to_string_lossy().to_uppercase());
        unsafe { windows_sys::Win32::Storage::FileSystem::GetFileAttributesExW(name.as_ptr(), 0, &mut seen as *mut _ as *mut _) };
        let sizes = [size(&common), seen.nFileSizeLow as usize, size(&dir.join("game").join(STORE)), size(&other)];
        // a copy elsewhere with the same name is not the game's
        let copy = dir.join(COMMON);
        std::fs::write(&copy, b"mine").unwrap();
        assert_eq!(std::fs::read(&copy).unwrap(), b"mine");
        if let Ok(w) = std::env::var("ELSILBON_WENT") {
            went(w == "1");
        }
        std::fs::write(dir.join("out.txt"), format!("{sizes:?} {}", figure())).unwrap();
    }

    #[test]
    fn starts_of_the_game() {
        let dir = minigame::folder("starts");
        let (game, folder) = (dir.join("game"), dir.join("mods").join("ElSilbon"));
        minigame::write(&game, 256);
        std::fs::create_dir_all(&folder).unwrap();
        let parts = minigame::parts(256);
        for (n, b) in [("figure.bin", &parts.figure), ("colour.png", &parts.colour), ("normal.png", &parts.normal)] {
            std::fs::write(folder.join(n), b).unwrap();
        }
        let len = |p: PathBuf| std::fs::metadata(p).map_or(0, |m| m.len() as usize);
        let own = [COMMON, COMMON, STORE, "packs.rpf"].map(|f| len(game.join(f)));
        let run = |said: bool, went: Option<&str>| {
            let mut c = Command::new(std::env::current_exe().unwrap());
            c.args(["session::tests::game", "--exact", "--ignored", "--nocapture"]).env("ELSILBON_TEST", &dir).env_remove("CLANCY_GAME_DIR").env_remove("ELSILBON_WENT");
            if said { c.env("CLANCY_GAME_DIR", &game); }
            if let Some(w) = went { c.env("ELSILBON_WENT", w); }
            let _ = std::fs::remove_file(dir.join("out.txt"));
            let out = c.output().unwrap();
            assert!(out.status.success(), "{}", String::from_utf8_lossy(&out.stdout));
            let log = std::fs::read_to_string(folder.join("log.txt")).unwrap();
            let last = log.rsplit("----\r\n").next().unwrap().to_string();
            (std::fs::read_to_string(dir.join("out.txt")).unwrap(), last, std::fs::read_to_string(folder.join("ready").join("starts.txt")).unwrap_or_default())
        };
        let ready = || ["common.rpf", "common.rpf", "platform.ttpf"].map(|f| len(folder.join("ready").join(f)));

        // the first start: the launcher does not say where the game is, and nothing is made yet
        let (sizes, log, starts) = run(false, None);
        let [a, b, c] = ready();
        assert!(a > own[0] && c > own[2]);
        let with_him = format!("{:?} true", [a, b, c, own[3]]);
        assert_eq!(sizes, with_him, "{log}");
        assert!(log.contains("waiting for it to open its files") && log.contains("the figure is ready") && log.contains("signatures are off"), "{log}");
        assert_eq!(starts, "1");
        // the next one has it from before; the world never ran, so the one after that goes without him
        let (sizes, log, starts) = run(true, None);
        assert_eq!((sizes.as_str(), starts.as_str()), (with_him.as_str(), "2"), "{log}");
        assert!(log.contains("there from before") && !log.contains("putting"), "{log}");
        let without = format!("{own:?} false");
        let (sizes, log, _) = run(true, Some("1"));
        assert_eq!(sizes, without, "{log}");
        assert!(log.contains("did not get as far as the world"), "{log}");
        // another file of the mod: made anew, and with the world running the count starts again
        std::fs::write(folder.join("colour.png"), minigame::parts(512).colour).unwrap();
        let (sizes, log, starts) = run(true, Some("1"));
        assert!(sizes.ends_with("true") && log.contains("putting") && starts == "0", "{sizes} {log}");
        // he was about to be put in the world when the game stopped
        assert_eq!(run(true, Some("0")).2, "2");
        assert!(run(true, None).0.ends_with("false"));
        // something is missing: the game gets its own files, and the log says why
        std::fs::remove_file(folder.join("figure.bin")).unwrap();
        let (sizes, log, _) = run(true, None);
        assert_eq!(sizes, without);
        assert!(log.contains("the figure is left out: reading") && log.contains("figure.bin"), "{log}");
        std::fs::remove_dir_all(dir).unwrap();
    }
}
