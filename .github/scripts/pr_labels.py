#!/usr/bin/env python3
# PROJECT:     LiberNT GitHub automation
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Label pull requests by the paths they change
# COPYRIGHT:   Copyright 2026 LiberNT

import argparse
import http.client
import json
import os
import re
import subprocess
import sys
import time
import tomllib
import urllib.error
import urllib.parse
import urllib.request

CONFIG = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "pr-labels.toml")
API = "https://api.github.com"


def glob_to_regex(pattern):
    out = []
    i = 0
    while i < len(pattern):
        if pattern.startswith("**/", i):
            out.append("(?:.*/)?")
            i += 3
        elif pattern.startswith("/**", i) and i + 3 == len(pattern):
            out.append("(?:/.*)?")
            i += 3
        elif pattern.startswith("**", i):
            out.append(".*")
            i += 2
        elif pattern[i] == "*":
            out.append("[^/]*")
            i += 1
        elif pattern[i] == "?":
            out.append("[^/]")
            i += 1
        else:
            out.append(re.escape(pattern[i]))
            i += 1
    return re.compile("".join(out) + r"\Z")


def load_rules(path):
    with open(path, "rb") as f:
        config = tomllib.load(f)
    rules = []
    for label in config["label"]:
        rules.append({
            "name": label["name"],
            "color": label["color"],
            "description": label["description"],
            "renamed_from": label.get("renamed_from", []),
            "paths": label["paths"],
            "regex": [glob_to_regex(p) for p in label["paths"]],
        })
    return rules


def labels_for(rules, paths):
    found = []
    for rule in rules:
        if any(r.match(p) for p in paths for r in rule["regex"]):
            found.append(rule["name"])
    return found


def check(rules, tree):
    errors = []
    seen = set()
    names = {rule["name"].lower() for rule in rules}
    old_names = set()
    for rule in rules:
        key = rule["name"].lower()
        if key in seen:
            errors.append(f"{rule['name']}: duplicate label")
        seen.add(key)
        if not re.fullmatch(r"[0-9a-f]{6}", rule["color"]):
            errors.append(f"{rule['name']}: color must be six lowercase hex digits")
        if not 0 < len(rule["description"]) <= 100:
            errors.append(f"{rule['name']}: description must be 1 to 100 characters")
        for old in rule["renamed_from"]:
            if not isinstance(old, str) or not old:
                errors.append(f"{rule['name']}: renamed_from takes label names")
            elif old.lower() in names or old.lower() in old_names:
                errors.append(f"{rule['name']}: {old} is already another label or an old name")
            else:
                old_names.add(old.lower())
        if not rule["paths"]:
            errors.append(f"{rule['name']}: no paths")
        for pattern, regex in zip(rule["paths"], rule["regex"]):
            if not any(regex.match(p) for p in tree):
                errors.append(f"{rule['name']}: {pattern} matches no file in the tree")
    return errors


class GitHub:
    def __init__(self, repo, token, dry_run):
        self.repo = repo
        self.token = token
        self.dry_run = dry_run

    def request(self, method, path, body=None):
        data = None if body is None else json.dumps(body).encode()
        req = urllib.request.Request(API + path, data=data, method=method)
        req.add_header("Accept", "application/vnd.github+json")
        req.add_header("X-GitHub-Api-Version", "2022-11-28")
        req.add_header("Authorization", f"Bearer {self.token}")
        if data is not None:
            req.add_header("Content-Type", "application/json")
        for attempt in range(1, 4):
            try:
                with urllib.request.urlopen(req, timeout=60) as resp:
                    return json.load(resp)
            except urllib.error.HTTPError as e:
                if e.code < 500 or attempt == 3:
                    raise
            except (urllib.error.URLError, http.client.HTTPException, ConnectionError, TimeoutError):
                if attempt == 3:
                    raise
            time.sleep(5 * attempt)

    def pages(self, path):
        sep = "&" if "?" in path else "?"
        page = 1
        while True:
            items = self.request("GET", f"{path}{sep}per_page=100&page={page}")
            yield from items
            if len(items) < 100:
                return
            page += 1

    def existing_labels(self):
        return {l["name"].lower(): l for l in self.pages(f"/repos/{self.repo}/labels")}

    def create_label(self, rule):
        if self.dry_run:
            return
        try:
            self.request("POST", f"/repos/{self.repo}/labels", {
                "name": rule["name"],
                "color": rule["color"],
                "description": rule["description"],
            })
        except urllib.error.HTTPError as e:
            if e.code != 422:
                raise

    def update_label(self, name, rule):
        if self.dry_run:
            return
        self.request("PATCH", f"/repos/{self.repo}/labels/{urllib.parse.quote(name, safe='')}", {
            "new_name": rule["name"],
            "color": rule["color"],
            "description": rule["description"],
        })

    def open_prs(self):
        return [pr["number"] for pr in self.pages(f"/repos/{self.repo}/pulls?state=open")]

    def pr_paths(self, number):
        paths = []
        for f in self.pages(f"/repos/{self.repo}/pulls/{number}/files"):
            paths.append(f["filename"])
            if f.get("previous_filename"):
                paths.append(f["previous_filename"])
        return paths

    def pr_labels(self, number):
        return {l["name"].lower() for l in self.request("GET", f"/repos/{self.repo}/issues/{number}")["labels"]}

    def add_labels(self, number, names):
        if self.dry_run:
            return
        self.request("POST", f"/repos/{self.repo}/issues/{number}/labels", {"labels": names})


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--pr", help='pull request number, or "open" for every open pull request')
    parser.add_argument("--check", action="store_true", help="validate the configuration against the git tree")
    parser.add_argument("--dry-run", action="store_true", help="print the labels without writing them")
    parser.add_argument("--config", default=CONFIG)
    args = parser.parse_args()

    rules = load_rules(args.config)

    if args.check:
        tree = subprocess.run(["git", "ls-tree", "-r", "--name-only", "HEAD"],
                              check=True, capture_output=True, text=True).stdout.splitlines()
        errors = check(rules, tree)
        for e in errors:
            print(e)
        print(f"{len(rules)} labels, {sum(len(r['paths']) for r in rules)} patterns, {len(errors)} errors")
        return 1 if errors else 0

    if not args.pr or not (args.pr == "open" or args.pr.isdigit()):
        parser.error('--pr takes a pull request number or "open"')

    gh = GitHub(os.environ["GITHUB_REPOSITORY"], os.environ["GITHUB_TOKEN"], args.dry_run)

    existing = gh.existing_labels()
    for rule in rules:
        key = rule["name"].lower()
        label = existing.get(key)
        if label is None:
            label = next((existing[o.lower()] for o in rule["renamed_from"] if o.lower() in existing), None)
        if label is None:
            print(f"create label {rule['name']}")
            gh.create_label(rule)
        elif (label["name"], label["color"].lower(), label["description"] or "") != (rule["name"], rule["color"], rule["description"]):
            print(f"update label {label['name']}" + (f" to {rule['name']}" if label["name"] != rule["name"] else ""))
            gh.update_label(label["name"], rule)
            existing.pop(label["name"].lower())
        existing[key] = {"name": rule["name"], "color": rule["color"], "description": rule["description"]}

    numbers = gh.open_prs() if args.pr == "open" else [int(args.pr)]
    for number in numbers:
        wanted = labels_for(rules, gh.pr_paths(number))
        present = gh.pr_labels(number)
        missing = [existing[n.lower()]["name"] for n in wanted if n.lower() not in present]
        print(f"#{number}: {', '.join(wanted) or '-'}" + (f" (adding {', '.join(missing)})" if missing else ""))
        if missing:
            gh.add_labels(number, missing)
    return 0


if __name__ == "__main__":
    sys.exit(main())
