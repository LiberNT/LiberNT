/*
 * PROJECT:     PreCall
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     precall-probe capability report
 * COPYRIGHT:   Copyright 2026 Erkin Alp Güney <erkinalp9035@gmail.com>
 */
//! `precall-probe` — what this system implements, in one run.
//!
//! The client is written against the Windows 10/11 surface and degrades on
//! systems that implement less of it. This binary runs the same probes the
//! client uses at startup and prints the result, so a deployment can be
//! checked without a broker, a config, or a running capture service:
//!
//! ```text
//! precall-probe            # human report
//! precall-probe --json     # the same, machine readable
//! precall-probe --require-capture   # exit 1 when no capture path exists
//! ```
//!
//! It is the tool to run on a Windows 11 box to record the baseline, and on a
//! LiberNT machine to record what the port has to make up for. Nothing here
//! writes to the system except the HKCU probe value, which is deleted again.

use clap::Parser;
use precall_client::capabilities::{probe_all, Report, Status};
use std::process::ExitCode;

#[derive(Parser)]
#[command(
    name = "precall-probe",
    about = "Report which Windows 10/11 APIs this system implements",
    long_about = None
)]
struct Cli {
    /// Machine-readable JSON instead of a table.
    #[arg(long)]
    json: bool,
    /// Exit non-zero when PreCall cannot capture at all.
    ///
    /// Without this flag a degraded system still exits 0: missing OCR or audio
    /// are reportable findings, not probe failures.
    #[arg(long)]
    require_capture: bool,
}

fn main() -> ExitCode {
    let cli = Cli::parse();
    let report = probe_all();

    if cli.json {
        match serde_json::to_string_pretty(&report) {
            Ok(s) => println!("{s}"),
            Err(e) => {
                eprintln!("precall-probe: cannot serialize report: {e}");
                return ExitCode::FAILURE;
            }
        }
    } else {
        print_report(&report);
    }

    if cli.require_capture && !report.can_capture() {
        eprintln!("\nprecall-probe: no capture path on this system (see the table above)");
        return ExitCode::FAILURE;
    }
    ExitCode::SUCCESS
}

fn print_report(report: &Report) {
    println!("precall-probe — Windows 10/11 capability report\n");
    println!(
        "  system   {} {} ({})",
        if report.os.product_name.is_empty() {
            "unknown"
        } else {
            report.os.product_name.as_str()
        },
        report.os.build,
        report.os.architecture
    );
    if !report.os.display_version.is_empty() {
        println!("  version  {}", report.os.display_version);
    }
    println!("  backend  {}", report.capture_backend);
    println!("  verdict  {}\n", report.verdict());

    let width = report
        .checks
        .iter()
        .map(|c| c.id.len())
        .max()
        .unwrap_or(0)
        .max(10);
    for c in &report.checks {
        let status = match c.status {
            Status::Ok => "ok",
            Status::Missing => "missing",
            Status::Failed => "failed",
        };
        println!("  {:<width$}  {:<7}  {}", c.id, status, c.detail);
        if c.status != Status::Ok {
            println!("  {:<width$}           → {}", "", c.affects);
        }
    }

    // The line a maintainer reads first: what to do about it.
    if report.can_capture() && report.verdict() == "degraded" {
        println!(
            "\nCapturing works; every finding above is a feature PreCall does not get \
             on this system.\nRun the same probe on Windows 11 to compare check by check."
        );
    } else if !report.can_capture() {
        println!(
            "\nNo capture backend: PreCall cannot run here. Either the duplicator is \
             reserved for the\nattached compositor and GDI screen reads fail too, or \
             neither surface is implemented."
        );
    }
}
