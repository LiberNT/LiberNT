#!/usr/bin/env python3
# PROJECT:     LiberNT HTML document
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     JS gate of lntweb: Wine's documentmode, es5, jstest and events pages run against the tree's
#              bootstrap.js and linkedom with native stubs, the engine pins of jspins/ and the page pins of
#              pagepins/<modes>-<name>.js (run once in each listed document mode)
# COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
#              Copyright 2008-2009 Jacek Caban for CodeWeavers (HOST_STUB, after Wine's script.c, LGPL-2.1-or-later)
#
# Usage: jsgate.py [--accept]
#   LNT_SRC names the source tree (default: the tree holding this script). The working directory holds qrun
#   (built from qrun.c and sdk/lib/3rdparty/quickjs: quickjs.c libregexp.c libunicode.c dtoa.c, -lm -lpthread)
#   and is JSGATE_HOME, or ~/lntqrun. Without --accept the run is compared with gate.base next to this script:
#   PASS when no check fails that does not fail in the baseline (the fixed ones are counted). A failing
#   check of a test that stopped with an exception in the baseline is surfaced when it comes after the last
#   line of the test that failed before, and one of a page that gave no result always: gate.out lists each
#   in a SURFACED line with the line it stood behind. A failure whose message changed pairs, one to one,
#   with the baseline failure of the same test and the same text up to its result: it is listed as renamed
#   in gate.out, and is neither fixed nor new. An exception thrown by an entry point of the host (READY EXC,
#   TIMER EXC, EVENT EXC) is a failing check, whatever the page counted before it. A check that passes only as
#   broken() is listed as BROKEN in gate.out: neither fixed nor new. The host drains its jobs
#   before each of its calls; qrun never runs a job, so the gate clears the cache of the document modes as
#   that job does before each call of an entry point. With --accept the current result becomes gate.base; accept it
#   only when the previous run showed 0 new failures.

import atexit, collections, json, os, re, shutil, subprocess, sys, tempfile

home = (os.environ.get("JSGATE_HOME") or os.path.expanduser("~/lntqrun")).rstrip("/") + "/"
q = home
tree = os.path.dirname(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))
src = os.environ.get("LNT_SRC") or tree
if not src.endswith("/"):
    src += "/"
tdir = src + "modules/rostests/winetests/mshtml/"
SESSION_UA_STUB = ("sessionUserAgent: mode => { let v = Number(mode) === 5 ? 7 : Number(mode);"
                   " if (!(v >= 7 && v <= 11)) return \"Mozilla/5.0 (Windows NT 10.0; Win64; x64)\";"
                   " return \"Mozilla/\" + (v < 9 ? \"4.0\" : \"5.0\") + \" (\" + (v < 11 ? \"compatible; MSIE \" + v + \".0; \" : \"\") +"
                   " \"Windows NT 10.0; Win64; x64; Trident/7.0\" + (v >= 11 ? \"; rv:11.0) like Gecko\" : \")\"); },")
STATE_STUB = ("state: (() => { let level = 0; const set = s => { const n = s === \"interactive\" ? 1 : 2; if (n <= level) return;"
              " if (n === 2 && level < 1) set(\"interactive\"); level = n; if (typeof __lntTiming === \"function\") __lntTiming(s); };"
              " return s => { if (s === \"interactive\" || s === \"complete\") set(s); }; })(),")
GETVT_STUB = ("nullDisp: null, getVT: v => v === undefined ? \"VT_EMPTY\" : v === null ? \"VT_NULL\" : typeof v === \"boolean\" ? \"VT_BOOL\" :"
              " typeof v === \"number\" ? (v >= -2147483648 && v <= 2147483647 && v === (v | 0) ? \"VT_I4\" : \"VT_R8\") :"
              " typeof v === \"string\" ? \"VT_BSTR\" : \"VT_DISPATCH\",")
STORAGE_STUB = ("storage: (() => { const areas = new Map(); return (op, name, key, value, index) => {"
                " const area = areas.get(String(name)) || (areas.set(String(name), []), areas.get(String(name)));"
                " const k = key === undefined ? \"\" : String(key), i = area.findIndex(e => e[0] === k);"
                " switch (op) {"
                " case 0: return area.length;"
                " case 1: return index >= 0 && index < area.length ? area[index][0] : null;"
                " case 2: return i >= 0 ? area[i][1] : null;"
                " case 3: { const v = value === undefined ? \"\" : String(value); if (i >= 0) area[i][1] = v; else area.push([k, v]); return undefined; }"
                " case 4: if (i >= 0) area.splice(i, 1); return undefined;"
                " case 5: area.length = 0; return undefined;"
                " case 6: return 5000000 - area.reduce((n, e) => n + e[0].length + e[1].length, 0);"
                " } throw new TypeError(\"bad storage operation\"); }; })(),")
# The display name of a MIME type as Windows 11 gives it (DocumentXmlMime), where Wine's test host asks the
# system for it (script.c, get_mime_type_display_name): HTML Document, XML Document, XHTML Document, SVG
# Document; any other type has none.
MIME_NAME_STUB = ('__external.getExpectedMimeType = m => ({ "text/html": "HTML Document", "text/xml": "XML Document", '
                  '"application/xml": "XML Document", "application/xhtml+xml": "XHTML Document", "image/svg+xml": "SVG Document" })'
                  '[String(m).toLowerCase()] || null;\n')
# The members of Wine's test host that es5 reads and native-stubs.js has not, ported from script.c
# (testHostContextDisp, objWithMethod, test_script_vars and setViewSize) as far as a page can see them: how the
# engine hands a host function its object is read by the native tests, not here.
HOST_STUB = (
    # isEnglish (DISPID_EXTERNAL_IS_ENGLISH): the user's locale is English. listSeparator (DISPID_EXTERNAL_LIST_SEP):
    # LOCALE_SLIST of the user's default locale, "," on an English system (both measured on Windows 11)
    '__external.isEnglish = true;\n'
    '__external.listSeparator = ",";\n'
    '__external.testHostContext = () => function (value, index, array) {\n'
    '    ok(value === 137 && index === 0 && typeof array === "object" && array !== null, "testHostContext: " + value + ", " + index + ", " + array);\n'
    '};\n'
    '__external.objWithMethod = { func: function (arg) { ok(arg === 42, "objWithMethod.func: the argument is " + arg); } };\n'
    '__external.testVars = function (body, obj) {\n'
    '    ok(arguments.length === 2, "test_script_vars: argc = " + arguments.length);\n'
    '    ok(!!body && body.tagName === "BODY", "test_script_vars: the first argument is not the body element");\n'
    '    const keys = () => { const all = []; for (let p = obj; p !== null; p = Object.getPrototypeOf(p)) all.push(...Object.getOwnPropertyNames(p)); return all; };\n'
    '    for (const name of ["abc", "foO", "bar", "TostRing", "hasownpropERty"]) {\n'
    '        ok(keys().indexOf(name) < 0, "GetDispID(" + name + ") with the name as written found it");\n'
    '        ok(keys().some(k => k.toLowerCase() === name.toLowerCase()), "GetDispID(" + name + ") with fdexNameCaseInsensitive failed");\n'
    '    }\n'
    '    ok(keys().indexOf("foo") >= 0, "GetDispID(foo) failed");\n'
    '    for (const key of Object.keys(obj))\n'
    '        if (key.toLowerCase() === "foo")\n'
    '            delete obj[key];\n'
    '    ok(!Object.keys(obj).some(k => k.toLowerCase() === "foo") && keys().indexOf("foo") >= 0, "DeleteMemberByName(foo, fdexNameCaseInsensitive) failed");\n'
    '    ok(keys().some(k => k.toLowerCase() === "foo"), "GetDispID(fOo) with fdexNameCaseInsensitive failed");\n'
    '};\n'
    # setViewSize (externalDisp_InvokeEx, DISPID_EXTERNAL_SETVIEWSIZE): two 32-bit numbers, the width and the
    # height, that become the rectangle of the view: the page sees a resize with the new size
    '__external.setViewSize = function (width, height) {\n'
    '    ok(arguments.length === 2 && typeof width === "number" && width === (width | 0) && typeof height === "number" && height === (height | 0), "setViewSize: " + arguments.length + " arguments, " + typeof width + " and " + typeof height);\n'
    '    __lnt.viewportWidth = width;\n'
    '    __lnt.viewportHeight = height;\n'
    '    __lntWindowEvent(0, null, 0, { type: "resize", x: width, y: height });\n'
    '};\n')
BROKEN = []
# broken(e) answers TRUE when e holds, as the test host of Wine does (script.c, DISPID_EXTERNAL_BROKEN). The ok()
# that follows it lists a check that passes only so as BROKEN, and gate.out carries it in its own section.
OK_STUB_OLD = "ok: (b, m) => { if (b) __oks++; else {"
OK_STUB = ("ok: (b, m) => { const broken = globalThis.__brokenPending; globalThis.__brokenPending = false; "
           "if (b) { __oks++; if (broken) __print(\"BROKEN: \" + m); } else {")
BROKEN_STUB = "broken: e => !!e && (globalThis.__brokenPending = true),"
NATIVE_STUBS = [
    ("storage: () => null,", STORAGE_STUB),
    ("userAgent: \"Mozilla/4.0 (compatible; MSIE 7.0)\",", "userAgent: \"Mozilla/5.0 (Windows NT 10.0; Win64; x64)\", " + SESSION_UA_STUB),
    ("state: () => {},", STATE_STUB),
    ("nullDisp: null,", GETVT_STUB),
    (OK_STUB_OLD, OK_STUB),
    ("broken: e => false,", BROKEN_STUB),
    # testHostContext (DISPID_EXTERNAL_TESTHOSTCTX): with true a host function object, with false the callback of
    # the "host this" test (it reads its arguments); the host object is a member object of the gate's host
    ("testHostContext: () => function () {},", "testHostContext: yes => yes ? __lntHost(777) : function () {},"),
    # the external of the test host is not an object of the script: it has no prototype (Wine's es5 getPrototypeOf
    # reads null for it on Windows)
    ("var __external = {", "var __external = new Proxy({"),
    ("  reportSuccess: () => __print(\"reportSuccess\"), todo_wine_ok: (b, m) => __print(\"todo \" + b + \" \" + m),\n};",
     "  reportSuccess: () => __print(\"reportSuccess\"), todo_wine_ok: (b, m) => __print(\"todo \" + b + \" \" + m),\n}, { getPrototypeOf: () => null });"),
    # newRefTest (DISPID_EXTERNAL_NEWREFTEST): an object of the host with a count of references (ref) whose get()
    # hands the object back with a reference added (script.c, refTest_InvokeEx). The page drops what holds the added
    # reference and calls CollectGarbage: the collection of the engine then takes the reference off on the host, and
    # the CollectGarbage of the page tail below calls the stub's release, which sets the counts back. The count is
    # not read elsewhere.
    ("  reportSuccess: () => __print(\"reportSuccess\"),",
     "  newRefTest: (() => { const live = []; const make = () => { const r = { ref: 1, get() { r.ref++; return { of: r }; } }; live.push(r); return r; };\n"
     "                       make.release = () => { for (let i = 0; i < live.length; i++) live[i].ref = 1; };\n"
     "                       return make; })(),\n"
     "  reportSuccess: () => __print(\"reportSuccess\"),"),
]
# The host drains its jobs before each of its calls. An observer of the mutations of the document of the window
# clears the cache of the document modes when its records come, as such a job; qrun never runs a job, so a
# document that was mutated would keep its modes read from the load on, and a cycle that begins with a cold one
# (below document mode 9: the read of the mode goes through the methods of the page, which are host objects only
# when the mode is known) could not show. The gate makes the function of bootstrap.js that reads the records a
# member of the window and calls it before each call of an entry point. Both are members that a for-in loop does
# not list, so that the pages of the document modes do not count them.
MODE_CACHE = "    const modesAgain = () => { if (modeObserver) modeChanged(modeObserver.takeRecords().length); else documentModes = null; };"
MODES_AGAIN = (MODE_CACHE + "\n    Object.defineProperty(globalThis, \"__lntModesAgain\", { configurable: true, writable: true, value: modesAgain });")
DRAIN = ("Object.defineProperty(globalThis, \"__lntDrain\", { configurable: true, writable: true, value: () => { if (typeof globalThis.__lntModesAgain === \"function\") globalThis.__lntModesAgain(); } });\n")
ENTRY_CALLS = [("try { __lntReady(); }", "__lntDrain(); try { __lntReady(); }"),
               ("__lntFire(__timers[i])", "(0, __lntDrain(), __lntFire(__timers[i]))")]
scratch = os.path.dirname(os.path.abspath(__file__))


def wrapper():
    text = open(src + "dll/win32/lntweb/scriptscope.h", encoding="utf-8").read()
    names = re.findall(r"\bX\((\w+)\)", text)
    body = re.search(r'LNTWEB_KEPT_PARAMETER\) "\)(.*)"\n', text)
    if not names or not body:
        sys.exit("jsgate: cannot find the kept globals in scriptscope.h")
    return ("(function (" + ", ".join(names) + ")" + json.loads('"' + body.group(1) + '"'),
            "\n})(" + ", ".join("globalThis." + name for name in names) + ");")


def layout_prefix():
    gen = src + "dll/win32/lntweb/genbridges.py"
    if "def layout(argv):" not in open(gen, encoding="utf-8").read():
        return ""
    import glob
    mshtml = sorted(glob.glob(src + "dll/win32/mshtml/*.c")), sorted(glob.glob(src + "dll/win32/mshtml/*.idl"))
    out = q + "lyt_%d.json" % os.getpid()
    subprocess.run([sys.executable, gen, "--layout", out] + mshtml[0] + ["--", src + "sdk/include/psdk/mshtml.idl"] + mshtml[1], capture_output=True, check=True)
    return "globalThis.__lntIeLayout = " + open(out, encoding="utf-8").read() + ";\n"


def run(args):
    try:
        r = subprocess.run([q + "qrun"] + args, capture_output=True, text=True, timeout=300)
        return r.stdout + r.stderr
    except subprocess.TimeoutExpired:
        return "TIMEOUT"


def summarize(name, out, result_re):
    fails = [l[len("FAIL: "):] for l in out.split("\n") if l.startswith("FAIL: ")]
    # a page that died in an entry point of the host has no check to show for it: the exception is one
    fails += [l[:240] for l in out.split("\n") if l.startswith(("READY EXC ", "TIMER EXC ", "EVENT EXC "))]
    # a check that passes only as broken is listed on its own: neither fixed nor new
    BROKEN.extend((name, l[len("BROKEN: "):]) for l in out.split("\n") if l.startswith("BROKEN: "))
    m = None
    for l in out.split("\n"):
        mm = re.search(result_re, l)
        if mm:
            m = mm
    if not m:
        exc = [l for l in out.split("\n") if "EXCEPTION" in l or l == "TIMEOUT"]
        fails.append("NO RESULT " + (exc[-1] if exc else out.strip().split("\n")[-1] if out.strip() else "empty"))
        return name, None, None, fails
    return name, int(m.group(1)), int(m.group(2)), fails


def main():
    pre, post = wrapper()
    wrap = lambda t: pre + t + post
    text = open(src + "dll/win32/lntweb/bootstrap.js", encoding="utf-8").read()
    if text.count(MODE_CACHE) != 1:
        print("GATE FAIL: mode cache anchor found %d times in bootstrap.js" % text.count(MODE_CACHE))
        return 1
    # the job that clears the cache of the document modes becomes a function the gate calls before an entry point
    bs = layout_prefix() + wrap(DRAIN + text.replace(MODE_CACHE, MODES_AGAIN))
    ld = wrap(open(src + "sdk/lib/3rdparty/linkedom/linkedom.js", encoding="utf-8").read())
    open(q + "gate_bs.js", "w", encoding="utf-8").write(bs)
    open(q + "gate_ld.js", "w", encoding="utf-8").write(ld)
    results = []
    gen = tempfile.mkdtemp(prefix="jsgate_")
    atexit.register(shutil.rmtree, gen, True)
    for page in ["jstest.html", "exectest.html", "events.html"]:
        subprocess.run([sys.executable, scratch + "/mkh2.py", page, gen], capture_output=True, check=True)
        base = page.split(".")[0]
        pre2 = open(os.path.join(gen, "pre2.js"), encoding="utf-8").read()
        for old_stub, new_stub in ((OK_STUB_OLD, OK_STUB), ("broken: e => false,", BROKEN_STUB)):
            if pre2.count(old_stub) != 1:
                print("GATE FAIL: stub anchor %r found %d times in the pre script of %s" % (old_stub, pre2.count(old_stub), page))
                return 1
            pre2 = pre2.replace(old_stub, new_stub)
        open(os.path.join(gen, "pre2.js"), "w", encoding="utf-8").write(pre2)
        run2 = open(os.path.join(gen, "run2.js"), encoding="utf-8").read()
        for old_call, new_call in ENTRY_CALLS:
            if run2.count(old_call) != 1:
                print("GATE FAIL: entry call anchor %r found %d times in %s" % (old_call, run2.count(old_call), page))
                return 1
            run2 = run2.replace(old_call, new_call)
        open(os.path.join(gen, "run2.js"), "w", encoding="utf-8").write(run2)
        shutil.move(os.path.join(gen, "pre2.js"), q + "gate_pre_" + base + ".js")
        shutil.move(os.path.join(gen, "run2.js"), q + "gate_run_" + base + ".js")
        out = run([q + "gate_pre_" + base + ".js", q + "gate_bs.js", q + "gate_ld.js", q + "gate_run_" + base + ".js"])
        open(q + "gate_" + base + ".out", "w").write(out)
        results.append(summarize(base, out, r"^oks=(\d+) fails=(\d+)"))

    stub = open(scratch + "/native-stubs.js", encoding="utf-8").read()
    for old, new in NATIVE_STUBS:
        if stub.count(old) != 1:
            print("GATE FAIL: stub anchor %r found %d times in native-stubs.js" % (old, stub.count(old)))
            return 1
        stub = stub.replace(old, new)
    files = {"winetest.js": open(tdir + "winetest.js", encoding="utf-8").read() + "\nvar __at = async_test; async_test = function(n, f) { if (SKIP.indexOf(n) < 0) __at(n, f); };\nguard = function(f) { return function() { try { f(); } catch(e) { ok(false, \"Got exception \" + (e && e.message ? e.message : e)); external.trace(\"STACK \" + (e && e.stack)); if(\"tests\" in window) next_test(); } }; };\n".replace("SKIP", json.dumps(["iframe_doc_mode", "script_load", "storage events", "postMessage", "postMessage targetOrigin", "window own props"])),
             "documentmode.js": open(tdir + "documentmode.js", encoding="utf-8").read()}
    for opt, mode in [("0", None), ("5", "5"), ("5", "6"), ("7", "7"), ("8", "8"), ("9", "9"), ("10", "10;abc"), ("11", "11"), ("11", "edge;123")]:
        html = ("<!DOCTYPE html>\n" if mode else "") + "<html>\n  <head>\n    " + \
            ("<meta http-equiv=\"x-ua-compatible\" content=\"Ie=" + mode + "\">" if mode else "") + \
            "\n    <script src=\"winetest.js\" type=\"text/javascript\"></script>\n    <script src=\"documentmode.js\" type=\"text/javascript\"></script>\n  </head>\n  <body onload=\"run_tests();\">\n  </body>\n</html>\n"
        tail = ('__lntLoad(__HTML, "http://winetest.example.org/index.html?%s", { mimeName: "HTML Document" });\n' % opt +
                'Object.defineProperty(globalThis, "external", { configurable: true, get: () => __external });\n'
                # CollectGarbage: on the host the collection takes the reference the page dropped off; the stub's
                # newRefTest keeps its counts, so the collection here is the stub's release of them
                'Object.defineProperty(globalThis, "CollectGarbage", { configurable: true, writable: true, value: () => { if (__external.newRefTest) __external.newRefTest.release(); } });\n'
                '__lntRunScripts();\n'
                '__lntDrain();\n'
                'try { __lntReady(); } catch (e) { __print("READY EXC " + e + e.stack); }\n'
                'for (let i = 0; i < __timers.length && i < 400; i++) { try { __lntDrain(); __lntFire(__timers[i]); } catch (e) { __print("TIMER EXC " + e); } }\n'
                '__print("RESULT oks=" + __oks + " fails=" + __fails);\n')
        body = stub + "\n" + MIME_NAME_STUB + "var __FILES = " + json.dumps(files) + ";\nvar __HTML = " + json.dumps(html) + ";\n" + bs + ld + tail
        name = "dm_%s_%s" % (opt, (mode or "q").replace(";", "_"))
        open(q + "gate_" + name + ".js", "w", encoding="utf-8").write(body)
        out = run([q + "gate_" + name + ".js"])
        open(q + "gate_" + name + ".out", "w").write(out)
        results.append(summarize(name, out, r"^RESULT oks=(\d+) fails=(\d+)"))

    files5 = {"winetest.js": files["winetest.js"], "es5.js": open(tdir + "es5.js", encoding="utf-8").read()}
    html5 = "<!DOCTYPE html>\n<html>\n  <head>\n    <meta http-equiv=\"x-ua-compatible\" content=\"Ie=11\">\n    <script src=\"winetest.js\" type=\"text/javascript\"></script>\n    <script src=\"es5.js\" type=\"text/javascript\"></script>\n  </head>\n  <body onload=\"run_tests();\">\n  </body>\n</html>\n"
    tail5 = tail.replace("index.html?11", "index.html")
    body = stub + "\n" + MIME_NAME_STUB + HOST_STUB + "var __FILES = " + json.dumps(files5) + ";\nvar __HTML = " + json.dumps(html5) + ";\n" + bs + ld + tail5
    open(q + "gate_es5_11.js", "w", encoding="utf-8").write(body)
    out = run([q + "gate_es5_11.js"])
    open(q + "gate_es5_11.out", "w").write(out)
    results.append(summarize("es5_11", out, r"^RESULT oks=(\d+) fails=(\d+)"))

    # page pins: pagepins/<modes>-<name>.js is a winetest page script run once in each of the comma separated
    # document modes, as check <name>_<mode>
    pages = scratch + "/pagepins"
    for pin in sorted(os.listdir(pages)) if os.path.isdir(pages) else []:
        if not pin.endswith(".js"):
            continue
        modes, name = pin[:-3].split("-", 1)
        for mode in modes.split(","):
            files = {"winetest.js": open(tdir + "winetest.js", encoding="utf-8").read(),
                     name + ".js": open(pages + "/" + pin, encoding="utf-8").read()}
            html = ("<!DOCTYPE html>\n<html>\n  <head>\n    <meta http-equiv=\"x-ua-compatible\" content=\"Ie=" + mode + "\">"
                    "\n    <script src=\"winetest.js\" type=\"text/javascript\"></script>\n    <script src=\"" + name + ".js\" type=\"text/javascript\"></script>"
                    "\n  </head>\n  <body onload=\"run_tests();\">\n  </body>\n</html>\n")
            tail = ('__lntLoad(__HTML, "http://winetest.example.org/index.html", {});\n__lntRunScripts();\n__lntDrain();\n'
                    'try { __lntReady(); } catch (e) { __print("READY EXC " + e + e.stack); }\n'
                    '__print("RESULT oks=" + __oks + " fails=" + __fails);\n')
            test = name + "_" + mode
            open(q + "gate_" + test + ".js", "w", encoding="utf-8").write(stub + "\n" + HOST_STUB + "var __FILES = " + json.dumps(files) + ";\nvar __HTML = " + json.dumps(html) + ";\n" + bs + ld + tail)
            out = run([q + "gate_" + test + ".js"])
            open(q + "gate_" + test + ".out", "w").write(out)
            results.append(summarize(test, out, r"^RESULT oks=(\d+) fails=(\d+)"))

    stream = r"""
var __now = 0, __tq = [], __seq = 0, __streams = {}, __written = {}, __events = [], __reported = false;
__lnt.setTimer = (id, ms) => { __tq.push({ id, at: __now + (Number(ms) || 0), seq: __seq++ }); };
__lnt.clearTimer = id => { __tq = __tq.filter(t => t.id !== id); };
__lnt.request = (method, url, headers, body, id, scriptText) => {
  const m = /jsstream\.php\?(.*)$/.exec(String(url));
  if (!(id > 0)) return null;
  if (!m) { const b = String(url).split("/").pop(); __events.push(() => __lntRequestDone(id, b in __FILES ? { status: 200, headers: "", body: __FILES[b] } : null)); return true; }
  if (m[1] in __written) __events.push(() => __lntRequestDone(id, { status: 200, headers: "", body: __written[m[1]] }));
  else __streams[m[1]] = id;
  return true;
};
__external.writeStream = (name, data) => {
  if (name in __streams) { const id = __streams[name]; delete __streams[name]; __events.push(() => __lntRequestDone(id, { status: 200, headers: "", body: data })); }
  else __written[name] = data;
};
__external.reportSuccess = () => { __reported = true; };
"""
    filesa = {"winetest.js": open(tdir + "winetest.js", encoding="utf-8").read(), "asyncscriptload.js": open(tdir + "asyncscriptload.js", encoding="utf-8").read()}
    htmla = "<!DOCTYPE html>\n<html>\n  <head>\n    <meta http-equiv=\"x-ua-compatible\" content=\"Ie=9\">\n    <script src=\"winetest.js\" type=\"text/javascript\"></script>\n    <script src=\"asyncscriptload.js\" type=\"text/javascript\"></script>\n  </head>\n  <body onload=\"run_tests();\">\n  </body>\n</html>\n"
    taila = ('__lntLoad(__HTML, "http://winetest.example.org/index.html?asyncscriptload.js", { mimeName: "HTML Document" });\n'
             'Object.defineProperty(globalThis, "external", { configurable: true, get: () => __external });\n'
             '__lntRunScripts();\n'
             '__lntDrain();\n'
             'try { __lntReady(); } catch (e) { __print("READY EXC " + e + e.stack); }\n'
             'for (let i = 0; i < 2000; i++) {\n'
             '  if (__events.length) { const f = __events.shift(); __lntDrain(); try { f(); } catch (e) { __print("EVENT EXC " + e); } continue; }\n'
             '  if (!__tq.length) break;\n'
             '  __tq.sort((a, b) => a.at - b.at || a.seq - b.seq); const t = __tq.shift(); __now = Math.max(__now, t.at);\n'
             '  __lntDrain();\n'
             '  try { __lntFire(t.id); } catch (e) { __print("TIMER EXC " + e); }\n'
             '}\n'
             'if (!__reported) { __fails++; __print("FAIL: run_tests did not finish; pending streams " + Object.keys(__streams)); }\n'
             '__print("RESULT oks=" + __oks + " fails=" + __fails);\n')
    body = stub + stream + "\nvar __FILES = " + json.dumps(filesa) + ";\nvar __HTML = " + json.dumps(htmla) + ";\n" + bs + ld + taila
    open(q + "gate_async_9.js", "w", encoding="utf-8").write(body)
    out = run([q + "gate_async_9.js"])
    open(q + "gate_async_9.out", "w").write(out)
    results.append(summarize("async_9", out, r"^RESULT oks=(\d+) fails=(\d+)"))

    pins = scratch + "/jspins"
    for pin in sorted(os.listdir(pins)) if os.path.isdir(pins) else []:
        if pin.endswith(".js"):
            out = run([pins + "/" + pin])
            results.append(summarize("pin_" + pin[:-3], out, r"^RESULT oks=(\d+) fails=(\d+)"))

    lines = []
    for name, oks, fails, msgs in results:
        lines.append("TEST %s oks=%s fails=%s" % (name, oks, fails))
    for name, oks, fails, msgs in results:
        for msg in msgs:
            lines.append("FAIL %s\t%s" % (name, msg))
    open(q + "gate.out", "w", encoding="utf-8").write("\n".join(lines) + "\n")
    for name, oks, fails, msgs in results:
        print("%-16s oks=%s fails=%s" % (name, oks, fails))

    if "--accept" in sys.argv:
        open(scratch + "/gate.base", "w", encoding="utf-8").write("\n".join(lines) + "\n")
        print("GATE baseline updated")
        return 0
    if not os.path.exists(scratch + "/gate.base"):
        print("GATE FAIL: no baseline; run with --accept")
        return 1
    base = collections.Counter(l for l in open(scratch + "/gate.base", encoding="utf-8").read().split("\n") if l.startswith("FAIL "))
    cur = collections.Counter(l for l in lines if l.startswith("FAIL "))
    new = cur - base
    fixed = base - cur
    # a check that passes only as broken is the failure of the baseline that has its text: neither fixed nor new
    for name, msg in BROKEN:
        line = "FAIL %s\t%s" % (name, msg)
        if fixed[line] > 0:
            fixed[line] -= 1

    def test_of(line):
        m = re.search(r":\s*([\w .\-()]+?):\s", line[5:])
        return line[5:].split("\t", 1)[0], (m.group(1) if m else "")

    def check_of(line):
        """the test and the text of a failing check up to its result, where a changed value follows"""
        cfg, msg = line[5:].split("\t", 1)
        m = re.match(r".*?:[^:]+: .*?(?:=|unexpected) ", msg)
        return cfg, (m.group(0) if m else None)

    # a failure whose message changed is the same check failing with another result: it pairs with the
    # baseline failure of its test, one to one, and is renamed: neither fixed nor new. The line of a test
    # that stopped with an exception, and the line of a page without a result, take no part in it.
    partners = collections.defaultdict(list)
    for l in fixed.elements():
        if "Got exception" in l or "NO RESULT" in l:
            continue
        cfg, text = check_of(l)
        if text is not None:
            partners[(cfg, text)].append(l)

    def stood_before(line):
        """a line that failed in the baseline too, as it is or with another result"""
        key = check_of(line)
        return line in base or (key[1] is not None and bool(partners[key]))

    # a test that stopped with an exception, or a page that gave no result, hid its own checks: a failing
    # check of that test that comes after its last line that failed before is surfaced, not new; one that
    # comes before it is new
    masked, dead = {}, set()
    for l in fixed.elements():
        cfg, test = test_of(l)
        if "Got exception" in l:
            masked[(cfg, test)] = l[5:].split("\t", 1)[1]
        if "NO RESULT" in l:
            dead.add(cfg)
    current = collections.defaultdict(list)
    for line in lines:
        if line.startswith("FAIL "):
            current[test_of(line)].append(line)
    surfaced = []

    def surface(cfg, behind, line):
        new[line] -= 1
        if not new[line]:
            del new[line]
        surfaced.append((cfg, behind, line[5:].split("\t", 1)[1]))

    for key, behind in masked.items():
        last = max([idx for idx, line in enumerate(current[key]) if stood_before(line)], default=-1)
        for idx, line in enumerate(current[key]):
            if idx > last and new[line] > 0:
                surface(key[0], behind, line)
    for cfg in dead:
        for line in list(new.elements()):
            if test_of(line)[0] == cfg:
                surface(cfg, "NO RESULT", line)
    if surfaced:
        print("surfaced (their test stopped with an exception before): %d" % len(surfaced))
        with open(q + "gate.out", "a", encoding="utf-8") as out:
            for cfg, behind, msg in surfaced:
                out.write("SURFACED %s\t%s\t%s\n" % (cfg, behind, msg))

    renamed = []
    for l in list(new.elements()):
        key = check_of(l)
        if key[1] is not None and partners[key]:
            old = partners[key].pop()
            renamed.append((old, l))
            for counter, line in ((new, l), (fixed, old)):
                counter[line] -= 1
                if not counter[line]:
                    del counter[line]
    if renamed:
        print("renamed since baseline: %d" % len(renamed))
        for old, l in sorted(renamed):
            print("  %s\n     was: %s" % (l[5:], old[5:].split("\t", 1)[1]))
        with open(q + "gate.out", "a", encoding="utf-8") as out:
            for old, l in sorted(renamed):
                out.write("RENAMED %s\t%s\t%s\n" % (l[5:].split("\t", 1)[0], old[5:].split("\t", 1)[1], l[5:].split("\t", 1)[1]))
    if BROKEN:
        print("broken (passed as broken, neither fixed nor new): %d" % len(BROKEN))
        with open(q + "gate.out", "a", encoding="utf-8") as out:
            for name, msg in BROKEN:
                out.write("BROKEN %s\t%s\n" % (name, msg))
    print("fixed since baseline: %d" % sum(fixed.values()))
    if new:
        print("GATE FAIL: %d new failing checks" % sum(new.values()))
        for l in sorted(new.elements()):
            print("  " + l[5:])
        return 1
    print("GATE PASS")
    return 0


sys.exit(main())
