#!/usr/bin/env python3
# PROJECT:     LiberNT functional regression tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Exercise functional regression staging, grading and supervision offline
# COPYRIGHT:   Copyright 2026 LiberNT contributors
"""Offline tests of staging, ordering, regression grading and VM supervision."""
import argparse
import contextlib
import io
import json
import os
from pathlib import Path
import tempfile
import unittest
from unittest import mock
import xml.etree.ElementTree as ET
import run


def transcript(profile, fail=None):
    cases=profile['cases']
    s=['APPLAUNCH_BEGIN D:',f"LNR START {profile['signature']} {len(cases)}",'LNR HEALTH 0 OK 72']
    for i,c in enumerate(cases,1):
        s.append(f"LNR CASE {i} {c['id']}")
        for j,step in enumerate(c['steps'],1):
            s.extend([f'LNR BEGIN {i} {j}',f'LNR BEAT {i} 23452'])
            status=fail[2] if fail and fail[:2]==(i,j) else 'OK'
            s.append(f"LNR STEP {i} {j} {status} {step.get('exit',0)} 280")
            if status!='OK':
                break
        s.append(f'LNR HEALTH {i} OK 72')
    s += [f"LNR DONE {'FAIL' if fail else 'OK'} {len(cases)}",f'APPLAUNCH_EXIT {int(bool(fail))}','APPLAUNCH_DONE']
    return ''.join('kd> '+m+'\r\n' for m in s)


class Functional(unittest.TestCase):
    def setUp(self):
        tmp=tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.t=Path(tmp.name)
        self.a=argparse.Namespace(tcc=None,lua_src=None,youtube=False,pick=None,suite=run.HOME/'suite.json')
        self.p,self.assets=run.provision(self.a)
        self.log=transcript(self.p)

    def fails(self,text):
        self.assertTrue(run.unsuccessful(run.evaluate(text,self.p)))

    def test_default(self):
        r=run.evaluate(self.log,self.p)
        self.assertFalse(run.unsuccessful(r))
        self.assertEqual(len(r['cases']),6)
        self.assertFalse(self.p['network'])

    def test_mismatch_continues(self):
        data=run.evaluate(transcript(self.p,(1,1,'MISMATCH')),self.p)
        self.assertTrue(run.unsuccessful(data))
        self.assertEqual(data['issues'],[])
        self.assertEqual(data['cases'][0]['health'],'OK')
        self.assertEqual(data['cases'][-1]['result'],'PASS')

    def test_missing_return_health(self):
        data=run.evaluate(self.log.split('LNR HEALTH 2')[0],self.p)
        self.assertTrue(run.unsuccessful(data))
        self.assertEqual(data['cases'][1]['result'],'PASS')
        self.assertEqual(data['cases'][1]['health'],'UNKNOWN')
        self.assertEqual(data['cases'][2]['result'],'NOT_RUN')

    def test_shell_and_probe(self):
        for state in ('OK 87','RESTART 87','PROBE 72','SHELL 0','CLEANUP 72'):
            data=run.evaluate(self.log.replace('HEALTH 1 OK 72','HEALTH 1 '+state),self.p)
            self.assertTrue(data['issues'])
            self.assertEqual(data['cases'][1]['result'],'NOT_RUN')

    def test_damage(self):
        for text in [self.log*2,'APPLAUNCH_NO_DISK\nAPPLAUNCH_DONE\n',
                     self.log.replace('1 sort','1 unexpected'),self.log.replace('OK 0 280','OK 9 280',1),
                     self.log.replace('LNR BEGIN 2','LNR BEGIN 3'),self.log.replace('APPLAUNCH_EXIT 0','APPLAUNCH_EXIT 1'),
                     self.log.replace('LNR DONE OK','LNR DONE FAIL'),self.log.replace('APPLAUNCH_DONE',''),
                     self.log.replace(self.p['signature'],'incorrect'),
                     self.log+'*** STOP: 0x00FE\n']:
            self.fails(text)

    def test_check_reference(self):
        out=self.t/'out'
        out.mkdir()
        prior=run.evaluate(self.log,self.p)
        data=run.evaluate(transcript(self.p,(3,1,'TIMEOUT')),self.p)
        with contextlib.redirect_stdout(io.StringIO()):
            self.assertEqual(run.write_report(out,data,prior),1)
        self.assertEqual(data['cases'][2]['previous'],'PASS / OK')
        self.assertEqual(ET.parse(out/'junit.xml').getroot().get('failures'),'1')
        prior['signature']='different'
        with contextlib.redirect_stdout(io.StringIO()):
            self.assertEqual(run.write_report(out,run.evaluate(self.log,self.p),prior),1)

    def test_staging(self):
        run.stage(self.t/'cd',self.p,self.assets)
        d=self.t/'cd'
        self.assertEqual((d/'a0000.in').read_bytes(),b'10\r\n9\r\n1\r\n')
        self.assertEqual((d/'a0000.ref').read_bytes(),b'1\r\n10\r\n9\r\n')
        self.assertIn(b'@disc\\fixtures\\note.txt',(d/'a0004.cmdline').read_bytes())
        self.assertTrue((d/'fixtures/page.htm').is_file())
        self.assertEqual((d/'plan.txt').read_text().splitlines()[0],self.p['signature']+' 6')

    def test_pick(self):
        self.a.pick='local_page,command'
        p,_=run.provision(self.a)
        self.assertEqual([c['id'] for c in p['cases']],['local_page','command'])
        self.a.pick='sort,sort'
        with self.assertRaises(ValueError):
            run.provision(self.a)

    def test_internet_explicit(self):
        self.a.youtube=True
        self.a.pick='youtube_live'
        p,_=run.provision(self.a)
        self.assertTrue(p['network'])
        self.assertEqual(p['cases'][0]['steps'][0]['argv'][1],'--youtube')

    def test_build_dependencies(self):
        self.a.tcc=self.t/'tc'
        self.a.lua_src=self.t/'src'
        self.a.tcc.mkdir()
        self.a.lua_src.mkdir()
        (self.a.tcc/'tcc.exe').touch()
        for name in ('lua.c','lua.h','lvm.c','lapi.c','linit.c','luac.c'):
            (self.a.lua_src/name).touch()
        p,assets=run.provision(self.a)
        self.assertNotIn(r'@disc\lua\luac.c',p['cases'][-1]['steps'][0]['argv'])
        run.stage(self.t/'cd',p,assets)
        self.assertFalse(run.unsuccessful(run.evaluate(transcript(p),p)))
        log=transcript(p,(7,1,'EXIT'))
        data=run.evaluate(log,p)
        self.assertFalse(data['issues'])
        self.assertEqual(len(data['cases'][6]['steps']),1)
        self.assertEqual(data['cases'][7]['result'],'PASS')

    def test_watchdog(self):
        w=run.Watchdog(0,self.p,1,1000)
        self.assertIsNone(w.poll(1,b'LNR ST') or None)
        self.assertFalse(w.poll(2,b'ART ab 1\nLNR BEGIN 1 1\n'))
        self.assertIn('heartbeat',w.poll(35,b'kernel chatter\n'))
        w=run.Watchdog(0,self.p,1,1000)
        w.poll(2,b'LNR START ab 1\nLNR BEGIN 1 1\n')
        for t in (20,40,60):
            self.assertFalse(w.poll(t,b'LNR BEAT 1 33\n'))
        self.assertIn('Deadline',w.poll(64,b'LNR BEAT 1 34\n'))

    def test_recheck(self):
        (self.t/'profile.json').write_text(json.dumps(self.p))
        (self.t/'serial.log').write_bytes(self.log.encode())
        with contextlib.redirect_stdout(io.StringIO()):
            self.assertEqual(run.main(['check',str(self.t/'serial.log'),str(self.t/'result')]),0)

    @unittest.skipUnless(os.name=='posix','POSIX emulator simulation')
    def test_one_vm(self):
        (self.t/'LiberNT.img').touch()
        iso=self.t/'xorriso'
        iso.write_text('#!/bin/sh\nwhile [ "$1" != -o ]; do shift; done\ntouch "$2"\n')
        iso.chmod(0o755)
        vm=self.t/'qemu-system-x86_64'
        for name,log,code in [('ok',self.log,0),('lost',self.log.replace('HEALTH 3','LOST 3'),1),('stuck','',1)]:
            dest=self.t/name
            vm.write_text('#!/usr/bin/env python3\nimport sys\nfrom pathlib import Path\n'
                          'assert "type=11,value=libernt.applaunch" in sys.argv\n'
                          'assert any("snapshot=on" in a for a in sys.argv)\n'
                          'assert sys.argv[sys.argv.index("-nic")+1]=="none"\n'
                          f'Path("serial.log").write_bytes({log!r}.encode())\n'
                          'Path("monitor.log").write_bytes(sys.stdin.buffer.read())\n')
            vm.chmod(0o755)
            with mock.patch.dict(os.environ,PATH=str(self.t)+os.pathsep+os.environ['PATH']),contextlib.redirect_stdout(io.StringIO()):
                self.assertEqual(run.main(['vm',str(self.t/'LiberNT.img'),str(dest),'--wall','1']),code)
            self.assertEqual(b'screendump' in (dest/'monitor.log').read_bytes(),bool(code))


if __name__=='__main__':
    unittest.main()
