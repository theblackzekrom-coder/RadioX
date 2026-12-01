//! Compiles the window description, and gives the exe its icon and the version
//! from ../version.json (the one place it is set).

use std::path::PathBuf;

/// A Windows .ico holding one PNG.
fn icon(png: &[u8]) -> Vec<u8> {
    let mut out = vec![0, 0, 1, 0, 1, 0]; // reserved, icon, one image
    out.extend([0, 0, 0, 0, 1, 0, 32, 0]); // 256 x 256, 32 bit
    out.extend((png.len() as u32).to_le_bytes());
    out.extend(22u32.to_le_bytes());
    out.extend(png);
    out
}

fn main() {
    println!("cargo:rerun-if-changed=../version.json");
    println!("cargo:rerun-if-changed=../docs/branding/icon-256.png");
    let info: serde_json::Value =
        serde_json::from_slice(&std::fs::read("../version.json").expect("version.json"))
            .expect("version.json is JSON");
    let version = info["version"].as_str().expect("version");
    println!("cargo:rustc-env=RADIOX_VERSION={version}");

    let config = slint_build::CompilerConfiguration::new().with_style("fluent-dark".into());
    slint_build::compile_with_config("ui/app.slint", config).expect("ui/app.slint");

    if std::env::var("CARGO_CFG_TARGET_OS").as_deref() != Ok("windows") {
        return;
    }
    let out = PathBuf::from(std::env::var("OUT_DIR").expect("OUT_DIR")).join("radiox.ico");
    let png = std::fs::read("../docs/branding/icon-256.png").expect("icon-256.png");
    std::fs::write(&out, icon(&png)).expect("write icon");
    let mut resource = winresource::WindowsResource::new();
    resource
        .set_icon(out.to_str().expect("path"))
        .set("ProductName", "RadioX")
        .set("FileDescription", "RadioX Companion")
        .set("ProductVersion", version)
        .set("FileVersion", version)
        .set("LegalCopyright", "GPL-3.0-only");
    resource.compile().expect("resource compiler (Windows SDK)");
}
