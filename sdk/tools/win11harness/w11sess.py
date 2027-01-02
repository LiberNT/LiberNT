#!/usr/bin/env python3
# w11sess.py — one-shot session driver: listen for guest xshell5 reverse reconnect,
# upload files, run commands, download files. Reuses exact w11run.sh channel logic.
import socket, base64, sys, os, json

HOST, PORT = "127.0.0.1", 2324
def main(specfile, wait=90):
    spec = json.load(open(specfile))
    srv = socket.socket()
    srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    srv.bind((HOST, PORT))
    srv.listen(1)
    srv.settimeout(wait)
    print("waiting for guest reconnect (max %ds)..." % wait, file=sys.stderr)
    try:
        conn, addr = srv.accept()
    except socket.timeout:
        print("SESS-TIMEOUT"); sys.exit(10)
    srv.close()
    conn.settimeout(20)
    f = conn.makefile("rb")
    banner = f.readline()
    if not banner.startswith(b"XSHELL"):
        print("bad banner %r" % banner); sys.exit(11)
    print("SESSION-UP %s" % banner.strip().decode(), file=sys.stderr)

    def exchange(cmd, timeout):
        conn.sendall(cmd.encode() + b"\n")
        conn.settimeout(timeout)
        out = b""
        while True:
            line = f.readline()
            if not line: raise RuntimeError("conn-closed")
            if line.rstrip(b"\r\n") == b"===EOF===": break
            out += line
        return out.decode(errors="replace")

    def b64cmd(cmdtext, timeout):
        return exchange("B64:" + base64.b64encode(cmdtext.encode()).decode(), timeout)

    def upload(local, remote, cmdtmo=120):
        data = open(local, "rb").read()
        b64 = base64.b64encode(data).decode()
        lines = ["@echo off", "mkdir C:\\pl 2>nul"]
        chunk = 4000
        first = True
        for i in range(0, len(b64), chunk):
            op = ">" if first else ">>"
            first = False
            lines.append("echo %s %s C:\\pl\\%s.b64" % (b64[i:i+chunk], op, remote))
        lines.append("certutil -decode -f C:\\pl\\%s.b64 C:\\pl\\%s >nul" % (remote, remote))
        lines.append(f"for %%I in (C:\\pl\\{remote}) do echo UPLOADED {remote} size=%%~zI")
        out = b64cmd("\r\n".join(lines), max(cmdtmo, 120))
        if "UPLOADED" in out:
            print("UPLOAD-OK %s -> C:\\pl\\%s (%d bytes)" % (local, remote, len(data)))
            return True
        print("UPLOAD-FAIL %s: %s" % (local, out[-400:]))
        return False

    def download(remote, local, cmdtmo=120):
        psremote = remote.replace(chr(39), chr(39)+chr(39))
        ps = "$b=[IO.File]::ReadAllBytes(" + chr(39) + psremote + chr(39) + "); [Console]::Out.WriteLine(" + chr(39) + "DLB64:" + chr(39) + "+[Convert]::ToBase64String($b))"
        cmdtext = "@echo off\r\npowershell -NoProfile -ExecutionPolicy Bypass -Command \"" + ps + "\"\r\n"
        out = b64cmd(cmdtext, max(cmdtmo, 120))
        body = None
        for ln in out.splitlines():
            if ln.startswith("DLB64:"):
                body = ln[6:].strip()
        if body is None:
            print("DOWNLOAD-FAIL %s: %s" % (remote, out[-300:])); return False
        try:
            open(local, "wb").write(base64.b64decode(body))
            print("DOWNLOAD-OK %s -> %s (%d bytes)" % (remote, local, os.path.getsize(local)))
            return True
        except Exception as e:
            print("DOWNLOAD-FAIL %s decode: %s" % (remote, e)); return False

    ok = True
    for up in spec.get("uploads", []):
        local, _, remote = up.partition(":")
        if not remote: remote = os.path.basename(local)
        ok = upload(local, remote) and ok
    for cmdtext in spec.get("cmds", []):
        print("----- CMD OUTPUT -----")
        sys.stdout.flush()
        try:
            out = b64cmd(cmdtext, spec.get("cmdtmo", 120))
        except Exception as e:
            print("CMD-ERROR: %s" % e); ok = False; break
        sys.stdout.write(out)
        if not out.endswith("\n"): sys.stdout.write("\n")
        print("----- CMD END -----")
        sys.stdout.flush()
    for dl in spec.get("downloads", []):
        remote, _, local = dl.rpartition(":")
        download(remote, local)
    try: conn.close()
    except Exception: pass
    sys.exit(0 if ok else 12)

if __name__ == "__main__":
    main(sys.argv[1], int(sys.argv[2]) if len(sys.argv) > 2 else 90)
