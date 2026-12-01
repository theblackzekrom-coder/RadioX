//! The Windows calls the app needs.

use windows_sys::Win32::Foundation::{
    CloseHandle, GetLastError, ERROR_ALREADY_EXISTS, ERROR_SUCCESS, HANDLE, INVALID_HANDLE_VALUE,
    WAIT_OBJECT_0,
};
use windows_sys::Win32::System::Diagnostics::ToolHelp::{
    CreateToolhelp32Snapshot, Process32FirstW, Process32NextW, PROCESSENTRY32W, TH32CS_SNAPPROCESS,
};
use windows_sys::Win32::System::Registry::{
    RegCloseKey, RegCreateKeyW, RegDeleteValueW, RegGetValueW, RegSetValueExW, HKEY,
    HKEY_CURRENT_USER, REG_SZ, RRF_RT_REG_SZ,
};
use windows_sys::Win32::System::Threading::{
    CreateEventW, CreateMutexW, OpenEventW, SetEvent, WaitForSingleObject, EVENT_MODIFY_STATE,
    INFINITE,
};
use windows_sys::Win32::UI::Shell::ShellExecuteW;
use windows_sys::Win32::UI::WindowsAndMessaging::{
    GetSystemMetrics, SM_CXVIRTUALSCREEN, SM_CYVIRTUALSCREEN, SM_XVIRTUALSCREEN, SM_YVIRTUALSCREEN,
    SW_SHOWNORMAL,
};

fn wide(text: &str) -> Vec<u16> {
    text.encode_utf16().chain(Some(0)).collect()
}

/// Whether any running process satisfies `wanted`. One snapshot, no handles to
/// other processes.
pub fn any_process(wanted: impl Fn(&str) -> bool) -> bool {
    // SAFETY: the snapshot handle is checked and closed, and the entry is
    // initialised with its size as the API requires.
    unsafe {
        let snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if snapshot == INVALID_HANDLE_VALUE {
            return false;
        }
        let mut entry: PROCESSENTRY32W = std::mem::zeroed();
        entry.dwSize = std::mem::size_of::<PROCESSENTRY32W>() as u32;
        let mut found = false;
        let mut more = Process32FirstW(snapshot, &mut entry);
        while more != 0 && !found {
            let length = entry.szExeFile.iter().position(|&c| c == 0).unwrap_or(0);
            found = wanted(&String::from_utf16_lossy(&entry.szExeFile[..length]));
            more = Process32NextW(snapshot, &mut entry);
        }
        CloseHandle(snapshot);
        found
    }
}

const RUN_KEY: &str = r"Software\Microsoft\Windows\CurrentVersion\Run";

/// Adds or removes the app from the programs Windows starts at sign-in.
pub fn set_autostart(command: Option<&str>) -> bool {
    set_autostart_at(RUN_KEY, command)
}

fn set_autostart_at(path: &str, command: Option<&str>) -> bool {
    let path = wide(path);
    let name = wide("RadioX");
    // SAFETY: all strings are NUL terminated and outlive the calls; the key is
    // closed.
    unsafe {
        let mut key: HKEY = std::ptr::null_mut();
        if RegCreateKeyW(HKEY_CURRENT_USER, path.as_ptr(), &mut key) != ERROR_SUCCESS {
            return false;
        }
        let ok = match command {
            Some(command) => {
                let value = wide(command);
                RegSetValueExW(
                    key,
                    name.as_ptr(),
                    0,
                    REG_SZ,
                    value.as_ptr().cast(),
                    (value.len() * 2) as u32,
                ) == ERROR_SUCCESS
            }
            None => {
                RegDeleteValueW(key, name.as_ptr());
                true
            }
        };
        RegCloseKey(key);
        ok
    }
}

/// Where Steam is installed, from its registry entry.
pub fn steam_dir() -> Option<std::path::PathBuf> {
    let key = wide(r"Software\Valve\Steam");
    let name = wide("SteamPath");
    let mut buffer = [0u16; 1024];
    let mut bytes = std::mem::size_of_val(&buffer) as u32;
    // SAFETY: NUL-terminated names, and a buffer whose size is passed with it.
    let status = unsafe {
        RegGetValueW(
            HKEY_CURRENT_USER,
            key.as_ptr(),
            name.as_ptr(),
            RRF_RT_REG_SZ,
            std::ptr::null_mut(),
            buffer.as_mut_ptr().cast(),
            &mut bytes,
        )
    };
    if status != ERROR_SUCCESS {
        return None;
    }
    let length = buffer.iter().position(|&c| c == 0)?;
    let path = String::from_utf16_lossy(&buffer[..length]).replace('/', "\\");
    Some(path.into())
}

/// Downloads with Windows' own curl, and runs ReShade's setup.
pub struct SystemNet;

fn quiet(program: &std::path::Path) -> std::process::Command {
    use std::os::windows::process::CommandExt;
    let mut command = std::process::Command::new(program);
    command.creation_flags(0x0800_0000); // no console window
    command
}

impl crate::install::Fetch for SystemNet {
    fn fetch(&self, url: &str, to: &std::path::Path) -> Result<(), String> {
        let windows = std::env::var_os("SystemRoot").ok_or("No Windows folder.")?;
        let curl = std::path::PathBuf::from(windows).join(r"System32\curl.exe");
        let status = quiet(&curl)
            .args(["--fail", "--silent", "--location", "--proto", "=https"])
            .args(["--max-time", "180", "--output"])
            .arg(to)
            .arg(url)
            .status()
            .map_err(|e| format!("Cannot download: {e}"))?;
        if status.success() {
            Ok(())
        } else {
            Err(format!("Download failed ({url}). Check your connection."))
        }
    }

    fn run_setup(&self, setup: &std::path::Path, game: &std::path::Path) -> Result<(), String> {
        // Run from the download folder: the setup copies a ReShade.ini it
        // finds in its working directory.
        let mut child = quiet(setup)
            .arg(game)
            .args(["--api", "dxgi", "--headless"])
            .current_dir(setup.parent().ok_or("No download folder.")?)
            .spawn()
            .map_err(|e| format!("Cannot start ReShade's setup: {e}"))?;
        let started = std::time::Instant::now();
        loop {
            match child.try_wait() {
                Ok(Some(status)) if status.success() => return Ok(()),
                Ok(Some(status)) => {
                    return Err(format!("ReShade's setup reported a problem ({status})."))
                }
                Ok(None) if started.elapsed().as_secs() < 180 => {
                    std::thread::sleep(std::time::Duration::from_millis(200));
                }
                _ => {
                    let _ = child.kill();
                    return Err("ReShade's setup did not finish.".into());
                }
            }
        }
    }
}

/// The first copy of the app. Later copies ask it to show itself and exit.
pub struct Instance {
    mutex: HANDLE,
    event: HANDLE,
}

// SAFETY: Windows event and mutex handles may be used from any thread.
unsafe impl Send for Instance {}

impl Instance {
    /// None if another copy is running; it has been asked to show its window.
    pub fn acquire(name: &str) -> Option<Instance> {
        let mutex_name = wide(&format!("Local\\{name}Mutex"));
        let event_name = wide(&format!("Local\\{name}Show"));
        // SAFETY: names are NUL terminated; handles are checked or closed.
        unsafe {
            let mutex = CreateMutexW(std::ptr::null(), 0, mutex_name.as_ptr());
            if mutex.is_null() || GetLastError() == ERROR_ALREADY_EXISTS {
                if !mutex.is_null() {
                    CloseHandle(mutex);
                }
                let event = OpenEventW(EVENT_MODIFY_STATE, 0, event_name.as_ptr());
                if !event.is_null() {
                    SetEvent(event);
                    CloseHandle(event);
                }
                return None;
            }
            let event = CreateEventW(std::ptr::null(), 0, 0, event_name.as_ptr());
            Some(Instance { mutex, event })
        }
    }

    /// Calls `show` on a thread of its own each time another copy starts.
    pub fn watch(self, show: impl Fn() + Send + 'static) {
        std::thread::spawn(move || {
            let this = self;
            // SAFETY: the event handle lives as long as `this`.
            while unsafe { WaitForSingleObject(this.event, INFINITE) } == WAIT_OBJECT_0 {
                show();
            }
        });
    }
}

impl Drop for Instance {
    fn drop(&mut self) {
        // SAFETY: both handles belong to this value.
        unsafe {
            CloseHandle(self.event);
            CloseHandle(self.mutex);
        }
    }
}

/// Opens a web address in the default browser.
pub fn open_url(url: &str) {
    let operation = wide("open");
    let target = wide(url);
    // SAFETY: NUL-terminated strings that outlive the call.
    unsafe {
        ShellExecuteW(
            std::ptr::null_mut(),
            operation.as_ptr(),
            target.as_ptr(),
            std::ptr::null(),
            std::ptr::null(),
            SW_SHOWNORMAL,
        );
    }
}

/// The area covering all monitors: left, top, width, height.
pub fn desktop() -> (i32, i32, u32, u32) {
    // SAFETY: no arguments to get wrong.
    unsafe {
        (
            GetSystemMetrics(SM_XVIRTUALSCREEN),
            GetSystemMetrics(SM_YVIRTUALSCREEN),
            GetSystemMetrics(SM_CXVIRTUALSCREEN).max(0) as u32,
            GetSystemMetrics(SM_CYVIRTUALSCREEN).max(0) as u32,
        )
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn finds_running_processes() {
        let me = std::env::current_exe().unwrap();
        let name = me.file_name().unwrap().to_string_lossy().into_owned();
        assert!(any_process(|p| p.eq_ignore_ascii_case(&name)));
        assert!(!any_process(|p| p == "no-such-radiox-process.exe"));
    }

    #[test]
    fn autostart_writes_and_removes() {
        // A key of the test's own, never the real Run key.
        let key = r"Software\RadioXTest\Run";
        assert!(set_autostart_at(key, Some("\"x.exe\" --tray")));
        assert!(set_autostart_at(key, None));
        let _ = std::process::Command::new("reg")
            .args(["delete", r"HKCU\Software\RadioXTest", "/f"])
            .output();
    }

    #[test]
    fn only_one_instance() {
        let name = format!("RadioXTest{}", std::process::id());
        let first = Instance::acquire(&name).expect("first copy");
        let (sender, receiver) = std::sync::mpsc::channel();
        first.watch(move || {
            let _ = sender.send(());
        });
        assert!(Instance::acquire(&name).is_none());
        receiver
            .recv_timeout(std::time::Duration::from_secs(3))
            .expect("the running copy is asked to show");
    }

    #[test]
    fn desktop_has_a_size() {
        let (_, _, width, height) = desktop();
        assert!(width > 0 && height > 0);
    }
}
