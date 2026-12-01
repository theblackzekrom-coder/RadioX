//! The app's own settings, in %LOCALAPPDATA%\RadioX\companion.json (or the
//! folder named by RADIOX_COMPANION_DIR). The mod's settings stay in the mod.

use serde::{Deserialize, Serialize};
use std::path::{Path, PathBuf};

#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
#[serde(default)]
pub struct Config {
    /// Closing the window keeps the app in the tray.
    pub close_to_tray: bool,
    /// Show when the game starts, leave when it closes.
    pub start_with_game: bool,
    pub start_with_windows: bool,
    /// Window position and size in physical pixels; empty until first saved.
    pub window: Option<Window>,
    pub port: u16,
    /// The game folder last chosen on the setup page.
    pub game_folder: Option<String>,
}

#[derive(Clone, Copy, Debug, PartialEq, Serialize, Deserialize)]
pub struct Window {
    pub x: i32,
    pub y: i32,
    pub width: u32,
    pub height: u32,
}

impl Default for Config {
    fn default() -> Self {
        Config {
            game_folder: None,
            close_to_tray: true,
            start_with_game: false,
            start_with_windows: false,
            window: None,
            port: 8103,
        }
    }
}

impl Window {
    /// Whether the saved rectangle is worth restoring: a sane size, and a
    /// title bar that can still be reached on the given desktop area.
    pub fn is_usable(&self, desktop: (i32, i32, u32, u32)) -> bool {
        let (left, top, width, height) = desktop;
        let right = left + width as i32;
        let bottom = top + height as i32;
        (320..=10_000).contains(&self.width)
            && (320..=10_000).contains(&self.height)
            && self.x + self.width as i32 > left + 80
            && self.x < right - 80
            && self.y >= top - 8
            && self.y < bottom - 40
    }
}

pub fn directory() -> PathBuf {
    if let Some(dir) = std::env::var_os("RADIOX_COMPANION_DIR") {
        return PathBuf::from(dir);
    }
    let base = std::env::var_os("LOCALAPPDATA")
        .map(PathBuf::from)
        .unwrap_or_else(std::env::temp_dir);
    base.join("RadioX")
}

/// A missing or damaged file gives the defaults.
pub fn load(dir: &Path) -> Config {
    std::fs::read(dir.join("companion.json"))
        .ok()
        .and_then(|bytes| serde_json::from_slice(&bytes).ok())
        .unwrap_or_default()
}

/// Written to a temporary file first, so a crash cannot leave half a file.
pub fn save(dir: &Path, config: &Config) -> std::io::Result<()> {
    std::fs::create_dir_all(dir)?;
    let temporary = dir.join("companion.json.tmp");
    std::fs::write(&temporary, serde_json::to_vec_pretty(config)?)?;
    std::fs::rename(temporary, dir.join("companion.json"))
}

#[cfg(test)]
mod tests {
    use super::*;

    fn scratch(name: &str) -> PathBuf {
        let dir = std::env::temp_dir().join(format!("radiox-config-{name}-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&dir);
        dir
    }

    #[test]
    fn defaults_are_opt_in() {
        let c = Config::default();
        assert!(c.close_to_tray && !c.start_with_game && !c.start_with_windows);
        assert_eq!(c.port, 8103);
    }

    #[test]
    fn round_trips_and_survives_damage() {
        let dir = scratch("round");
        assert_eq!(load(&dir), Config::default());
        let c = Config {
            start_with_game: true,
            window: Some(Window {
                x: -200,
                y: 40,
                width: 500,
                height: 700,
            }),
            ..Config::default()
        };
        save(&dir, &c).unwrap();
        assert_eq!(load(&dir), c);
        std::fs::write(dir.join("companion.json"), b"{ not json").unwrap();
        assert_eq!(load(&dir), Config::default());
        std::fs::write(dir.join("companion.json"), br#"{"close_to_tray":false}"#).unwrap();
        assert!(!load(&dir).close_to_tray);
        assert_eq!(load(&dir).port, 8103);
        let _ = std::fs::remove_dir_all(dir);
    }

    #[test]
    fn rejects_windows_that_cannot_be_reached() {
        let desktop = (0, 0, 1920, 1080);
        let at = |x, y| Window {
            x,
            y,
            width: 500,
            height: 700,
        };
        assert!(at(100, 100).is_usable(desktop));
        assert!(!at(5000, 100).is_usable(desktop));
        assert!(!at(-490, 100).is_usable(desktop));
        assert!(!at(100, -200).is_usable(desktop));
        assert!(!at(100, 1070).is_usable(desktop));
        assert!(!Window {
            x: 0,
            y: 0,
            width: 10,
            height: 700
        }
        .is_usable(desktop));
        assert!(at(-300, 10).is_usable((-1920, 0, 3840, 1080)));
    }
}
