#!/usr/bin/env python3
# PROJECT:     LiberNT verification kit
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Extract the full Windows/system32 tree from a LiberNT CI image in userland
# COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>

"""Extract full Windows/system32 tree from a LiberNT CI image, userland-only."""
import subprocess, time, os, signal, sys
from pathlib import Path
from concurrent.futures import ThreadPoolExecutor

IMG = sys.argv[1] if len(sys.argv) > 1 else '/home/xor/reactos/work/lnt-master-store/os-master-024b91caa3a.qcow2'
OUT = Path(sys.argv[2] if len(sys.argv) > 2 else '/home/xor/reactos/work/lnt-sys32')
WORK = Path('/tmp/lntextract')
OFFSET, SIZE = 68157440, 1542455296

def main():
    WORK.mkdir(exist_ok=True)
    mp = WORK / 'part.fuse'
    pidfile = WORK / 'qsd.pid'
    mp.unlink(missing_ok=True)
    mp.touch()
    pidfile.unlink(missing_ok=True)
    # ntfsprogs tools open volumes O_RDWR unconditionally, so a read-only
    # export cannot work at all. The CI image is protected by a throwaway
    # qcow2 overlay: the export is writable in name, every write — which the
    # extraction never performs — would land in the overlay, never the base.
    overlay = WORK / 'extract-overlay.qcow2'
    overlay.unlink(missing_ok=True)
    r = subprocess.run(['qemu-img', 'create', '-q', '-f', 'qcow2', '-F', 'qcow2', '-b', IMG, str(overlay)],
                       capture_output=True, text=True)
    if r.returncode:
        print('overlay create failed:', r.stderr[:200]); return 1
    r = subprocess.run([
        'qemu-storage-daemon',
        '--blockdev', f'driver=file,node-name=f,filename={overlay}',
        '--blockdev', 'driver=qcow2,node-name=disk,file=f',
        '--blockdev', f'driver=raw,node-name=part,file=disk,offset={OFFSET},size={SIZE}',
        '--export', f'type=fuse,id=exp0,node-name=part,mountpoint={mp},writable=on',
        '--pidfile', str(pidfile), '--daemonize',
    ], capture_output=True, text=True)
    if r.returncode:
        print('qsd failed:', r.stderr[:200]); return 1
    time.sleep(2)
    try:
        def probe_is_dir(rel):
            # calibrated: a directory long-listing starts with the `.` entry;
            # a file path long-lists exactly itself. rc is unreliable.
            path = 'Windows/system32' + ('/' + rel if rel else '')
            rr = subprocess.run(['ntfsls', '-l', '-p', path, str(mp)], capture_output=True, text=True)
            lines = [l for l in rr.stdout.splitlines() if l.strip()]
            if not lines:
                return False, []
            first_parts = lines[0].split(None, 5)
            first_name = first_parts[5].strip() if len(first_parts) >= 6 else ''
            if first_name != '.':
                return False, []
            names = []
            for line in lines:
                parts = line.split(None, 5)
                if len(parts) >= 6:
                    nm = parts[5].strip()
                    if nm not in ('.', '..'):
                        names.append(nm)
            return True, names

        files = []
        # top level
        def ntfsls_names(rel):
            path = 'Windows/system32' + ('/' + rel if rel else '')
            rr = subprocess.run(['ntfsls', '-p', path, str(mp)], capture_output=True, text=True)
            if rr.returncode != 0:
                return []
            return [n for n in rr.stdout.split() if n not in ('.', '..')]

        top = ntfsls_names('')
        probes = {}
        with ThreadPoolExecutor(max_workers=8) as ex:
            results = list(ex.map(lambda n: (n,) + probe_is_dir(n), top))
        dirs = []
        for name, isdir, entries in results:
            if isdir:
                dirs.append((name, entries))
            else:
                files.append(name)
        print(f'top: {len(files)} files, {len(dirs)} dirs', flush=True)
        # recurse into dirs (one pass, entries already fetched)
        def walk(rel, entries):
            found = []
            subprobes = []
            with ThreadPoolExecutor(max_workers=8) as ex:
                res = list(ex.map(lambda n: (n,) + probe_is_dir(f'{rel}/{n}'), entries))
            for name, isdir, sub in res:
                if isdir:
                    found.extend(walk(f'{rel}/{name}', sub))
                else:
                    found.append(f'{rel}/{name}')
            return found
        for d, entries in dirs:
            files.extend(walk(d, entries))
        print(f'inventory complete: {len(files)} files', flush=True)

        def fetch(rel):
            # extraction is ntfscat (device path > stdout); ntfscp writes the
            # other direction, host into the volume — a wrong-tool bug that
            # cost three iterations before calibration on the real image.
            src = f'Windows/system32/{rel}'
            dst = OUT / rel
            dst.parent.mkdir(parents=True, exist_ok=True)
            with dst.open('wb') as out:
                rr = subprocess.run(['ntfscat', str(mp), src], stdout=out, capture_output=False)
            if rr.returncode != 0:
                dst.unlink(missing_ok=True)
                return rel
            return None
        done = 0
        fails = []
        with ThreadPoolExecutor(max_workers=8) as ex:
            for result in ex.map(fetch, files):
                done += 1
                if result:
                    fails.append(result)
                if done % 200 == 0:
                    print(f'progress {done}/{len(files)}', flush=True)
        print(f'done: {done - len(fails)}/{len(files)} extracted, {len(fails)} failures', flush=True)
        if fails[:5]:
            print('sample fails:', fails[:5])
    finally:
        subprocess.run(['fusermount', '-u', str(mp)], capture_output=True)
        time.sleep(1)
        try:
            os.kill(int(pidfile.read_text().strip()), signal.SIGTERM)
        except Exception:
            pass
    return 0

if __name__ == '__main__':
    sys.exit(main())
