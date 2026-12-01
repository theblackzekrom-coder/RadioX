//! Small decisions, kept apart from Windows and the window.

/// "3:07", or "1:02:09" past an hour.
pub fn clock(ms: u64) -> String {
    let s = ms / 1000;
    if s >= 3600 {
        format!("{}:{:02}:{:02}", s / 3600, s / 60 % 60, s % 60)
    } else {
        format!("{}:{:02}", s / 60, s % 60)
    }
}

/// The track position as last reported, advanced while playing.
#[derive(Clone, Copy, Debug, Default, PartialEq)]
pub struct Progress {
    pub position_ms: Option<u64>,
    pub duration_ms: u64,
    pub playing: bool,
}

pub struct Shown {
    pub fraction: f32,
    pub elapsed: String,
    pub total: String,
}

impl Progress {
    /// What to draw `since_ms` after the report; None hides the bar, which is
    /// what a track without a position or length gets.
    pub fn at(&self, since_ms: u64) -> Option<Shown> {
        let position = self.position_ms?;
        if self.duration_ms == 0 {
            return None;
        }
        let advanced = if self.playing {
            position.saturating_add(since_ms)
        } else {
            position
        };
        let now = advanced.min(self.duration_ms);
        Some(Shown {
            fraction: now as f32 / self.duration_ms as f32,
            elapsed: clock(now),
            total: clock(self.duration_ms),
        })
    }
}

pub fn is_game_process(name: &str) -> bool {
    name.eq_ignore_ascii_case("ForzaHorizon5.exe") || name.eq_ignore_ascii_case("forzahorizon6.exe")
}

#[derive(Debug, PartialEq, Eq)]
pub enum GameAction {
    None,
    /// The game appeared.
    Show,
    /// The game closed and the app should leave.
    Quit,
    /// The game closed, but "Start with Windows" keeps the app in the tray to
    /// catch the next session.
    Hide,
}

/// "Start with the game": feed it whether the game is running every few
/// seconds.
#[derive(Debug, Default)]
pub struct GameWatch {
    running: bool,
}

impl GameWatch {
    pub fn step(&mut self, enabled: bool, stays: bool, running: bool) -> GameAction {
        let was = std::mem::replace(&mut self.running, running);
        if !enabled {
            return GameAction::None;
        }
        match (was, running) {
            (false, true) => GameAction::Show,
            (true, false) if stays => GameAction::Hide,
            (true, false) => GameAction::Quit,
            _ => GameAction::None,
        }
    }
}

/// The mod's comma-separated favourites.
pub fn favorites(list: &str) -> Vec<String> {
    list.split(',')
        .map(str::trim)
        .filter(|s| !s.is_empty())
        .map(str::to_string)
        .collect()
}

/// An exe name without its ending.
pub fn short_name(exe: &str) -> &str {
    let end = exe.len().saturating_sub(4);
    match exe.get(end..) {
        Some(tail) if tail.eq_ignore_ascii_case(".exe") => &exe[..end],
        _ => exe,
    }
}

/// The command Windows runs at sign-in.
pub fn autostart_command(exe: &str) -> String {
    format!("\"{exe}\" --tray")
}

/// Controller buttons the mod accepts, as stored and as shown.
pub const BUTTONS: &[(&str, &str)] = &[
    ("None", "None"),
    ("LS", "Left stick click"),
    ("RS", "Right stick click"),
    ("LB", "LB"),
    ("RB", "RB"),
    ("View", "View"),
    ("Menu", "Menu"),
    ("A", "A"),
    ("B", "B"),
    ("X", "X"),
    ("Y", "Y"),
    ("DPadUp", "D-pad Up"),
    ("DPadDown", "D-pad Down"),
    ("DPadLeft", "D-pad Left"),
    ("DPadRight", "D-pad Right"),
];

/// What FH5 does with a button by default, from published control guides.
pub fn game_use(button: &str) -> Option<&'static str> {
    Some(match button {
        "DPadUp" => "opens Photo Mode",
        "DPadDown" => "activates ANNA",
        "DPadLeft" => "opens Forza Link (quick chat)",
        "DPadRight" => "changes the radio station",
        "RS" => "sounds the horn",
        "LB" => "is the clutch",
        "RB" => "changes the camera",
        "A" => "is the handbrake",
        "B" => "shifts up",
        "X" => "shifts down or activates",
        "Y" => "rewinds",
        "View" => "opens the map",
        "Menu" => "pauses",
        _ => return None,
    })
}

/// Warnings for the buttons the chosen controller mode uses.
pub fn conflicts(mode: &str, single: &str, chord: [&str; 3]) -> Vec<String> {
    let used: Vec<&str> = match mode {
        "single" => vec![single],
        "chord" if chord[0] != "None" => chord.to_vec(),
        _ => Vec::new(),
    };
    used.iter()
        .filter_map(|button| {
            let label = BUTTONS
                .iter()
                .find(|b| b.0 == *button)
                .map_or(*button, |b| b.1);
            game_use(button).map(|use_| format!("FH5 also {use_} on {label} by default."))
        })
        .collect()
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn clock_text() {
        assert_eq!(clock(0), "0:00");
        assert_eq!(clock(187_999), "3:07");
        assert_eq!(clock(3_729_000), "1:02:09");
    }

    #[test]
    fn progress_advances_only_while_playing() {
        let mut p = Progress {
            position_ms: Some(50_000),
            duration_ms: 200_000,
            playing: true,
        };
        let shown = p.at(10_000).unwrap();
        assert_eq!(
            (shown.elapsed.as_str(), shown.total.as_str()),
            ("1:00", "3:20")
        );
        assert!((shown.fraction - 0.3).abs() < 1e-6);
        p.playing = false;
        assert_eq!(p.at(10_000).unwrap().elapsed, "0:50");
        p.playing = true;
        assert_eq!(p.at(u64::MAX).unwrap().fraction, 1.0);
    }

    #[test]
    fn no_position_or_length_means_no_bar() {
        let p = Progress {
            position_ms: None,
            duration_ms: 200_000,
            playing: true,
        };
        assert!(p.at(0).is_none());
        let radio = Progress {
            position_ms: Some(5),
            duration_ms: 0,
            playing: true,
        };
        assert!(radio.at(0).is_none());
    }

    #[test]
    fn recognises_the_game() {
        assert!(is_game_process("ForzaHorizon5.exe"));
        assert!(is_game_process("FORZAHORIZON5.EXE"));
        assert!(is_game_process("forzahorizon6.exe"));
        assert!(!is_game_process("ForzaHorizon4.exe"));
        assert!(!is_game_process("ForzaHorizon5.exe.bak"));
    }

    #[test]
    fn start_with_game() {
        let mut w = GameWatch::default();
        assert_eq!(w.step(true, false, false), GameAction::None);
        assert_eq!(w.step(true, false, true), GameAction::Show);
        assert_eq!(w.step(true, false, true), GameAction::None);
        assert_eq!(w.step(true, false, false), GameAction::Quit);
        assert_eq!(w.step(true, true, true), GameAction::Show);
        assert_eq!(w.step(true, true, false), GameAction::Hide);
        // Switched off: nothing, and switching on mid-game does not quit later
        // for a game it never saw start.
        assert_eq!(w.step(false, false, true), GameAction::None);
        assert_eq!(w.step(true, false, true), GameAction::None);
        let mut fresh = GameWatch::default();
        assert_eq!(fresh.step(true, false, false), GameAction::None);
    }

    #[test]
    fn favourite_names() {
        assert_eq!(favorites("TIDAL.exe, vlc.exe,,"), ["TIDAL.exe", "vlc.exe"]);
        assert!(favorites("").is_empty());
        assert_eq!(short_name("TIDAL.EXE"), "TIDAL");
        assert_eq!(short_name("a"), "a");
        assert_eq!(short_name("\u{591c}\u{99c6}"), "\u{591c}\u{99c6}");
    }

    #[test]
    fn autostart_quotes_the_path() {
        assert_eq!(
            autostart_command(r"C:\My Games\RadioX.exe"),
            "\"C:\\My Games\\RadioX.exe\" --tray"
        );
    }

    #[test]
    fn conflict_warnings_follow_the_mode() {
        let chord = ["RS", "DPadDown", "DPadLeft"];
        assert_eq!(conflicts("single", "DPadLeft", chord).len(), 1);
        assert!(conflicts("single", "LS", chord).is_empty());
        assert_eq!(conflicts("chord", "DPadLeft", chord).len(), 3);
        assert!(conflicts("chord", "DPadLeft", ["None", "A", "B"]).is_empty());
        assert!(conflicts("off", "A", chord).is_empty());
    }
}
