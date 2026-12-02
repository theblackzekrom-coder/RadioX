//! Connects the window, the tray and the mod.
//!
//! Network work happens on two threads (the live stream and a request worker);
//! the window is only touched on the main thread. While hidden or minimised,
//! nothing is polled and nothing is drawn.

use radiox_companion::config::{self, Config};
use radiox_companion::http::Client;
use radiox_companion::live::{Event, Live, Timing};
use radiox_companion::logic::{self, GameAction, GameWatch, Progress};
use radiox_companion::platform;
use serde_json::{json, Value};
use slint::{CloseRequestResponse, ComponentHandle, ModelRc, SharedString, VecModel};
use std::cell::RefCell;
use std::rc::Rc;
use std::sync::mpsc::{channel, Sender};
use std::sync::Arc;
use std::time::{Duration, Instant};
use tray_icon::menu::{Menu, MenuEvent, MenuItem, PredefinedMenuItem};
use tray_icon::{Icon, MouseButton, MouseButtonState, TrayIconBuilder, TrayIconEvent};

slint::include_modules!();

#[path = "setup.rs"]
mod setup;

const ICON: &[u8] = include_bytes!("../../docs/branding/icon-256.png");

type Job = Box<dyn FnOnce(Client) + Send>;

#[derive(Default)]
pub(crate) struct State {
    pub(crate) config: Config,
    live: Option<Value>,
    received: Option<Instant>,
    artwork_key: String,
}

thread_local! {
    static STATE: RefCell<State> = RefCell::new(State::default());
}

#[derive(Clone)]
struct App {
    window: slint::Weak<MainWindow>,
    jobs: Sender<Job>,
}

fn text(value: &Value) -> SharedString {
    value.as_str().unwrap_or_default().into()
}

fn number(value: &Value) -> f32 {
    value.as_f64().unwrap_or_default() as f32
}

fn index_of(list: &[&str], value: &Value) -> i32 {
    list.iter()
        .position(|item| Some(*item) == value.as_str())
        .unwrap_or(0) as i32
}

fn button_index(value: &Value) -> i32 {
    let name = value.as_str().unwrap_or("None");
    logic::BUTTONS.iter().position(|b| b.0 == name).unwrap_or(0) as i32
}

impl App {
    /// Runs `work` on the request thread, then `then` with its result on the
    /// window's thread. Failures show in the message strip.
    fn request(
        &self,
        work: impl FnOnce(Client) -> std::io::Result<Value> + Send + 'static,
        then: impl FnOnce(&MainWindow, Value) + Send + 'static,
    ) {
        let window = self.window.clone();
        let _ = self.jobs.send(Box::new(move |client| {
            let result = work(client);
            let _ = window.upgrade_in_event_loop(move |window| match result {
                Ok(value) => then(&window, value),
                // Once disconnected, the connection screen says it all.
                Err(error) if window.get_connected() => {
                    window.set_message(error.to_string().into());
                }
                Err(_) => {}
            });
        }));
    }

    fn fetch(&self, path: &'static str, then: impl FnOnce(&MainWindow, Value) + Send + 'static) {
        self.request(move |c| c.get_json(path), then);
    }

    fn send(
        &self,
        path: &'static str,
        body: Value,
        then: impl FnOnce(&MainWindow, Value) + Send + 'static,
    ) {
        if let Some(window) = self.window.upgrade() {
            window.set_message("".into());
        }
        self.request(move |c| c.post_json(path, &body), then);
    }

    /// Reads what the current page shows.
    fn refresh(&self) {
        let Some(window) = self.window.upgrade() else {
            return;
        };
        if window.get_page() == 5 {
            setup::show(&window);
            return;
        }
        if !window.get_connected() {
            return;
        }
        match window.get_page() {
            0 => {
                self.fetch("/api/state", show_sources);
                self.fetch("/api/apps", show_apps);
            }
            1 => self.fetch("/api/controls", show_controls),
            2 => self.fetch("/api/rattle", show_rattle),
            3 => self.fetch("/api/hud", show_hud),
            _ => self.fetch("/api/system", show_system),
        }
    }
}

fn show_sources(w: &MainWindow, state: Value) {
    w.set_source_id(text(&state["activeSource"]));
    w.set_app_target(text(&state["app"]["targetExe"]));
    let list = state["app"]["favorites"].as_str().unwrap_or_default();
    let favorites: Vec<AppEntry> = logic::favorites(list)
        .into_iter()
        .map(|exe| AppEntry {
            label: logic::short_name(&exe).into(),
            exe: exe.into(),
            detail: "".into(),
        })
        .collect();
    w.set_favorites(ModelRc::new(VecModel::from(favorites)));
}

fn show_apps(w: &MainWindow, reply: Value) {
    let entries: Vec<AppEntry> = reply["apps"]
        .as_array()
        .map(|apps| {
            apps.iter()
                .map(|app| {
                    let exe = app["exe"].as_str().unwrap_or_default();
                    let state = if app["playing"] == true {
                        "playing"
                    } else {
                        "quiet"
                    };
                    let title = app["title"].as_str().unwrap_or_default();
                    AppEntry {
                        exe: exe.into(),
                        label: logic::short_name(exe).into(),
                        detail: if title.is_empty() {
                            state.into()
                        } else {
                            format!("{state} · {title}").into()
                        },
                    }
                })
                .collect()
        })
        .unwrap_or_default();
    w.set_apps(ModelRc::new(VecModel::from(entries)));
}

fn show_controls(w: &MainWindow, c: Value) {
    w.set_pad_mode(index_of(&["single", "chord", "off"], &c["padMode"]));
    w.set_pad_button(button_index(&c["padButton"]));
    w.set_pad_modifier(button_index(&c["padModifier"]));
    w.set_pad_next(button_index(&c["padNext"]));
    w.set_pad_previous(button_index(&c["padPrevious"]));
    w.set_key_next(text(&c["keyNext"]));
    w.set_key_previous(text(&c["keyPrevious"]));
    w.set_panic_key(text(&c["panicKey"]));
    w.set_media_keys(c["mediaKeys"] == true);
    w.set_sound(c["sound"] == true);
    w.set_sound_volume(number(&c["soundVolume"]));
    let field = |key: &str| c[key].as_str().unwrap_or("None").to_string();
    let chord = [field("padModifier"), field("padNext"), field("padPrevious")];
    let warnings: Vec<SharedString> = logic::conflicts(
        &field("padMode"),
        &field("padButton"),
        [&chord[0], &chord[1], &chord[2]],
    )
    .into_iter()
    .map(Into::into)
    .collect();
    w.set_warnings(ModelRc::new(VecModel::from(warnings)));
}

fn show_rattle(w: &MainWindow, r: Value) {
    w.set_rattle_on(r["enabled"] == true);
    w.set_shake(r["shake"] == true);
    w.set_deadening(number(&r["deadening"]));
    w.set_camera_mode(text(&r["cameraMode"]));
    w.set_camera_text(if r["suppressed"] == true {
        "Off while safe mode is on.".into()
    } else if r["cameraMode"] == "auto" {
        format!(
            "Tracking: {} ({} mix)",
            r["tracking"]["name"].as_str().unwrap_or("-"),
            r["tracking"]["mix"].as_str().unwrap_or("-")
        )
        .into()
    } else {
        "Manual override.".into()
    });
    let car = &r["car"];
    let ordinal = car["ordinal"].as_i64().unwrap_or(0);
    w.set_car_known(ordinal > 0);
    w.set_car_name(match car["name"].as_str() {
        Some(name) if !name.is_empty() => name.into(),
        _ => format!("Car #{ordinal}").into(),
    });
    w.set_car_detail(match car["basis"].as_str() {
        Some("saved") => "Your saved value for this car".into(),
        Some("table") => format!("Type: {}", car["type"].as_str().unwrap_or("-")).into(),
        _ => "Not in the table: from class and cylinders".into(),
    });
    w.set_car_saved(car["custom"] == true);
    w.set_looseness(number(&car["looseness"]));
    w.set_testing(r["testing"] == true);
    let data = &r["dataOut"];
    let silent_ms = data["lastAgeMs"].as_i64().unwrap_or(-1);
    w.set_data_out(if data["failed"] == true {
        match data["portOwner"].as_str() {
            Some(owner) if !owner.is_empty() => format!(
                "UDP port {} is in use by {owner}. Close it or use another port.",
                data["port"]
            ),
            _ => format!("UDP port {} is in use by another program.", data["port"]),
        }
        .into()
    } else if data["listening"] != true {
        "Listening starts when Bass rattle is on.".into()
    } else if !(0..5000).contains(&silent_ms) {
        // The step-by-step card, shown whenever no packets arrived for 5 seconds.
        let mut card = format!(
            "Set up Data Out in Forza Horizon 5:
1. Settings > HUD and Gameplay.
2. Data Out: On.
3. Data Out IP Address: 127.0.0.1.
4. Data Out IP Port: {}.
5. Packet format: Car Dash if offered (Sled also works).
Packets only flow while you are driving.",
            data["port"]
        );
        if data["unparsed"].as_i64().unwrap_or(0) > 0 && data["total"].as_i64().unwrap_or(0) == 0 {
            card.push_str(&format!(
                "
Data is arriving but cannot be read: {} bytes per packet (232, 311 or 324 expected).",
                data["unparsedLength"]
            ));
        }
        card.into()
    } else {
        format!(
            "{} packets per second, last car ID {}",
            data["packetsPerSecond"], data["lastCarId"]
        )
        .into()
    });
    w.set_cabin_line(if ordinal > 0 {
        format!(
            "{} ({}), cabin profile: {}",
            car["name"].as_str().unwrap_or("-"),
            car["type"].as_str().unwrap_or("-"),
            r["cabin"]["profileName"].as_str().unwrap_or("-")
        )
        .into()
    } else {
        "".into()
    });
    w.set_cabin_output(text(&r["cabin"]["output"]));
    let hs = &r["hapticsSettings"];
    let hx = &r["haptics"];
    let ctl = &r["controller"];
    w.set_haptics_testing(hx["feelTest"] == true);
    w.set_haptics_offset(number(&hx["offsetMs"]));
    w.set_ds_present(ctl["dualsense"] == true);
    w.set_ds_allow(hs["dualsenseAudio"] == true);
    w.set_ds_low(number(&hs["dsLowHz"]));
    w.set_ds_high(number(&hs["dsHighHz"]));
    let level = |v: &Value| format!("{:.2}", v.as_f64().unwrap_or(0.0));
    w.set_haptics_diag(
        format!(
            "Controller: {} ({})
Path: {}
Game rumble API: {} at {} calls/s
Game {}, {}  Music {}, {}  Merged {}, {}{}",
            ctl["type"].as_str().unwrap_or("-"),
            ctl["connection"].as_str().unwrap_or("-"),
            if hx["path"] == "dualsense-audio" {
                "DualSense audio haptics"
            } else {
                "Rumble merge"
            },
            hx["gameApi"].as_str().unwrap_or("none seen yet"),
            hx["callsPerSecond"].as_i64().unwrap_or(0),
            level(&hx["game"][0]),
            level(&hx["game"][1]),
            level(&hx["music"][0]),
            level(&hx["music"][1]),
            level(&hx["out"][0]),
            level(&hx["out"][1]),
            match ctl["audio"]["error"].as_str() {
                Some(e) if !e.is_empty() => format!(
                    "
{e}"
                ),
                _ => String::new(),
            }
        )
        .into(),
    );
    w.set_haptics_on(hs["enabled"] == true);
    w.set_haptics_intensity(number(&hs["intensity"]));
    w.set_haptics_note(
        (match r["haptics"]["state"].as_str() {
            Some("active") => "Hooked into the game's rumble.".to_string(),
            Some("waiting for the game") => "Hooked, waiting for the game to rumble.".to_string(),
            Some("safe") => "Off in safe mode.".to_string(),
            Some("fault") => format!(
                "Disabled after a fault; the game's rumble is untouched: {}",
                r["haptics"]["fault"].as_str().unwrap_or("")
            ),
            Some("not hooked") => {
                "The game does not use XInput rumble here, so haptics are off.".to_string()
            }
            _ => "Off.".to_string(),
        } + " Wireless controllers use more battery with haptics on.")
            .into(),
    );
    let emitters: Vec<Emitter> = r["emitters"]
        .as_array()
        .map(|list| {
            list.iter()
                .map(|e| Emitter {
                    id: text(&e["id"]),
                    name: text(&e["name"]),
                    level: e["level"].as_i64().unwrap_or(100) as i32,
                    muted: e["muted"] == true,
                    activity: number(&e["activity"]),
                })
                .collect()
        })
        .unwrap_or_default();
    // Replacing the list would end a slider drag, so only do it on a change.
    use slint::Model;
    let current = w.get_emitters();
    let same = current.row_count() == emitters.len()
        && emitters.iter().enumerate().all(|(i, e)| {
            current
                .row_data(i)
                .is_some_and(|c| c.id == e.id && c.level == e.level && c.muted == e.muted)
        });
    if !same {
        w.set_emitters(ModelRc::new(VecModel::from(emitters)));
    }
}

fn show_hud(w: &MainWindow, h: Value) {
    w.set_hud_mode(index_of(&["off", "change", "always"], &h["mode"]));
    w.set_hud_position(index_of(
        &[
            "speedometer",
            "bottom-right",
            "bottom-center",
            "bottom-left",
            "top-right",
            "top-center",
            "top-left",
        ],
        &h["position"],
    ));
    w.set_hud_seconds(number(&h["seconds"]));
    w.set_hud_scale(number(&h["scale"]));
    w.set_hud_opacity(number(&h["opacity"]));
    w.set_hud_x(number(&h["offsetX"]));
    w.set_hud_y(number(&h["offsetY"]));
    w.set_hud_accent(text(&h["accent"]));
    w.set_hud_art(h["art"] == true);
}

fn show_system(w: &MainWindow, s: Value) {
    w.set_version(
        format!(
            "{} {}",
            s["name"].as_str().unwrap_or("RadioX"),
            s["version"].as_str().unwrap_or_default()
        )
        .into(),
    );
    let safe = &s["safeMode"];
    w.set_safe_mode(safe["active"] == true);
    w.set_safe_text(match (safe["active"] == true, safe["reason"].as_str()) {
        (false, _) => "".into(),
        (_, Some("crash")) => "On because the last game session did not end cleanly.".into(),
        (_, Some("hotkey")) => "On because the safe mode hotkey was pressed.".into(),
        _ => "On.".into(),
    });
    let lan = &s["lan"];
    w.set_lan_on(lan["enabled"] == true);
    let urls: Vec<&str> = lan["urls"]
        .as_array()
        .map(|u| u.iter().filter_map(Value::as_str).collect())
        .unwrap_or_default();
    w.set_lan_detail(if lan["enabled"] == true {
        format!(
            "PIN {}\nOn your phone open: {}\nUse only on a network you trust: anyone on it with the PIN can control playback, and the connection is not encrypted.",
            lan["pin"].as_str().unwrap_or("-"),
            if urls.is_empty() { "(no network found)".into() } else { urls.join("  ") }
        )
        .into()
    } else {
        "Off: only this PC can reach the dashboard.".into()
    });
    let failed: Vec<&str> = s["features"]
        .as_array()
        .map(|f| {
            f.iter()
                .filter(|f| f["ok"] == false)
                .filter_map(|f| f["id"].as_str())
                .collect()
        })
        .unwrap_or_default();
    w.set_problems(if failed.is_empty() {
        "".into()
    } else {
        format!(
            "Stopped after an error: {}. Export a debug bundle.",
            failed.join(", ")
        )
        .into()
    });
}

fn hidden(window: &MainWindow) -> bool {
    !window.window().is_visible() || window.window().is_minimized()
}

/// Draws the latest live state; the progress advances from when it arrived.
fn draw(app: &App) {
    let Some(window) = app.window.upgrade() else {
        return;
    };
    if hidden(&window) {
        return;
    }
    STATE.with_borrow_mut(|state| {
        let Some(live) = &state.live else { return };
        window.set_track_title(text(&live["title"]));
        window.set_track_artist(text(&live["artist"]));
        let source = live["sourceName"].as_str().unwrap_or_default();
        let name = live["appName"].as_str().unwrap_or_default();
        window.set_source_line(
            if name.is_empty() {
                source.to_string()
            } else {
                format!("{source} · {name}")
            }
            .into(),
        );
        window.set_playing(live["playing"] == true);
        window.set_can_control(live["available"] == true);
        let progress = Progress {
            position_ms: live["positionMs"].as_u64(),
            duration_ms: live["durationMs"].as_u64().unwrap_or(0),
            playing: live["playing"] == true,
        };
        let since = state.received.map_or(0, |t| t.elapsed().as_millis() as u64);
        match progress.at(since) {
            Some(shown) => {
                window.set_has_progress(true);
                window.set_progress(shown.fraction);
                window.set_elapsed(shown.elapsed.into());
                window.set_total(shown.total.into());
            }
            None => window.set_has_progress(false),
        }
        if let Some(meters) = live["meters"].as_array() {
            let values: Vec<f32> = meters.iter().map(number).collect();
            window.set_meters(ModelRc::new(VecModel::from(values)));
        }
        let key = live["artworkKey"].as_str().unwrap_or_default().to_string();
        if key != state.artwork_key {
            state.artwork_key.clone_from(&key);
            if key.is_empty() {
                window.set_has_art(false);
            } else {
                load_art(app);
            }
        }
    });
}

fn load_art(app: &App) {
    let window = app.window.clone();
    let _ = app.jobs.send(Box::new(move |client| {
        // Decoded and shrunk off the window's thread.
        let pixels = client
            .get("/api/artwork")
            .ok()
            .filter(|r| r.status == 200)
            .and_then(|r| image::load_from_memory(&r.body).ok())
            .map(|picture| picture.thumbnail(300, 300).into_rgba8());
        let _ = window.upgrade_in_event_loop(move |w| match pixels {
            Some(p) => {
                let buffer = slint::SharedPixelBuffer::<slint::Rgba8Pixel>::clone_from_slice(
                    p.as_raw(),
                    p.width(),
                    p.height(),
                );
                w.set_art(slint::Image::from_rgba8(buffer));
                w.set_has_art(true);
            }
            None => w.set_has_art(false),
        });
    }));
}

fn show_window(window: &MainWindow) {
    let _ = window.show();
    window.window().set_minimized(false);
}

fn remember_window(window: &MainWindow) {
    if hidden(window) {
        return;
    }
    let position = window.window().position();
    let size = window.window().size();
    STATE.with_borrow_mut(|state| {
        let placed = config::Window {
            x: position.x,
            y: position.y,
            width: size.width,
            height: size.height,
        };
        if state.config.window != Some(placed) && placed.is_usable(platform::desktop()) {
            state.config.window = Some(placed);
            save_config(&state.config);
        }
    });
}

fn save_config(config: &Config) {
    if let Err(error) = config::save(&config::directory(), config) {
        log(&format!("could not save settings: {error}"));
    }
}

fn log(line: &str) {
    use std::io::Write;
    let dir = config::directory();
    let _ = std::fs::create_dir_all(&dir);
    let path = dir.join("companion.log");
    // Kept small: start again past 256 KB.
    if std::fs::metadata(&path).is_ok_and(|m| m.len() > 256 * 1024) {
        let _ = std::fs::rename(&path, dir.join("companion.1.log"));
    }
    if let Ok(mut file) = std::fs::OpenOptions::new()
        .create(true)
        .append(true)
        .open(path)
    {
        let seconds = std::time::SystemTime::now()
            .duration_since(std::time::UNIX_EPOCH)
            .map_or(0, |d| d.as_secs());
        let _ = writeln!(file, "{seconds} {line}");
    }
}

fn tray_icon_image() -> Option<Icon> {
    let picture = image::load_from_memory(ICON).ok()?;
    let small = picture
        .resize_exact(32, 32, image::imageops::FilterType::Lanczos3)
        .into_rgba8();
    Icon::from_rgba(small.into_raw(), 32, 32).ok()
}

fn export_bundle(app: &App) {
    let window = app.window.clone();
    let _ = app.jobs.send(Box::new(move |client| {
        let message = match client.get("/api/debug-bundle") {
            Ok(reply) if reply.status == 200 => {
                match rfd::FileDialog::new()
                    .set_title("Save the RadioX debug bundle")
                    .set_file_name("radiox-debug.zip")
                    .add_filter("Zip", &["zip"])
                    .save_file()
                {
                    Some(path) => match std::fs::write(&path, &reply.body) {
                        Ok(()) => "Saved. Look through it before sharing.".to_string(),
                        Err(error) => format!("Could not save: {error}"),
                    },
                    None => String::new(),
                }
            }
            _ => "Could not get the debug bundle from the mod.".to_string(),
        };
        let _ = window.upgrade_in_event_loop(move |w| w.set_message(message.into()));
    }));
}

fn wire(window: &MainWindow, app: &App) {
    macro_rules! on {
        ($method:ident, $app:ident, || $body:block) => {{
            let $app = app.clone();
            window.$method(move || $body);
        }};
        ($method:ident, $app:ident, |$($arg:ident : $type:ty),*| $body:block) => {{
            let $app = app.clone();
            window.$method(move |$($arg: $type),*| $body);
        }};
    }
    on!(on_transport, app, |action: SharedString| {
        app.send(
            "/api/transport",
            json!({ "action": action.as_str() }),
            |w, reply| {
                if reply["ok"] == false {
                    w.set_message("The player did not accept that command.".into());
                }
            },
        );
    });
    on!(on_pick_source, app, |source: SharedString| {
        app.send(
            "/api/source/switch",
            json!({ "source": source.as_str() }),
            move |w, _| {
                w.set_source_id(source);
                w.invoke_page_changed(0);
            },
        );
    });
    on!(on_pick_app, app, |exe: SharedString| {
        app.send(
            "/api/source/app/config",
            json!({ "targetExe": exe.as_str(), "mediaSessionId": "" }),
            move |w, _| w.set_app_target(exe),
        );
    });
    on!(
        on_skip_set,
        app,
        |key: SharedString, value: SharedString| {
            // Buttons arrive as their shown names.
            let mut value = value.to_string();
            if key.starts_with("pad") && key != "padMode" {
                if let Some(b) = logic::BUTTONS.iter().find(|b| b.1 == value) {
                    value = b.0.to_string();
                }
            }
            let typed = match key.as_str() {
                "mediaKeys" | "sound" => json!(value == "true"),
                "soundVolume" => json!(value.parse::<u32>().unwrap_or(40)),
                _ => json!(value.trim()),
            };
            if let Some(w) = app.window.upgrade() {
                w.set_message("".into());
            }
            let body = json!({ key.as_str(): typed });
            let window = app.window.clone();
            let _ = app.jobs.send(Box::new(move |client| {
                let result = client.post_json("/api/controls", &body);
                let _ = window.upgrade_in_event_loop(move |w| match result {
                    Ok(reply) => show_controls(&w, reply),
                    Err(error) => {
                        // Shows why, and puts the form back to what is saved.
                        w.set_message(error.to_string().into());
                        w.invoke_page_changed(1);
                    }
                });
            }));
        }
    );
    on!(on_car_set, app, |key: SharedString, value: SharedString| {
        let typed = match key.as_str() {
            "enabled" | "shake" => json!(value == "true"),
            "camera" => json!(value.as_str()),
            _ => value.parse::<i64>().map_or(Value::Null, Value::from),
        };
        app.send("/api/rattle", json!({ key.as_str(): typed }), show_rattle);
    });
    on!(
        on_emitter_set,
        app,
        |id: SharedString, key: SharedString, value: SharedString| {
            let typed = if key == "muted" {
                json!(value == "true")
            } else {
                json!(value.parse::<i64>().unwrap_or(100))
            };
            app.send(
                "/api/rattle",
                json!({ "emitter": { "id": id.as_str(), key.as_str(): typed } }),
                show_rattle,
            );
        }
    );
    on!(
        on_haptics_set,
        app,
        |key: SharedString, value: SharedString| {
            let typed = if key == "enabled" || key == "dualsenseAudio" {
                json!(value == "true")
            } else {
                value.parse::<i64>().map_or(Value::Null, Value::from)
            };
            app.send(
                "/api/rattle",
                json!({ "haptics": { key.as_str(): typed } }),
                show_rattle,
            );
        }
    );
    on!(
        on_cabin_set,
        app,
        |key: SharedString, value: SharedString| {
            app.send(
                "/api/rattle",
                json!({ "cabin": { key.as_str(): value.as_str() } }),
                show_rattle,
            );
        }
    );
    on!(on_feel_test, app, || {
        app.send("/api/haptics/test", json!({}), |_, _| {});
    });
    on!(on_feel_stop, app, || {
        app.send("/api/haptics/test/stop", json!({}), |_, _| {});
    });
    on!(on_tap_along, app, || {
        app.send("/api/haptics/tap", json!({}), |_, _| {});
    });
    on!(on_car_test, app, || {
        app.send("/api/rattle/test", json!({}), |w, _| w.set_testing(true));
    });
    on!(on_hud_set, app, |key: SharedString, value: SharedString| {
        let typed = match key.as_str() {
            "mode" | "position" | "accent" => json!(value.trim()),
            "art" => json!(value == "true"),
            _ => json!(value.parse::<i64>().unwrap_or(0)),
        };
        app.send("/api/hud", json!({ key.as_str(): typed }), show_hud);
    });
    on!(on_hud_preview, app, || {
        app.send("/api/hud/preview", json!({}), |w, _| {
            w.set_message("Showing on the game for 10 seconds.".into());
        });
    });
    on!(on_safe_set, app, |active: bool| {
        app.send("/api/safemode", json!({ "active": active }), show_system);
    });
    on!(on_lan_set, app, |enabled: bool| {
        app.send("/api/lan", json!({ "enabled": enabled }), show_system);
    });
    on!(on_export_bundle, app, || { export_bundle(&app) });
    window.on_open_dashboard(|| {
        let port = STATE.with_borrow(|s| s.config.port);
        platform::open_url(&format!("http://127.0.0.1:{port}/"));
    });
    on!(on_page_changed, app, |_page: i32| { app.refresh() });
    on!(on_app_set, app, |key: SharedString, value: bool| {
        STATE.with_borrow_mut(|state| {
            match key.as_str() {
                "closeToTray" => state.config.close_to_tray = value,
                "startWithGame" => state.config.start_with_game = value,
                _ => {
                    let exe = std::env::current_exe().unwrap_or_default();
                    let command = logic::autostart_command(&exe.to_string_lossy());
                    if platform::set_autostart(value.then_some(command.as_str())) {
                        state.config.start_with_windows = value;
                    } else if let Some(w) = app.window.upgrade() {
                        w.set_start_with_windows(state.config.start_with_windows);
                        w.set_message("Windows refused the start-up entry.".into());
                    }
                }
            }
            save_config(&state.config);
        });
    });
}

pub fn run() {
    std::panic::set_hook(Box::new(|info| log(&format!("crash: {info}"))));
    let arguments: Vec<String> = std::env::args().skip(1).collect();
    let flag = |name: &str| arguments.iter().any(|a| a == name);
    let value = |name: &str| {
        arguments
            .iter()
            .position(|a| a == name)
            .and_then(|i| arguments.get(i + 1))
            .and_then(|v| v.parse::<u32>().ok())
    };
    if let Some(code) = setup::command_line(&arguments) {
        std::process::exit(code);
    }
    let instance = if flag("--allow-second") {
        None
    } else {
        match platform::Instance::acquire("RadioXCompanion") {
            Some(instance) => Some(instance),
            None => return,
        }
    };

    let mut settings = config::load(&config::directory());
    let port = value("--port").map_or(settings.port, |p| p as u16);
    settings.port = port;
    let window = match MainWindow::new() {
        Ok(window) => window,
        Err(error) => {
            log(&format!("cannot open a window: {error}"));
            return;
        }
    };
    window.set_close_to_tray(settings.close_to_tray);
    window.set_start_with_game(settings.start_with_game);
    window.set_start_with_windows(settings.start_with_windows);
    let labels: Vec<SharedString> = logic::BUTTONS.iter().map(|b| b.1.into()).collect();
    window.set_buttons(ModelRc::new(VecModel::from(labels)));
    if let Some(page) = value("--page") {
        window.set_page(page.min(5) as i32);
    }
    if let Some(saved) = settings.window.filter(|w| w.is_usable(platform::desktop())) {
        window
            .window()
            .set_size(slint::PhysicalSize::new(saved.width, saved.height));
        window
            .window()
            .set_position(slint::PhysicalPosition::new(saved.x, saved.y));
    }
    STATE.with_borrow_mut(|s| s.config = settings);

    let (jobs, queue) = channel::<Job>();
    let client = Client { port };
    std::thread::spawn(move || {
        for job in queue {
            job(client);
        }
    });
    let app = App {
        window: window.as_weak(),
        jobs,
    };
    wire(&window, &app);
    setup::wire(&window);
    if flag("--setup") {
        window.set_page(5);
    }
    if window.get_page() == 5 {
        setup::show(&window);
    }

    // The live stream pushes changes; the window thread draws them.
    thread_local! {
        static APP: RefCell<Option<App>> = const { RefCell::new(None) };
    }
    APP.set(Some(app.clone()));
    let weak = window.as_weak();
    let live = Rc::new(Live::start(client, Timing::default(), move |event| {
        let _ = weak.upgrade_in_event_loop(move |w| {
            APP.with_borrow(|app| {
                let Some(app) = app else { return };
                match event {
                    Event::Connected => {
                        w.set_connected(true);
                        w.set_message("".into());
                        app.refresh();
                    }
                    Event::Disconnected => {
                        w.set_connected(false);
                        w.set_message("".into());
                        STATE.with_borrow_mut(|s| {
                            s.live = None;
                            s.artwork_key.clear();
                        });
                    }
                    Event::State(value) => {
                        let source_changed = STATE.with_borrow_mut(|s| {
                            let changed = s.live.as_ref().is_some_and(|old| {
                                old["source"] != value["source"]
                                    || old["safeMode"] != value["safeMode"]
                            });
                            s.live = Some(value);
                            s.received = Some(Instant::now());
                            changed
                        });
                        draw(app);
                        if source_changed && !hidden(&w) {
                            app.refresh();
                        }
                    }
                }
            });
        });
    }));

    // The tray icon. Its menu and clicks arrive on this thread's message loop.
    let menu = Menu::new();
    let previous = MenuItem::with_id("previous", "Previous", true, None);
    let toggle = MenuItem::with_id("toggle", "Play / Pause", true, None);
    let next = MenuItem::with_id("next", "Next", true, None);
    let show = MenuItem::with_id("show", "Show", true, None);
    let quit = MenuItem::with_id("quit", "Quit", true, None);
    let _ = menu.append_items(&[
        &previous,
        &toggle,
        &next,
        &PredefinedMenuItem::separator(),
        &show,
        &quit,
    ]);
    let weak = window.as_weak();
    MenuEvent::set_event_handler(Some(Arc::new(move |event: MenuEvent| {
        let _ = weak.upgrade_in_event_loop(move |w| match event.id.0.as_str() {
            "show" => show_window(&w),
            "quit" => {
                remember_window(&w);
                let _ = slint::quit_event_loop();
            }
            action => w.invoke_transport(action.into()),
        });
    })));
    let weak = window.as_weak();
    TrayIconEvent::set_event_handler(Some(move |event: TrayIconEvent| {
        if let TrayIconEvent::Click {
            button: MouseButton::Left,
            button_state: MouseButtonState::Up,
            ..
        } = event
        {
            let _ = weak.upgrade_in_event_loop(|w| show_window(&w));
        }
    }));
    let mut builder = TrayIconBuilder::new()
        .with_menu(Box::new(menu))
        .with_menu_on_left_click(false)
        .with_tooltip("RadioX");
    if let Some(icon) = tray_icon_image() {
        builder = builder.with_icon(icon);
    }
    let tray = builder.build();
    if let Err(error) = &tray {
        log(&format!("no tray icon: {error}"));
    }
    let has_tray = tray.is_ok();

    let weak = window.as_weak();
    window.window().on_close_requested(move || {
        let Some(w) = weak.upgrade() else {
            return CloseRequestResponse::HideWindow;
        };
        remember_window(&w);
        if !(has_tray && STATE.with_borrow(|s| s.config.close_to_tray)) {
            let _ = slint::quit_event_loop();
        }
        CloseRequestResponse::HideWindow
    });

    if let Some(instance) = instance {
        let weak = window.as_weak();
        instance.watch(move || {
            let _ = weak.upgrade_in_event_loop(|w| show_window(&w));
        });
    }

    // One slow timer for everything periodic. Hidden, it only checks that.
    let ticker = slint::Timer::default();
    {
        let app = app.clone();
        let live = live.clone();
        let mut ticks = 0u32;
        let mut watch = GameWatch::default();
        let mut was_visible = false;
        ticker.start(
            slint::TimerMode::Repeated,
            Duration::from_millis(500),
            move || {
                ticks = ticks.wrapping_add(1);
                let Some(w) = app.window.upgrade() else {
                    return;
                };
                let visible = !hidden(&w);
                let car = visible && w.get_page() == 2 && w.get_connected();
                live.set_meters(car);
                // Every 5 s: has the game started or closed?
                if ticks % 10 == 1 {
                    let (enabled, stays) = STATE
                        .with_borrow(|s| (s.config.start_with_game, s.config.start_with_windows));
                    let running = enabled && platform::any_process(logic::is_game_process);
                    match watch.step(enabled, stays, running) {
                        GameAction::Show => show_window(&w),
                        GameAction::Hide => {
                            remember_window(&w);
                            let _ = w.hide();
                        }
                        GameAction::Quit => {
                            remember_window(&w);
                            let _ = slint::quit_event_loop();
                        }
                        GameAction::None => {}
                    }
                }
                let returned = visible && !was_visible;
                was_visible = visible;
                if !visible {
                    return;
                }
                if returned {
                    // Catch up on what arrived while nothing was being drawn.
                    draw(&app);
                    app.refresh();
                }
                if w.get_playing() {
                    draw(&app);
                }
                // Pages whose contents change without a live message.
                if car && ticks.is_multiple_of(3) {
                    app.fetch("/api/rattle", show_rattle);
                } else if ticks.is_multiple_of(6) && matches!(w.get_page(), 0 | 4) {
                    app.refresh();
                }
                if ticks.is_multiple_of(4) {
                    remember_window(&w);
                }
            },
        );
    }
    if !(flag("--tray") && has_tray) {
        show_window(&window);
    }
    if let Err(error) = slint::run_event_loop_until_quit() {
        log(&format!("window loop failed: {error}"));
    }
    drop(ticker);
    drop(tray);
    drop(live);
    APP.set(None);
}
