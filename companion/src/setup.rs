//! The setup page, and the same actions from the command line.

use super::{log, save_config, MainWindow, STATE};
use radiox_companion::config;
use radiox_companion::install::{self, Existing};
use radiox_companion::logic;
use radiox_companion::platform;
use slint::ComponentHandle;
use std::path::{Path, PathBuf};

fn payload() -> Option<PathBuf> {
    install::find_payload(&std::env::current_exe().ok()?)
}

fn backups() -> PathBuf {
    config::directory().join("backups")
}

fn running() -> bool {
    platform::any_process(logic::is_game_process)
}

/// The folder chosen before, else the one this app sits in, else Steam's.
fn game_folder() -> Option<PathBuf> {
    let chosen = STATE.with_borrow(|s| s.config.game_folder.clone());
    chosen
        .map(PathBuf::from)
        .filter(|p| install::game_exe(p).is_some())
        .or_else(|| payload().filter(|p| install::game_exe(p).is_some()))
        .or_else(|| {
            platform::steam_dir()
                .map(|steam| install::find_games(&steam))
                .and_then(|games| games.into_iter().next())
        })
}

/// Fills the setup page from what is on disk.
pub fn show(window: &MainWindow) {
    let Some(game) = game_folder() else {
        window.set_game_folder("".into());
        window.set_setup_state("Choose the folder that holds ForzaHorizon5.exe.".into());
        window.set_can_install(false);
        window.set_can_remove(false);
        window.set_other_mod(false);
        return;
    };
    let found = install::existing(&game);
    let mut lines = vec![match found {
        Existing::Nothing => "No mod is installed.",
        Existing::RadioX => "RadioX is installed. Installing again updates it.",
        Existing::SpotifyRadio => {
            "spotify-radio is installed. RadioX replaces it and copies your settings."
        }
        Existing::Other => "Another mod's version.dll is installed.",
    }
    .to_string()];
    lines.push(match install::reshade_module(&game) {
        Some(file) => format!("ReShade: found ({file})."),
        None => "ReShade: not installed.".into(),
    });
    let source = payload();
    if source.is_none() {
        lines.push(
            "This copy of the app has no mod files beside it: run RadioX.exe from the \
             extracted release zip to install."
                .into(),
        );
    }
    if running() {
        lines.push("The game is running: close it first.".into());
    }
    window.set_game_folder(game.to_string_lossy().as_ref().into());
    window.set_setup_state(lines.join("\n").into());
    window.set_can_install(source.is_some());
    window.set_can_remove(install::can_remove(&game, &backups()));
    window.set_other_mod(found == Existing::Other);
}

fn do_install(game: &Path, source: &Path, shake: bool, replace: bool) -> Result<String, String> {
    let mut said = install::install(source, game, &backups(), replace, running())?;
    if shake {
        let downloads = config::directory().join("downloads");
        match install::install_shake(
            source,
            game,
            &backups(),
            &downloads,
            running(),
            &platform::SystemNet,
        ) {
            Ok(more) => said = format!("{said} {more}"),
            Err(error) => {
                return Err(format!(
                    "{said} Screen shake was not set up: {error} The radio works without it."
                ))
            }
        }
    }
    Ok(said)
}

/// Runs `work` away from the window and reports what it said.
fn in_background(
    window: &MainWindow,
    work: impl FnOnce() -> Result<String, String> + Send + 'static,
) {
    window.set_busy(true);
    window.set_setup_result("".into());
    let weak = window.as_weak();
    std::thread::spawn(move || {
        let result = work().unwrap_or_else(|error| error);
        log(&format!("setup: {result}"));
        let _ = weak.upgrade_in_event_loop(move |w| {
            w.set_busy(false);
            w.set_setup_result(result.into());
            show(&w);
        });
    });
}

pub fn wire(window: &MainWindow) {
    let weak = window.as_weak();
    window.on_browse_game(move || {
        let Some(w) = weak.upgrade() else { return };
        let dialog = rfd::FileDialog::new().set_title("Choose the game folder");
        if let Some(folder) = dialog.pick_folder() {
            if install::game_exe(&folder).is_some() {
                STATE.with_borrow_mut(|s| {
                    s.config.game_folder = Some(folder.to_string_lossy().into_owned());
                    save_config(&s.config);
                });
                w.set_setup_result("".into());
            } else {
                w.set_setup_result("That folder does not hold ForzaHorizon5.exe.".into());
            }
            show(&w);
        }
    });
    let weak = window.as_weak();
    window.on_setup_install(move || {
        let Some(w) = weak.upgrade() else { return };
        let (Some(game), Some(source)) = (game_folder(), payload()) else {
            return;
        };
        let (shake, replace) = (w.get_with_shake(), w.get_replace_other());
        in_background(&w, move || do_install(&game, &source, shake, replace));
    });
    let weak = window.as_weak();
    window.on_setup_remove(move || {
        let Some(w) = weak.upgrade() else { return };
        let Some(game) = game_folder() else { return };
        in_background(&w, move || install::remove(&game, &backups(), running()));
    });
}

/// `--install <folder> [--shake] [--replace]` or `--remove <folder>`. Returns
/// the exit code, or None when neither was asked for.
pub fn command_line(arguments: &[String]) -> Option<i32> {
    let value = |name: &str| {
        arguments
            .iter()
            .position(|a| a == name)
            .and_then(|i| arguments.get(i + 1))
            .map(PathBuf::from)
    };
    let flag = |name: &str| arguments.iter().any(|a| a == name);
    let result = if let Some(game) = value("--install") {
        match value("--payload").or_else(payload) {
            Some(source) => do_install(&game, &source, flag("--shake"), flag("--replace")),
            None => Err("No mod files beside this app.".into()),
        }
    } else {
        let game = value("--remove")?;
        install::remove(&game, &backups(), running())
    };
    let code = i32::from(result.is_err());
    let said = result.unwrap_or_else(|error| error);
    log(&format!("setup: {said}"));
    println!("{said}");
    Some(code)
}
