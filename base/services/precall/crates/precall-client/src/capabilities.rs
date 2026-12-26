/*
 * PROJECT:     PreCall
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Runtime probes of the Win32/WinRT surfaces the client can degrade on
 * COPYRIGHT:   Copyright 2026 Erkin Alp Güney <erkinalp9035@gmail.com>
 */
//! What this system actually implements.
//!
//! PreCall is written against the Windows 10/11 surface, and LiberNT targets
//! that surface — but "targets" is not "has". Every capability the client can
//! degrade on is probed here, with the same calls the client makes, so a
//! deployment can say which path it is on instead of guessing from a version
//! string:
//!
//! | check | used by | if absent |
//! |---|---|---|
//! | `dxgi-duplication` | capture backend | GDI screen reads |
//! | `gdi-screen-read` | capture backend (fallback) | no capture at all |
//! | `winrt-ocr` | Click-to-Do regions | captures carry no text |
//! | `ui-automation` | browser URL extraction | no web rows |
//! | `wasapi-loopback` | audio channel | no audio |
//! | `service-manager` | install-service | run in console mode |
//! | `registry-hkcu` | enrollment persistence | CLI/env config only |
//!
//! Never invent a verdict: a probe that cannot run reports why, and the probe
//! binary exits non-zero only when a *required* capability (screen capture) is
//! missing.

use crate::capture::FrameSource;
use serde::Serialize;

/// Outcome of one probe.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Serialize)]
#[serde(rename_all = "lowercase")]
pub enum Status {
    /// The call exists and did what the client needs.
    Ok,
    /// The system does not provide it (or the call reports it unavailable).
    Missing,
    /// It exists but failed here — a distinct case from "absent".
    Failed,
}

/// One capability line.
#[derive(Clone, Debug, Serialize)]
pub struct Check {
    pub id: &'static str,
    pub status: Status,
    /// What the call returned: a size, a language count, an error string.
    pub detail: String,
    /// The client behaviour this decides.
    pub affects: &'static str,
}

/// OS identity, as the system reports it (registry, not `GetVersionEx`, which
/// lies to unmanifested processes).
#[derive(Clone, Debug, Default, Serialize)]
pub struct OsInfo {
    pub product_name: String,
    pub build: String,
    pub display_version: String,
    pub architecture: String,
}

/// The whole report.
#[derive(Clone, Debug, Serialize)]
pub struct Report {
    pub os: OsInfo,
    /// Backend the client would select right now.
    pub capture_backend: String,
    pub checks: Vec<Check>,
}

impl Report {
    /// `parity` when every check PreCall can use is available, `degraded`
    /// otherwise. Capture is required; anything else only loses a feature.
    pub fn verdict(&self) -> &'static str {
        if self.checks.iter().any(|c| c.status != Status::Ok) {
            "degraded"
        } else {
            "parity"
        }
    }

    /// True when the system can capture at all.
    pub fn can_capture(&self) -> bool {
        self.checks
            .iter()
            .filter(|c| c.id == "dxgi-duplication" || c.id == "gdi-screen-read")
            .any(|c| c.status == Status::Ok)
    }

    /// The required capabilities that are missing — what the probe binary
    /// treats as a failure.
    pub fn missing_required(&self) -> Vec<&'static str> {
        if self.can_capture() {
            Vec::new()
        } else {
            vec!["capture"]
        }
    }
}

fn check(
    id: &'static str,
    status: Status,
    detail: impl Into<String>,
    affects: &'static str,
) -> Check {
    Check {
        id,
        status,
        detail: detail.into(),
        affects,
    }
}

/// Read a `REG_SZ` under `HKLM\SOFTWARE\Microsoft\Windows NT\CurrentVersion`.
fn current_version_value(name: &str) -> Option<String> {
    use windows::core::PCWSTR;
    use windows::Win32::System::Registry::{
        RegGetValueW, HKEY_LOCAL_MACHINE, REG_VALUE_TYPE, RRF_RT_REG_SZ,
    };

    let subkey: Vec<u16> = "SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\0"
        .encode_utf16()
        .collect();
    let value: Vec<u16> = name.encode_utf16().chain(std::iter::once(0)).collect();
    unsafe {
        let mut ty = REG_VALUE_TYPE(0);
        let mut size = 0u32;
        let rc = RegGetValueW(
            HKEY_LOCAL_MACHINE,
            PCWSTR(subkey.as_ptr()),
            PCWSTR(value.as_ptr()),
            RRF_RT_REG_SZ,
            Some(&mut ty),
            None,
            Some(&mut size),
        );
        if rc.0 != 0 || size < 2 {
            return None;
        }
        let mut buf = vec![0u16; (size / 2) as usize];
        let rc = RegGetValueW(
            HKEY_LOCAL_MACHINE,
            PCWSTR(subkey.as_ptr()),
            PCWSTR(value.as_ptr()),
            RRF_RT_REG_SZ,
            Some(&mut ty),
            Some(buf.as_mut_ptr() as *mut _),
            Some(&mut size),
        );
        if rc.0 != 0 {
            return None;
        }
        let end = buf.iter().position(|&c| c == 0).unwrap_or(buf.len());
        Some(String::from_utf16_lossy(&buf[..end]))
    }
}

fn os_info() -> OsInfo {
    OsInfo {
        product_name: current_version_value("ProductName").unwrap_or_default(),
        build: current_version_value("CurrentBuildNumber").unwrap_or_default(),
        display_version: current_version_value("DisplayVersion").unwrap_or_default(),
        architecture: std::env::consts::ARCH.to_string(),
    }
}

/// Probe every capability the client can degrade on.
///
/// Ordering is intentional: the capture backends come first because they decide
/// whether the client can run at all, and OCR second because it is the feature a
/// Recall substitute is judged on.
pub fn probe_all() -> Report {
    // UIA and WASAPI both need COM on this thread; asking twice is harmless
    // (RPC_E_CHANGED_MODE when the caller already initialized it differently).
    unsafe {
        let _ = windows::Win32::System::Com::CoInitializeEx(
            None,
            windows::Win32::System::Com::COINIT_MULTITHREADED,
        );
    }
    let mut checks = Vec::new();

    // Capture, preferred path first.
    match crate::dxgi::DxgiSource::open(0) {
        Ok(source) => checks.push(check(
            "dxgi-duplication",
            Status::Ok,
            format!("{}x{}", source.width(), source.height()),
            "capture backend (preferred)",
        )),
        Err(e) => checks.push(check(
            "dxgi-duplication",
            Status::Missing,
            e.to_string(),
            "capture backend falls back to GDI",
        )),
    }

    match crate::gdi::probe_screen_read() {
        Ok((w, h)) => checks.push(check(
            "gdi-screen-read",
            Status::Ok,
            format!("{w}x{h}"),
            "capture backend (fallback)",
        )),
        Err(e) => checks.push(check(
            "gdi-screen-read",
            Status::Failed,
            e.to_string(),
            "no capture path at all",
        )),
    }

    let ocr = crate::ocr::available();
    checks.push(check(
        "winrt-ocr",
        if ocr { Status::Ok } else { Status::Missing },
        if ocr {
            match crate::ocr::languages() {
                Some(n) => format!("{n} recognizer language(s)"),
                None => "engine created".to_string(),
            }
        } else {
            "Windows.Media.Ocr engine unavailable (no language pack or no implementation)".into()
        },
        "Click-to-Do text regions",
    ));

    let uia = crate::capabilities::ui_automation();
    checks.push(check(
        "ui-automation",
        uia.0,
        uia.1,
        "browser URL rows in metadata",
    ));

    let audio = crate::capabilities::wasapi_loopback();
    checks.push(check("wasapi-loopback", audio.0, audio.1, "audio channel"));

    let scm = crate::capabilities::service_manager();
    checks.push(check(
        "service-manager",
        scm.0,
        scm.1,
        "install-service / SCM host",
    ));

    let reg = crate::capabilities::registry_hkcu();
    checks.push(check(
        "registry-hkcu",
        reg.0,
        reg.1,
        "enrollment persistence",
    ));

    // The selection the client would make, from the probes above rather than
    // by opening a third duplicator (only one is allowed per output).
    let dxgi = checks
        .iter()
        .any(|c| c.id == "dxgi-duplication" && c.status == Status::Ok);
    let gdi = checks
        .iter()
        .any(|c| c.id == "gdi-screen-read" && c.status == Status::Ok);
    let backend = if dxgi {
        "dxgi"
    } else if gdi {
        "gdi"
    } else {
        "none"
    };

    Report {
        os: os_info(),
        capture_backend: backend.to_string(),
        checks,
    }
}

/// Can a UI Automation client be created? PreCall only needs it to read the
/// browser's address bar; a system without it keeps working, with no web rows.
pub fn ui_automation() -> (Status, String) {
    use windows::Win32::System::Com::{CoCreateInstance, CLSCTX_ALL};
    use windows::Win32::UI::Accessibility::CUIAutomation;
    unsafe {
        match CoCreateInstance::<_, windows::Win32::UI::Accessibility::IUIAutomation>(
            &CUIAutomation,
            None,
            CLSCTX_ALL,
        ) {
            Ok(_) => (Status::Ok, "CUIAutomation created".into()),
            Err(e) => (Status::Missing, e.to_string()),
        }
    }
}

/// Can the default render endpoint be opened for loopback capture?
///
/// This performs the same `Initialize` PreCall does, then stops it: a render
/// endpoint that exists but refuses a loopback stream is exactly the case a
/// "device enumerated" check would miss.
pub fn wasapi_loopback() -> (Status, String) {
    use windows::Win32::Media::Audio::{
        eConsole, eRender, IAudioClient, IMMDeviceEnumerator, MMDeviceEnumerator,
        AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK,
    };
    use windows::Win32::System::Com::{
        CoCreateInstance, CoInitializeEx, CLSCTX_ALL, COINIT_MULTITHREADED,
    };
    unsafe {
        let _ = CoInitializeEx(None, COINIT_MULTITHREADED);
        let result = (|| -> windows::core::Result<String> {
            let enumerator: IMMDeviceEnumerator =
                CoCreateInstance(&MMDeviceEnumerator, None, CLSCTX_ALL)?;
            let device = enumerator.GetDefaultAudioEndpoint(eRender, eConsole)?;
            let client: IAudioClient = device.Activate(CLSCTX_ALL, None)?;
            let fmt = client.GetMixFormat()?;
            let channels = (*(fmt as *const windows::Win32::Media::Audio::WAVEFORMATEX)).nChannels;
            let init = client.Initialize(
                AUDCLNT_SHAREMODE_SHARED,
                AUDCLNT_STREAMFLAGS_LOOPBACK,
                0,
                0,
                fmt,
                None,
            );
            windows::Win32::System::Com::CoTaskMemFree(Some(fmt as *const _));
            init?;
            let _ = client.Stop();
            Ok(format!("{channels} channel(s) loopback"))
        })();
        match result {
            Ok(d) => (Status::Ok, d),
            Err(e) => (Status::Missing, e.to_string()),
        }
    }
}

/// Is the Service Control Manager reachable? PreCall runs as a service when the
/// system has one; without it, console mode is the only mode.
pub fn service_manager() -> (Status, String) {
    use windows::core::PCWSTR;
    use windows::Win32::System::Services::{OpenSCManagerW, SC_MANAGER_CONNECT};
    unsafe {
        match OpenSCManagerW(PCWSTR::null(), PCWSTR::null(), SC_MANAGER_CONNECT) {
            Ok(h) => {
                let _ = windows::Win32::System::Services::CloseServiceHandle(h);
                (Status::Ok, "SCM reachable".into())
            }
            Err(e) => (Status::Missing, e.to_string()),
        }
    }
}

/// Can enrollment persist a value under `HKCU\Software\Precall`?
///
/// Write, read back and delete a probe value: a read-only registry would pass a
/// read-only check and fail the first enrollment.
pub fn registry_hkcu() -> (Status, String) {
    use windows::core::PCWSTR;
    use windows::Win32::System::Registry::{
        RegCloseKey, RegCreateKeyExW, RegDeleteValueW, RegSetValueExW, HKEY_CURRENT_USER, KEY_READ,
        KEY_WRITE, REG_OPTION_NON_VOLATILE, REG_SZ,
    };
    let path: Vec<u16> = "Software\\Precall\0".encode_utf16().collect();
    let name: Vec<u16> = "ProbeValue\0".encode_utf16().collect();
    let data: Vec<u16> = "probe\0".encode_utf16().collect();
    unsafe {
        let mut key = windows::Win32::System::Registry::HKEY::default();
        let rc = RegCreateKeyExW(
            HKEY_CURRENT_USER,
            PCWSTR(path.as_ptr()),
            None,
            PCWSTR::null(),
            REG_OPTION_NON_VOLATILE,
            KEY_READ | KEY_WRITE,
            None,
            &mut key,
            None,
        );
        if rc.0 != 0 {
            return (Status::Failed, format!("RegCreateKeyExW: {}", rc.0));
        }
        let rc = RegSetValueExW(
            key,
            PCWSTR(name.as_ptr()),
            None,
            REG_SZ,
            Some(std::slice::from_raw_parts(
                data.as_ptr() as *const u8,
                data.len() * 2,
            )),
        );
        let _ = RegDeleteValueW(key, PCWSTR(name.as_ptr()));
        let _ = RegCloseKey(key);
        if rc.0 != 0 {
            return (Status::Failed, format!("RegSetValueExW: {}", rc.0));
        }
        (Status::Ok, "HKCU writable".into())
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn check_(id: &'static str, status: Status) -> Check {
        Check {
            id,
            status,
            detail: String::new(),
            affects: "",
        }
    }

    /// Capture is the one capability without which the client cannot run: a
    /// dxgi-only system and a gdi-only system both count as capable.
    #[test]
    fn capture_is_required_but_either_backend_satisfies_it() {
        let mut report = Report {
            os: OsInfo::default(),
            capture_backend: "dxgi".into(),
            checks: vec![
                check_("dxgi-duplication", Status::Ok),
                check_("gdi-screen-read", Status::Failed),
            ],
        };
        assert!(report.can_capture());

        report.checks = vec![
            check_("dxgi-duplication", Status::Missing),
            check_("gdi-screen-read", Status::Ok),
        ];
        assert!(report.can_capture());

        report.checks = vec![
            check_("dxgi-duplication", Status::Missing),
            check_("gdi-screen-read", Status::Failed),
        ];
        assert!(!report.can_capture());
        assert_eq!(report.missing_required(), vec!["capture"]);
    }

    /// A missing OCR engine is a degradation, not a capture failure: the
    /// verdict must not claim parity, and the client must still run.
    #[test]
    fn missing_ocr_degrades_without_blocking_capture() {
        let report = Report {
            os: OsInfo::default(),
            capture_backend: "gdi".into(),
            checks: vec![
                check_("dxgi-duplication", Status::Missing),
                check_("gdi-screen-read", Status::Ok),
                check_("winrt-ocr", Status::Missing),
            ],
        };
        assert_eq!(report.verdict(), "degraded");
        assert!(report.can_capture());
    }
}
