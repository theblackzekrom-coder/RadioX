//! The little HTTP the app needs: requests to the mod on this PC.
//!
//! The mod's server is the only peer, so this speaks plain HTTP/1.1 over a
//! loopback socket: no TLS, proxies or redirects. It sends no Origin header and
//! names a loopback Host, which the mod accepts from native programs while still
//! refusing web pages from elsewhere.

use std::io::{BufRead, BufReader, Error, ErrorKind, Read, Result, Write};
use std::net::{SocketAddr, TcpStream};
use std::time::Duration;

const CONNECT: Duration = Duration::from_millis(800);
const MAX_BODY: u64 = 32 * 1024 * 1024;

#[derive(Clone, Copy, Debug)]
pub struct Client {
    pub port: u16,
}

#[derive(Debug)]
pub struct Response {
    pub status: u16,
    pub body: Vec<u8>,
}

impl Response {
    pub fn json(&self) -> Result<serde_json::Value> {
        serde_json::from_slice(&self.body).map_err(|e| Error::new(ErrorKind::InvalidData, e))
    }
}

/// An open response whose body is read as it arrives.
pub struct Stream {
    pub status: u16,
    reader: Body,
}

impl Stream {
    /// The next line of the body without its line ending; None at the end.
    pub fn line(&mut self) -> Result<Option<String>> {
        let mut line = Vec::new();
        loop {
            let mut byte = [0u8; 1];
            if self.reader.read(&mut byte)? == 0 {
                return Ok(None);
            }
            if byte[0] == b'\n' {
                break;
            }
            line.push(byte[0]);
            if line.len() as u64 > MAX_BODY {
                return Err(Error::new(ErrorKind::InvalidData, "line too long"));
            }
        }
        if line.last() == Some(&b'\r') {
            line.pop();
        }
        Ok(Some(String::from_utf8_lossy(&line).into_owned()))
    }
}

enum Framing {
    Length(u64),
    Chunked { left: u64, done: bool },
    UntilClose,
}

struct Body {
    source: BufReader<TcpStream>,
    framing: Framing,
}

impl Read for Body {
    fn read(&mut self, out: &mut [u8]) -> Result<usize> {
        match &mut self.framing {
            Framing::UntilClose => self.source.read(out),
            Framing::Length(left) => {
                if *left == 0 {
                    return Ok(0);
                }
                let wanted = out.len().min(*left as usize);
                let got = self.source.read(&mut out[..wanted])?;
                if got == 0 {
                    return Err(Error::new(ErrorKind::UnexpectedEof, "body cut short"));
                }
                *left -= got as u64;
                Ok(got)
            }
            Framing::Chunked { left, done } => {
                if *done {
                    return Ok(0);
                }
                if *left == 0 {
                    let mut size = String::new();
                    // The previous chunk ends with an empty line.
                    while size.trim().is_empty() {
                        size.clear();
                        if self.source.read_line(&mut size)? == 0 {
                            return Err(Error::new(ErrorKind::UnexpectedEof, "no chunk size"));
                        }
                    }
                    let digits = size.trim().split(';').next().unwrap_or_default();
                    *left = u64::from_str_radix(digits, 16)
                        .map_err(|e| Error::new(ErrorKind::InvalidData, e))?;
                    if *left == 0 {
                        *done = true;
                        return Ok(0);
                    }
                }
                let wanted = out.len().min(*left as usize);
                let got = self.source.read(&mut out[..wanted])?;
                if got == 0 {
                    return Err(Error::new(ErrorKind::UnexpectedEof, "chunk cut short"));
                }
                *left -= got as u64;
                Ok(got)
            }
        }
    }
}

impl Client {
    /// Opens a request and reads the response headers. `idle` is the longest
    /// wait for any further data.
    pub fn open(
        &self,
        method: &str,
        path: &str,
        body: Option<&str>,
        idle: Duration,
    ) -> Result<Stream> {
        let address = SocketAddr::from(([127, 0, 0, 1], self.port));
        let mut socket = TcpStream::connect_timeout(&address, CONNECT)?;
        socket.set_read_timeout(Some(idle))?;
        socket.set_write_timeout(Some(Duration::from_secs(3)))?;
        let mut request = format!(
            "{method} {path} HTTP/1.1\r\nHost: 127.0.0.1:{}\r\n\
             User-Agent: RadioX-Companion\r\nConnection: close\r\n",
            self.port
        );
        if let Some(body) = body {
            request.push_str(&format!(
                "Content-Type: application/json\r\nContent-Length: {}\r\n",
                body.len()
            ));
        }
        request.push_str("\r\n");
        request.push_str(body.unwrap_or_default());
        socket.write_all(request.as_bytes())?;

        let mut source = BufReader::new(socket);
        let mut line = String::new();
        source.read_line(&mut line)?;
        let status: u16 = line
            .split_whitespace()
            .nth(1)
            .and_then(|s| s.parse().ok())
            .ok_or_else(|| Error::new(ErrorKind::InvalidData, "not an HTTP response"))?;
        let mut framing = Framing::UntilClose;
        loop {
            line.clear();
            if source.read_line(&mut line)? == 0 {
                return Err(Error::new(ErrorKind::UnexpectedEof, "headers cut short"));
            }
            let header = line.trim_end();
            if header.is_empty() {
                break;
            }
            let Some((name, value)) = header.split_once(':') else {
                continue;
            };
            let value = value.trim();
            if name.eq_ignore_ascii_case("content-length") {
                let length: u64 = value
                    .parse()
                    .map_err(|e| Error::new(ErrorKind::InvalidData, e))?;
                if length > MAX_BODY {
                    return Err(Error::new(ErrorKind::InvalidData, "body too large"));
                }
                if !matches!(framing, Framing::Chunked { .. }) {
                    framing = Framing::Length(length);
                }
            } else if name.eq_ignore_ascii_case("transfer-encoding")
                && value.eq_ignore_ascii_case("chunked")
            {
                framing = Framing::Chunked {
                    left: 0,
                    done: false,
                };
            }
        }
        Ok(Stream {
            status,
            reader: Body { source, framing },
        })
    }

    fn whole(&self, method: &str, path: &str, body: Option<&str>) -> Result<Response> {
        let stream = self.open(method, path, body, Duration::from_secs(8))?;
        let mut data = Vec::new();
        stream.reader.take(MAX_BODY).read_to_end(&mut data)?;
        Ok(Response {
            status: stream.status,
            body: data,
        })
    }

    pub fn get(&self, path: &str) -> Result<Response> {
        self.whole("GET", path, None)
    }

    pub fn post(&self, path: &str, body: &serde_json::Value) -> Result<Response> {
        self.whole("POST", path, Some(&body.to_string()))
    }

    /// Whether the mod answers promptly.
    pub fn alive(&self) -> bool {
        self.open("GET", "/api/system", None, Duration::from_millis(1500))
            .is_ok_and(|r| r.status == 200)
    }

    /// GET that must succeed and be JSON.
    pub fn get_json(&self, path: &str) -> Result<serde_json::Value> {
        let response = self.get(path)?;
        if response.status != 200 {
            return Err(Error::other(format!("{path}: {}", response.status)));
        }
        response.json()
    }

    /// POST; the error carries the mod's explanation.
    pub fn post_json(&self, path: &str, body: &serde_json::Value) -> Result<serde_json::Value> {
        let response = self.post(path, body)?;
        let json = response.json().unwrap_or_default();
        if response.status != 200 {
            let why = json["error"].as_str().unwrap_or("the mod refused that");
            return Err(Error::other(why.to_string()));
        }
        Ok(json)
    }
}
