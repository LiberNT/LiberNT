# PROJECT:     LiberNT verification kit
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Offline tests for the job generator and the local fault profiles
# COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>

"""Offline tests for the job generator and the local fault profiles."""

import json
import os
import shutil
import signal
import subprocess
import sys
import tempfile
import time
import unittest

from pathlib import Path

HERE = Path(__file__).resolve().parent
if str(HERE) not in sys.path:
    sys.path.insert(0, str(HERE))

import blkdebug
import collect
import lab
import provision


class Jobs(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory(dir=".")
        self.addCleanup(directory.cleanup)
        self.root = Path(directory.name)

    def test_guest_evidence(self):
        from machines import guest, valpipe, xshell

        harvest = self.root / "harvested"
        self.assertIsNone(guest.parse_job_exit_code(harvest))
        results = harvest / "RESULTS"
        results.mkdir(parents=True)
        for adapter_error in (valpipe.ValpipeError, xshell.XshellAdapterError):
            with self.assertRaises(adapter_error):
                guest.prepare_results_dir(harvest, adapter_error)
        (results / "JOB.EXITCODE").write_bytes("17".encode("utf-16le"))
        (results / "job.STATUS").write_bytes(b"FAILED\r\n")
        self.assertEqual(guest.parse_job_exit_code(harvest), 17)
        self.assertEqual(guest.collect_status_files(harvest), {"RESULTS/job.STATUS": "FAILED"})
        (self.root / "xshell-console.log").write_bytes(b"console")
        hashes = guest.file_sha256_map(self.root, harvest, ("xshell-console.log",))
        self.assertEqual(hashes["xshell-console.log"], guest.sha256_bytes(b"console"))
        self.assertNotIn("xshell-console.log", guest.file_sha256_map(self.root, harvest, ("serial.log",)))

    def cli(self, *args, code=0):
        result = subprocess.run(
            [sys.executable, str(HERE / "lab.py"), *args],
            capture_output=True,
            text=True,
            check=False,
        )
        self.assertEqual(code, result.returncode, result.stderr)
        return result.stdout

    def test_discovery(self):
        rows = json.loads(self.cli("list"))
        self.assertEqual(list(range(1, 11)), [r["rank"] for r in rows])
        cmd = self.cli("query")
        for row in rows:
            if row["lane"] != "host":
                self.assertIn(row["executable"], cmd)
        self.assertNotIn("/reset", cmd)

    def test_guest_profiles(self):
        for tool, mode, arg in [
            ("sqlite", "wal", "multiwrite01.test"),
            ("sqlite", "crash", "crash01.test"),
            ("traffic", "listen", "-serverexitlimit:2"),
            ("traffic", "connect", "-target:127.0.0.1"),
            ("fio", "write", "--end_fsync=1"),
        ]:
            script = self.cli(tool, mode)
            self.assertIn(arg, script)
            self.assertLess(script.index('mkdir "run-test"'), script.index("EXIT_ZERO"))
            self.assertIn("exit /b 2", script)
        self.assertIn("-c 42", self.cli("fs", "quiet", "--case", "42", "--disposable"))
        script = self.cli("fio", "verify")
        self.assertIn("fio-written.ok", script)
        self.assertIn("--verify_only=1", script)
        self.assertNotIn("mkdir", script)

    def test_fs_needs_disposable_guest(self):
        self.cli("fs", "quiet", code=2)

    def test_fs_job_uses_kit_scanner_and_fresh_directories(self):
        script = self.cli("fs", "quiet", "--disposable", "--run-id", "sample")
        self.assertIn('"%KIT%fsvol.exe" > volumes.txt', script)
        self.assertIn(r'mkdir "%1:\fsprobe-sample" || exit /b 1', script)
        self.assertIn("call :fstest %%L || goto failed", script)
        self.assertIn(":fstest", script.splitlines())

    def test_fs_batch_requires_disposable(self):
        root = self.root / "fs-batch"
        cmd = [sys.executable, str(HERE / "batch.py"), str(root), "--portable", "fs"]
        self.assertEqual(subprocess.run(cmd, capture_output=True).returncode, 2)
        self.assertFalse(root.exists())
        subprocess.run([*cmd, "--disposable"], check=True)
        self.assertIn('"%KIT%fsvol.exe"', (root / "fs.cmd").read_text())

    def test_reject_unsafe_or_unsupported_jobs(self):
        for args in [
            ["app", "cuzz", "--target", "test.exe", "--os", "win11"],
            ["driver", "standard", "--target", "test.sys", "--disposable"],
            ["power", "s3", "--os", "win11"],
            ["hlk", "inventory"],
            ["sqlite", "wal", "--run-id", "../old"],
            ["traffic", "listen", "--peer", "0.0.0.0"],
            ["fs", "quiet", "--case", "-4", "--disposable"],
        ]:
            self.cli(*args, code=2)
        for target in ("pci.sys", "*.sys", "a & b.sys", "../demo.sys"):
            self.cli(
                "driver",
                "systematic",
                "--target",
                target,
                "--os",
                "win11",
                "--disposable",
                code=2,
            )

    def test_windows_jobs(self):
        flags = ["--os", "win11", "--disposable"]
        driver = self.cli("driver", "systematic", "--target", "test.sys", *flags)
        self.assertIn("/flags 0x40000 /driver test.sys", driver)
        self.assertIn("/bootmode oneboot", driver)
        self.assertNotIn("/all", driver)
        for layer in ("basics", "lowres", "cuzz"):
            app = self.cli("app", layer, "--target", "probe.exe", *flags)
            self.assertLess(app.index("-enable"), app.index("APP_RC="))
            self.assertLess(app.index("-disable"), app.index('if not "%APP_RC%"'))
        self.assertIn("/s:3", self.cli("power", "s3", *flags))
        heap = self.cli("heap", "snapshots", *flags)
        self.assertIn("+ust", heap)
        self.assertIn("-f:before.txt", heap)
        self.assertIn("delta.txt", heap)

    def test_emit_once(self):
        out = self.root / "query.cmd"
        self.cli("query", "--output", out)
        self.assertTrue(out.read_bytes().startswith(b"@echo off\r\n"))
        self.cli("query", "--output", out, code=2)

    def test_compare(self):
        a, b = self.root / "a", self.root / "b"
        a.write_bytes(b"1 OK\r\n")
        b.write_bytes(b"1 OK\n")
        self.cli("compare", "--logs", a, b)
        b.write_bytes(b"1 FAIL\n")
        self.assertIn("+1 FAIL", self.cli("compare", "--logs", a, b, code=1))
        b.write_bytes(b"")
        self.cli("compare", "--logs", a, b, code=2)


    def test_batch_traffic_portable(self):
        root = self.root / "suite-traffic"
        cmd = [
            sys.executable,
            str(HERE / "batch.py"),
            str(root),
            "--portable",
            "traffic",
        ]
        subprocess.run(cmd, check=True)
        script = (root / "traffic.cmd").read_text()
        self.assertIn("listen:127.0.0.1", script)
        self.assertIn("start /b", script)

    def test_batch(self):
        root = self.root / "suite"
        cmd = [
            sys.executable,
            str(HERE / "batch.py"),
            str(root),
            "--portable",
            "wal",
            "crash",
            "--apps",
            "probe.exe",
        ]
        denied = subprocess.run(cmd, capture_output=True, check=False)
        self.assertEqual(denied.returncode, 2)
        self.assertFalse(root.exists())
        subprocess.run([*cmd, "--disposable"], check=True)
        script = (root / "run.cmd").read_text()
        for name in ("query", "wal", "crash", "app-1"):
            self.assertIn("call " + name + ".cmd", script)
            self.assertTrue((root / (name + ".cmd")).is_file())
        self.assertEqual(script.count('set "LAST=%ERRORLEVEL%"'), 4)
        reused = subprocess.run(
            [*cmd, "--disposable"], capture_output=True, check=False
        )
        self.assertEqual(reused.returncode, 2)

    def test_classification(self):
        log = self.root / "wal.log"
        for text, status in [
            ("Summary: 0 errors out of 5 tests\r\nEXIT_ZERO", "PASS"),
            ("Summary: 1 errors out of 5 tests\nEXIT_ZERO", "FAIL"),
            ("Summary: 0 errors out of 0 tests\nEXIT_ZERO", "INCOMPLETE"),
            ("Summary: 0 errors out of 5 tests", "INCOMPLETE"),
            ("EXIT_ZERO", "INCOMPLETE"),
            ("FAILED", "FAIL"),
        ]:
            summary, _, marker = text.rpartition("\n")
            if marker.startswith("Summary"):
                summary, marker = marker, ""
            log.write_bytes(summary.encode())
            log.with_suffix(".status").write_bytes(marker.encode())
            self.assertEqual(collect.classify(log)["status"], status)

    def test_classification_accepts_uppercase_fat_names(self):
        log = self.root / "WAL.LOG"
        log.write_text("Summary: 0 errors out of 5 tests\n", encoding="utf-8")
        (self.root / "WAL.STATUS").write_text("EXIT_ZERO", encoding="utf-8")
        self.assertEqual(collect.classify(log)["status"], "PASS")

    def test_block_rules(self):
        with self.assertRaises(ValueError):
            blkdebug.config("flush", 5)
        self.assertIn('sector = "8"', blkdebug.config("read", 8))
        self.assertIn("[set-state]", blkdebug.config("write", second=True))

    @unittest.skipUnless(shutil.which("qemu-io"), "qemu-io missing")
    def test_real_injection(self):
        for args in [
            ("read",),
            ("write",),
            ("write", True),
            ("read", False, 8),
            ("flush",),
        ]:
            report = blkdebug.probe(self.root, shutil.which("qemu-io"), *args)
            self.assertTrue(report["passed"], report)


class LabInterface(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory(dir=".")
        self.addCleanup(directory.cleanup)
        self.root = Path(directory.name)

    def invoke(self, *args):
        return subprocess.run(
            [sys.executable, str(HERE / "lab.py"), *map(str, args)],
            capture_output=True,
            text=True,
            timeout=25,
            check=False,
        )

    def cli(self, *args, code=0):
        result = self.invoke(*args)
        self.assertEqual(code, result.returncode, result.stderr + result.stdout)
        return result.stdout

    def write_lab(self, config):
        path = self.root / "lab.json"
        path.write_text(json.dumps(config), encoding="utf-8")
        return path

    def simple_config(self, machine=None):
        return {
            "schema_version": 1,
            "results_dir": "results",
            "kit_dir": "kit",
            "machines": {
                "ln": machine
                or {
                    "type": "null",
                    "os": "libernt",
                    "disposable": True,
                    "tools": {"sqlite": {"version": "test-sqlite"}},
                }
            },
            "targets": {"libernt": {"machine": "ln"}},
            "tools": {
                "sqlite": {
                    "target": "libernt",
                    "profiles": {"wal": {}, "crash": {}},
                }
            },
        }

    def full_config(self):
        config = self.simple_config()
        config["machines"].update(
            {
                "win": {"type": "null", "os": "win11", "disposable": True},
                "host": {"type": "null", "os": "host"},
            }
        )
        config["targets"].update(
            {
                "windows11": {"machine": "win"},
                "usb-controller": {"machine": "win", "device": "test-device"},
                "qemu-host": {"machine": "host"},
            }
        )
        config["tools"] = {
            "driver": {
                "target": "windows11",
                "profiles": {
                    "standard": {"arguments": {"file": "sample.sys"}},
                    "systematic": {"arguments": {"file": "sample.sys"}},
                },
            },
            "app": {
                "target": "windows11",
                "profiles": {
                    layer: {"arguments": {"file": "probe.exe"}}
                    for layer in ("basics", "lowres", "cuzz")
                },
            },
            "blkdebug": {
                "target": "qemu-host",
                "profiles": {name: {} for name in ("read", "write", "flush", "sector", "second")},
            },
            "sqlite": config["tools"]["sqlite"],
            "fs": {
                "target": "libernt",
                "profiles": {
                    "quiet": {},
                    "case": {"arguments": {"case": 1}},
                },
            },
            "hlk": {
                "target": "usb-controller",
                "profiles": {"device-fundamentals": {}},
            },
            "traffic": {
                "target": "libernt",
                "profiles": {"duplex": {"arguments": {"peer": "192.168.50.2"}}},
            },
            "heap": {
                "target": "windows11",
                "profiles": {"snapshots": {"arguments": {"pid": 1234}}},
            },
            "power": {
                "target": "windows11",
                "profiles": {"sleep-resume": {}},
            },
            "fio": {
                "target": "libernt",
                "profiles": {"persist": {"timeout": 30}},
            },
        }
        return config

    def test_config_validation_errors(self):
        cases = []
        bad = self.simple_config()
        bad["machines"]["ln"]["type"] = "bogus"
        cases.append((bad, "machines.ln.type"))
        bad = self.simple_config()
        bad["tools"]["sqlite"]["target"] = "absent"
        cases.append((bad, "tools.sqlite.target"))
        bad = self.simple_config()
        bad["tools"]["sqlite"]["profiles"]["wal"]["timeout"] = 0
        cases.append((bad, "tools.sqlite.profiles.wal.timeout"))
        bad = self.simple_config()
        bad["machines"]["ln"]["unexpected"] = True
        cases.append((bad, "machines.ln.unexpected"))
        bad = self.simple_config()
        bad["tools"]["sqlite"]["profiles"]["wal"].setdefault("arguments", {})["case"] = "1"
        cases.append((bad, "arguments.case"))
        bad = self.simple_config()
        bad["schema_version"] = True
        cases.append((bad, "schema_version"))
        for config, fragment in cases:
            lab = self.write_lab(config)
            result = self.invoke("query", "--lab", lab, "--all")
            self.assertEqual(2, result.returncode, result.stdout)
            self.assertIn(fragment, result.stderr)
        duplicate = self.root / "duplicate.json"
        duplicate.write_text(
            '{"machines":{"ln":{"type":"null","type":"null","os":"libernt"}},"targets":{}}',
            encoding="utf-8",
        )
        result = self.invoke("query", "--lab", duplicate, "--all")
        self.assertEqual(2, result.returncode)
        self.assertIn("duplicate JSON key", result.stderr)

    def test_invalid_query_and_suite_selections_are_rejected(self):
        lab = self.write_lab(self.simple_config())
        result = self.invoke("query", "--lab", lab, "--all", "--tool", "sqlite")
        self.assertEqual(2, result.returncode)
        self.assertIn("--all cannot be combined", result.stderr)
        result = self.invoke("query", "--lab", lab, "--profile", "wal")
        self.assertEqual(2, result.returncode)
        self.assertIn("require --tool", result.stderr)
        result = self.invoke("run", "--lab", lab, "--suite", "sqlite,sqlite", "--plan-only")
        self.assertEqual(2, result.returncode)
        self.assertIn("duplicate suite tool", result.stderr)

    def test_plan_only_covers_all_tools_and_writes_nothing(self):
        lab = self.write_lab(self.full_config())
        output = self.cli(
            "run", "--lab", lab, "--suite", "all", "--run-id", "plan", "--plan-only"
        )
        for tool in ("driver", "app", "blkdebug", "sqlite", "fs", "hlk", "traffic", "heap", "power", "fio"):
            self.assertIn(tool + "/", output)
        self.assertIn("tools represented 10/10", output)
        self.assertIn("fio/persist: ready", output)
        self.assertIn("write, verify", output)
        self.assertIn("hlk/device-fundamentals: unsupported", output)
        self.assertFalse((self.root / "results").exists())

    def test_null_adapter_end_to_end_suite_run(self):
        lab = self.write_lab(self.full_config())
        output = self.cli(
            "run", "--lab", lab, "--suite", "all", "--run-id", "nullsuite", code=1
        )
        self.assertIn("tools accounted 10/10", output)
        run_root = self.root / "results" / "nullsuite"
        summary = json.loads((run_root / "summary.json").read_text())
        self.assertEqual(10, summary["tools_accounted"])
        self.assertEqual(19, summary["profiles_total"])
        self.assertEqual(12, summary["counts"].get("passed"))
        self.assertEqual(7, summary["counts"].get("unsupported"))
        wal = json.loads((run_root / "sqlite-wal" / "result.json").read_text())
        self.assertEqual("passed", wal["outcome"])
        self.assertEqual("libernt", wal["target"])
        self.assertIn("multiwrite01.test", (run_root / "sqlite-wal" / "null-job.txt").read_text())
        self.assertTrue((run_root / "fio-persist" / "write" / "job.cmd").is_file())
        self.assertTrue((run_root / "fio-persist" / "verify" / "job.cmd").is_file())
        hlk = json.loads((run_root / "hlk-device-fundamentals" / "result.json").read_text())
        self.assertEqual("unsupported", hlk["outcome"])
        self.assertIn("usb-controller", hlk["target"])

    def test_missing_tool_continues_independent_jobs(self):
        config = self.simple_config()
        config["machines"]["ln"]["tools"] = {
            "sqlite": {"available": False, "version": "missing"},
            "fs": {"version": "test-fs"},
        }
        config["tools"]["fs"] = {
            "target": "libernt",
            "profiles": {
                "quiet": {},
                "case": {"arguments": {"case": 1}},
            },
        }
        lab = self.write_lab(config)
        self.cli(
            "run", "--lab", lab, "--suite", "sqlite,fs", "--run-id", "missing", code=1
        )
        summary = json.loads((self.root / "results" / "missing" / "summary.json").read_text())
        rows = {(row["tool"], row["profile"]): row for row in summary["profiles"]}
        self.assertEqual("blocked", rows[("sqlite", "wal")]["outcome"])
        self.assertIn("unavailable", rows[("sqlite", "wal")]["reason"])
        self.assertEqual("passed", rows[("fs", "quiet")]["outcome"])
        self.assertTrue((self.root / "results" / "missing" / "fs-quiet" / "job.cmd").is_file())

    def test_unconfigured_required_profile_is_skipped_not_executed(self):
        config = self.simple_config()
        del config["tools"]["sqlite"]["profiles"]["crash"]
        lab = self.write_lab(config)
        self.cli("run", "--lab", lab, "--suite", "sqlite", "--run-id", "partial", code=1)
        run_root = self.root / "results" / "partial"
        summary = json.loads((run_root / "summary.json").read_text())
        rows = {(row["tool"], row["profile"]): row for row in summary["profiles"]}
        self.assertEqual("passed", rows[("sqlite", "wal")]["outcome"])
        self.assertEqual("skipped", rows[("sqlite", "crash")]["outcome"])
        self.assertIn("not configured", rows[("sqlite", "crash")]["reason"])
        self.assertFalse((run_root / "sqlite-crash" / "job.cmd").exists())
        self.assertTrue((run_root / "sqlite-crash" / "result.json").is_file())

    def test_fio_resume_after_interrupted_verify_does_not_repeat_write(self):
        counter = self.root / "fio-adapter-count"
        marker = self.root / "verify-failed-once"
        adapter = self.root / "fio_adapter.py"
        adapter.write_text(
            "#!/usr/bin/env python3\n"
            "import argparse, json\n"
            "from pathlib import Path\n"
            "ap = argparse.ArgumentParser()\n"
            "for name in ('job', 'kit', 'results'):\n"
            "    ap.add_argument('--' + name)\n"
            "ap.add_argument('--timeout', type=int)\n"
            "args = ap.parse_args()\n"
            f"counter = Path({str(counter)!r})\n"
            "count = int(counter.read_text()) if counter.exists() else 0\n"
            "counter.write_text(str(count + 1))\n"
            "job = Path(args.job).read_text()\n"
            "verify = '--verify_only=1' in job\n"
            f"marker = Path({str(marker)!r})\n"
            "rc = 0\n"
            "outcome = 'passed'\n"
            "if verify and not marker.exists():\n"
            "    marker.write_text('interrupted')\n"
            "    rc = 2\n"
            "    outcome = 'blocked'\n"
            "Path(args.results).mkdir(parents=True, exist_ok=True)\n"
            "(Path(args.results) / 'result.json').write_text(json.dumps({'outcome': outcome, 'reason': 'phase adapter'}))\n"
            "raise SystemExit(rc)\n",
            encoding="utf-8",
        )
        adapter.chmod(0o755)
        config = self.simple_config(
            {
                "type": "script",
                "os": "libernt",
                "adapter": adapter.name,
                "disposable": True,
                "tools": {"fio": {"version": "script-fio"}},
            }
        )
        config["tools"] = {"fio": {"target": "libernt", "profiles": {"persist": {}}}}
        lab = self.write_lab(config)
        args = ("run", "--lab", lab, "--tool", "fio", "--profile", "persist", "--target", "libernt", "--run-id", "fio-resume")
        self.cli(*args, code=1)
        self.assertEqual("2", counter.read_text())
        self.cli(*args)
        self.assertEqual("3", counter.read_text())
        result = json.loads((self.root / "results" / "fio-resume" / "fio-persist" / "result.json").read_text())
        phases = {row["phase"]: row for row in result["phases"]}
        self.assertTrue(phases["write"].get("reused"))
        self.assertEqual("passed", phases["write"]["outcome"])
        self.assertEqual("passed", phases["verify"]["outcome"])

    def test_interrupted_fio_checkpoint_is_not_reused_after_machine_identity_change(self):
        config = self.simple_config()
        config["machines"]["ln"]["version"] = "build-one"
        config["machines"]["ln"]["arch"] = "amd64"
        config["tools"] = {
            "fio": {"target": "libernt", "profiles": {"persist": {}}}
        }
        lab = self.write_lab(config)
        args = ("run", "--lab", lab, "--tool", "fio", "--profile", "persist", "--target", "libernt", "--run-id", "identity")
        self.cli(*args)
        profile = self.root / "results" / "identity" / "fio-persist"
        shutil.rmtree(profile / "verify")
        state_path = profile / "state.json"
        state = json.loads(state_path.read_text())
        del state["phases"]["verify"]
        state_path.write_text(json.dumps(state), encoding="utf-8")
        config["machines"]["ln"]["version"] = "build-two"
        lab.write_text(json.dumps(config), encoding="utf-8")
        self.cli(*args, code=1)
        result = json.loads((profile / "result.json").read_text())
        phases = {row["phase"]: row for row in result["phases"]}
        self.assertEqual("incomplete", phases["write"]["outcome"])
        self.assertIn("machine_version", phases["write"]["reason"])
        self.assertEqual("not-started", phases["verify"]["execution"])
        self.assertFalse((profile / "verify").exists())

    def test_completed_checkpoint_is_not_reused_after_timeout_configuration_change(self):
        config = self.simple_config()
        config["machines"]["ln"]["timeout"] = 10
        lab = self.write_lab(config)
        args = ("run", "--lab", lab, "--tool", "sqlite", "--profile", "wal", "--target", "libernt", "--run-id", "timeout-identity")
        self.cli(*args)
        config["machines"]["ln"]["timeout"] = 20
        lab.write_text(json.dumps(config), encoding="utf-8")
        self.cli(*args, code=1)
        result = json.loads((self.root / "results" / "timeout-identity" / "sqlite-wal" / "result.json").read_text())
        self.assertEqual("incomplete", result["outcome"])
        self.assertIn("timeout", result["reason"])
        self.assertIn("use a new run id", result["reason"])

    def test_missing_checkpoint_record_does_not_count_as_passed(self):
        config = self.simple_config()
        config["tools"] = {
            "fio": {"target": "libernt", "profiles": {"persist": {}}}
        }
        lab = self.write_lab(config)
        args = ("run", "--lab", lab, "--tool", "fio", "--profile", "persist", "--target", "libernt", "--run-id", "evidence")
        self.cli(*args)
        profile = self.root / "results" / "evidence" / "fio-persist"
        (profile / "write" / "result.json").unlink()
        self.cli(*args, code=1)
        result = json.loads((profile / "result.json").read_text())
        phases = {row["phase"]: row for row in result["phases"]}
        self.assertEqual("incomplete", phases["write"]["outcome"])
        self.assertIn("missing its phase record", phases["write"]["reason"])

    def test_fio_resume_reuses_completed_write_phase(self):
        config = self.simple_config()
        config["tools"] = {
            "fio": {"target": "libernt", "profiles": {"persist": {}}}
        }
        lab = self.write_lab(config)
        args = ("run", "--lab", lab, "--tool", "fio", "--profile", "persist", "--target", "libernt", "--run-id", "resume")
        self.cli(*args)
        profile = self.root / "results" / "resume" / "fio-persist"
        write_record = profile / "write" / "null-job.txt"
        write_record.write_text("write phase was already complete", encoding="ascii")
        shutil.rmtree(profile / "verify")
        state_path = profile / "state.json"
        state = json.loads(state_path.read_text())
        del state["phases"]["verify"]
        state_path.write_text(json.dumps(state), encoding="utf-8")
        self.cli(*args)
        self.assertEqual("write phase was already complete", write_record.read_text(encoding="ascii"))
        verify_text = (profile / "verify" / "null-job.txt").read_text(encoding="ascii")
        self.assertIn("--verify_only=1", verify_text)
        result = json.loads((profile / "result.json").read_text())
        self.assertEqual("passed", result["outcome"])
        phases = {row["phase"]: row for row in result["phases"]}
        self.assertTrue(phases["write"].get("reused"))
        self.assertFalse(phases["verify"].get("reused", False))

    def make_counting_adapter(self, outcome="passed", sleep=0, exit_code=0):
        counter = self.root / "adapter-count"
        adapter = self.root / "adapter.py"
        adapter.write_text(
            "#!/usr/bin/env python3\n"
            "import argparse, json, time\n"
            "from pathlib import Path\n"
            "ap = argparse.ArgumentParser()\n"
            "for name in ('job', 'kit', 'results'):\n"
            "    ap.add_argument('--' + name)\n"
            "ap.add_argument('--timeout', type=int)\n"
            "args = ap.parse_args()\n"
            f"counter = Path({str(counter)!r})\n"
            "count = int(counter.read_text()) if counter.exists() else 0\n"
            "counter.write_text(str(count + 1))\n"
            f"time.sleep({sleep})\n"
            "results = Path(args.results)\n"
            "results.mkdir(parents=True, exist_ok=True)\n"
            "(results / 'result.json').write_text(json.dumps({\n"
            f"    'outcome': {outcome!r},\n"
            "    'reason': 'counting adapter',\n"
            "    'version': 'adapter-tool-1',\n"
            "    'timeout_seen': args.timeout,\n"
            "    'job_exists': Path(args.job).is_file(),\n"
            "    'results_entries_at_start': sorted(p.name for p in results.iterdir()),\n"
            "}))\n"
            f"raise SystemExit({exit_code})\n",
            encoding="utf-8",
        )
        adapter.chmod(0o755)
        return adapter, counter

    def script_config(self, adapter, timeout=17):
        config = self.simple_config(
            {
                "type": "script",
                "os": "libernt",
                "adapter": adapter.name,
                "timeout": timeout,
                "disposable": True,
                "tools": {"sqlite": {"version": "script-sqlite"}},
            }
        )
        return config

    def test_status_and_collect_do_not_launch_work(self):
        adapter, counter = self.make_counting_adapter()
        lab = self.write_lab(self.script_config(adapter))
        args = ("run", "--lab", lab, "--tool", "sqlite", "--profile", "wal", "--target", "libernt", "--run-id", "inspect")
        self.cli(*args)
        self.assertEqual("1", counter.read_text())
        record = json.loads((self.root / "results" / "inspect" / "sqlite-wal" / "result.json").read_text())
        self.assertEqual("passed", record["outcome"])
        self.assertEqual("adapter-tool-1", record["versions"]["tool"])
        self.assertTrue(record["adapter_result"]["job_exists"])
        self.assertEqual([], record["adapter_result"]["results_entries_at_start"])
        self.assertEqual(17, record["adapter_result"]["timeout_seen"])
        status = self.cli("status", "--lab", lab, "--run-id", "inspect")
        self.assertIn("sqlite/wal: passed", status)
        collected = self.cli("collect", "--lab", lab, "--run-id", "inspect")
        report = json.loads(collected)
        self.assertEqual("passed", report["outcome"])
        self.assertEqual("1", counter.read_text())
        self.cli(*args)
        self.assertEqual("1", counter.read_text())
        record = json.loads((self.root / "results" / "inspect" / "sqlite-wal" / "result.json").read_text())
        self.assertTrue(record["phases"][0].get("reused"))
        self.assertTrue(record["phases"][0]["adapter_result"]["job_exists"])

    def test_collect_reclassifies_retained_sqlite_log_evidence(self):
        adapter, counter = self.make_counting_adapter(outcome="review")
        lab = self.write_lab(self.script_config(adapter))
        self.cli(
            "run", "--lab", lab, "--tool", "sqlite", "--profile", "wal", "--target", "libernt", "--run-id", "reclass", code=1
        )
        profile = self.root / "results" / "reclass" / "sqlite-wal"
        log = profile / "adapter" / "harvested" / "run-reclass-sqlite-wal" / "WAL.LOG"
        log.parent.mkdir(parents=True, exist_ok=True)
        status = log.with_name("WAL.STATUS")
        log.write_text("worker output\nSummary: 0 errors out of 5 tests\n", encoding="utf-8")
        status.write_text("EXIT_ZERO", encoding="utf-8")
        (profile / "launcher.log").write_text("adapter noise without a verdict\n", encoding="utf-8")
        collected = self.cli("collect", "--lab", lab, "--run-id", "reclass")
        report = json.loads(collected)
        self.assertEqual("passed", report["outcome"])
        self.assertEqual("passed", report["profiles"][0]["outcome"])
        log.write_text("worker output\nSummary: 1 errors out of 5 tests\n", encoding="utf-8")
        status.write_text("FAILED", encoding="utf-8")
        collected = self.cli("collect", "--lab", lab, "--run-id", "reclass", code=1)
        report = json.loads(collected)
        self.assertEqual("failed", report["profiles"][0]["outcome"])
        self.assertEqual("1", counter.read_text())

    def test_collect_does_not_override_adapter_pass_with_review_only_log(self):
        adapter, _counter = self.make_counting_adapter()
        config = self.script_config(adapter)
        config["tools"] = {"traffic": {"target": "libernt", "profiles": {"listen": {}}}}
        lab = self.write_lab(config)
        self.cli(
            "run", "--lab", lab, "--tool", "traffic", "--profile", "listen", "--target", "libernt", "--run-id", "oracle"
        )
        profile = self.root / "results" / "oracle" / "traffic-listen"
        (profile / "listen.log").write_text("tool output without a parsed oracle\n", encoding="utf-8")
        (profile / "listen.status").write_text("EXIT_ZERO", encoding="utf-8")
        collected = self.cli("collect", "--lab", lab, "--run-id", "oracle")
        report = json.loads(collected)
        self.assertEqual("passed", report["outcome"])
        self.assertEqual("passed", report["profiles"][0]["outcome"])

    def test_missing_adapter_result_is_retried_under_same_run_id(self):
        counter = self.root / "missing-result-count"
        adapter = self.root / "missing_result_adapter.py"
        adapter.write_text(
            "#!/usr/bin/env python3\n"
            "import argparse, json\n"
            "from pathlib import Path\n"
            "ap = argparse.ArgumentParser()\n"
            "for name in ('job', 'kit', 'results'):\n"
            "    ap.add_argument('--' + name)\n"
            "ap.add_argument('--timeout', type=int)\n"
            "args = ap.parse_args()\n"
            f"counter = Path({str(counter)!r})\n"
            "count = int(counter.read_text()) if counter.exists() else 0\n"
            "count += 1\n"
            "counter.write_text(str(count))\n"
            "if count > 1:\n"
            "    results = Path(args.results)\n"
            "    results.mkdir(parents=True, exist_ok=True)\n"
            "    (results / 'result.json').write_text(json.dumps({'outcome': 'passed', 'reason': 'adapter repaired'}))\n"
            "raise SystemExit(0)\n",
            encoding="utf-8",
        )
        adapter.chmod(0o755)
        lab = self.write_lab(self.script_config(adapter))
        args = ("run", "--lab", lab, "--tool", "sqlite", "--profile", "wal", "--target", "libernt", "--run-id", "missing-result")
        self.cli(*args, code=1)
        self.assertEqual("1", counter.read_text())
        self.cli(*args)
        self.assertEqual("2", counter.read_text())
        record = json.loads((self.root / "results" / "missing-result" / "sqlite-wal" / "result.json").read_text())
        self.assertEqual("passed", record["outcome"])
        self.assertEqual("adapter repaired", record["phases"][0]["reason"])

    def test_script_prerequisite_exit_is_blocked_and_recorded(self):
        adapter, _counter = self.make_counting_adapter(outcome="blocked", exit_code=2)
        lab = self.write_lab(self.script_config(adapter))
        self.cli(
            "run", "--lab", lab, "--tool", "sqlite", "--profile", "wal", "--target", "libernt", "--run-id", "prereq", code=1
        )
        record = json.loads((self.root / "results" / "prereq" / "sqlite-wal" / "result.json").read_text())
        self.assertEqual("blocked", record["outcome"])
        self.assertEqual(2, record["adapter_returncode"])
        self.assertEqual("incomplete", record["execution"])
        self.assertIn("counting adapter", record["reason"])

    def test_script_timeout_is_enforced_by_runner(self):
        adapter, _counter = self.make_counting_adapter(sleep=8)
        lab = self.write_lab(self.script_config(adapter, timeout=1))
        self.cli(
            "run", "--lab", lab, "--tool", "sqlite", "--profile", "wal", "--target", "libernt", "--run-id", "timeout", code=1
        )
        record = json.loads((self.root / "results" / "timeout" / "sqlite-wal" / "result.json").read_text())
        self.assertEqual("timeout", record["outcome"])
        self.assertLess(record["duration_seconds"], 6)
        self.assertTrue((self.root / "results" / "timeout" / "sqlite-wal" / "adapter.stdout").is_file())

    @unittest.skipUnless(os.name == "posix", "POSIX process-group interruption test")
    def test_interrupt_marks_phase_incomplete_and_kills_adapter(self):
        pid_path = self.root / "adapter.pid"
        adapter = self.root / "sleeping_adapter.py"
        adapter.write_text(
            "#!/usr/bin/env python3\n"
            "import os, time\n"
            "from pathlib import Path\n"
            f"Path({str(pid_path)!r}).write_text(str(os.getpid()))\n"
            "time.sleep(30)\n",
            encoding="utf-8",
        )
        adapter.chmod(0o755)
        config = self.script_config(adapter, timeout=20)
        lab = self.write_lab(config)
        process = subprocess.Popen(
            [
                sys.executable,
                str(HERE / "lab.py"),
                "run",
                "--lab",
                str(lab),
                "--tool",
                "sqlite",
                "--profile",
                "wal",
                "--target",
                "libernt",
                "--run-id",
                "interrupt",
            ],
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            start_new_session=True,
        )
        deadline = time.monotonic() + 5
        while not pid_path.exists() and time.monotonic() < deadline:
            time.sleep(0.05)
        self.assertTrue(pid_path.is_file())
        process.send_signal(signal.SIGINT)
        _stdout, stderr = process.communicate(timeout=5)
        self.assertEqual(130, process.returncode)
        self.assertIn("interrupted", stderr.decode("utf-8", errors="replace"))
        adapter_pid = int(pid_path.read_text())
        alive = True
        deadline = time.monotonic() + 2
        while time.monotonic() < deadline:
            try:
                os.kill(adapter_pid, 0)
            except ProcessLookupError:
                alive = False
                break
            time.sleep(0.05)
        self.assertFalse(alive)
        state = json.loads((self.root / "results" / "interrupt" / "sqlite-wal" / "state.json").read_text())
        self.assertEqual("incomplete", state["phases"]["wal"]["state"])
        self.assertEqual("incomplete", state["phases"]["wal"]["outcome"])
        status = self.cli("status", "--lab", lab, "--run-id", "interrupt")
        self.assertIn("sqlite/wal: incomplete", status)

    def test_disabled_machine_and_exec_machine_are_clean_resolution_states(self):
        disabled = self.simple_config({"type": "null", "os": "libernt", "enabled": False})
        lab = self.write_lab(disabled)
        self.cli(
            "run", "--lab", lab, "--tool", "sqlite", "--profile", "wal", "--target", "libernt", "--run-id", "disabled", code=1
        )
        record = json.loads((self.root / "results" / "disabled" / "sqlite-wal" / "result.json").read_text())
        self.assertEqual("skipped", record["outcome"])
        self.assertIn("disabled", record["reason"])

        exec_config = self.simple_config({"type": "exec", "os": "libernt"})
        lab = self.write_lab(exec_config)
        output = self.cli(
            "run", "--lab", lab, "--tool", "sqlite", "--profile", "wal", "--target", "libernt", "--run-id", "execplan", "--plan-only"
        )
        if os.name == "nt":
            self.assertIn("sqlite/wal: ready", output)
        else:
            self.assertIn("sqlite/wal: unsupported", output)
            self.assertIn("exec machines require a Windows host", output)


    def make_vmstyle_adapter(self, job_rc, statuses):
        adapter = self.root / "vm-adapter.py"
        adapter.write_text(
            "#!/usr/bin/env python3\n"
            "import argparse, json\n"
            "from pathlib import Path\n"
            "ap = argparse.ArgumentParser()\n"
            "for name in ('job', 'kit', 'results'):\n"
            "    ap.add_argument('--' + name)\n"
            "ap.add_argument('--timeout', type=int)\n"
            "args = ap.parse_args()\n"
            "results = Path(args.results)\n"
            "results.mkdir(parents=True, exist_ok=True)\n"
            "(results / 'result.json').write_text(json.dumps({\n"
            "    'status': 'completed',\n"
            "    'exit_code': 0,\n"
            f"    'job_exit_code': {job_rc},\n"
            f"    'job_status_files': {statuses},\n"
            "}))\n"
            "raise SystemExit(0)\n",
            encoding="utf-8",
        )
        adapter.chmod(0o755)
        return adapter

    def test_vm_adapter_kit_oracle_maps_negative_verdicts(self):
        # Adapters that only harvest the guest job's own artifacts supply no
        # outcome of their own; the kit-level exit codes are definitive evidence.
        adapter = self.make_vmstyle_adapter(2, {"RESULTS/job.status": "FAILED"})
        lab = self.write_lab(self.script_config(adapter))
        self.cli(
            "run", "--lab", lab, "--tool", "sqlite", "--profile", "wal", "--target", "libernt", "--run-id", "kitoracle", code=1
        )
        record = json.loads((self.root / "results" / "kitoracle" / "sqlite-wal" / "result.json").read_text())
        self.assertEqual("blocked", record["outcome"])
        self.assertIn("missing prerequisite", record["reason"])

        adapter = self.make_vmstyle_adapter(1, {"RESULTS/job.status": "FAILED"})
        lab = self.write_lab(self.script_config(adapter))
        self.cli(
            "run", "--lab", lab, "--tool", "sqlite", "--profile", "wal", "--target", "libernt", "--run-id", "kitfail", code=1
        )
        record = json.loads((self.root / "results" / "kitfail" / "sqlite-wal" / "result.json").read_text())
        self.assertEqual("failed", record["outcome"])

        # A bare EXIT_ZERO without a log oracle is not a pass: it stays review.
        adapter = self.make_vmstyle_adapter(0, {"RESULTS/job.status": "EXIT_ZERO"})
        lab = self.write_lab(self.script_config(adapter))
        self.cli(
            "run", "--lab", lab, "--tool", "sqlite", "--profile", "wal", "--target", "libernt", "--run-id", "kitreview", code=1
        )
        record = json.loads((self.root / "results" / "kitreview" / "sqlite-wal" / "result.json").read_text())
        self.assertEqual("review", record["outcome"])

    def test_sample_blkdebug_profiles_use_a_disposable_guest(self):
        output = self.cli("query", "--lab", str(HERE / "lab.sample.json"), "--tool", "blkdebug")
        rows = json.loads(output)["resolutions"]
        self.assertCountEqual(["read", "write", "flush", "sector", "second"], [r["profile"] for r in rows])
        for row in rows:
            with self.subTest(profile=row["profile"]):
                self.assertEqual("ready", row["state"], row["reason"])
                self.assertEqual("libernt", row["os"])
                self.assertTrue(row["disposable"])
                self.assertEqual("null", row["machine_type"])

    def test_sample_config_and_targeted_query(self):
        output = self.cli(
            "query", "--lab", str(HERE / "lab.sample.json"), "--tool", "hlk", "--target", "usb-controller"
        )
        data = json.loads(output)
        self.assertEqual("hlk", data["tool"])
        self.assertEqual("usb-controller", data["target"])
        self.assertEqual("unsupported", data["resolutions"][0]["state"])
        self.assertEqual("usb-controller", data["resolutions"][0]["target"])


class ProvisionTests(unittest.TestCase):
    def test_inventory_reports_missing(self):
        with tempfile.TemporaryDirectory() as tmp:
            rows = provision.inventory(Path(tmp))
            by_tool = {r["tool"]: r for r in rows}
            self.assertEqual(by_tool["fio"]["status"], "missing")
            self.assertEqual(by_tool["sqlite"]["status"], "missing")
            self.assertEqual(by_tool["driver"]["status"], "external")
            self.assertIn("System32", by_tool["driver"]["guidance"])

    def test_inventory_detects_present_binary(self):
        with tempfile.TemporaryDirectory() as tmp:
            kit = Path(tmp)
            (kit / "fio.exe").write_bytes(b"MZ" + bytes(100))
            rows = provision.inventory(kit)
            fio = [r for r in rows if r["tool"] == "fio"][0]
            self.assertEqual(fio["status"], "present")
            self.assertEqual(fio["sha256"], provision.sha256(kit / "fio.exe"))

    def test_inventory_detects_staged_source(self):
        with tempfile.TemporaryDirectory() as tmp:
            kit = Path(tmp)
            (kit / "stage-fs").mkdir()
            rows = provision.inventory(kit)
            fs = [r for r in rows if r["tool"] == "fs"][0]
            self.assertEqual(fs["status"], "staged-needs-build")

    def test_pinned_artifacts_have_required_fields(self):
        for name, spec in provision.ARTIFACTS.items():
            self.assertTrue(spec["url"].startswith("https://"), name)
            self.assertIn("sha256", spec, name)
            self.assertIn("license", spec, name)
        self.assertEqual(
            provision.ARTIFACTS["zig"]["sha256"],
            "d45312e61ebcc48032b77bc4cf7fd6915c11fa16e4aad116b66c9468211230ea",
        )

    def test_sha256_mismatch_detected(self):
        with tempfile.TemporaryDirectory() as tmp:
            blob = Path(tmp) / "x"
            blob.write_bytes(b"tampered")
            self.assertNotEqual(provision.sha256(blob), "0" * 64)


class SqliteOracleTests(unittest.TestCase):
    def test_pass_upgrade(self):
        with tempfile.TemporaryDirectory() as tmp:
            harvested = Path(tmp) / "harvested" / "run-x"
            harvested.mkdir(parents=True)
            (harvested / "WAL.LOG").write_text("noise\nSummary: 0 errors out of 81 tests\n")
            (harvested / "wal.status").write_text("EXIT_ZERO")
            verdict = lab._sqlite_log_oracle(Path(tmp), "wal")
            self.assertIsNotNone(verdict)
            self.assertEqual("passed", verdict[0])

    def test_errors_fail(self):
        with tempfile.TemporaryDirectory() as tmp:
            harvested = Path(tmp) / "harvested" / "run-x"
            harvested.mkdir(parents=True)
            (harvested / "CRASH.LOG").write_text("Summary: 3 errors out of 94 tests\n")
            (harvested / "crash.status").write_text("EXIT_ZERO")
            verdict = lab._sqlite_log_oracle(Path(tmp), "crash")
            self.assertEqual("failed", verdict[0])

    def test_missing_summary_not_a_pass(self):
        with tempfile.TemporaryDirectory() as tmp:
            harvested = Path(tmp) / "harvested" / "run-x"
            harvested.mkdir(parents=True)
            (harvested / "WAL.LOG").write_text("clients started, no summary\n")
            (harvested / "wal.status").write_text("EXIT_ZERO")
            verdict = lab._sqlite_log_oracle(Path(tmp), "wal")
            self.assertNotEqual(("passed", ""), verdict)
            self.assertEqual("incomplete", verdict[0])

    def test_failed_marker_not_a_pass(self):
        with tempfile.TemporaryDirectory() as tmp:
            harvested = Path(tmp) / "harvested" / "run-x"
            harvested.mkdir(parents=True)
            (harvested / "WAL.LOG").write_text("Summary: 0 errors out of 81 tests\n")
            (harvested / "wal.status").write_text("FAILED")
            verdict = lab._sqlite_log_oracle(Path(tmp), "wal")
            self.assertNotEqual("passed", verdict[0] if verdict else "none")

    def test_no_harvest_returns_none(self):
        with tempfile.TemporaryDirectory() as tmp:
            self.assertIsNone(lab._sqlite_log_oracle(Path(tmp), "wal"))




class FsOracleTest(unittest.TestCase):
    def test_parse_cases(self):
        text = "(Case 00001) OK [x]\n(Case 00309) KO [y]\nnoise\n"
        cases = lab.parse_fs_cases(text)
        self.assertEqual(cases, {"00001": "OK", "00309": "KO"})

    def _stage(self, root, cases_text, marker=b"EXIT_ZERO", blkdebug=False):
        run = root / "adapter" / "harvested" / "run-t-fs-quiet"
        run.mkdir(parents=True)
        (run / "cases.txt").write_bytes(cases_text.encode())
        (run / "quiet.status").write_bytes(marker)
        return root / "adapter"

    def test_review_without_baseline(self):
        import tempfile
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            adapter = self._stage(root, "(Case 00001) OK [x]\n")
            verdict = lab._fs_log_oracle(adapter, "quiet", root / "nokit")
            self.assertEqual(verdict[0], "review")
            self.assertIn("no Windows baseline", verdict[1])

    def _stage_multifs(self, root, letters, volumes_text, marker=b"EXIT_ZERO"):
        run = root / "adapter" / "harvested" / "run-t-fs-quiet"
        run.mkdir(parents=True)
        for letter, cases_text in letters.items():
            (run / f"cases-{letter}.txt").write_bytes(cases_text.encode())
        (run / "volumes.txt").write_bytes(volumes_text.encode())
        (run / "quiet.status").write_bytes(marker)
        return root / "adapter"

    def test_multifs_rejects_unparseable_baseline(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "fs-baseline-cases-ntfs.txt").write_text("no cases")
            adapter = self._stage_multifs(root, {"C": "(Case 00001) OK [x]\n"}, "C fs=NTFS\n")
            self.assertEqual(lab._fs_log_oracle(adapter, "quiet", root)[0], "incomplete")

    def test_multifs_requires_all_reported_volumes(self):
        import tempfile
        passed = "(Case 00001) OK [x]\n"
        for label, additional, expected in (
            ("missing", {}, "incomplete"),
            ("empty", {"G": ""}, "incomplete"),
            ("regression", {"G": "(Case 00001) KO [x]\n"}, "failed"),
            ("match", {"G": passed}, "passed"),
        ):
            with self.subTest(label=label), tempfile.TemporaryDirectory() as tmp:
                root = Path(tmp)
                adapter = self._stage_multifs(
                    root, {"C": passed, **additional}, "C fs=NTFS\nG fs=NTFS\n"
                )
                (root / "fs-baseline-cases-ntfs.txt").write_text(passed)
                verdict, reason = lab._fs_log_oracle(adapter, "quiet", root)
                self.assertEqual(verdict, expected, reason)
                self.assertIn("G", reason)

    def test_multifs_empty_unbaselined_volume_is_incomplete(self):
        import tempfile
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            passed = "(Case 00001) OK [x]\n"
            adapter = self._stage_multifs(
                root, {"C": passed, "G": "rc-1\n"}, "C fs=NTFS\nG fs=BTRFS\n"
            )
            (root / "fs-baseline-cases-ntfs.txt").write_text(passed)
            self.assertEqual(lab._fs_log_oracle(adapter, "quiet", root)[0], "incomplete")

    def test_multifs_per_fs_verdicts(self):
        import tempfile
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            adapter = self._stage_multifs(
                root,
                {"C": "(Case 00001) OK [x]\n", "G": "(Case 00001) OK [x]\n"},
                "C fs=NTFS label=System serial=1\nG fs=BTRFS label=LNTBTRFS serial=2\n",
            )
            kit = root / "kit"
            kit.mkdir()
            (kit / "fs-baseline-cases-ntfs.txt").write_text("(Case 00001) OK [x]\n")
            verdict = lab._fs_log_oracle(adapter, "quiet", kit)
            self.assertEqual(verdict[0], "passed")
            self.assertIn("BTRFS", verdict[1])

    def test_multifs_regression_in_one_fs_fails(self):
        import tempfile
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            adapter = self._stage_multifs(
                root,
                {"C": "(Case 00001) KO [x]\n", "E": "(Case 00001) OK [x]\n"},
                "C fs=NTFS label=System serial=1\nE fs=FAT32 label=LNTKIT serial=2\n",
            )
            kit = root / "kit"
            kit.mkdir()
            (kit / "fs-baseline-cases-ntfs.txt").write_text("(Case 00001) OK [x]\n")
            verdict = lab._fs_log_oracle(adapter, "quiet", kit)
            self.assertEqual(verdict[0], "failed")
            self.assertIn("NTFS", verdict[1])

    def test_multifs_no_reference_is_review_not_fail(self):
        import tempfile
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            adapter = self._stage_multifs(
                root,
                {"G": "(Case 00001) KO [x]\n"},
                "G fs=EXT4 label=LNTEXT4 serial=1\n",
            )
            verdict = lab._fs_log_oracle(adapter, "quiet", root / "nokit")
            self.assertEqual(verdict[0], "review")
            self.assertIn("no Windows reference", verdict[1])

    def test_parse_volumes(self):
        volumes = lab.parse_fs_volumes("E fs=FAT32 label=LNTKIT serial=6401121a\nG fs=Btrfs label=X serial=2\nnoise\n")
        self.assertEqual(volumes, {"E": "FAT32", "G": "BTRFS"})

    def test_regression_detected(self):
        import tempfile
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            adapter = self._stage(root, "(Case 00001) KO [x]\n(Case 00002) OK [y]\n")
            kit = root / "kit"
            kit.mkdir()
            (kit / "fs-baseline-cases.txt").write_text("(Case 00001) OK [x]\n(Case 00002) OK [y]\n")
            verdict = lab._fs_log_oracle(adapter, "quiet", kit)
            self.assertEqual(verdict[0], "failed")
            self.assertIn("Case 00001", verdict[1])

    def test_parity_passes(self):
        import tempfile
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            adapter = self._stage(root, "(Case 00001) OK [x]\n(Case 00002) KO [y]\n")
            kit = root / "kit"
            kit.mkdir()
            (kit / "fs-baseline-cases.txt").write_text("(Case 00001) OK [x]\n(Case 00002) KO [y]\n")
            verdict = lab._fs_log_oracle(adapter, "quiet", kit)
            self.assertEqual(verdict[0], "passed")

    def test_failed_marker_overrides(self):
        import tempfile
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            adapter = self._stage(root, "(Case 00001) OK [x]\n", marker=b"FAILED")
            verdict = lab._fs_log_oracle(adapter, "quiet", root / "nokit")
            self.assertEqual(verdict[0], "failed")


class BlkdebugOracleTest(unittest.TestCase):
    def _stage(self, root, log_text, marker=b"EXIT_ZERO", with_blkdebug=True):
        adapter = root / "adapter"
        run = adapter / "harvested" / "run-t-blkdebug-write"
        run.mkdir(parents=True)
        (run / "write.log").write_bytes(log_text.encode())
        (run / "write.status").write_bytes(marker)
        result = {"blkdebug": {"rules": "x"}} if with_blkdebug else {}
        (adapter / "result.json").write_text(json.dumps(result))
        return adapter

    def test_incomplete_without_injection(self):
        import tempfile
        with tempfile.TemporaryDirectory() as tmp:
            adapter = self._stage(Path(tmp), "scratch-found-E:\n", with_blkdebug=False)
            verdict = lab._blkdebug_log_oracle(adapter, "write")
            self.assertEqual(verdict[0], "incomplete")
            self.assertIn("never applied", verdict[1])

    def test_passed_survival(self):
        import tempfile
        log = ("scratch-found-E:\nseed1-write-ok\nbig-write-error\ncopy-ok\n"
               "big-copy-verify-ok\nafter-write-ok\nseed-payload-line\nseed1-read-done\n")
        with tempfile.TemporaryDirectory() as tmp:
            adapter = self._stage(Path(tmp), log)
            verdict = lab._blkdebug_log_oracle(adapter, "write")
            self.assertEqual(verdict[0], "passed")
            self.assertIn("1 writes surfaced clean errors", verdict[1])

    def test_failed_when_matrix_incomplete(self):
        import tempfile
        with tempfile.TemporaryDirectory() as tmp:
            adapter = self._stage(Path(tmp), "scratch-found-E:\n", marker=b"")
            verdict = lab._blkdebug_log_oracle(Path(tmp) / "adapter", "write")
            self.assertEqual(verdict[0], "failed")

    def test_failed_when_seed_corrupt(self):
        import tempfile
        log = "scratch-found-E:\nseed1-write-ok\nafter-write-ok\nseed1-read-[garbage]\n"
        with tempfile.TemporaryDirectory() as tmp:
            adapter = self._stage(Path(tmp), log)
            verdict = lab._blkdebug_log_oracle(adapter, "write")
            self.assertEqual(verdict[0], "failed")
            self.assertIn("seed", verdict[1])



class TrafficOracleTest(unittest.TestCase):
    """The samples mirror the real Windows 11 capture format byte for byte."""

    REAL_FAILURE = """[2.050] ConnectEx failed (10061) connection refused
  Configured Settings
-----------------------
\tProtocol: TCP
[2.050] TCP connection failed with the error 10061: refused : [ - ] [] : SendBytes[0]  RecvBytes[0]

  Historic Connection Statistics (all connections over the complete lifetime)
-------------------------------------------------------------------------------
  SuccessfulConnections [0]   NetworkErrors [2]   ProtocolErrors [0]

  Total Bytes Recv : 0
  Total Bytes Sent : 0
  Total Time : 2064 ms.
"""

    REAL_SUCCESS = """  Configured Settings
-----------------------
\tProtocol: TCP

  Historic Connection Statistics (all connections over the complete lifetime)
-------------------------------------------------------------------------------
  SuccessfulConnections [2]   NetworkErrors [0]   ProtocolErrors [0]

  Total Bytes Recv : 2097152
  Total Bytes Sent : 2097152
  Total Time : 4501 ms.
"""

    def _stage(self, root, client_text, server_text="server-listening", marker=b"EXIT_ZERO"):
        adapter = root / "adapter"
        run = adapter / "harvested" / "run-t-traffic-loopback"
        run.mkdir(parents=True)
        if client_text is not None:
            (run / "client.txt").write_bytes(client_text.encode())
        if server_text is not None:
            (run / "server.txt").write_bytes(server_text.encode())
        (run / "loopback.status").write_bytes(marker)
        return adapter

    def test_failed_on_real_connection_refused_capture(self):
        import tempfile
        with tempfile.TemporaryDirectory() as tmp:
            adapter = self._stage(Path(tmp), self.REAL_FAILURE, marker=b"FAILED")
            verdict = lab._traffic_log_oracle(adapter, "loopback")
            self.assertEqual(verdict[0], "failed")

    def test_failed_counters_when_zero_connections_despite_zero_exit(self):
        import tempfile
        with tempfile.TemporaryDirectory() as tmp:
            adapter = self._stage(Path(tmp), self.REAL_FAILURE)
            verdict = lab._traffic_log_oracle(adapter, "loopback")
            self.assertEqual(verdict[0], "failed")
            self.assertIn("zero successful connections", verdict[1])

    def test_passed_on_verified_exchange(self):
        import tempfile
        with tempfile.TemporaryDirectory() as tmp:
            adapter = self._stage(Path(tmp), self.REAL_SUCCESS)
            verdict = lab._traffic_log_oracle(adapter, "loopback")
            self.assertEqual(verdict[0], "passed")
            self.assertIn("2 successful connections", verdict[1])

    def test_incomplete_without_client_evidence(self):
        import tempfile
        with tempfile.TemporaryDirectory() as tmp:
            adapter = self._stage(Path(tmp), None)
            verdict = lab._traffic_log_oracle(adapter, "loopback")
            self.assertEqual(verdict[0], "incomplete")

    def test_failed_fastfail_serial_evidence(self):
        import tempfile
        serial_line = "(ntos\\ke\\excdispatch.c:272) Kill ctsTraffic.exe, ExceptionCode: c0000409, ExceptionAddress: 00007FF8BA780DD8\n"
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            adapter = self._stage(root, "", server_text="")
            (adapter / "serial.log").write_text(serial_line)
            verdict = lab._traffic_log_oracle(adapter, "loopback")
            self.assertEqual(verdict[0], "failed")
            self.assertIn("winsock extension", verdict[1])

    def test_fastfail_names_missing_extension_from_kernel_log(self):
        import tempfile
        serial = (
            "err:(dll\\win32\\msafd\\misc\\dllmain.c:3317) Querying unknown extension function: d9689da0\n"
            "(ntos\\ke\\excdispatch.c:272) Kill ctsTraffic.exe, ExceptionCode: c0000409, ExceptionAddress: 00007FF8BA780DD8\n"
        )
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            adapter = self._stage(root, "", server_text="")
            (adapter / "serial.log").write_text(serial)
            verdict = lab._traffic_log_oracle(adapter, "loopback")
            self.assertEqual(verdict[0], "failed")
            self.assertIn("TransmitPackets", verdict[1])

    def test_failed_on_client_crash(self):
        import tempfile
        with tempfile.TemporaryDirectory() as tmp:
            adapter = self._stage(Path(tmp), "unhandled exception c0000005\n" + self.REAL_SUCCESS)
            verdict = lab._traffic_log_oracle(adapter, "loopback")
            self.assertEqual(verdict[0], "failed")


class ControlInit(unittest.TestCase):
    class Transcript:
        def __init__(self):
            self.events = []
            self.commands = []

        def event(self, message):
            self.events.append(message)

        def command(self, *args):
            self.commands.append(args)

    class SuccessfulXshell:
        def __init__(self):
            self.calls = 0
            self.reconnects = 0
            self.conn = object()

        def ps64(self, _script, _timeout):
            self.calls += 1
            return "CONTROL-INIT-OK\r\n"

        def reconnect(self, _deadline):
            self.reconnects += 1

    class TimeoutOnceXshell(SuccessfulXshell):
        def ps64(self, _script, _timeout):
            from machines import xshell as control_xshell

            self.calls += 1
            if self.calls == 1:
                self.conn = None
                raise control_xshell.XshellTimeout("first response timed out")
            return "CONTROL-INIT-OK\r\n"

        def reconnect(self, _deadline):
            self.reconnects += 1
            self.conn = object()

    def test_slow_guest_launch_still_obeys_job_deadline(self):
        from machines import xshell
        from unittest.mock import Mock

        channel = Mock()
        channel.ps64.return_value = "JOB-STARTED"
        for budget in (45, 180):
            xshell.start_guest_job(channel, time.monotonic() + budget, self.Transcript())
            timeout = channel.ps64.call_args.args[1]
            self.assertGreater(timeout, 20)
            self.assertLessEqual(timeout, min(90, budget))

    def test_control_init_success_does_not_reconnect(self):
        xs = self.SuccessfulXshell()
        transcript = self.Transcript()
        from machines import xshell

        xshell.initialize_control(xs, time.monotonic() + 1000, transcript)
        self.assertEqual(xs.calls, 1)
        self.assertEqual(xs.reconnects, 0)

    def test_control_init_timeout_reconnects_and_retries(self):
        xs = self.TimeoutOnceXshell()
        transcript = self.Transcript()
        from machines import xshell

        xshell.initialize_control(xs, time.monotonic() + 1000, transcript)
        self.assertEqual(xs.calls, 2)
        self.assertEqual(xs.reconnects, 1)
        self.assertEqual(transcript.commands[0][2], "(timeout)")


class UploadProtocolTest(unittest.TestCase):
    def test_exact_chunk_overwrite(self):
        from machines import xshell

        script = xshell.upload_chunk_script("Q+/=", 7)
        self.assertIn("chunk-0007.b64", script)
        self.assertIn("WriteAllText($file, 'Q+/=', [Text.Encoding]::ASCII)", script)
        self.assertIn(".Length -eq 4", script)

    def test_extract_concatenates_sequence_sorted_chunks(self):
        from machines import xshell

        script = xshell.extract_payload_script("ab" * 32, 2)
        self.assertIn("Get-ChildItem -LiteralPath $ctrl -Filter 'chunk-*.b64' | Sort-Object Name", script)
        self.assertIn("no upload chunk files present", script)
        self.assertNotIn("payload.b64", script)

    def test_lost_chunk_reply_rewrites_identical_bytes(self):
        from machines import xshell
        from unittest.mock import Mock

        with tempfile.TemporaryDirectory() as tmp:
            payload = Path(tmp) / "test.gz"
            payload.write_bytes(b"test")
            channel = Mock()
            channel.ps64.side_effect = ["CONTROL-INIT-OK", xshell.XshellTimeout("lost"),
                                        "XSHELL_CHUNK_OK\r\n", "UPLOAD-EXTRACT-OK"]
            archive = dict(gzip_path=payload, gzip_size=4, zip_sha256="ab" * 32)
            self.assertEqual(1, xshell.upload_payload_archive(
                channel, archive, 1, time.monotonic() + 90, Mock()))
            calls = channel.ps64.call_args_list
            self.assertEqual(calls[1].args[0], calls[2].args[0])


class AppJobGenerationTest(unittest.TestCase):
    def _generate(self, arguments=None):
        class A:
            pass

        a = A()
        a.tool = "app"
        a.mode = "basics"
        a.os = "win11"
        a.run_id = "apptest"
        a.target = "probe.exe"
        a.disposable = True
        a.arguments = arguments or {}
        return lab.generate(a)

    def test_nine_individual_layer_names(self):
        text = "\n".join(self._generate())
        self.assertIn(
            "-enable Exceptions Handles Heaps Leak Locks Memory SRWLock Threadpool TLS -for probe.exe",
            text,
        )

    def test_invocation_args_embedded(self):
        lines = self._generate({"args": "/c workload.cmd"})
        exec_lines = [l for l in lines if l.startswith('"%KIT%probe.exe"')]
        self.assertEqual(exec_lines, ['"%KIT%probe.exe" /c workload.cmd >>"%LOG%" 2>&1'])

    def test_no_args_means_bare_invocation(self):
        lines = self._generate()
        exec_lines = [l for l in lines if l.startswith('"%KIT%probe.exe"')]
        self.assertEqual(exec_lines, ['"%KIT%probe.exe" >>"%LOG%" 2>&1'])

    def test_gui_harness_launches_detached_then_kills(self):
        lines = self._generate({"gui": "1", "path": r"C:\lnt\probe.exe", "treecopy": "1"})
        text = "\n".join(lines)
        self.assertIn(r'start "" "C:\lnt\probe.exe"', text)
        self.assertIn("timeout /t 15 /nobreak", text)
        self.assertIn("taskkill /im probe.exe /f", text)
        self.assertIn("LNTTREE.MRK", text)

    def test_treecopy_prelude_probes_payload_drive(self):
        lines = self._generate({"treecopy": "1"})
        text = "\n".join(lines)
        self.assertIn(r"for %%d in (d e f g h) do if exist %%d:\LNTTREE.MRK", text)
        self.assertIn(r'xcopy "%TREE%\sys32" C:\lnt\ /s /e /q /y', text)

    def test_rc_capture_not_aborting(self):
        text = "\n".join(self._generate())
        self.assertIn('>"query-rc.txt" echo %ERRORLEVEL%', text)
        self.assertIn('>"export-rc.txt" echo %ERRORLEVEL%', text)
        self.assertIn('>"disable-rc.txt" echo %ERRORLEVEL%', text)

    def test_harness_lifecycle_noise_never_aborts(self):
        # measured on the lane: a target that exits on its own before the
        # timeout makes taskkill fail, and the positional gate chain then
        # aborted the job before the export — losing the verifier log, the
        # only evidence that matters. start/timeout/taskkill must carry no
        # errorlevel gate at all.
        lines = self._generate({"gui": "1", "path": "C:\\lnt\\probe.exe", "treecopy": "1"})
        for i, line in enumerate(lines):
            if line.startswith(("start ", "timeout ", "taskkill ")):
                follow = lines[i + 1] if i + 1 < len(lines) else ""
                self.assertNotIn("goto failed", follow, f"harness line gated: {line}")

    def test_gui_mode_has_no_process_rc_gate(self):
        # under the detached harness the captured rc is taskkill's, which is
        # lifecycle noise — the final APP_RC gate must only exist for direct
        # invocations
        gui_text = "\n".join(self._generate({"gui": "1", "path": "C:\\lnt\\probe.exe"}))
        self.assertNotIn('if not "%APP_RC%"=="0" goto failed', gui_text)
        direct_text = "\n".join(self._generate())
        self.assertIn('if not "%APP_RC%"=="0" goto failed', direct_text)
        self.assertIn('>"app-rc.txt" echo %APP_RC%', direct_text)


class DriverRebootJobTest(unittest.TestCase):
    def _generate(self, mode="standard"):
        class A:
            pass

        a = A()
        a.tool = "driver"
        a.mode = mode
        a.os = "win11"
        a.run_id = "drvtest"
        a.target = "null.sys"
        a.disposable = True
        return lab.generate(a)

    def test_two_phase_job_structure(self):
        lines = self._generate()
        text = "\n".join(lines)
        self.assertIn("/standard /driver null.sys", text)
        self.assertIn("certutil -decode cont.b64 cont.cmd", text)
        self.assertIn("shutdown /r /t 5 /f", text)
        self.assertIn("lntcont", text)

    def test_continuation_blob_carries_completion_contract(self):
        import base64

        lines = self._generate()
        blob_line = [l for l in lines if "cont.b64 echo " in l][0]
        blob = blob_line.split("echo ")[1].strip()
        cont = base64.b64decode(blob).decode()
        self.assertIn("verifier.exe /querysettings >armed-querysettings.txt", cont)
        self.assertIn("verifier.exe /reset >reset.txt", cont)
        self.assertIn("DONE.TXT", cont)
        self.assertIn("job.exitcode", cont)
        self.assertIn("EXIT_ZERO", cont)
        # маркеры batch должны пережить base64-транспорт нераскрытыми
        self.assertIn("%errorlevel%", cont)


class DriverRebootOracleTest(unittest.TestCase):
    ARMED = """mojibake line: 0x000001bb

    [X] 0x00000001 aaaa
    [X] 0x00000002 bbbb
    [ ] 0x00000004 cccc

    verified drivers mojibake:

    null.sys (loads: 1 / unloads: 0)
query-rc-0
"""

    ARMED += "".join(f"[X] 0x{flag:08x}\n" for flag in (8, 16, 32, 128, 256, 2048, 131072))

    def _stage(self, root, status="EXIT_ZERO", armed=ARMED, reset="reset-rc-0"):
        run = root / "harvested" / "run-drvtest"
        run.mkdir(parents=True)
        (run / "exercise-rc.txt").write_text("0")
        (run / "standard.status").write_text(status)
        if armed is not None:
            (run / "armed-query.txt").write_text(armed)
        if reset is not None:
            (run / "reset.txt").write_text(reset)
        return root

    def test_reject_unrelated_or_incomplete_runs(self):
        with tempfile.TemporaryDirectory() as tmp:
            adapter = self._stage(Path(tmp))
            run = adapter / "harvested/run-drvtest"
            for target in ("other.sys", "ull.sys", None):
                self.assertEqual("incomplete", lab._driver_log_oracle(adapter, "standard", target=target)[0])
            (run / "systematic.status").write_text("EXIT_ZERO")
            self.assertEqual("failed", lab._driver_log_oracle(adapter, "systematic", target="null.sys")[0])
            (run / "reset.txt").unlink()
            self.assertEqual("review", lab._driver_log_oracle(adapter, "standard", target="null.sys")[0])
            (run / "exercise-rc.txt").write_text("1")
            self.assertEqual("failed", lab._driver_log_oracle(adapter, "standard", target="null.sys")[0])

    def test_passes_full_lifecycle(self):
        import tempfile

        with tempfile.TemporaryDirectory() as tmp:
            adapter = self._stage(Path(tmp))
            verdict = lab._driver_log_oracle(adapter, "standard", target="null.sys")
            self.assertEqual("passed", verdict[0])
            self.assertIn("null.sys", verdict[1])

    def test_fails_when_no_flags_enabled(self):
        import tempfile

        disarmed = self.ARMED.replace("[X]", "[ ]")
        with tempfile.TemporaryDirectory() as tmp:
            adapter = self._stage(Path(tmp), armed=disarmed)
            verdict = lab._driver_log_oracle(adapter, "standard", target="null.sys")
            self.assertEqual("failed", verdict[0])
            self.assertIn("did not survive the boot", verdict[1])

    def test_incomplete_without_status(self):
        import tempfile

        with tempfile.TemporaryDirectory() as tmp:
            adapter = self._stage(Path(tmp), status="")
            verdict = lab._driver_log_oracle(adapter, "standard", target="null.sys")
            self.assertEqual("incomplete", verdict[0])

    def test_reset_rc2_counts_as_clean_revert(self):
        import tempfile

        with tempfile.TemporaryDirectory() as tmp:
            adapter = self._stage(Path(tmp), reset="output\r\nreset-rc-2\r\n")
            verdict = lab._driver_log_oracle(adapter, "standard", target="null.sys")
            self.assertEqual("passed", verdict[0])
            self.assertIn("reverted cleanly", verdict[1])

    def test_reset_rc1_surfaces_as_review(self):
        import tempfile

        with tempfile.TemporaryDirectory() as tmp:
            adapter = self._stage(Path(tmp), reset="access denied\r\nreset-rc-1\r\n")
            verdict = lab._driver_log_oracle(adapter, "standard", target="null.sys")
            self.assertEqual("review", verdict[0])
            self.assertIn("reset exited 1", verdict[1])


    def test_ambiguous_multi_run_harvest_is_incomplete(self):
        import tempfile

        with tempfile.TemporaryDirectory() as tmp:
            adapter = self._stage(Path(tmp))
            other = Path(tmp) / "harvested" / "run-stale"
            other.mkdir(parents=True)
            (other / "standard.status").write_text("EXIT_ZERO")
            verdict = lab._driver_log_oracle(adapter, "standard", target="null.sys")
            self.assertEqual("incomplete", verdict[0])
            self.assertIn("ambiguous", verdict[1])


class AppOracleTest(unittest.TestCase):
    QUERY = "Application Verifier\ntest.exe: Basics enabled\n"
    EXPORT_CLEAN = ("<?xml version=\"1.0\"?><avrf:logfile xmlns:avrf=\"Application Verifier\">"
                    "<avrf:logSession TimeStarted=\"t\" PID=\"100\" Version=\"2\"/></avrf:logfile>")
    EXPORT_STOP = ("<?xml version=\"1.0\"?><avrf:logfile xmlns:avrf=\"Application Verifier\">"
                   "<avrf:logSession TimeStarted=\"t\" PID=\"100\" Version=\"2\"/>"
                   "<avrf:logEntry Time=\"t\" LayerName=\"Heaps\" StopCode=\"0x6\" Severity=\"Error\"/></avrf:logfile>")

    LOG_PROOF = "avcanary: verifier.dll=loaded vfbasics.dll=loaded\navcanary: clean\n"

    def _stage(self, root, status="EXIT_ZERO", query=QUERY, export=EXPORT_CLEAN, log=LOG_PROOF):
        run = root / "harvested" / "run-apptest"
        run.mkdir(parents=True)
        for step in ("query", "export", "disable"):
            (run / (step + "-rc.txt")).write_text("0")
        (run / "basics.status").write_text(status)
        if query is not None:
            (run / "query.txt").write_text(query)
        if export is not None:
            (run / "export.xml").write_text(export)
        if log is not None:
            (run / "basics.log").write_text(log)
        return root

    def test_passes_clean_verification(self):
        import tempfile

        with tempfile.TemporaryDirectory() as tmp:
            verdict = lab._app_log_oracle(self._stage(Path(tmp)), "basics")
            self.assertEqual("passed", verdict[0])

    def test_cleanup_and_process_exit_required(self):
        with tempfile.TemporaryDirectory() as tmp:
            adapter = self._stage(Path(tmp))
            run = adapter / "harvested/run-apptest"
            (run / "disable-rc.txt").write_text("1")
            self.assertEqual("incomplete", lab._app_log_oracle(adapter, "basics")[0])
            (run / "taskkill.txt").touch()
            self.assertEqual("review", lab._app_log_oracle(adapter, "basics")[0])

    def test_single_vm_job_uses_harvest_and_rejects_result_reuse(self):
        from unittest.mock import patch
        from argparse import Namespace

        with tempfile.TemporaryDirectory() as tmp:
            kit, out = Path(tmp) / "kit", Path(tmp) / "out"
            kit.mkdir()
            args = Namespace(tool="app", mode="basics", target="test.exe", vm=(kit, out),
                             timeout=90, run_id="one", disposable=True, os="win11")
            lines = lab.generate(args)
            with self.assertRaisesRegex(ValueError, "missing application"):
                lab.vm_run(args, lines)
            (kit / "test.exe").touch()

            def dispatch(adapter, job, payload, evidence, output, timeout):
                self.assertEqual(payload, kit.resolve())
                self.assertIn("test.exe", job.read_text())
                self._stage(evidence)
                return {"outcome": "review"}

            with patch.object(lab, "_dispatch_script", dispatch):
                self.assertEqual(0, lab.vm_run(args, lines))
                self.assertEqual("passed", json.loads((out / "result.json").read_text())["outcome"])
                with self.assertRaises(FileExistsError):
                    lab.vm_run(args, lines)

    def test_verifier_stop_is_failed(self):
        import tempfile

        with tempfile.TemporaryDirectory() as tmp:
            verdict = lab._app_log_oracle(self._stage(Path(tmp), export=self.EXPORT_STOP), "basics")
            self.assertEqual("failed", verdict[0])
            self.assertIn("application verifier fired", verdict[1])
            self.assertIn("0x6", verdict[1])
            self.assertIn("Heaps", verdict[1])

    def test_missing_logsession_is_incomplete(self):
        import tempfile

        with tempfile.TemporaryDirectory() as tmp:
            nosession = "<?xml version=\"1.0\"?><avrf:logfile xmlns:avrf=\"Application Verifier\"></avrf:logfile>"
            verdict = lab._app_log_oracle(self._stage(Path(tmp), export=nosession), "basics")
            self.assertEqual("incomplete", verdict[0])
            self.assertIn("logSession", verdict[1])

    def test_missing_query_is_incomplete(self):
        import tempfile

        with tempfile.TemporaryDirectory() as tmp:
            verdict = lab._app_log_oracle(self._stage(Path(tmp), query=None), "basics")
            self.assertEqual("incomplete", verdict[0])

class LiberntAppGenerationTest(unittest.TestCase):
    def _generate(self, arguments=None, mode="basics", target="cmd.exe"):
        class A:
            pass

        a = A()
        a.tool = "app"
        a.mode = mode
        a.os = "libernt"
        a.run_id = "lnttest"
        a.target = target
        a.disposable = True
        a.arguments = arguments or {}
        return lab.generate(a)

    def test_ifeo_arming_values_match_validated_lane(self):
        text = "\n".join(self._generate())
        self.assertIn("Image File Execution Options\\lockscanary.exe\" /v GlobalFlag /t REG_DWORD /d 256 /f", text)
        self.assertIn("/v VerifierDlls /t REG_SZ /d \"vrfcore.dll vfbasics.dll\" /f", text)
        # positive control armed with Locks (0x4A22F), target without (0xA22F):
        # the two bit patterns measured on the validated lane
        self.assertIn("lockscanary.exe\" /v VerifierFlags /t REG_DWORD /d 303663 /f", text)
        self.assertIn("cmd.exe\" /v VerifierFlags /t REG_DWORD /d 41519 /f", text)

    def test_positive_control_precedes_target_and_never_aborts(self):
        lines = self._generate()
        ctrl = next(i for i, l in enumerate(lines) if l.startswith('"%KIT%lockscanary.exe" static'))
        target = next(i for i, l in enumerate(lines) if l.startswith('"%TARGETEXE%"'))
        self.assertLess(ctrl, target)
        self.assertEqual('>"ctrl-rc.txt" echo %ERRORLEVEL%', lines[ctrl + 1])

    def test_provider_injection_before_arming(self):
        lines = self._generate()
        inject = next(i for i, l in enumerate(lines) if "x64-vrfcore.dll" in l and l.startswith("if exist"))
        arm = next(i for i, l in enumerate(lines) if "GlobalFlag" in l)
        self.assertLess(inject, arm)
        text = "\n".join(lines)
        for provider in ("vrfcore.dll", "vfbasics.dll", "vfcuzz.dll", "cuzzapi.dll"):
            self.assertIn(f'copy /y "%KIT%x64-{provider}" "%windir%\\System32\\{provider}"', text)

    def test_no_installer_machinery_on_libernt(self):
        text = "\n".join(self._generate())
        self.assertNotIn("msiexec", text)
        self.assertNotIn("appverif.msi", text)
        self.assertNotIn(" -enable ", text)
        self.assertNotIn("export.xml", text)

    def test_missing_prerequisites_fail_before_arming(self):
        lines = self._generate()
        text = "\n".join(lines)
        self.assertIn('if not exist "%KIT%x64-vrfcore.dll" (echo MISSING x64-vrfcore.dll & exit /b 2)', text)
        self.assertIn('if not exist "%KIT%lockscanary.exe" (echo MISSING lockscanary.exe & exit /b 2)', text)

    def test_arming_failure_aborts_but_cleanup_never_does(self):
        lines = self._generate()
        for i, line in enumerate(lines):
            follow = lines[i + 1] if i + 1 < len(lines) else ""
            if line.startswith("reg add "):
                self.assertIn("goto failed", follow, f"arming step ungated: {line}")
            if line.startswith("reg delete "):
                # cleanup must not be errorlevel-gated; the line after the
                # final cleanup may legitimately be the APP_RC process gate
                self.assertNotIn('if not "%ERRORLEVEL%"=="0" goto failed', follow, f"cleanup gated: {line}")

    def test_com_target_accepted_on_libernt_rejected_on_win11(self):
        lines = self._generate({"args": "/?"}, target="format.com")
        text = "\n".join(lines)
        self.assertIn('"%TARGETEXE%" /? >>"%LOG%" 2>&1', text)
        self.assertIn('set "TARGETEXE=%windir%\\System32\\format.com"', text)
        self.assertIn("format.com\" /v VerifierFlags", text)

        class A:
            pass

        a = A()
        a.tool = "app"
        a.mode = "basics"
        a.os = "win11"
        a.run_id = "apptest"
        a.target = "format.com"
        a.disposable = True
        a.arguments = {}
        with self.assertRaisesRegex(ValueError, "exe"):
            lab.generate(a)

    def test_target_path_probe_order_and_loud_failure(self):
        lines = self._generate(target="regedit.exe")
        text = "\n".join(lines)
        sys32 = next(i for i, l in enumerate(lines) if l == 'set "TARGETEXE=%windir%\\System32\\regedit.exe" >>"%LOG%" 2>&1')
        root = next(i for i, l in enumerate(lines) if l.startswith('if not exist "%TARGETEXE%" if exist "%windir%\\regedit.exe"'))
        missing = next(i for i, l in enumerate(lines) if l == 'if not exist "%TARGETEXE%" goto failed')
        self.assertLess(sys32, root)
        self.assertLess(root, missing)
        self.assertIn("TARGET MISSING regedit.exe", text)

    def test_unvalidated_modes_rejected(self):
        for mode in ("lowres", "cuzz"):
            with self.assertRaisesRegex(ValueError, "Basics minus Locks"):
                self._generate(mode=mode)

    def test_gui_target_uses_detached_harness(self):
        lines = self._generate({"gui": "1"}, target="notepad.exe")
        text = "\n".join(lines)
        self.assertIn('start "" "%TARGETEXE%"', text)
        self.assertIn("taskkill /im notepad.exe /f >taskkill.txt 2>&1", text)
        for i, line in enumerate(lines):
            if line.startswith(("start ", "ping ", "taskkill ")):
                follow = lines[i + 1] if i + 1 < len(lines) else ""
                self.assertNotIn("goto failed", follow, f"harness line gated: {line}")

    def test_invocation_args_embedded(self):
        lines = self._generate({"args": "/c ver"})
        exec_lines = [l for l in lines if l.startswith('"%TARGETEXE%"')]
        self.assertEqual(['"%TARGETEXE%" /c ver >>"%LOG%" 2>&1'], exec_lines)


class LiberntAppOracleTest(unittest.TestCase):
    CONTROL_STOP = """[   99.148681]
=======================================
VERIFIER STOP 0000000000000210: pid 0x5DC: Critical section not initialized.

	00007FF9E7D03020 : Critical section address. Run !cs -s <address> to get more information.


=======================================
This verifier stop is continuable.
After debugging it use `go' to continue.

=======================================

[   99.242195] (dll\\ntdll\\ldr\\ldrinit.c:974) LDR: DLL_PROCESS_ATTACH for dll "kernel32.dll" (InitRoutine: 00007FFF56767530) failed
[   99.273696] (dll\\ntdll\\ldr\\ldrinit.c:3707) LDR: Process initialization failure for D:\\lockscanary.exe; NTSTATUS = c0000142
[   99.304966] (ntos\\ke\\excdispatch.c:272) Kill lockscanary.ex, ExceptionCode: c0000142, ExceptionAddress: 00007FFB81184930, BaseAddress: 00007FFE57DE0000
"""
    TARGET_STOP = """[  120.148681]
=======================================
VERIFIER STOP 0000000000000300: pid 0x6AA: Invalid handle exception for current stack trace.

	0000000000000000 : Not used.


=======================================
This verifier stop is continuable.
After debugging it use `go' to continue.

=======================================

[  120.304966] (ntos\\ke\\excdispatch.c:272) Kill cmd.ex, ExceptionCode: c0000374, ExceptionAddress: 00007FFB81184930, BaseAddress: 00007FFE57DE0000
"""

    def _stage(self, root, status="EXIT_ZERO", ctrl_rc="-1073741502", serial=CONTROL_STOP,
               app_rc="0", taskkill=False):
        run = root / "harvested" / "run-lnttest"
        run.mkdir(parents=True)
        (run / "basics.status").write_text(status)
        (run / "basics.log").write_text("ver\napp basics\n")
        if ctrl_rc is not None:
            (run / "ctrl-rc.txt").write_text(ctrl_rc)
        if app_rc is not None:
            (run / "app-rc.txt").write_text(app_rc)
        if taskkill:
            (run / "taskkill.txt").write_text("SUCCESS")
        if serial is not None:
            (root / "serial.log").write_text(serial)
        return root

    def test_passes_with_enforcement_proof_and_quiet_target(self):
        import tempfile

        with tempfile.TemporaryDirectory() as tmp:
            verdict = lab._app_libernt_oracle(self._stage(Path(tmp)), "basics")
            self.assertEqual("passed", verdict[0])
            self.assertIn("enforcement proven", verdict[1])

    def test_surviving_control_means_false_clean(self):
        import tempfile

        with tempfile.TemporaryDirectory() as tmp:
            verdict = lab._app_libernt_oracle(self._stage(Path(tmp), ctrl_rc="0"), "basics")
            self.assertEqual("incomplete", verdict[0])
            self.assertIn("false clean", verdict[1])

    def test_missing_control_evidence_is_incomplete(self):
        import tempfile

        with tempfile.TemporaryDirectory() as tmp:
            verdict = lab._app_libernt_oracle(self._stage(Path(tmp), ctrl_rc=None), "basics")
            self.assertEqual("incomplete", verdict[0])
            self.assertIn("ctrl-rc.txt", verdict[1])

    def test_control_death_without_serial_stop_is_incomplete(self):
        import tempfile

        with tempfile.TemporaryDirectory() as tmp:
            verdict = lab._app_libernt_oracle(self._stage(Path(tmp), serial="just boot noise\n"), "basics")
            self.assertEqual("incomplete", verdict[0])
            self.assertIn("no control-attributed verifier stop", verdict[1])

    def test_unattributed_stop_is_failed(self):
        import tempfile

        with tempfile.TemporaryDirectory() as tmp:
            serial = self.CONTROL_STOP + self.TARGET_STOP
            verdict = lab._app_libernt_oracle(self._stage(Path(tmp), serial=serial), "basics")
            self.assertEqual("failed", verdict[0])
            self.assertIn("unattributed", verdict[1])
            self.assertIn("0000000000000300", verdict[1])

    def test_failed_marker_is_failed(self):
        import tempfile

        with tempfile.TemporaryDirectory() as tmp:
            verdict = lab._app_libernt_oracle(self._stage(Path(tmp), status="FAILED"), "basics")
            self.assertEqual("failed", verdict[0])

    def test_missing_serial_is_incomplete(self):
        import tempfile

        with tempfile.TemporaryDirectory() as tmp:
            verdict = lab._app_libernt_oracle(self._stage(Path(tmp), serial=None), "basics")
            self.assertEqual("incomplete", verdict[0])
            self.assertIn("serial.log", verdict[1])

    def test_detached_target_is_review(self):
        import tempfile

        with tempfile.TemporaryDirectory() as tmp:
            verdict = lab._app_libernt_oracle(self._stage(Path(tmp), taskkill=True), "basics")
            self.assertEqual("review", verdict[0])

    def test_repeated_control_stops_still_pass(self):
        import tempfile

        with tempfile.TemporaryDirectory() as tmp:
            serial = self.CONTROL_STOP + self.CONTROL_STOP + self.CONTROL_STOP
            verdict = lab._app_libernt_oracle(self._stage(Path(tmp), serial=serial), "basics")
            self.assertEqual("passed", verdict[0])
            self.assertIn("3 control-attributed", verdict[1])



class DriverOracleTest(unittest.TestCase):
    INVENTORY = """driver query "verifier.exe"
  \xefff flags mojibake 0x00000000
    [ ] 0x00000001 a
    [ ] 0x00000002 b
    [ ] 0x00000008 c
    [ ] 0x00000010 d
    [ ] 0x00000020 e
    [ ] 0x00000080 f
    [ ] 0x00000100 g
    [ ] 0x00000800 h
    [ ] 0x00020000 i
    [ ] 0x00000004 j
    [ ] 0x00000200 k
    [ ] 0x00000400 l
No drivers are currently verified.
"""

    def _stage(self, root, log_text, marker=b"EXIT_ZERO"):
        adapter = root / "adapter"
        run = adapter / "harvested" / "run-t-driver-query"
        run.mkdir(parents=True)
        if log_text is not None:
            (run / "query.log").write_bytes(log_text.encode())
        (run / "query.status").write_bytes(marker)
        return adapter

    def test_passed_on_full_inventory(self):
        import tempfile
        with tempfile.TemporaryDirectory() as tmp:
            adapter = self._stage(Path(tmp), self.INVENTORY)
            verdict = lab._driver_log_oracle(adapter, "query")
            self.assertEqual(verdict[0], "passed")
            self.assertIn("distinct values", verdict[1])

    def test_failed_on_truncated_inventory(self):
        import tempfile
        with tempfile.TemporaryDirectory() as tmp:
            adapter = self._stage(Path(tmp), "[ ] 0x00000001 x\nNo drivers are currently verified.\n")
            verdict = lab._driver_log_oracle(adapter, "query")
            self.assertEqual(verdict[0], "failed")
            self.assertIn("truncated", verdict[1])

    def test_failed_when_query_nonzero(self):
        import tempfile
        with tempfile.TemporaryDirectory() as tmp:
            adapter = self._stage(Path(tmp), self.INVENTORY, marker=b"FAILED")
            verdict = lab._driver_log_oracle(adapter, "query")
            self.assertEqual(verdict[0], "failed")

    def test_incomplete_without_log(self):
        import tempfile
        with tempfile.TemporaryDirectory() as tmp:
            adapter = self._stage(Path(tmp), None)
            verdict = lab._driver_log_oracle(adapter, "query")
            self.assertEqual(verdict[0], "incomplete")


class HeapOracleTest(unittest.TestCase):
    DELTA_GROWTH = ("// umdh diff legend mentions increase in bytes between before and after log\n"
                    "+    c8000 (   d2000 -    6000)    200 allocs\tBackTrace000A\n"
                    "+     200 (      3 -      1)      1 allocs\tBackTrace000B\n")
    DELTA_FLAT = "// umdh diff\n// increase in bytes between before and after log\nno growth entries at all\n"

    def _stage(self, root, status="EXIT_ZERO", pid="target-pid=4321", files=("before.txt", "after.txt", "delta.txt"), delta=DELTA_GROWTH):
        run = root / "harvested" / "run-heaptop"
        run.mkdir(parents=True)
        (run / "snapshots.status").write_text(status)
        if pid is not None:
            (run / "pid.txt").write_text(pid)
        for name in files:
            content = delta if name == "delta.txt" else "snapshot-data"
            (run / name).write_text(content)
        return root

    def test_passes_on_positive_control_growth(self):
        with tempfile.TemporaryDirectory() as tmp:
            verdict = lab._heap_log_oracle(self._stage(Path(tmp)), "snapshots")
            self.assertEqual("passed", verdict[0])
            self.assertIn("4321", verdict[1])

    def test_flat_delta_is_failed(self):
        with tempfile.TemporaryDirectory() as tmp:
            verdict = lab._heap_log_oracle(self._stage(Path(tmp), delta=self.DELTA_FLAT), "snapshots")
            self.assertEqual("failed", verdict[0])
            self.assertIn("no allocation growth", verdict[1])

    def test_missing_delta_is_incomplete(self):
        with tempfile.TemporaryDirectory() as tmp:
            verdict = lab._heap_log_oracle(self._stage(Path(tmp), files=("before.txt", "after.txt")), "snapshots")
            self.assertEqual("incomplete", verdict[0])
            self.assertIn("delta.txt", verdict[1])

    def test_missing_pid_is_incomplete(self):
        with tempfile.TemporaryDirectory() as tmp:
            verdict = lab._heap_log_oracle(self._stage(Path(tmp), pid=None), "snapshots")
            self.assertEqual("incomplete", verdict[0])
            self.assertIn("pid", verdict[1])

    def test_failed_marker_is_failed(self):
        with tempfile.TemporaryDirectory() as tmp:
            verdict = lab._heap_log_oracle(self._stage(Path(tmp), status="FAILED"), "snapshots")
            self.assertEqual("failed", verdict[0])

    def test_heap_generation_is_self_contained(self):
        # the job must arm ust, capture the pid, bracket the burst and clean
        # up — all without any pre-existing pid or external workload
        import types
        a = types.SimpleNamespace(
            tool="heap", mode="snapshots", target="", pid=None, os="win11",
            disposable=True, run_id="heapgen", arguments={},
        )
        lines = lab.generate(a)
        text = "\n".join(lines)
        self.assertIn("gflags.exe", text)
        self.assertIn("+ust", text)
        self.assertIn("leakcanary.exe", text)
        self.assertIn("-ust", text)
        self.assertIn("Start-Process -PassThru", text)
        self.assertIn("-f:before.txt", text)
        self.assertIn("-f:after.txt", text)
        self.assertIn("delta.txt", text)
        # pid capture must precede the first snapshot
        self.assertLess(text.index("TPID"), text.index("before.txt"))

    def test_heap_generation_custom_target(self):
        import types
        a = types.SimpleNamespace(
            tool="heap", mode="snapshots", target="lntcmd.exe", pid=None, os="win11",
            disposable=True, run_id="heapgen2", arguments={},
        )
        text = "\n".join(lab.generate(a))
        self.assertIn("lntcmd.exe", text)
        self.assertNotIn("leakcanary", text)


if __name__ == "__main__":
    unittest.main()


class PowerOracleTest(unittest.TestCase):
    STATES_S3 = "The following sleep states are available on this system:\n    Standby (S3)\n    Hibernate\n"
    STATES_NONE = "The following sleep states are not available on this system:\n    Standby (S3)\n"

    def _stage(self, root, status="EXIT_ZERO", states=STATES_S3, out="some output\npwrtest-rc=0\n"):
        run = root / "harvested" / "run-powertest"
        run.mkdir(parents=True)
        for state_mode in ("s1", "s2", "s3", "s4"):
            (run / (state_mode + ".status")).write_text(status)
        if states is not None:
            (run / "powercfg-states.txt").write_text(states)
        if out is not None:
            (run / "pwrtest-out.txt").write_text(out)
        return root

    def test_rc0_is_review_not_pass(self):
        with tempfile.TemporaryDirectory() as tmp:
            verdict = lab._power_log_oracle(self._stage(Path(tmp)), "s3")
            self.assertEqual("review", verdict[0])

    def test_rc0_with_completion_marker_passes(self):
        import tempfile
        from pathlib import Path
        import lab
        with tempfile.TemporaryDirectory() as tmp:
            verdict = lab._power_log_oracle(self._stage(Path(tmp), out="No.1 of 1 Transition -- Complete\npwrtest-rc=0\n"), "s4")
            self.assertEqual(verdict[0], "passed")

    def test_nonzero_rc_is_failed_with_states(self):
        with tempfile.TemporaryDirectory() as tmp:
            verdict = lab._power_log_oracle(self._stage(Path(tmp), out="SystemS3StateSupported = 1\nerr\npwrtest-rc=5\n"), "s3")
            self.assertEqual("failed", verdict[0])

    def test_nonzero_rc_no_states_is_unsupported(self):
        with tempfile.TemporaryDirectory() as tmp:
            verdict = lab._power_log_oracle(self._stage(Path(tmp), out="SystemS3StateSupported = 0\nerr\npwrtest-rc=1\n"), "s3")
            self.assertEqual("unsupported", verdict[0])

    def test_missing_states_is_incomplete(self):
        with tempfile.TemporaryDirectory() as tmp:
            verdict = lab._power_log_oracle(self._stage(Path(tmp), states=None), "s3")
            self.assertEqual("incomplete", verdict[0])

    def test_power_generation_captures_states(self):
        import types
        a = types.SimpleNamespace(
            tool="power", mode="s3", target="", pid=None, os="win11",
            disposable=True, run_id="pgen", arguments={},
        )
        text = "\n".join(lab.generate(a))
        self.assertIn("powercfg /a", text)
        self.assertIn("pwrtest-rc=", text)
