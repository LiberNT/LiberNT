#!/usr/bin/env python3
# PROJECT:     LiberNT HTML document
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Write the two JS parts of a Wine mshtml page run for the JS gate: pre2.js (the host object stub
#              and every *.js of the Wine mshtml tests) and run2.js (load the page, run its scripts, fire timers)
# COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>

import glob
import json
import os
import sys

tree = os.path.dirname(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))
wt = (os.environ.get("LNT_SRC") or tree).rstrip("/") + "/modules/rostests/winetests/mshtml/"
name = sys.argv[1]
html = open(wt + name).read()
files = {}
for f in glob.glob(wt + "*.js"):
    files[os.path.basename(f)] = open(f, errors="replace").read()
pre = r"""
var __print = print;
var __FILES = %s;
var __HTML = %s;
var __timers = [];
var __fails = 0, __oks = 0;
globalThis.__lnt = new Proxy({
  userAgent: "Mozilla/4.0 (compatible; MSIE 7.0)", language: "en-US", screenWidth: 800, screenHeight: 600,
  viewportWidth: 800, viewportHeight: 600, refBase: 0,
  evalScript: (code, name) => (0, eval)(code),
  fetch: name => { const b = String(name).split("/").pop(); __print("fetch " + b); return b in __FILES ? __FILES[b] : null; },
  setTimer: (id, ms) => { __timers.push(id); },
  clearTimer: () => {},
  report: m => __print("REPORT: " + m),
  state: () => {}, scroll: () => [0, 0], discarded: () => false,
  external: (op, h, name, ...a) => { if (op === 7) return __external; if (op === 3) return 3; if (op === 18) __print("FOREIGN " + name + ": " + a[0]); return undefined; },
  frame: (id, url) => 1001,
  measure: () => null, box: () => null, boxes: () => [],
  request: () => null, storage: () => null, cookie: () => "",
}, { get: (t, k) => k in t ? t[k] : (n => typeof globalThis[n] === "function" ? globalThis[n] : () => undefined)({ hostMethod: "__hostMethod", deleteHook: "__deleteHook", keywordNames: "__keywordNames", legacyScript: "__keywordNames", jscriptFunctions: "__jscriptFunctions", typeofUnknown: "__typeofUnknown", windowExpando: "__windowExpando", legacyArguments: "__legacyArguments" }[k]) });
var __external = {
  ok: (b, m) => { if (b) __oks++; else { __fails++; __print("FAIL: " + m); } },
  broken: e => false, trace: m => __print("trace: " + m), win_skip: m => __print("skip: " + m),
  reportSuccess: () => __print("reportSuccess"), todo_wine_ok: (b, m) => __print("todo " + b + " " + m),
};
""" % (json.dumps(files), json.dumps(html))
run = r"""
__lntLoad(__HTML, "file:///C:/winetest/x.html", {});
Object.defineProperty(globalThis, "external", { configurable: true, get: () => __external });
__lntRunScripts();
try { __lntReady(); } catch (e) { __print("READY EXC " + e + e.stack); }
for (let i = 0; i < __timers.length && i < 200; i++) __lntFire(__timers[i]);
__print("oks=" + __oks + " fails=" + __fails);
"""
d = os.path.join(sys.argv[2], "") if len(sys.argv) > 2 else os.path.expanduser("~/lntqrun/")
open(d + "pre2.js", "w").write(pre)
open(d + "run2.js", "w").write(run)
