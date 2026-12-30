//! Sends the performance data to the mod's maker when the player agreed to it in the menu (ElSilbon.asi asks them and puts it together):
//! one message on Discord for each run of the game, written anew as the run goes on. The address is in ElSilbon\report.txt, which is in
//! the finished zip and not in this source: without it nothing is ever sent.
use crate::hook::{untouched, wide};
use crate::session::{self, log};
use anyhow::{bail, ensure, Result};
use std::ffi::c_void;
use std::ptr::{null, null_mut};
use std::sync::{Mutex, OnceLock};
use std::time::{Duration, Instant};
use windows_sys::Win32::Networking::WinHttp::*;

pub struct Address {
    host: String,
    port: u16,
    path: String,
}

/// The message of this run, once there is one, and when the next may go. None: the address is gone.
struct Sent {
    message: Option<String>,
    next: Instant,
}

fn address() -> Option<&'static Address> {
    static ADDRESS: OnceLock<Option<Address>> = OnceLock::new();
    ADDRESS.get_or_init(|| parse(&std::fs::read_to_string(session::folder()?.join("report.txt")).ok()?)).as_ref()
}

/// Only a webhook of Discord's is an address.
fn parse(text: &str) -> Option<Address> {
    let path = text.trim().strip_prefix("https://discord.com")?;
    let ok = path.starts_with("/api/webhooks/") && path.bytes().all(|c| c.is_ascii_alphanumeric() || b"/-_".contains(&c));
    ok.then(|| Address { host: "discord.com".into(), port: 443, path: path.trim_end_matches('/').into() })
}

/// 1: there is an address. With a message it is on its way there, unless the one before still is.
pub fn report(json: Option<String>) -> i32 {
    static SENT: Mutex<Option<Sent>> = Mutex::new(None);
    let Some(to) = address() else { return 0 };
    let Some(json) = json else { return 1 };
    let work = move || {
        let Ok(mut sent) = SENT.try_lock() else { return };
        let sent = sent.get_or_insert_with(|| Sent { message: None, next: Instant::now() });
        if Instant::now() < sent.next {
            return;
        }
        let first = sent.message.is_none();
        match untouched(|| send(to, sent, &json)) {
            Ok(()) if first => log("the performance data is on its way to the mod's maker, as agreed in the menu"),
            Ok(()) => {}
            Err(e) => log(&format!("the performance data cannot be sent: {e:#}")),
        }
    };
    let _ = std::thread::Builder::new().name("ElSilbon report".into()).spawn(work);
    1
}

/// Writes the message of this run, or writes it anew.
fn send(to: &Address, sent: &mut Sent, json: &str) -> Result<()> {
    let (verb, path) = match &sent.message {
        Some(id) => ("PATCH", format!("{}/messages/{id}", to.path)),
        None => ("POST", format!("{}?wait=true", to.path)),
    };
    let (status, wait, body) = ask(to, verb, &path, json)?;
    match status {
        200..=299 if sent.message.is_none() => sent.message = top_id(&body).map(str::to_string),
        200..=299 => {}
        429 => sent.next = Instant::now() + Duration::from_secs(wait.clamp(1, 3600)),
        // somebody deleted the message: a new one the next time
        404 if sent.message.take().is_some() => {}
        // the address is not good any more: not again before the game starts anew
        400..=499 => sent.next = Instant::now() + Duration::from_secs(1 << 30),
        _ => {}
    }
    ensure!((200..300).contains(&status), "the answer is {status}");
    Ok(())
}

/// A handle of WinHTTP's that is closed again.
struct Handle(*mut c_void);
impl Handle {
    fn new(h: *mut c_void) -> Result<Self> {
        if h.is_null() {
            bail!(std::io::Error::last_os_error());
        }
        Ok(Self(h))
    }
}
impl Drop for Handle {
    fn drop(&mut self) {
        unsafe { WinHttpCloseHandle(self.0) };
    }
}

/// The answer's status, how many seconds to wait, and its text.
fn ask(to: &Address, verb: &str, path: &str, json: &str) -> Result<(u32, u64, String)> {
    let ok = |done: i32| if done == 0 { Err(std::io::Error::last_os_error()) } else { Ok(()) };
    let agent = wide(concat!("DiscordBot (ElSilbon, ", env!("CARGO_PKG_VERSION"), ")"));
    let (host, verb, path, headers) = (wide(&to.host), wide(verb), wide(path), wide("Content-Type: application/json\r\n"));
    let flags = if to.port == 443 { WINHTTP_FLAG_SECURE } else { 0 };
    unsafe {
        let session = Handle::new(WinHttpOpen(agent.as_ptr(), WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, null(), null(), 0))?;
        ok(WinHttpSetTimeouts(session.0, 10_000, 10_000, 10_000, 10_000))?;
        let host = Handle::new(WinHttpConnect(session.0, host.as_ptr(), to.port, 0))?;
        let r = Handle::new(WinHttpOpenRequest(host.0, verb.as_ptr(), path.as_ptr(), null(), null(), null(), flags))?;
        ok(WinHttpSendRequest(r.0, headers.as_ptr(), u32::MAX, json.as_ptr().cast(), json.len() as u32, json.len() as u32, 0))?;
        ok(WinHttpReceiveResponse(r.0, null_mut()))?;
        let number = |what: u32| {
            let (mut text, mut size) = ([0u16; 32], 64);
            ok(WinHttpQueryHeaders(r.0, what, null(), text.as_mut_ptr().cast(), &mut size, null_mut())).ok()?;
            String::from_utf16_lossy(&text[..size as usize / 2]).trim().parse::<u32>().ok()
        };
        let (status, wait) = (number(WINHTTP_QUERY_STATUS_CODE).unwrap_or(0), number(WINHTTP_QUERY_RETRY_AFTER).unwrap_or(60));
        let (mut body, mut part, mut n) = (Vec::new(), [0u8; 4096], 0);
        while body.len() < 1 << 18 && WinHttpReadData(r.0, part.as_mut_ptr().cast(), part.len() as u32, &mut n) != 0 && n > 0 {
            body.extend_from_slice(&part[..n as usize]);
        }
        Ok((status, wait.into(), String::from_utf8_lossy(&body).into_owned()))
    }
}

/// The "id" of the object itself, not of one inside it: the author has one too.
fn top_id(json: &str) -> Option<&str> {
    let (mut depth, mut key, mut at) = (0, "", 0);
    let bytes = json.as_bytes();
    while at < bytes.len() {
        match bytes[at] {
            b'{' | b'[' => depth += 1,
            b'}' | b']' => depth -= 1,
            b',' => key = "",
            b'"' => {
                let begin = at + 1;
                at = begin;
                while at < bytes.len() && bytes[at] != b'"' {
                    at += if bytes[at] == b'\\' { 2 } else { 1 };
                }
                let text = json.get(begin..at)?;
                if depth == 1 && key == "id" {
                    return Some(text).filter(|t| !t.is_empty() && t.bytes().all(|c| c.is_ascii_digit()));
                }
                key = if key.is_empty() { text } else { key };
            }
            _ => {}
        }
        at += 1;
    }
    None
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::io::{Read, Write};

    #[test]
    fn addresses() {
        let a = parse(" https://discord.com/api/webhooks/123/ab_c-D \r\n").unwrap();
        assert_eq!((a.host.as_str(), a.port, a.path.as_str()), ("discord.com", 443, "/api/webhooks/123/ab_c-D"));
        for no in ["", "http://discord.com/api/webhooks/1/a", "https://discord.com.example/api/webhooks/1/a", "https://discord.com/api/webhooks/1/a?x", "https://example.com/api/webhooks/1/a"] {
            assert!(parse(no).is_none(), "{no}");
        }
    }

    #[test]
    fn ids() {
        assert_eq!(top_id(r#"{"type":0,"content":"\"id\": {","author":{"id":"7","bot":true},"embeds":[{"id":"8"}],"x":"id","id":"42","y":1}"#), Some("42"));
        assert_eq!(top_id(r#"{"author":{"id":"7"}}"#), None);
        assert_eq!(top_id(r#"{"id":"../x"}"#), None);
        assert_eq!(top_id(r#"{"id":"4"#), Some("4"));
        assert_eq!(top_id("\"\\"), None);
    }

    /// A run of the game against a small server in the place of Discord's.
    #[test]
    fn a_run() {
        let server = std::net::TcpListener::bind("127.0.0.1:0").unwrap();
        let to = Address { host: "127.0.0.1".into(), port: server.local_addr().unwrap().port(), path: "/api/webhooks/1/a".into() };
        let answers = [("200 OK", "", r#"{"author":{"id":"7"},"id":"42"}"#), ("200 OK", "", "{}"), ("404 Not Found", "", "{}"), ("200 OK", "", r#"{"id":"43"}"#), ("429 Too Many Requests", "Retry-After: 30\r\n", "{}"), ("401 Unauthorized", "", "{}")];
        let there = std::thread::spawn(move || {
            answers.map(|(status, more, body)| {
                let (mut s, _) = server.accept().unwrap();
                let (mut got, mut part) = (Vec::new(), [0; 4096]);
                while !got.ends_with(b"\xC3\xB3\"}") {
                    let n = s.read(&mut part).unwrap();
                    assert!(n > 0);
                    got.extend_from_slice(&part[..n]);
                }
                write!(s, "HTTP/1.1 {status}\r\n{more}Content-Length: {}\r\nConnection: close\r\n\r\n{body}", body.len()).unwrap();
                String::from_utf8(got).unwrap()
            })
        });
        let mut sent = Sent { message: None, next: Instant::now() };
        let mut go = || (send(&to, &mut sent, "{\"content\":\"jó\"}").is_ok(), sent.message.clone(), sent.next.saturating_duration_since(Instant::now()).as_secs());
        let id = |s: &str| Some(s.to_string());
        assert_eq!([go(), go(), go(), go()], [(true, id("42"), 0), (true, id("42"), 0), (false, None, 0), (true, id("43"), 0)]);
        let (ok, message, wait) = go();
        assert!(!ok && message == id("43") && (28..=30).contains(&wait), "{wait}");
        assert!(go().2 > 1 << 29);
        let got = there.join().unwrap();
        let lines: Vec<_> = got.iter().map(|g| g.lines().next().unwrap()).collect();
        let (new, anew) = ("POST /api/webhooks/1/a?wait=true HTTP/1.1", |n| format!("PATCH /api/webhooks/1/a/messages/{n} HTTP/1.1"));
        assert_eq!(lines, [new, &anew(42), &anew(42), new, &anew(43), &anew(43)]);
        assert!(got[0].contains("Content-Type: application/json\r\n") && got[0].contains("User-Agent: DiscordBot (ElSilbon, "), "{}", got[0]);
    }
}
