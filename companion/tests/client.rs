//! The API client against a pretend mod: requests, live updates, disconnects
//! and reconnects.

use radiox_companion::http::Client;
use radiox_companion::live::{Event, Live, Timing};
use serde_json::json;
use std::io::{BufRead, BufReader, Read, Write};
use std::net::{TcpListener, TcpStream};
use std::sync::atomic::{AtomicBool, AtomicUsize, Ordering};
use std::sync::mpsc::{channel, Receiver};
use std::sync::{Arc, Mutex};
use std::time::Duration;

#[derive(Default)]
struct Mock {
    requests: Mutex<Vec<String>>, // "METHOD path | headers | body"
    live_connections: AtomicUsize,
    /// While set, live streams are dropped and new requests refused.
    down: AtomicBool,
}

fn chunk(socket: &mut TcpStream, text: &str) -> std::io::Result<()> {
    write!(socket, "{:x}\r\n{text}\r\n", text.len())
}

fn serve(mock: Arc<Mock>, mut socket: TcpStream) -> std::io::Result<()> {
    let mut reader = BufReader::new(socket.try_clone()?);
    let mut first = String::new();
    reader.read_line(&mut first)?;
    let mut headers = String::new();
    let mut length = 0;
    loop {
        let mut line = String::new();
        reader.read_line(&mut line)?;
        if line.trim().is_empty() {
            break;
        }
        if let Some(value) = line.to_ascii_lowercase().strip_prefix("content-length:") {
            length = value.trim().parse().unwrap_or(0);
        }
        headers.push_str(&line);
    }
    let mut body = vec![0; length];
    reader.read_exact(&mut body)?;
    let mut parts = first.split_whitespace();
    let (method, path) = (parts.next().unwrap_or(""), parts.next().unwrap_or(""));
    mock.requests.lock().unwrap().push(format!(
        "{method} {path} | {headers} | {}",
        String::from_utf8_lossy(&body)
    ));
    if mock.down.load(Ordering::SeqCst) {
        return Ok(()); // closes without answering
    }
    if path.starts_with("/api/live") {
        let n = mock.live_connections.fetch_add(1, Ordering::SeqCst) + 1;
        write!(
            socket,
            "HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\n"
        )?;
        write!(socket, "Transfer-Encoding: chunked\r\n\r\n")?;
        chunk(
            &mut socket,
            &format!("data: {{\"title\":\"Song {n}\"}}\n\n"),
        )?;
        chunk(&mut socket, ": heartbeat\n\n")?;
        // A message split across two chunks.
        chunk(&mut socket, "data: {\"title\":")?;
        chunk(&mut socket, "\"Split\"}\n\n")?;
        chunk(&mut socket, "data: not json\n\n")?;
        while !mock.down.load(Ordering::SeqCst) {
            std::thread::sleep(Duration::from_millis(40));
            if chunk(&mut socket, ": heartbeat\n\n").is_err() {
                break;
            }
        }
        return Ok(());
    }
    let (status, answer) = match path {
        "/api/system" => ("200 OK", json!({"version": "test"})),
        "/api/refuse" => (
            "400 Bad Request",
            json!({"error": "that button changes the camera"}),
        ),
        "/api/echo" => ("200 OK", serde_json::from_slice(&body).unwrap_or_default()),
        _ => ("404 Not Found", json!({"error": "no such route"})),
    };
    let text = answer.to_string();
    write!(
        socket,
        "HTTP/1.1 {status}\r\nContent-Length: {}\r\n\r\n{text}",
        text.len()
    )
}

fn start() -> (Arc<Mock>, Client) {
    let listener = TcpListener::bind("127.0.0.1:0").unwrap();
    let port = listener.local_addr().unwrap().port();
    let mock = Arc::new(Mock::default());
    let shared = mock.clone();
    std::thread::spawn(move || {
        for socket in listener.incoming().flatten() {
            let mock = shared.clone();
            std::thread::spawn(move || {
                let _ = serve(mock, socket);
            });
        }
    });
    (mock, Client { port })
}

fn next(events: &Receiver<Event>) -> Event {
    events
        .recv_timeout(Duration::from_secs(5))
        .expect("an event")
}

#[test]
fn requests_and_errors() {
    let (mock, client) = start();
    assert_eq!(client.get_json("/api/system").unwrap()["version"], "test");
    let echoed = client
        .post_json("/api/echo", &json!({"action": "next"}))
        .unwrap();
    assert_eq!(echoed["action"], "next");
    let refused = client.post_json("/api/refuse", &json!({})).unwrap_err();
    assert_eq!(refused.to_string(), "that button changes the camera");
    assert!(client.get_json("/api/missing").is_err());
    assert_eq!(client.get("/api/missing").unwrap().status, 404);
    let requests = mock.requests.lock().unwrap();
    let post = requests
        .iter()
        .find(|r| r.starts_with("POST /api/echo"))
        .unwrap();
    assert!(post.contains("Content-Type: application/json"));
    assert!(post.contains(&format!("Host: 127.0.0.1:{}", client.port)));
    // A native client sends no Origin, which is how the mod tells it from a web page.
    assert!(!requests
        .iter()
        .any(|r| r.to_ascii_lowercase().contains("origin:")));
}

#[test]
fn nothing_listening_is_an_error_not_a_hang() {
    let port = TcpListener::bind("127.0.0.1:0")
        .unwrap()
        .local_addr()
        .unwrap()
        .port();
    let started = std::time::Instant::now();
    assert!(Client { port }.get("/api/system").is_err());
    assert!(started.elapsed() < Duration::from_secs(5));
}

#[test]
fn live_updates_disconnect_and_reconnect() {
    let (mock, client) = start();
    let (sender, events) = channel();
    let timing = Timing {
        retry: Duration::from_millis(150),
        idle: Duration::from_secs(2),
    };
    let live = Live::start(client, timing, move |e| {
        let _ = sender.send(e);
    });
    assert_eq!(next(&events), Event::Connected);
    assert_eq!(next(&events), Event::State(json!({"title": "Song 1"})));
    assert_eq!(next(&events), Event::State(json!({"title": "Split"})));
    // Heartbeats and junk produce nothing.
    assert!(events.recv_timeout(Duration::from_millis(300)).is_err());

    mock.down.store(true, Ordering::SeqCst);
    assert_eq!(next(&events), Event::Disconnected);
    assert!(
        events.recv_timeout(Duration::from_millis(500)).is_err(),
        "no repeats while down"
    );
    mock.down.store(false, Ordering::SeqCst);
    assert_eq!(next(&events), Event::Connected);
    assert!(matches!(next(&events), Event::State(_)));

    // Asking for meters reopens the stream with the query.
    live.set_meters(true);
    let deadline = std::time::Instant::now() + Duration::from_secs(4);
    while !mock
        .requests
        .lock()
        .unwrap()
        .iter()
        .any(|r| r.starts_with("GET /api/live?meters=1"))
    {
        assert!(std::time::Instant::now() < deadline, "meters requested");
        std::thread::sleep(Duration::from_millis(50));
    }
    live.stop();
}

#[test]
fn a_silent_connection_is_given_up() {
    // Accepts and answers, then never sends anything more.
    let listener = TcpListener::bind("127.0.0.1:0").unwrap();
    let port = listener.local_addr().unwrap().port();
    std::thread::spawn(move || {
        let mut held = Vec::new();
        for socket in listener.incoming().flatten().take(1) {
            let mut socket = socket;
            let mut buffer = [0; 1024];
            let _ = socket.read(&mut buffer);
            let _ = write!(
                socket,
                "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n"
            );
            held.push(socket);
        }
        std::thread::sleep(Duration::from_secs(10));
        drop(held);
    });
    let (sender, events) = channel();
    let timing = Timing {
        retry: Duration::from_millis(100),
        idle: Duration::from_millis(400),
    };
    let live = Live::start(Client { port }, timing, move |e| {
        let _ = sender.send(e);
    });
    assert_eq!(next(&events), Event::Connected);
    assert_eq!(next(&events), Event::Disconnected);
    drop(live);
}
