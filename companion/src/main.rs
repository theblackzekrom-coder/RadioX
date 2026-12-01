//! RadioX Companion: a small native window and tray icon that drives the mod
//! over its local HTTP API. No web view.
//!
//!   RadioX.exe [--tray] [--port N] [--page N] [--allow-second]

#![cfg_attr(not(debug_assertions), windows_subsystem = "windows")]

mod app;

fn main() {
    app::run();
}
