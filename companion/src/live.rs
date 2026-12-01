//! Follows the mod's live event stream (/api/live) on its own thread and
//! reconnects by itself. Nothing is polled while connected.

use crate::http::Client;
use serde_json::Value;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::Arc;
use std::thread::JoinHandle;
use std::time::Duration;

#[derive(Debug, Clone, PartialEq)]
pub enum Event {
    Connected,
    State(Value),
    Disconnected,
}

#[derive(Clone, Copy)]
pub struct Timing {
    /// Pause between connection attempts.
    pub retry: Duration,
    /// Silence longer than this means the connection is dead (the mod sends
    /// something at least every ten seconds).
    pub idle: Duration,
}

impl Default for Timing {
    fn default() -> Self {
        Timing {
            retry: Duration::from_secs(2),
            idle: Duration::from_secs(25),
        }
    }
}

pub struct Live {
    stop: Arc<AtomicBool>,
    meters: Arc<AtomicBool>,
    thread: Option<JoinHandle<()>>,
}

impl Live {
    pub fn start(client: Client, timing: Timing, on: impl Fn(Event) + Send + 'static) -> Live {
        let stop = Arc::new(AtomicBool::new(false));
        let meters = Arc::new(AtomicBool::new(false));
        let (stopped, wanted) = (stop.clone(), meters.clone());
        let thread = std::thread::Builder::new()
            .name("live".into())
            .spawn(move || follow(client, timing, &stopped, &wanted, on))
            .ok();
        Live {
            stop,
            meters,
            thread,
        }
    }

    /// Asks for the ten-a-second rattle meters. The stream is reopened when
    /// this changes, at the next message.
    pub fn set_meters(&self, wanted: bool) {
        self.meters.store(wanted, Ordering::Relaxed);
    }

    /// Ends the thread. It may take until the next message or retry.
    pub fn stop(mut self) {
        self.stop.store(true, Ordering::Relaxed);
        if let Some(thread) = self.thread.take() {
            let _ = thread.join();
        }
    }
}

impl Drop for Live {
    fn drop(&mut self) {
        self.stop.store(true, Ordering::Relaxed);
    }
}

fn follow(
    client: Client,
    timing: Timing,
    stop: &AtomicBool,
    meters: &AtomicBool,
    on: impl Fn(Event),
) {
    let mut connected = false;
    while !stop.load(Ordering::Relaxed) {
        let wanted = meters.load(Ordering::Relaxed);
        let path = if wanted {
            "/api/live?meters=1"
        } else {
            "/api/live"
        };
        // Quiet streams are checked for a stop or meter change when a message
        // or heartbeat arrives.
        let reopened = match client.open("GET", path, None, timing.idle) {
            Ok(mut stream) if stream.status == 200 => {
                if !connected {
                    connected = true;
                    on(Event::Connected);
                }
                loop {
                    if stop.load(Ordering::Relaxed) {
                        return;
                    }
                    if meters.load(Ordering::Relaxed) != wanted {
                        break true;
                    }
                    match stream.line() {
                        Ok(Some(line)) => {
                            if let Some(data) = line.strip_prefix("data: ") {
                                if let Ok(value) = serde_json::from_str(data) {
                                    on(Event::State(value));
                                }
                            }
                        }
                        _ => break false,
                    }
                }
            }
            _ => false,
        };
        if reopened {
            continue;
        }
        if connected {
            // The mod reopens its listener when LAN access changes; one quick
            // retry avoids flashing "disconnected" for that.
            std::thread::sleep(timing.retry.min(Duration::from_millis(600)));
            if client.alive() {
                continue;
            }
            connected = false;
            on(Event::Disconnected);
        }
        let mut waited = Duration::ZERO;
        while waited < timing.retry && !stop.load(Ordering::Relaxed) {
            let step = Duration::from_millis(100).min(timing.retry);
            std::thread::sleep(step);
            waited += step;
        }
    }
}
