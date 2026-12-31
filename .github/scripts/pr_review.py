#!/usr/bin/env python3
# PROJECT:     LiberNT GitHub automation
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Review the tests and the scope of pull requests with a language model
# COPYRIGHT:   Copyright 2026 LiberNT

import argparse
import base64
import http.client
import json
import os
import posixpath
import re
import sys
import time
import tomllib
import urllib.error
import urllib.parse
import urllib.request

from pr_labels import GitHub

CONFIG = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "pr-review.toml")
MARKER = "<!-- libernt-pr-review -->"
BOT = "github-actions[bot]"
HOST = "submodules/host-tests/"
ROSTESTS = ("modules/rostests/apitests/", "modules/rostests/kmtests/")
CODE = (".c", ".cc", ".cpp", ".cxx", ".h", ".hpp", ".inl", ".inc")
SOURCE = (".c", ".cc", ".cpp", ".cxx")
INCLUDE = re.compile(r'^\s*#\s*include\s*["<]([^">]+)[">]', re.M)
FUNCTION = re.compile(r"^(?!\s)(?:[A-Za-z_][\w\s\*\(\),]*?[\s\*])?([A-Za-z_]\w*)\s*\(([^;{}]*)\)\s*\{", re.M)
KEYWORDS = {"if", "for", "while", "switch", "return", "sizeof", "START_TEST", "main", "wmain", "DllMain"}
EXTRACTS = re.compile(r"\bhost_extract\s*\(|\bfile\s*\(\s*(READ|STRINGS)\b|\bextract\.cmake\b|\bmake[-_]\w+\.(cmake|py)\b", re.I)
REGISTERS = re.compile(r"\b(add_test|host_c_test|START_TEST|add_subdirectory)\b|\{\s*\"[^\"]+\"\s*,\s*func_\w+")


def load_config(path):
    with open(path, "rb") as f:
        return tomllib.load(f)


def content(gh, path, ref):
    try:
        found = gh.request("GET", f"/repos/{gh.repo}/contents/{urllib.parse.quote(path)}?ref={ref}")
    except urllib.error.HTTPError as e:
        if e.code == 404:
            return None
        raise
    if not isinstance(found, dict) or found.get("encoding") != "base64":
        return None
    return base64.b64decode(found["content"]).decode("utf-8", errors="replace")


def functions(text):
    return {m.group(1) for m in FUNCTION.finditer(text)} - KEYWORDS


def included(path, text):
    for name in INCLUDE.findall(text):
        name = name.replace("\\", "/")
        yield posixpath.normpath(posixpath.join(posixpath.dirname(path), name)), posixpath.normpath(name)


def build_files(path, top):
    folder = posixpath.dirname(path)
    while folder.startswith(top.rstrip("/")):
        yield folder + "/CMakeLists.txt"
        folder = posixpath.dirname(folder)


def names_file(text, path):
    stem, ext = posixpath.splitext(posixpath.basename(path))
    return re.search(rf"(?<![\w-]){re.escape(stem)}({re.escape(ext)})?(?![\w-])", text) is not None


class Reader:
    def __init__(self, gh, ref, limit):
        self.gh, self.ref, self.left, self.seen = gh, ref, limit, {}

    def __call__(self, path):
        if path not in self.seen:
            if self.left <= 0:
                return None
            self.left -= 1
            self.seen[path] = content(self.gh, path, self.ref)
        return self.seen[path]


def real_sources(path, text, read, depth=2):
    found, local = [], []
    for near, rooted in included(path, text):
        if near.startswith(HOST):
            local.append(near)
        elif not near.startswith("..") and near.endswith(CODE) and "/" in near:
            found.append(near)
        if "/" in rooted and not rooted.startswith(("..", "submodules/")) and rooted.endswith(SOURCE):
            found.append(rooted)
    if depth:
        for header in local:
            inner = read(header)
            if inner:
                found += real_sources(header, inner, read, depth - 1)
    return sorted(set(found))


def facts(files, read):
    out = []
    kept = [f for f in files if f["status"] != "removed"]
    changed = {f["filename"] for f in kept}
    sources = [f["filename"] for f in kept if f["filename"].endswith(SOURCE)
               and not f["filename"].startswith((HOST, "modules/rostests/"))]
    real = {}
    for path in sources:
        for name in functions(read(path) or ""):
            real[name] = path
    for f in kept:
        path, patch = f["filename"], f.get("patch") or ""
        added = [line[1:].strip() for line in patch.splitlines() if line.startswith("+") and not line.startswith("+++")]
        if path.startswith(HOST):
            for line in added:
                if EXTRACTS.search(line):
                    out.append(f"{path}: adds a line that may pull code out of a source: {line[:200]}")
            if not path.endswith(CODE):
                continue
            text = read(path)
            if text is None:
                continue
            direct = real_sources(path, text, read)
            if path.endswith(SOURCE):
                out.append(f"{path}: real files of the tree it includes: {', '.join(direct) or 'none'}")
                if f["status"] == "added":
                    builds = [read(b) for b in build_files(path, HOST)]
                    if any(builds) and not any(b and names_file(b, path) for b in builds):
                        out.append(f"{path}: new, and no CMakeLists.txt above it names it")
            same = sorted(n for n in functions(text) if n in real and real[n] not in direct)
            if same:
                out.append(f"{path}: defines functions that also exist in changed sources: "
                           + ", ".join(f"{n} ({real[n]})" for n in same[:10]))
        elif path.startswith(ROSTESTS) and path.endswith(SOURCE) and f["status"] == "added":
            text = read(path) or ""
            top = next(t for t in ROSTESTS if path.startswith(t))
            builds = [read(b) for b in build_files(path, top)]
            if any(builds) and not any(b and names_file(b, path) for b in builds):
                out.append(f"{path}: new, and no CMakeLists.txt above it names it")
            test = re.search(r"^\s*START_TEST\s*\(\s*(\w+)\s*\)", text, re.M)
            listing = read(posixpath.dirname(path) + "/testlist.c") if test else None
            if listing and not re.search(rf"\bfunc_{test.group(1)}\b", listing):
                out.append(f"{path}: START_TEST({test.group(1)}) is not in testlist.c next to it")
    removed = [f for f in files if f["status"] == "removed"]
    if removed:
        out.append(f"{len(removed)} files removed: " + ", ".join(f["filename"] for f in removed[:40]))
    for f in files:
        for line in (f.get("patch") or "").splitlines():
            if line.startswith("-") and not line.startswith("---") and REGISTERS.search(line):
                if f["filename"].startswith((HOST, "modules/rostests/")):
                    out.append(f"{f['filename']}: removes a line that registers or defines a test: {line[1:].strip()[:200]}")
    out.append(f"{len(files)} files, +{sum(f['additions'] for f in files)} -{sum(f['deletions'] for f in files)}, "
               f"{len(changed)} kept")
    return out


def order(f):
    path = f["filename"]
    return (not path.startswith(HOST), not path.startswith("modules/rostests/"), -f["changes"])


def gather(gh, number, config):
    limits = config["limits"]
    pr = gh.request("GET", f"/repos/{gh.repo}/pulls/{number}")
    if pr["state"] != "open" and not gh.dry_run or pr["user"]["type"] == "Bot" or pr.get("draft") and not gh.dry_run:
        return None
    files = list(gh.pages(f"/repos/{gh.repo}/pulls/{number}/files"))
    head = pr["head"]["sha"]
    read = Reader(gh, head, limits["files"] * 4)
    found = facts(files, read)
    parts = [f"TITLE\n{pr['title']}\n\nDESCRIPTION\n{(pr['body'] or '')[:20000]}\n\nFACTS\n" + "\n".join(found)]
    size, partial = len(parts[0]), False
    shown = set()

    def add(title, text, limit):
        nonlocal size, partial
        if len(text) > limit:
            text, partial = text[:limit] + "\n[cut]", True
        if size + len(text) > limits["prompt"]:
            partial = True
            return
        parts.append(f"{title}\n{text}")
        size += len(text)

    tests = [f for f in files if f["filename"].startswith(HOST) and f["status"] != "removed"]
    for f in sorted(files, key=order):
        if f.get("patch"):
            add(f"PATCH {f['filename']} ({f['status']})", f["patch"], limits["patch"])
        elif f["changes"]:
            partial = True
            add(f"PATCH {f['filename']} ({f['status']})", "[not shown: too large or binary]", limits["patch"])
    for f in tests[:limits["files"]]:
        paths = [f["filename"]] if f["status"] != "added" and f["filename"].endswith(CODE) else []
        paths += list(build_files(f["filename"], HOST))[:1]
        for path in paths:
            if path not in shown:
                shown.add(path)
                text = read(path)
                if text:
                    add(f"FILE {path} (after the change)", text, limits["file"])
    return {"number": number, "head": head, "paths": [f["filename"] for f in files],
            "partial": partial, "prompt": "\n\n".join(parts)}


def ask(config, key, system, prompt):
    model = config["model"]
    body = json.dumps({
        "model": model["name"], "reasoning_effort": model["effort"], "max_tokens": model["max_tokens"],
        "response_format": {"type": "json_object"},
        "messages": [{"role": "system", "content": system}, {"role": "user", "content": prompt}],
    }).encode()
    for attempt in range(1, 4):
        request = urllib.request.Request(model["url"], data=body, method="POST", headers={
            "Authorization": f"Bearer {key}", "Content-Type": "application/json"})
        try:
            with urllib.request.urlopen(request, timeout=model["timeout"]) as resp:
                answer = json.load(resp)
            found = json.loads(answer["choices"][0]["message"]["content"])["findings"]
            if isinstance(found, list):
                return found, answer.get("usage", {})
            error = "findings is not a list"
        except urllib.error.HTTPError as e:
            if e.code not in (429, 500, 502, 503, 504):
                raise SystemExit(f"The model refused the request: HTTP {e.code}")
            error = f"HTTP {e.code}"
        except (urllib.error.URLError, http.client.HTTPException, ConnectionError, TimeoutError, ValueError,
                KeyError, IndexError, TypeError) as e:
            error = type(e).__name__
        print(f"attempt {attempt}: {error}", file=sys.stderr)
        if attempt < 3:
            time.sleep(10 * attempt)
    raise SystemExit("The model gave no usable answer")


def squeeze(text):
    return " ".join(text.split())


def repeats(text, system, run=7):
    words, own = (re.findall(r"\w+", t.lower()) for t in (text, system))
    known = {tuple(own[i:i + run]) for i in range(len(own) - run + 1)}
    return any(tuple(words[i:i + run]) in known for i in range(len(words) - run + 1))


def proven(found, bundle, config, system):
    lines = {squeeze(line.lstrip("+-")) for line in bundle["prompt"].splitlines()} | {
        squeeze(line) for line in bundle["prompt"].splitlines()}
    good, dropped, seen = [], [], set()
    for f in found:
        ok = isinstance(f, dict) and all(isinstance(f.get(k), str) for k in ("check", "path", "quote", "reason"))
        if not ok or f["check"] not in config["checks"]:
            dropped.append((f, "not a known check"))
            continue
        quote = squeeze(f["quote"])
        if f["path"] not in bundle["paths"] and not (f["path"] == "" and f["check"] in ("destructive", "taste")):
            dropped.append((f, "path is not in the pull request"))
        elif len(quote) < 8 or not any(quote in line for line in lines):
            dropped.append((f, "quote is not in the pull request"))
        elif repeats(f["reason"], system):
            dropped.append((f, "repeats the instructions"))
        elif (f["check"], f["path"]) not in seen:
            seen.add((f["check"], f["path"]))
            good.append({k: f[k] for k in ("check", "path", "quote", "reason")})
    return good[:config["limits"]["findings"]], dropped


def plain(text, limit):
    text = re.sub(r"https?://\S+", "", squeeze(text))
    text = text.replace("`", "'").replace("@", "@\u200b").replace("<", "&lt;")
    text = re.sub(r"([\[\]*_#|\\])", r"\\\1", text)
    return text if len(text) <= limit else text[:limit].rstrip("\\") + "..."


def code(text, limit):
    return "`" + squeeze(text).replace("`", "'")[:limit] + "`"


def render(result, config):
    text = config["text"]
    if not result["findings"]:
        return f"{MARKER}\n{text['resolved']}"
    out = [MARKER, text["intro"], ""]
    for f in result["findings"]:
        where = f" in {code(f['path'], 200)}" if f["path"] else ""
        out.append(f"- **{config['checks'][f['check']]}**{where}: {plain(f['reason'], 500)}")
        out.append(f"  - {code(f['quote'], 200)}")
    if any(f["check"] in ("destructive", "taste") for f in result["findings"]):
        out += ["", text["decide"]]
    if result["partial"]:
        out += ["", text["partial"]]
    out += ["", f"Commit {result['head'][:11]}."]
    return "\n".join(out)


def post(gh, result, config):
    number, body = result["number"], render(result, config)
    if gh.dry_run:
        print(body)
        return
    pr = gh.request("GET", f"/repos/{gh.repo}/pulls/{number}")
    if pr["state"] != "open" or pr["head"]["sha"] != result["head"]:
        print(f"#{number}: closed or changed since the review, nothing posted")
        return
    comment = next((c for c in gh.pages(f"/repos/{gh.repo}/issues/{number}/comments")
                    if c["user"]["login"] == BOT and MARKER in (c.get("body") or "")), None)
    if comment is None:
        if result["findings"]:
            gh.request("POST", f"/repos/{gh.repo}/issues/{number}/comments", {"body": body})
    elif comment["body"] != body:
        gh.request("PATCH", f"/repos/{gh.repo}/issues/comments/{comment['id']}", {"body": body})
    print(f"#{number}: {len(result['findings'])} findings")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("step", choices=("gather", "review", "post"))
    parser.add_argument("--pr", help="pull request number, for gather")
    parser.add_argument("--dry-run", action="store_true", help="read closed and draft pull requests too, and write nothing to GitHub")
    parser.add_argument("--config", default=CONFIG)
    args = parser.parse_args()
    config = load_config(args.config)
    if args.step == "review":
        bundle = json.load(sys.stdin)
        system = os.environ["PR_REVIEW_PROMPT"]
        found, usage = ask(config, os.environ["DEEPSEEK_API_KEY"].strip(), system, bundle["prompt"])
        good, dropped = proven(found, bundle, config, system)
        for _, why in dropped:
            print(f"dropped a finding: {why}", file=sys.stderr)
        print(f"tokens: {usage.get('prompt_tokens')} in, {usage.get('completion_tokens')} out", file=sys.stderr)
        json.dump({"number": bundle["number"], "head": bundle["head"], "partial": bundle["partial"], "findings": good}, sys.stdout)
        return 0
    gh = GitHub(os.environ["GITHUB_REPOSITORY"], os.environ["GITHUB_TOKEN"], args.dry_run)
    if args.step == "post":
        post(gh, json.load(sys.stdin), config)
        return 0
    if not (args.pr or "").isdigit():
        parser.error("gather takes --pr with a pull request number")
    bundle = gather(gh, int(args.pr), config)
    if bundle is None:
        print(f"#{args.pr}: closed, draft or by a bot: skipped", file=sys.stderr)
        return 0
    json.dump(bundle, sys.stdout)
    return 0


if __name__ == "__main__":
    sys.exit(main())
