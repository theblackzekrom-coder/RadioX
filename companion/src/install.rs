//! Installing the mod into a game folder, and taking it out again.
//!
//! The first install remembers what was there before (kept outside the game
//! folder), so removing puts it back. Settings in the game folder are never
//! overwritten or deleted. ReShade is not shipped: its official setup is
//! downloaded from reshade.me, checked against a known fingerprint and run.

use serde::{Deserialize, Serialize};
use sha2::{Digest, Sha256};
use std::collections::BTreeSet;
use std::fs;
use std::path::{Path, PathBuf};

pub const RESHADE_VERSION: &str = "6.8.0";
pub const RESHADE_URL: &str = "https://reshade.me/downloads/ReShade_Setup_6.8.0_Addon.exe";
pub const RESHADE_SHA256: &str = "afe4c8f13048306307983b8b3d41d5bf00a86820440b0e57dea10950e1176445";
/// The header BassShake.fx includes (CC0), from crosire/reshade-shaders.
pub const FXH_URL: &str = "https://raw.githubusercontent.com/crosire/reshade-shaders/fd0022170615ce0d8162d219bff07232fa6dd84f/Shaders/ReShade.fxh";
pub const FXH_SHA256: &str = "6dabfbbaf968c3871905d2ea17f96572ff7b1cec01310b5d0e5252b66b30174f";

const GAMES: [(&str, &str); 2] = [
    ("ForzaHorizon5", "ForzaHorizon5.exe"),
    ("ForzaHorizon6", "ForzaHorizon6.exe"),
];

/// The folder of an extracted release: the one holding this exe's `radiox`.
pub fn find_payload(exe: &Path) -> Option<PathBuf> {
    // <payload>\radiox\app\RadioX.exe
    let root = exe.parent()?.parent()?.parent()?;
    (root.join("version.dll").is_file() && root.join("radiox").join("ui").is_dir())
        .then(|| root.to_path_buf())
}

/// The library folders named in Steam's libraryfolders.vdf.
pub fn steam_libraries(vdf: &str) -> Vec<PathBuf> {
    vdf.lines()
        .filter_map(|line| {
            let rest = line.trim().strip_prefix("\"path\"")?.trim();
            let value = rest.strip_prefix('"')?.strip_suffix('"')?;
            Some(PathBuf::from(value.replace("\\\\", "\\")))
        })
        .collect()
}

pub fn game_exe(folder: &Path) -> Option<PathBuf> {
    GAMES
        .iter()
        .map(|(_, exe)| folder.join(exe))
        .find(|p| p.is_file())
}

/// Game folders in the Steam libraries of the Steam folder `steam`.
pub fn find_games(steam: &Path) -> Vec<PathBuf> {
    let vdf =
        fs::read_to_string(steam.join("steamapps").join("libraryfolders.vdf")).unwrap_or_default();
    let mut libraries = vec![steam.to_path_buf()];
    libraries.extend(steam_libraries(&vdf));
    let mut seen = BTreeSet::new();
    let mut games = Vec::new();
    for library in libraries {
        for (name, _) in GAMES {
            let folder = library.join("steamapps").join("common").join(name);
            let key = folder.to_string_lossy().replace('/', "\\").to_lowercase();
            if game_exe(&folder).is_some() && seen.insert(key) {
                games.push(folder);
            }
        }
    }
    games
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Existing {
    Nothing,
    RadioX,
    SpotifyRadio,
    /// A version.dll that is neither: some other mod.
    Other,
}

pub fn existing(game: &Path) -> Existing {
    if !game.join("version.dll").exists() {
        Existing::Nothing
    } else if game.join("radiox").is_dir() {
        Existing::RadioX
    } else if game.join("spotify-radio").is_dir() {
        Existing::SpotifyRadio
    } else {
        Existing::Other
    }
}

fn mentions_reshade(bytes: &[u8]) -> bool {
    // The product name in the version resource is UTF-16.
    let wide: Vec<u8> = "ReShade"
        .encode_utf16()
        .flat_map(u16::to_le_bytes)
        .collect();
    bytes.windows(wide.len()).any(|w| w == wide)
}

/// The file name ReShade is installed under, if it is there.
pub fn reshade_module(game: &Path) -> Option<&'static str> {
    ["dxgi.dll", "d3d12.dll", "d3d11.dll"]
        .into_iter()
        .find(|name| fs::read(game.join(name)).is_ok_and(|b| mentions_reshade(&b)))
}

#[derive(Debug, Default, Serialize, Deserialize)]
#[serde(default)]
struct Record {
    game: String,
    /// Files we put there, relative to the game folder.
    added: BTreeSet<String>,
    /// Files that were there before us; copies are kept beside the record.
    replaced: BTreeSet<String>,
}

/// One folder of backups per game folder.
fn record_dir(backups: &Path, game: &Path) -> PathBuf {
    let key = game.to_string_lossy().replace('/', "\\").to_lowercase();
    let digest = Sha256::digest(key.trim_end_matches('\\').as_bytes());
    let short: String = digest.iter().take(8).map(|b| format!("{b:02x}")).collect();
    backups.join(short)
}

fn load_record(dir: &Path) -> Option<Record> {
    serde_json::from_slice(&fs::read(dir.join("record.json")).ok()?).ok()
}

fn save_record(dir: &Path, record: &Record) -> Result<(), String> {
    fs::create_dir_all(dir).map_err(|e| format!("Cannot create the backup folder: {e}"))?;
    let text = serde_json::to_vec_pretty(record).map_err(|e| e.to_string())?;
    fs::write(dir.join("record.json"), text)
        .map_err(|e| format!("Cannot save the backup list: {e}"))
}

struct Writer<'a> {
    game: &'a Path,
    dir: PathBuf,
    record: Record,
}

impl Writer<'_> {
    fn open<'a>(game: &'a Path, backups: &Path) -> Writer<'a> {
        let dir = record_dir(backups, game);
        let mut record = load_record(&dir).unwrap_or_default();
        record.game = game.to_string_lossy().into_owned();
        Writer { game, dir, record }
    }

    /// Notes a file that is about to be written, keeping the original once.
    fn claim(&mut self, relative: &str) -> Result<(), String> {
        if self.record.added.contains(relative) || self.record.replaced.contains(relative) {
            return Ok(());
        }
        let target = self.game.join(relative);
        if target.is_file() {
            let copy = self.dir.join("files").join(relative);
            if let Some(parent) = copy.parent() {
                fs::create_dir_all(parent)
                    .map_err(|e| format!("Cannot back up {relative}: {e}"))?;
            }
            fs::copy(&target, &copy).map_err(|e| format!("Cannot back up {relative}: {e}"))?;
            self.record.replaced.insert(relative.to_string());
        } else {
            self.record.added.insert(relative.to_string());
        }
        // Saved before the file changes, so an interrupted install can be undone.
        save_record(&self.dir, &self.record)
    }

    fn put(&mut self, from: &Path, relative: &str) -> Result<(), String> {
        self.claim(relative)?;
        let target = self.game.join(relative);
        if let Some(parent) = target.parent() {
            fs::create_dir_all(parent).map_err(|e| format!("Cannot write {relative}: {e}"))?;
        }
        if fs::copy(from, &target).is_ok() {
            return Ok(());
        }
        // A running exe cannot be overwritten, but it can be moved aside.
        let aside = target.with_extension("old");
        let _ = fs::remove_file(&aside);
        let _ = fs::rename(&target, &aside);
        fs::copy(from, &target)
            .map(|_| ())
            .map_err(|e| format!("Cannot write {relative}: {e}"))
    }
}

fn files_under(root: &Path, relative: &str, out: &mut Vec<String>) -> std::io::Result<()> {
    for entry in fs::read_dir(root.join(relative))? {
        let entry = entry?;
        let name = format!("{relative}\\{}", entry.file_name().to_string_lossy());
        if entry.file_type()?.is_dir() {
            files_under(root, &name, out)?;
        } else {
            out.push(name);
        }
    }
    Ok(())
}

fn same_folder(a: &Path, b: &Path) -> bool {
    match (fs::canonicalize(a), fs::canonicalize(b)) {
        (Ok(a), Ok(b)) => a == b,
        _ => false,
    }
}

fn check(game: &Path, running: bool) -> Result<(), String> {
    if game_exe(game).is_none() {
        return Err("That folder does not hold ForzaHorizon5.exe.".into());
    }
    if running {
        return Err("Close the game first.".into());
    }
    Ok(())
}

/// Copies the mod from `payload` into `game`. Returns what to tell the user.
pub fn install(
    payload: &Path,
    game: &Path,
    backups: &Path,
    replace_other: bool,
    running: bool,
) -> Result<String, String> {
    check(game, running)?;
    if same_folder(payload, game) {
        return Ok("RadioX is already in this folder.".into());
    }
    let before = existing(game);
    if before == Existing::Other && !replace_other {
        return Err(
            "Another mod's version.dll is there. Only one can be installed; \
                    turn on \"Replace it\" to continue (it is backed up)."
                .into(),
        );
    }
    let fresh = !game.join("radiox").join("options.json").exists();
    let mut files = vec!["version.dll".to_string()];
    files_under(payload, "radiox", &mut files)
        .map_err(|e| format!("The download is incomplete: {e}"))?;
    // The DLL goes last: until then the game does not load a half-copied mod.
    files.rotate_left(1);
    let mut writer = Writer::open(game, backups);
    for file in &files {
        writer.put(&payload.join(file), file)?;
    }
    let mut notes = vec!["Installed.".to_string()];
    let old = game.join("spotify-radio");
    if fresh && old.join("options.json").is_file() {
        writer.put(&old.join("options.json"), "radiox\\options.json")?;
        let mut login = Vec::new();
        if old.join("librespot-cache").is_dir() {
            files_under(&old, "librespot-cache", &mut login).map_err(|e| e.to_string())?;
        }
        for file in login {
            writer.put(&old.join(&file), &format!("radiox\\{file}"))?;
        }
        notes.push("Your spotify-radio settings were copied.".into());
    }
    if before == Existing::SpotifyRadio || before == Existing::Other {
        notes.push("The previous version.dll is backed up; Remove puts it back.".into());
    }
    Ok(notes.join(" "))
}

/// Where downloads come from, so tests can stand in for the network.
pub trait Fetch {
    fn fetch(&self, url: &str, to: &Path) -> Result<(), String>;
    /// Runs ReShade's setup for `game_exe`.
    fn run_setup(&self, setup: &Path, game_exe: &Path) -> Result<(), String>;
}

pub fn verify(file: &Path, sha256: &str) -> Result<(), String> {
    let bytes = fs::read(file).map_err(|e| format!("Cannot read the download: {e}"))?;
    let found: String = Sha256::digest(&bytes)
        .iter()
        .map(|b| format!("{b:02x}"))
        .collect();
    if found == sha256 {
        Ok(())
    } else {
        Err("The download does not match the expected file, so it was not used.".into())
    }
}

/// Adds the shader folder to ReShade.ini if its search path misses it.
pub fn with_shader_path(ini: &str) -> String {
    const WANTED: &str = ".\\reshade-shaders\\Shaders";
    let mut lines: Vec<String> = ini.lines().map(str::to_string).collect();
    if let Some(line) = lines
        .iter_mut()
        .find(|l| l.starts_with("EffectSearchPaths="))
    {
        if !line
            .to_ascii_lowercase()
            .contains("reshade-shaders\\shaders")
        {
            if !line.ends_with('=') {
                line.push(',');
            }
            line.push_str(WANTED);
        }
    } else {
        let setting = format!("EffectSearchPaths=.\\,{WANTED}");
        match lines.iter().position(|l| l.trim() == "[GENERAL]") {
            Some(at) => lines.insert(at + 1, setting),
            None => lines.extend(["[GENERAL]".to_string(), setting]),
        }
    }
    lines.join("\r\n") + "\r\n"
}

/// The preset with BassShake added to its enabled effects.
pub fn with_technique(preset: &str) -> String {
    const NAME: &str = "BassShake@BassShake.fx";
    let mut lines: Vec<String> = preset.lines().map(str::to_string).collect();
    match lines.iter_mut().find(|l| l.starts_with("Techniques=")) {
        Some(line) => {
            if !line.contains(NAME) {
                if !line.ends_with('=') {
                    line.push(',');
                }
                line.push_str(NAME);
            }
        }
        // Settings before the first section belong to the preset itself.
        None => lines.insert(0, format!("Techniques={NAME}")),
    }
    lines.join("\r\n") + "\r\n"
}

/// The preset file ReShade.ini points at.
fn preset_name(ini: &str) -> String {
    ini.lines()
        .find_map(|l| l.strip_prefix("PresetPath="))
        .map(|p| p.trim().trim_start_matches(".\\").to_string())
        .filter(|p| !p.is_empty() && !p.contains(':') && !p.contains(".."))
        .unwrap_or_else(|| "ReShadePreset.ini".to_string())
}

/// Screen shake: ReShade (only if there is none), the add-on and the shader.
pub fn install_shake(
    payload: &Path,
    game: &Path,
    backups: &Path,
    downloads: &Path,
    running: bool,
    net: &dyn Fetch,
) -> Result<String, String> {
    check(game, running)?;
    let shake = payload.join("optional").join("bass-shake");
    let addon = shake.join("RadioXRattle.addon64");
    let effect = shake.join("BassShake.fx");
    if !addon.is_file() || !effect.is_file() {
        return Err("The screen shake files are missing from the download.".into());
    }
    fs::create_dir_all(downloads).map_err(|e| e.to_string())?;
    let mut writer = Writer::open(game, backups);
    let mut notes = Vec::new();
    if reshade_module(game).is_none() {
        if game.join("dxgi.dll").exists() {
            return Err("Another mod's dxgi.dll is there, so ReShade was not installed.".into());
        }
        let setup = downloads.join(format!("ReShade_Setup_{RESHADE_VERSION}_Addon.exe"));
        net.fetch(RESHADE_URL, &setup)?;
        verify(&setup, RESHADE_SHA256)?;
        for file in [
            "dxgi.dll",
            "ReShade.ini",
            "ReShadePreset.ini",
            "ReShade.log",
        ] {
            writer.claim(file)?;
        }
        let exe = game_exe(game).ok_or("The game exe disappeared.")?;
        net.run_setup(&setup, &exe)?;
        if reshade_module(game).is_none() {
            return Err("ReShade's setup finished without installing it.".into());
        }
        notes.push(format!(
            "ReShade {RESHADE_VERSION} (add-on support) installed."
        ));
    } else {
        notes.push(
            "Your ReShade was kept; screen shake needs its add-on support version.".to_string(),
        );
    }
    writer.put(&addon, "RadioXRattle.addon64")?;
    writer.put(&effect, "reshade-shaders\\Shaders\\BassShake.fx")?;
    let header = "reshade-shaders\\Shaders\\ReShade.fxh";
    if !game.join(header).exists() {
        let download = downloads.join("ReShade.fxh");
        net.fetch(FXH_URL, &download)?;
        verify(&download, FXH_SHA256)?;
        writer.put(&download, header)?;
    }
    let ini = game.join("ReShade.ini");
    let text = fs::read_to_string(&ini).unwrap_or_default();
    let changed = with_shader_path(&text);
    if changed.lines().ne(text.lines()) {
        writer.claim("ReShade.ini")?;
        fs::write(&ini, &changed).map_err(|e| format!("Cannot write ReShade.ini: {e}"))?;
    }
    let preset = preset_name(&changed);
    let path = game.join(&preset);
    let text = fs::read_to_string(&path).unwrap_or_default();
    let enabled = with_technique(&text);
    if enabled.lines().ne(text.lines()) {
        writer.claim(&preset)?;
        fs::write(&path, enabled).map_err(|e| format!("Cannot write {preset}: {e}"))?;
    }
    notes.push("BassShake is switched on in your ReShade preset.".into());
    Ok(notes.join(" "))
}

pub fn can_remove(game: &Path, backups: &Path) -> bool {
    load_record(&record_dir(backups, game)).is_some()
}

/// Undoes every install into `game`: removes what was added and puts back what
/// was replaced. Settings, logs and logins the mod made stay.
pub fn remove(game: &Path, backups: &Path, running: bool) -> Result<String, String> {
    check(game, running)?;
    let dir = record_dir(backups, game);
    let record = load_record(&dir)
        .ok_or("This app did not install RadioX here. See Uninstall in the README.")?;
    // The DLL first, so a partly removed mod is never loaded.
    let mut all: Vec<(&String, bool)> = record
        .replaced
        .iter()
        .map(|f| (f, true))
        .chain(record.added.iter().map(|f| (f, false)))
        .collect();
    all.sort_by_key(|(file, _)| file.as_str() != "version.dll");
    for (file, had) in all {
        let target = game.join(file);
        // Settings the mod keeps changing are the user's.
        if file.ends_with("options.json") || file.contains("librespot-cache") {
            continue;
        }
        if had {
            fs::copy(dir.join("files").join(file), &target)
                .map_err(|e| format!("Cannot restore {file}: {e}"))?;
        } else if target.exists() {
            fs::remove_file(&target).map_err(|e| format!("Cannot remove {file}: {e}"))?;
            // Folders we made and emptied.
            let mut parent = target.parent();
            while let Some(folder) = parent.filter(|p| *p != game) {
                if fs::remove_dir(folder).is_err() {
                    break;
                }
                parent = folder.parent();
            }
        }
    }
    fs::remove_dir_all(&dir).map_err(|e| format!("Removed, but the backup list stayed: {e}"))?;
    Ok("Removed. What was there before is back; your settings were left.".into())
}
