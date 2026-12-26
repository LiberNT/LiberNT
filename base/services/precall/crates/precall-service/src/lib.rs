/*
 * PROJECT:     PreCall
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Service Control Manager host for the PreCall server binaries
 * COPYRIGHT:   Copyright 2026 Erkin Alp Güney <erkinalp9035@gmail.com>
 */
//! Run a PreCall server binary under the Service Control Manager.
//!
//! The broker and the API are plain console programs (Docker runs them that
//! way); a single-machine install needs them started at boot, which on NT means
//! SCM. `run(name, body)` registers the dispatcher and calls `body` once the
//! service is reported running. The body keeps the process alive; a stop
//! request ends it, which is what SQLite's WAL recovery is for.
#![cfg(windows)]

use std::ffi::OsString;
use std::sync::{Mutex, OnceLock};
use windows_service::service::{
    ServiceControl, ServiceControlAccept, ServiceExitCode, ServiceState, ServiceStatus,
    ServiceType,
};
use windows_service::service_control_handler::{self, ServiceControlHandlerResult};
use windows_service::service_dispatcher;

windows_service::define_windows_service!(ffi_service_main, service_main);

static NAME: OnceLock<&'static str> = OnceLock::new();
static BODY: Mutex<Option<Box<dyn FnOnce() + Send>>> = Mutex::new(None);

/// Run `body` as the implementation of the service `name`.
///
/// Called from `main` when the binary was started by the SCM. Returns only if
/// the dispatcher fails to start (for example when run from a console).
pub fn run(name: &'static str, body: impl FnOnce() + Send + 'static) -> windows_service::Result<()> {
    let _ = NAME.set(name);
    *BODY.lock().unwrap() = Some(Box::new(body));
    service_dispatcher::start(name, ffi_service_main)
}

fn service_main(_args: Vec<OsString>) {
    let name = NAME.get().copied().unwrap_or("Precall");
    let handle = service_control_handler::register(name, |event| match event {
        ServiceControl::Stop | ServiceControl::Shutdown => {
            // The server loops only end by process exit; answer the stop and
            // terminate. SQLite recovers from the WAL on the next start.
            std::process::exit(0);
        }
        ServiceControl::Interrogate => ServiceControlHandlerResult::NoError,
        _ => ServiceControlHandlerResult::NotImplemented,
    })
    .expect("service control handler");
    let _ = handle.set_service_status(ServiceStatus {
        service_type: ServiceType::OWN_PROCESS,
        current_state: ServiceState::Running,
        controls_accepted: ServiceControlAccept::STOP | ServiceControlAccept::SHUTDOWN,
        exit_code: ServiceExitCode::Win32(0),
        checkpoint: 0,
        wait_hint: std::time::Duration::default(),
        process_id: None,
    });
    let body = BODY.lock().unwrap().take();
    if let Some(f) = body {
        f();
    }
    let _ = handle.set_service_status(ServiceStatus {
        service_type: ServiceType::OWN_PROCESS,
        current_state: ServiceState::Stopped,
        controls_accepted: ServiceControlAccept::empty(),
        exit_code: ServiceExitCode::Win32(0),
        checkpoint: 0,
        wait_hint: std::time::Duration::default(),
        process_id: None,
    });
}
