//! Installing into pretend game folders.

use radiox_companion::install::*;
use std::cell::RefCell;
use std::fs;
use std::path::{Path, PathBuf};

struct Folders {
    root: PathBuf,
    payload: PathBuf,
    game: PathBuf,
    backups: PathBuf,
}

fn write(root: &Path, file: &str, text: &str) {
    let path = root.join(file);
    fs::create_dir_all(path.parent().unwrap()).unwrap();
    fs::write(path, text).unwrap();
}

fn read(root: &Path, file: &str) -> String {
    fs::read_to_string(root.join(file)).unwrap()
}

fn folders(name: &str) -> Folders {
    let root = std::env::temp_dir().join(format!("radiox-install-{name}-{}", std::process::id()));
    let _ = fs::remove_dir_all(&root);
    let payload = root.join("download");
    let game = root.join("game");
    write(&payload, "version.dll", "radiox dll");
    write(&payload, "radiox\\ui\\dist\\index.html", "page");
    write(&payload, "radiox\\cars.json", "cars");
    write(&payload, "radiox\\app\\RadioX.exe", "app");
    write(
        &payload,
        "optional\\bass-shake\\RadioXRattle.addon64",
        "addon",
    );
    write(&payload, "optional\\bass-shake\\BassShake.fx", "effect");
    write(&game, "ForzaHorizon5.exe", "game");
    Folders {
        backups: root.join("backups"),
        root,
        payload,
        game,
    }
}

#[test]
fn finds_the_download_and_the_games() {
    let f = folders("find");
    let exe = f.payload.join("radiox\\app\\RadioX.exe");
    assert_eq!(find_payload(&exe), Some(f.payload.clone()));
    assert_eq!(find_payload(&f.root.join("a\\b\\RadioX.exe")), None);

    let steam = f.root.join("Steam");
    let other = f.root.join("Library");
    write(
        &other,
        "steamapps\\common\\ForzaHorizon5\\ForzaHorizon5.exe",
        "x",
    );
    let escaped = other.to_string_lossy().replace('\\', "\\\\");
    write(
        &steam,
        "steamapps\\libraryfolders.vdf",
        &format!("\"libraryfolders\"\n{{\n \"0\"\n {{\n  \"path\"\t\t\"{escaped}\"\n }}\n}}\n"),
    );
    assert_eq!(
        find_games(&steam),
        [other.join("steamapps").join("common").join("ForzaHorizon5")]
    );
}

#[test]
fn installs_and_removes() {
    let f = folders("clean");
    assert_eq!(existing(&f.game), Existing::Nothing);
    assert!(install(&f.payload, &f.game, &f.backups, false, true)
        .unwrap_err()
        .contains("Close the game"));
    assert!(!f.game.join("version.dll").exists());
    assert!(install(&f.payload, &f.root, &f.backups, false, false).is_err());

    install(&f.payload, &f.game, &f.backups, false, false).unwrap();
    assert_eq!(existing(&f.game), Existing::RadioX);
    assert_eq!(read(&f.game, "radiox\\ui\\dist\\index.html"), "page");

    // An update keeps settings.
    write(&f.game, "radiox\\options.json", "mine");
    write(&f.payload, "version.dll", "newer dll");
    install(&f.payload, &f.game, &f.backups, false, false).unwrap();
    assert_eq!(read(&f.game, "version.dll"), "newer dll");
    assert_eq!(read(&f.game, "radiox\\options.json"), "mine");

    assert!(can_remove(&f.game, &f.backups));
    remove(&f.game, &f.backups, false).unwrap();
    assert!(!f.game.join("version.dll").exists());
    assert!(!f.game.join("radiox\\app").exists());
    assert_eq!(read(&f.game, "radiox\\options.json"), "mine");
    assert_eq!(read(&f.game, "ForzaHorizon5.exe"), "game");
    assert!(!can_remove(&f.game, &f.backups));
    assert!(remove(&f.game, &f.backups, false).is_err());
}

#[test]
fn replaces_spotify_radio_and_puts_it_back() {
    let f = folders("upgrade");
    write(&f.game, "version.dll", "old dll");
    write(&f.game, "spotify-radio\\options.json", "old options");
    write(
        &f.game,
        "spotify-radio\\librespot-cache\\credentials.json",
        "login",
    );
    assert_eq!(existing(&f.game), Existing::SpotifyRadio);
    let said = install(&f.payload, &f.game, &f.backups, false, false).unwrap();
    assert!(said.contains("copied"), "{said}");
    assert_eq!(read(&f.game, "radiox\\options.json"), "old options");
    assert_eq!(
        read(&f.game, "radiox\\librespot-cache\\credentials.json"),
        "login"
    );
    // A second install must not forget the original.
    install(&f.payload, &f.game, &f.backups, false, false).unwrap();
    remove(&f.game, &f.backups, false).unwrap();
    assert_eq!(read(&f.game, "version.dll"), "old dll");
    assert_eq!(read(&f.game, "spotify-radio\\options.json"), "old options");
}

#[test]
fn another_mods_dll_needs_permission() {
    let f = folders("other");
    write(&f.game, "version.dll", "someone else's");
    assert_eq!(existing(&f.game), Existing::Other);
    assert!(install(&f.payload, &f.game, &f.backups, false, false).is_err());
    assert_eq!(read(&f.game, "version.dll"), "someone else's");
    install(&f.payload, &f.game, &f.backups, true, false).unwrap();
    remove(&f.game, &f.backups, false).unwrap();
    assert_eq!(read(&f.game, "version.dll"), "someone else's");
}

/// Serves the wrong bytes, and records what was run.
#[derive(Default)]
struct FakeNet {
    asked: RefCell<Vec<String>>,
}

impl Fetch for FakeNet {
    fn fetch(&self, url: &str, to: &Path) -> Result<(), String> {
        self.asked.borrow_mut().push(url.to_string());
        fs::write(to, "not the real file").map_err(|e| e.to_string())
    }
    fn run_setup(&self, _: &Path, _: &Path) -> Result<(), String> {
        panic!("an unverified download must never run");
    }
}

fn reshade_dll() -> Vec<u8> {
    let mut bytes = b"MZ".to_vec();
    bytes.extend("ReShade".encode_utf16().flat_map(u16::to_le_bytes));
    bytes
}

#[test]
fn a_wrong_download_is_refused() {
    let f = folders("tampered");
    let net = FakeNet::default();
    let error = install_shake(
        &f.payload,
        &f.game,
        &f.backups,
        &f.root.join("dl"),
        false,
        &net,
    )
    .unwrap_err();
    assert!(error.contains("does not match"), "{error}");
    assert_eq!(*net.asked.borrow(), [RESHADE_URL]);
    assert!(!f.game.join("RadioXRattle.addon64").exists());
}

#[test]
fn an_existing_reshade_is_kept() {
    let f = folders("kept");
    fs::write(f.game.join("dxgi.dll"), reshade_dll()).unwrap();
    write(
        &f.game,
        "ReShade.ini",
        "[GENERAL]\r\nEffectSearchPaths=.\\shaders\r\n",
    );
    write(&f.game, "reshade-shaders\\Shaders\\ReShade.fxh", "theirs");
    assert_eq!(reshade_module(&f.game), Some("dxgi.dll"));
    let net = FakeNet::default();
    install_shake(
        &f.payload,
        &f.game,
        &f.backups,
        &f.root.join("dl"),
        false,
        &net,
    )
    .unwrap();
    assert!(net.asked.borrow().is_empty(), "nothing downloaded");
    assert_eq!(read(&f.game, "RadioXRattle.addon64"), "addon");
    assert!(read(&f.game, "ReShade.ini")
        .contains("EffectSearchPaths=.\\shaders,.\\reshade-shaders\\Shaders"));
    remove(&f.game, &f.backups, false).unwrap();
    assert_eq!(fs::read(f.game.join("dxgi.dll")).unwrap(), reshade_dll());
    assert_eq!(
        read(&f.game, "reshade-shaders\\Shaders\\ReShade.fxh"),
        "theirs"
    );
    assert!(read(&f.game, "ReShade.ini").ends_with("EffectSearchPaths=.\\shaders\r\n"));
    assert!(!f.game.join("RadioXRattle.addon64").exists());
}

#[test]
fn another_dxgi_dll_is_not_overwritten() {
    let f = folders("dxgi");
    write(&f.game, "dxgi.dll", "other tool");
    let net = FakeNet::default();
    assert!(install_shake(
        &f.payload,
        &f.game,
        &f.backups,
        &f.root.join("dl"),
        false,
        &net
    )
    .is_err());
    assert_eq!(read(&f.game, "dxgi.dll"), "other tool");
}

#[test]
fn the_effect_is_switched_on_once() {
    let on = with_technique("Techniques=Levels@Levels.fx\r\n[Levels.fx]\r\nx=1\r\n");
    assert!(on.starts_with("Techniques=Levels@Levels.fx,BassShake@BassShake.fx\r\n"));
    assert_eq!(with_technique(&on), on);
    assert_eq!(with_technique(""), "Techniques=BassShake@BassShake.fx\r\n");
}

#[test]
fn shader_path() {
    assert_eq!(
        with_shader_path(""),
        "[GENERAL]\r\nEffectSearchPaths=.\\,.\\reshade-shaders\\Shaders\r\n"
    );
    let already = "[GENERAL]\r\nEffectSearchPaths=C:\\g\\reshade-shaders\\Shaders\\\r\n";
    assert_eq!(with_shader_path(already), already);
    assert!(with_shader_path("[INPUT]\nKeyOverlay=36\n").contains("[GENERAL]"));
}
