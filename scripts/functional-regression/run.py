#!/usr/bin/env python3
# PROJECT:     LiberNT functional regression tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Orchestrate staged functional regression runs in one LiberNT VM
# COPYRIGHT:   Copyright 2026 LiberNT contributors
"""Ordered functional regression in one desktop session. Python runs on the host."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import subprocess
import sys
import time
from xml.etree import ElementTree as ET

HOME=Path(__file__).resolve().parent
FATAL=re.compile(r'(?im)(?:\*\*\* STOP:?\s*0x[0-9a-f]+|Fatal System Error:\s*0x[0-9a-f]+|Assertion failed: [^\r\n]{1,180})')
TOKENS=re.compile(r'\b(?:LNR |APPLAUNCH_(?:BEGIN|EXIT|DONE|NO_DISK)\b)[^\r\n]*')


def validate(cases):
    names=set()
    if not isinstance(cases,list) or not 1<=len(cases)<=256:
        raise ValueError('Expected 1 to 256 test cases')
    for c in cases:
        name=c['id']
        if not re.fullmatch('[a-z][a-z0-9_]{0,39}',name) or name in names:
            raise ValueError('Invalid or duplicate ID '+name)
        names.add(name)
        if not 1<=len(c['steps'])<=64:
            raise ValueError('Each case needs 1 to 64 sequential steps')
        for s in c['steps']:
            args=s['argv']
            if not isinstance(args,list) or not 1<=len(args)<=256 or any(not isinstance(x,str) or
                    any(ch in x for ch in '\0\r\n') for x in args):
                raise ValueError('Invalid argument vector')
            if not re.fullmatch(r'@(?:disc|work|win|sys)\\.+\.(?:exe|com)',args[0],re.I):
                raise ValueError('Program path must begin with a supported directory alias')
            if len(('\n'.join(args)+'\n').encode())>24000:
                raise ValueError('Command too long')
            if ('stdout' in s)==('last_line' in s):
                raise ValueError('Specify exactly one output assertion')
            if 'last_line' in s and (not s['last_line'] or any(v in s['last_line'] for v in '\r\n')):
                raise ValueError('A marker must be a single nonempty line')
            if len(s.get('stdout',s.get('last_line','')).encode())>65536:
                raise ValueError('Output reference over 64 KiB')
            for k,default,lo,hi in [('timeout',30,1,3600),('exit',0,0,255)]:
                value=s.get(k,default)
                if type(value)!=int or not lo<=value<=hi:
                    raise ValueError('Invalid '+k)
            if set(s)-{'argv','timeout','exit','stdin','stdout','last_line'}:
                raise ValueError('Unknown step field')
    return cases


def stable(obj):
    return json.dumps(obj,sort_keys=True,separators=(',',':'),ensure_ascii=True).encode()


def tree_id(folder):
    h=hashlib.sha256()
    for item in sorted(folder.rglob('*')):
        if item.is_symlink():
            raise ValueError('Use regular files in '+str(folder))
        if item.is_file():
            h.update(item.relative_to(folder).as_posix().encode()+b'\0')
            h.update(hashlib.sha256(item.read_bytes()).digest())
    return h.hexdigest()


def provision(a):
    cases=json.loads(a.suite.read_text(encoding='utf-8-sig'))
    assets={'fixtures':HOME/'fixtures'}
    if a.tcc:
        if not (a.tcc/'tcc.exe').is_file():
            raise ValueError('Expected a portable x64 Windows toolchain folder with tcc.exe')
        assets['tcc']=a.tcc
        cases.append({'id':'c_build_run','steps':[
            {'argv':[r'@disc\tcc\tcc.exe','-o',r'@work\sample.exe',r'@disc\fixtures\sample.c'],
             'stdout':'','timeout':90},
            {'argv':[r'@work\sample.exe'],'last_line':'C PASS 5050'}]})
    if a.lua_src:
        if not a.tcc:
            raise ValueError('Lua compilation needs --tcc')
        src=a.lua_src
        if not all((src/p).is_file() for p in ('lua.c','lua.h','lvm.c','lapi.c','linit.c')):
            raise ValueError('Use the src directory from a Lua 5.4 source release')
        files=[r'@disc\lua'+'\\'+p.name for p in sorted(src.glob('*.c')) if p.name not in ('luac.c','onelua.c')]
        assets['lua']=src
        cases.append({'id':'lua54_build_test','steps':[
            {'argv':[r'@disc\tcc\tcc.exe','-o',r'@work\lua.exe','-I',r'@disc\lua',*files],
             'stdout':'','timeout':240},
            {'argv':[r'@work\lua.exe',r'@disc\fixtures\lang.lua'],'last_line':'LUA PASS 5050'}]})
    if a.youtube:
        cases.append({'id':'youtube_live','steps':[
            {'argv':[r'@disc\page.exe','--youtube'],'stdout':'PAGE PASS\r\n','timeout':95}]})
    validate(cases)
    if a.pick:
        by_id={c['id']:c for c in cases}
        cases=validate([by_id[k] for k in a.pick.split(',')])
    profile={'version':1,'cases':cases,'network':bool(a.youtube),
             'inputs':{k:tree_id(v) for k,v in assets.items()}}
    profile['signature']=hashlib.sha256(stable(profile)).hexdigest()
    return profile,assets


def stage(dest,profile,assets):
    dest.mkdir()
    for key,path in assets.items():
        shutil.copytree(path,dest/key)
        if tree_id(dest/key)!=profile['inputs'][key]:
            raise ValueError('Input changed during staging')
    for name in ('regress.exe','page.exe','guitest.exe','tui.exe'):
        shutil.copyfile(HOME/'bin'/name,dest/name)
    lines=[profile['signature']+' '+str(len(profile['cases']))]
    k=0
    for case in profile['cases']:
        lines.append(case['id']+' '+str(len(case['steps'])))
        for s in case['steps']:
            mode='L' if 'last_line' in s else 'E'
            lines.append(f"{s.get('timeout',30)} {s.get('exit',0)} {mode}")
            root=dest/f'a{k:04d}'
            root.with_suffix('.cmdline').write_bytes(('\n'.join(s['argv'])+'\n').encode())
            root.with_suffix('.in').write_bytes(s.get('stdin','').encode())
            root.with_suffix('.ref').write_bytes(s.get('stdout',s.get('last_line','')).encode())
            k+=1
    (dest/'plan.txt').write_bytes(('\n'.join(lines)+'\n').encode())
    (dest/'launcher.cmd').write_bytes(b'@echo off\r\ndbgprint --process ".\\regress.exe"\r\nexit /b %errorlevel%\r\n')


def evaluate(log,profile,reason=''):
    """Keep incorrect application results separate from lost OS health checks."""
    tests=[dict(id=c['id'],result='NOT_RUN',health='UNKNOWN',steps=[]) for c in profile['cases']]
    issues=[]
    if reason:
        issues.append(reason)
    fatal=FATAL.search(log)
    if fatal:
        issues.append(fatal.group())
    rec=[m.group().strip() for m in TOKENS.finditer(log) if not m.group().startswith('LNR BEAT ')]
    pos=0
    def take(pattern):
        nonlocal pos
        line=rec[pos] if pos<len(rec) else '<end>'
        m=re.fullmatch(pattern,line)
        if not m:
            raise ValueError(f'Expected {pattern}, received {line[:135]}')
        pos+=1
        return m.groups()
    try:
        take('APPLAUNCH_BEGIN [A-Za-z]:')
        take('LNR START '+profile['signature']+' '+str(len(tests)))
        shell,=take(r'LNR HEALTH 0 OK ([1-9]\d*)')
        for i,(row,case) in enumerate(zip(tests,profile['cases']),1):
            take(f"LNR CASE {i} {row['id']}")
            row['result']='INCOMPLETE'
            for j,s in enumerate(case['steps'],1):
                take(f'LNR BEGIN {i} {j}')
                value,rc,ms=take(fr'LNR STEP {i} {j} ([A-Z_]+) (\d+) (\d+)')
                row['steps'].append({'status':value,'exit':int(rc),'ms':int(ms)})
                if value!='OK' or int(rc)!=s.get('exit',0):
                    row['result']=value if value!='OK' else 'EXIT'
                    break
            else:
                row['result']='PASS'
            status,pid=take(fr'LNR HEALTH {i} ([A-Z_]+) (\d+)')
            row['health']=status if status!='OK' or pid==shell else 'RESTART'
            if row['health']!='OK':
                issues.append(f"Health check after {row['id']} returned {row['health']}")
                break
        else:
            failed=any(t['result']!='PASS' for t in tests)
            take('LNR DONE '+('FAIL' if failed else 'OK')+' '+str(len(tests)))
            take('APPLAUNCH_EXIT '+str(int(failed)))
            take('APPLAUNCH_DONE')
            if pos!=len(rec):
                raise ValueError('Extra completion records')
    except ValueError as exc:
        issues.append(str(exc))
    return {'signature':profile['signature'],'cases':tests,'issues':issues}


def unsuccessful(data):
    return bool(data['issues']) or any(t['result']!='PASS' or t['health']!='OK' for t in data['cases'])


def write_report(out,data,baseline=None):
    previous={}
    if baseline:
        if baseline.get('signature')!=data['signature']:
            data['issues'].append('Reference and current inputs differ. Comparison refused.')
        else:
            previous={c['id']:c for c in baseline['cases']}
    table=['## LiberNT functional regression','',
           '| Task | Result | System | Previous | Elapsed ms |','|---|---|---|---|---:|']
    suite=ET.Element('testsuite', name='LiberNT', tests=str(len(data['cases'])+1))
    failed=skipped=0
    for c in data['cases']:
        prior=previous.get(c['id'])
        c['previous']=(prior['result']+' / '+prior['health']) if prior else '—'
        elapsed=sum(x['ms'] for x in c['steps'])
        table.append(f"| {c['id']} | {c['result']} | {c['health']} | {c['previous']} | {elapsed} |")
        t=ET.SubElement(suite,'testcase',name=c['id'],classname='Functional',time=f'{elapsed/1000:.3f}')
        if c['result']=='NOT_RUN':
            skipped+=1
            ET.SubElement(t,'skipped',message='Earlier system check failed or execution was interrupted')
        elif c['result']!='PASS' or c['health']!='OK':
            failed+=1
            ET.SubElement(t,'failure',message=c['result']+' / system '+c['health'])
    status=ET.SubElement(suite,'testcase',name='session',classname='System')
    if data['issues']:
        failed+=1
        ET.SubElement(status,'failure',message=' | '.join(data['issues']))
        table+=['']+['- '+issue for issue in data['issues']]
    suite.set('failures',str(failed))
    suite.set('skipped',str(skipped))
    ET.ElementTree(suite).write(out/'junit.xml',encoding='utf-8',xml_declaration=True)
    (out/'report.json').write_text(json.dumps(data,indent=2)+'\n',encoding='utf-8')
    text='\n'.join(table)+'\n'
    (out/'summary.md').write_text(text,encoding='utf-8')
    print(text)
    return int(unsuccessful(data))


class Watchdog:
    def __init__(self,now,profile,scale,wall):
        self.start=self.last=self.advance=now
        self.scale=scale
        self.started=False
        self.wall=wall
        self.tail=b''
        self.progress=60
        self.profile=profile

    def poll(self,now,block):
        rows=(self.tail+block).split(b'\n')
        self.tail=rows.pop()[-512:]
        for row in rows:
            if b'LNR START ' in row:
                self.started=True
                self.advance=now
            if self.started and re.search(rb'\bLNR (START|BEAT|HEALTH|CASE|BEGIN|STEP|DONE) ',row):
                self.last=now
            if re.search(rb'\bLNR (HEALTH|STEP|DONE) ',row):
                self.advance=now
                self.progress=60
            m=re.search(rb'\bLNR BEGIN (\d+) (\d+)',row)
            if m:
                i,j=map(int,m.groups())
                try:
                    self.progress=self.profile['cases'][i-1]['steps'][j-1].get('timeout',30)+30
                except IndexError:
                    return 'Unexpected step'
                self.advance=now
        if now-self.start>self.wall:
            return 'Host time limit'
        if not self.started and now-self.start>180*self.scale:
            return 'Guest never reported readiness'
        if self.started and now-self.last>25*self.scale:
            return 'No guest heartbeat or result'
        if self.started and now-self.advance>self.progress*self.scale:
            return 'Deadline exceeded while guest still sending heartbeats'
        return ''


def supervise(cmd,out,a,profile):
    serial=out/'serial.log'
    factor=5 if a.accel=='tcg' else 1
    budget=sum(st.get('timeout',30)+30 for c in profile['cases'] for st in c['steps'])
    watchdog=Watchdog(time.monotonic(),profile,factor,a.wall or (300+budget)*factor)
    reason=''
    buf=bytearray()
    snap=True
    with (out/'qemu.log').open('wb') as output:
        p=subprocess.Popen(cmd,stdout=output,stderr=subprocess.STDOUT,stdin=subprocess.PIPE,cwd=out)
        try:
            while True:
                block=b''
                if serial.is_file():
                    with serial.open('rb') as f:
                        f.seek(len(buf))
                        block=f.read(1024*1024)
                        buf.extend(block)
                if len(buf)>128*1024*1024:
                    reason='Serial exceeded 128 MiB'
                    break
                if b'APPLAUNCH_DONE' in buf[-len(block)-64:]:
                    break
                if p.poll() is not None:
                    reason=f'QEMU exited unexpectedly ({p.returncode})'
                    break
                reason=watchdog.poll(time.monotonic(),block)
                if reason:
                    break
                time.sleep(0.2)
            data=evaluate(buf.decode('utf-8','replace'),profile,reason)
            snap=unsuccessful(data)
            return data
        finally:
            if p.poll() is None:
                try:
                    p.communicate(input=(b'screendump failure.ppm\n' if snap else b'')+b'quit\n',timeout=5)
                except subprocess.TimeoutExpired:
                    p.kill()
                    p.wait()
            if p.stdin and not p.stdin.closed:
                p.stdin.close()


def main(argv=None):
    p=argparse.ArgumentParser(description=__doc__)
    sub=p.add_subparsers(dest='action',required=True)
    for mode in ('stage','vm','check'):
        c=sub.add_parser(mode)
        if mode=='vm':
            c.add_argument('image',type=Path)
            c.add_argument('--accel',choices=['kvm','tcg'],default='kvm')
            c.add_argument('--wall',type=int)
        if mode=='check':
            c.add_argument('serial',type=Path)
        c.add_argument('out',type=Path)
        if mode!='check':
            c.add_argument('--suite',type=Path,default=HOME/'suite.json')
            c.add_argument('--pick',help='Case IDs in exact run order, separated by commas')
            c.add_argument('--youtube',action='store_true',help='Enable guest networking and add live site test')
            c.add_argument('--tcc',type=Path,help='Directory with portable Windows x64 Tiny C Compiler')
            c.add_argument('--lua-src',type=Path,help='Lua 5.4 source release src/ directory')
        if mode!='stage':
            c.add_argument('--reference',type=Path,help='Previous report.json from the same profile')
    a=p.parse_args(argv)
    out=a.out.resolve()
    try:
        previous=json.loads(a.reference.read_bytes()) if getattr(a,'reference',None) else None
        if a.action=='check':
            profile=json.loads(a.serial.with_name('profile.json').read_bytes())
            validate(profile['cases'])
            clone=dict(profile)
            sig=clone.pop('signature')
            if hashlib.sha256(stable(clone)).hexdigest()!=sig:
                raise ValueError('Modified profile')
        else:
            profile,assets=provision(a)
            if any(out.is_relative_to(d.resolve()) for d in assets.values()):
                raise ValueError('Choose output outside input folders')
        out.mkdir()
        (out/'profile.json').write_text(json.dumps(profile,indent=2)+'\n',encoding='utf-8')
    except (OSError,ValueError,TypeError,KeyError,AttributeError) as ex:
        p.error(str(ex))
    try:
        if a.action=='check':
            data=evaluate(a.serial.read_text(encoding='utf-8',errors='replace'),profile)
        else:
            payload=out/'payload'
            stage(payload,profile,assets)
            if a.action=='stage':
                return 0
            image=a.image.resolve(strict=True)
            if ',' in str(image) or not image.is_file():
                raise ValueError('Expected raw image at a path without commas')
            iso=out/'tests.iso'
            subprocess.run(['xorriso','-as','mkisofs','-quiet','-J','-R','-iso-level','3',
                            '-o',str(iso),str(payload)],check=True,timeout=90)
            cmd=['qemu-system-x86_64','-machine','pc','-accel',a.accel,
                 '-cpu','host' if a.accel=='kvm' else 'max','-m','3072','-smp','2',
                 '-vga','std','-display','none','-nic','user,model=e1000' if a.youtube else 'none',
                 '-no-reboot','-boot','order=c','-smbios','type=11,value=libernt.applaunch',
                 '-drive',f'file={image},format=raw,if=ide,index=0,snapshot=on','-cdrom',str(iso),
                 '-serial','file:serial.log','-monitor','stdio']
            data=supervise(cmd,out,a,profile)
    except (OSError,ValueError,subprocess.SubprocessError) as ex:
        data=evaluate('',profile,'Infrastructure failure '+str(ex))
    return write_report(out,data,previous)


if __name__=='__main__':
    sys.exit(main())
