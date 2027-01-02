#!/usr/bin/env python3
# PROJECT:     LiberNT GitHub automation
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check pull requests against the contribution rules and greet their authors
# COPYRIGHT:   Copyright 2026 LiberNT

import argparse
import os
import re
import sys
import tomllib
import urllib.error

from pr_labels import GitHub, glob_to_regex

CONFIG = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "pr-rules.toml")
MARKER = "<!-- libernt-pr-rules -->"
BOT = "github-actions[bot]"
NEW_AUTHOR = {"FIRST_TIME_CONTRIBUTOR", "FIRST_TIMER", "NONE"}
MAINTAINER = {"OWNER", "MEMBER"}
TITLE = re.compile(r"^(\[[^\]\s][^\]]*\])+ \S")
HEADING = re.compile(r"^\s{0,3}#{1,6}\s+(.*?)\s*#*\s*$")
HTML_COMMENT = re.compile(r"<!--.*?-->", re.S)
HINT = re.compile(r"^\s*_[^_\s].*_\s*$")
FENCE = re.compile(r"^\s*(```|~~~)")
AI_HEADING = re.compile(r"\bai\b", re.I)
CI_HEADING = re.compile(r"\blibernt ci\b", re.I)
DECLARES = re.compile(r"\b(ai|llm|assist\w*|generat\w*|written (with|by)|wrote|help\w*|model|agent)\b", re.I)
NO_AI = re.compile(r"\bno ai\b|\bwithout (any )?ai\b|\bai\s*:\s*(none|no)\b|\b(did|do) not use (any )?ai\b|"
                   r"\bnot used? (any )?ai\b", re.I)
NONE_LINE = re.compile(r"^\W*(none|no)\W*$", re.I)
AI_WORD = re.compile(r"\bai\b|\bllm\b|artificial intelligence", re.I)
BEFORE = re.compile(r"\b(before|baseline|master|unfixed|unpatched)\b", re.I)
AFTER = re.compile(r"\b(after|fixed|patched|with the (fix|change)|this (pr|pull request|change))\b", re.I)
SEPARATOR = re.compile(r"^\s*\|?\s*:?-{3,}:?\s*(\|\s*:?-{3,}:?\s*)*\|?\s*$")
NOT_RUN = re.compile(r"^(not run\b|tbd\b|todo\b|pending\b|\?+$)", re.I)
PLACEHOLDER = re.compile(r"^checks\s*/\s*failures$", re.I)
RESULT = re.compile(r"^\d[\d,]*\s*/\s*\d[\d,]*$")
EMPTY_CELL = re.compile(r"^[-\u2013\u2014\s]*$")
NO_REASON = re.compile(r"^(n\s*/?\s*a|none|not applicable|skipped)\W*$", re.I)
EXEMPT = re.compile(r"^\W*no test table\s*:\s*(\S.*?)\s*$", re.I | re.M)
NO_WINDOWS = re.compile(r"^\W*no windows 11 test\s*:\s*\w.*$", re.I | re.M)
WINDOWS = re.compile(r"\bwin(dows)?\s*11\b|\bwindows pe\b", re.I)
COMMITS_SHOWN = 10
TRAILER = r"(?:co-authored-by|signed-off-by|generated-by|assisted-by)\s*:.*"


def load_config(path):
    with open(path, "rb") as f:
        config = tomllib.load(f)
    tools = config["ai"]["tools"]
    name = "(?<![A-Za-z0-9])(?:" + "|".join(re.escape(t) for t in sorted(tools, key=len, reverse=True)) + ")(?![A-Za-z0-9])"
    config["ai"]["names"] = {t.lower(): t for t in tools}
    config["ai"]["regex"] = re.compile(name, re.I)
    config["ai"]["line"] = re.compile(
        rf"^[ \t]*(?:{TRAILER}{name}.*|.*\bgenerated (?:with|by) \[?{name}.*|.*\U0001F916.*)$", re.I | re.M)
    config["table"]["code_regex"] = [glob_to_regex("**/" + p) for p in config["table"]["code"]]
    config["table"]["exempt_regex"] = [glob_to_regex(p) for p in config["table"]["exempt"]]
    config["table"]["dll_regex"] = [glob_to_regex(p) for p in config["table"]["dll"]]
    return config


def clean(body):
    lines, fenced = [], False
    for line in HTML_COMMENT.sub("", body or "").splitlines():
        if FENCE.match(line):
            fenced = not fenced
        elif not fenced and not HINT.match(line):
            lines.append(line)
    return lines


def sections(lines):
    current, chunk, out = None, [], []
    for line in lines:
        m = HEADING.match(line)
        if m:
            out.append((current, chunk))
            current, chunk = m.group(1), []
        else:
            chunk.append(line)
    out.append((current, chunk))
    return out


def tools_in(text, config):
    found = []
    for m in config["ai"]["regex"].finditer(text):
        name = config["ai"]["names"][m.group(0).lower()]
        if name not in found:
            found.append(name)
    return found


def ai_declaration(body, config):
    parts = sections(clean(body))
    ai = [chunk for name, chunk in parts if name and AI_HEADING.search(name)]
    if ai:
        lines = [l for l in ai[-1] if l.strip()]
        tools = tools_in("\n".join(lines), config)
        if tools:
            return "ok", ", ".join(tools)
        if any(NO_AI.search(l) or NONE_LINE.match(l) for l in lines):
            return "ok", "no AI tools were used"
        return ("unnamed", None) if lines else ("missing", None)
    lines = [l for name, chunk in parts if not (name and CI_HEADING.search(name)) for l in chunk if l.strip()]
    tail = lines[-8:]
    tools = [t for l in tail if DECLARES.search(l) for t in tools_in(l, config)]
    if tools:
        return "ok", ", ".join(dict.fromkeys(tools))
    if any(NO_AI.search(l) for l in tail):
        return "ok", "no AI tools were used"
    if any(AI_WORD.search(l) for l in tail):
        return "unnamed", None
    tools = [t for l in lines if DECLARES.search(l) for t in tools_in(l, config)]
    return ("misplaced", ", ".join(dict.fromkeys(tools))) if tools else ("missing", None)


def check_title(title):
    return [] if TITLE.match(title or "") else ["title_bad"]


def tables(lines):
    for i in range(len(lines) - 1):
        if lines[i].strip().startswith("|") and SEPARATOR.match(lines[i + 1]):
            header = [c.strip() for c in lines[i].strip().strip("|").split("|")]
            rows = []
            for line in lines[i + 2:]:
                if not line.strip().startswith("|"):
                    break
                rows.append([c.strip() for c in line.strip().strip("|").split("|")])
            yield header, rows


def needs_table(files, config):
    for f in files:
        name = f["filename"]
        if f.get("additions", 0) <= 0:
            continue
        if any(r.match(name) for r in config["table"]["exempt_regex"]):
            continue
        if any(r.match(name) for r in config["table"]["code_regex"]):
            return True
    return False


def changed_dll(files, config):
    return next((f["filename"] for f in files if f.get("additions", 0) > 0
                 and any(r.match(f["filename"]) for r in config["table"]["dll_regex"])), None)


def windows_ran(found):
    for header, rows in found:
        i = next((i for i, h in enumerate(header) if WINDOWS.search(h)), None)
        if i is not None and any(i < len(row) and RESULT.match(re.sub(r"[`*_]", "", row[i]).strip()) for row in rows):
            return True
    return False


def check_table(body, needed, dll=None):
    lines = clean(body)
    exempt = EXEMPT.search("\n".join(lines))
    if exempt:
        return [], ("table_exempt", exempt.group(1))
    if not needed:
        return [], ("table_not_needed", None)
    found = list(tables(lines))
    for header, rows in found:
        windows = next((i for i, h in enumerate(header) if WINDOWS.search(h)), None)
        before = next((i for i, h in enumerate(header) if i != windows and BEFORE.search(h)), None)
        after = next((i for i, h in enumerate(header) if i not in (windows, before) and AFTER.search(h)), None)
        if before is None or after is None:
            continue
        findings = []
        if windows is None:
            findings.append(("table_no_windows", None))
        rows = [[re.sub(r"[`*]|^_+|_+$", "", c.strip()).strip() for c in row] for row in rows]
        if not rows:
            findings.append(("table_no_rows", None))
        cells = [c for row in rows for c in row[1:]]
        placeholder = next((c for c in cells if PLACEHOLDER.match(c)), None)
        if placeholder:
            findings.append(("table_placeholder", placeholder))
        not_run = next((c for c in cells if NOT_RUN.match(c)), None)
        if not_run:
            findings.append(("table_not_run", not_run))
        cell = lambda row, i: row[i] if i is not None and i < len(row) else ""
        reported = lambda c: PLACEHOLDER.match(c) or NOT_RUN.match(c)
        wrong = next((cell(row, i) for row in rows for i in (before, after)
                      if i is not None and not reported(cell(row, i)) and not RESULT.match(cell(row, i))), None)
        if wrong is not None:
            findings.append(("table_format", wrong) if wrong else ("table_empty_cell", None))
        if any(not row[0] and not any(reported(c) for c in row[1:]) for row in rows):
            findings.append(("table_no_name", None))
        blank = next((row[0] for row in rows if windows is not None and EMPTY_CELL.match(cell(row, windows))), None)
        if blank is not None:
            findings.append(("table_windows_empty", blank))
        bare = next((row[0] for row in rows if windows is not None and NO_REASON.match(cell(row, windows))), None)
        if bare is not None:
            findings.append(("table_windows_reason", bare))
        if dll and windows is not None and rows and not windows_ran(found) and not NO_WINDOWS.search("\n".join(lines)):
            findings.append(("table_dll", dll))
        return findings, ("table_ok", ", ".join(h for h in header[1:] if h))
    if any(WINDOWS.search(h) or "libernt" in h.lower() for header, _ in found for h in header):
        return [("table_columns", None)], None
    return [("table_missing", None)], None


def check_commits(commits, config):
    findings = []
    for c in commits:
        if len(c.get("parents", [])) > 1:
            continue
        message = c["commit"]["message"]
        subject, _, rest = message.partition("\n")
        info = {"sha": c["sha"][:11], "subject": subject[:72]}
        if not TITLE.match(subject):
            findings.append(("commit_subject", info))
        body = config["ai"]["line"].sub("", rest).strip()
        if body and not body.lower().startswith("feat:") and not all(
                re.search(rf"(?im)^{k}:", body) for k in ("Problem", "Why", "How")):
            findings.append(("commit_body", info))
    return findings


def evaluate(pr, files, commits, config):
    ai_state, ai_what = ai_declaration(pr["body"], config)
    dll = changed_dll(files, config) if pr.get("number", 0) > config["table"]["dll_after"] else None
    table, table_state = check_table(pr["body"], needs_table(files, config), dll)
    return {
        "title": check_title(pr["title"]),
        "ai": [] if ai_state == "ok" else [f"ai_{ai_state}"],
        "ai_what": ai_what,
        "table": table,
        "table_state": table_state,
        "commits": check_commits(commits, config),
    }


def failed(result):
    return bool(result["title"] or result["ai"] or result["table"] or result["commits"])


def code(value):
    return (value or "").replace("`", "'")


def render(pr, result, config):
    text = config["text"]
    fmt = lambda key, **kw: text[key].format(**config["links"], **kw)
    state = "fail" if failed(result) else "pass"
    if pr.get("author_association") in MAINTAINER:
        out = [MARKER, fmt("intro_" + state), ""]
    else:
        out = [MARKER, fmt("thanks_" + state, author=pr["user"]["login"]), ""]

    def check(label, problems):
        if not problems:
            out.append("- :white_check_mark: " + label)
            return
        out.append("- :x: " + label)
        out.extend("  - " + p.replace("\n", "\n    ") for p in problems)

    check(fmt("title_ok"), [fmt("title_bad")] if result["title"] else [])
    if result["ai"]:
        check(fmt("ai_label"), [fmt(result["ai"][0], what=result["ai_what"])])
    else:
        check(fmt("ai_ok", what=result["ai_what"]), [])
    if result["table"]:
        check(fmt("table_label"), [fmt(key, cell=code(value)) for key, value in result["table"]])
    else:
        key, value = result["table_state"]
        check(fmt(key, columns=value or "", reason=value or ""), [])
    problems = [fmt(key, **{k: code(v) for k, v in info.items()}) for key, info in result["commits"][:COMMITS_SHOWN]]
    if len(result["commits"]) > COMMITS_SHOWN:
        problems.append(fmt("commits_more", count=len(result["commits"]) - COMMITS_SHOWN))
    check(fmt("commits_ok"), problems)
    out += ["", fmt("next_" + state)]
    if pr.get("author_association") in NEW_AUTHOR:
        out += ["", fmt("welcome")]
    return "\n".join(out)


MINIMIZE = "mutation($id: ID!) { minimizeComment(input: {subjectId: $id, classifier: RESOLVED}) { clientMutationId } }"


HIDDEN = "query($ids: [ID!]!) { nodes(ids: $ids) { ... on PullRequestReview { id isMinimized } } }"


def own_reviews(gh, number, config):
    old = config["text"]["review"].split("{comment}")[0]
    return [r for r in gh.pages(f"/repos/{gh.repo}/pulls/{number}/reviews")
            if r["user"]["login"] == BOT and r["state"] in ("CHANGES_REQUESTED", "DISMISSED")
            and (MARKER in (r.get("body") or "") or (r.get("body") or "").startswith(old))]


def hidden_reviews(gh, reviews):
    if not reviews:
        return set()
    try:
        answer = gh.request("POST", "/graphql", {"query": HIDDEN, "variables": {"ids": [r["node_id"] for r in reviews]}})
    except urllib.error.HTTPError:
        return set()
    return {n["id"] for n in (answer.get("data") or {}).get("nodes") or [] if n and n.get("isMinimized")}


def resolve_steps(gh, number, reviews, config):
    text = config["text"]["dismiss"]
    resolved = f"{text}\n\n{MARKER}"
    hidden = hidden_reviews(gh, reviews)
    steps = []
    for r in reviews:
        path = f"/repos/{gh.repo}/pulls/{number}/reviews/{r['id']}"
        if r["state"] == "CHANGES_REQUESTED":
            steps.append(("PUT", path + "/dismissals", {"message": text, "event": "DISMISS"}))
        if r.get("body") != resolved:
            steps.append(("PUT", path, {"body": resolved}))
        if r["node_id"] not in hidden:
            steps.append(("POST", "/graphql", {"query": MINIMIZE, "variables": {"id": r["node_id"]}}))
    return steps


def resolve_reviews(gh, number, steps):
    for method, target, payload in steps:
        try:
            answer = gh.request(method, target, payload)
        except urllib.error.HTTPError as e:
            answer = {"errors": [e.code]}
        if answer.get("errors"):
            print(f"#{number}: {method} {target} failed: {answer['errors']}")


def wanted(pr, result, comment):
    return comment is not None or failed(result) or pr.get("author_association") not in MAINTAINER


def apply(gh, pr, result, body, config):
    repo, number = gh.repo, pr["number"]
    comment = next((c for c in gh.pages(f"/repos/{repo}/issues/{number}/comments")
                    if c["user"]["login"] == BOT and MARKER in (c.get("body") or "")), None)
    reviews = own_reviews(gh, number, config)
    review = failed(result) and not pr.get("draft") and not any(r["state"] == "CHANGES_REQUESTED" for r in reviews)
    steps = [] if failed(result) else resolve_steps(gh, number, reviews, config)
    if gh.dry_run:
        print(body if wanted(pr, result, comment) else "(no comment)")
        print(f"#{number}: {'request changes' if review else 'no new review'}"
              f"{', %d steps to resolve the change requests' % len(steps) if steps else ''}")
        return
    resolve_reviews(gh, number, steps)
    if comment is None:
        if not wanted(pr, result, comment):
            return
        comment = gh.request("POST", f"/repos/{repo}/issues/{number}/comments", {"body": body})
    elif comment["body"] != body:
        comment = gh.request("PATCH", f"/repos/{repo}/issues/comments/{comment['id']}", {"body": body})
    if review:
        try:
            gh.request("POST", f"/repos/{repo}/pulls/{number}/reviews", {
                "event": "REQUEST_CHANGES",
                "body": config["text"]["review"].format(comment=comment["html_url"]) + f"\n\n{MARKER}",
            })
        except urllib.error.HTTPError as e:
            print(f"#{number}: the review was refused ({e.code}); the comment stays")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--pr", required=True, help="pull request number")
    parser.add_argument("--dry-run", action="store_true", help="print the comment without writing anything")
    parser.add_argument("--config", default=CONFIG)
    args = parser.parse_args()
    if not args.pr.isdigit():
        parser.error("--pr takes a pull request number")

    config = load_config(args.config)
    gh = GitHub(os.environ["GITHUB_REPOSITORY"], os.environ["GITHUB_TOKEN"], args.dry_run)
    number = int(args.pr)
    pr = gh.request("GET", f"/repos/{gh.repo}/pulls/{number}")
    if pr["state"] != "open" or pr["user"]["type"] == "Bot":
        print(f"#{number}: {pr['state']}, by {pr['user']['login']}: skipped")
        return 0
    files = list(gh.pages(f"/repos/{gh.repo}/pulls/{number}/files"))
    commits = list(gh.pages(f"/repos/{gh.repo}/pulls/{number}/commits"))
    result = evaluate(pr, files, commits, config)
    apply(gh, pr, result, render(pr, result, config), config)
    print(f"#{number}: {'some checks fail' if failed(result) else 'all checks pass'}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
