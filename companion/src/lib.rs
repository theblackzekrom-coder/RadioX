//! Everything in RadioX Companion that does not need a window, so it can be
//! tested on its own.

pub mod config;
pub mod http;
pub mod install;
pub mod live;
pub mod logic;
#[cfg(windows)]
pub mod platform;
