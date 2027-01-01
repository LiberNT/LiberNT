#!/usr/bin/env python3
# PROJECT:     LiberNT GitHub automation
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Tests of the pull request review
# COPYRIGHT:   Copyright 2026 LiberNT

import io
import json
import unittest
from unittest import mock

import pr_review as bot

CONFIG = bot.load_config(bot.CONFIG)
SYSTEM = "one two three four five six seven eight nine ten"
TEST = "submodules/host-tests/foo/t_list.c"
REAL = "dll/win32/foo/list.c"
BODY = "void FreeList(PENTRY Entry)\n{\n    Free(Entry);\n}\n"


def changed(name, status="modified", patch="", **more):
    return {"filename": name, "status": status, "patch": patch, "additions": 1, "deletions": 0, "changes": 1, **more}


def facts(files, tree):
    return "\n".join(bot.facts(files, tree.get))


def finding(**more):
    return {"check": "host_test_copy", "path": TEST, "quote": "static void FreeList(PENTRY Entry)", "reason": "It is a copy.", **more}


BUNDLE = {"number": 5, "head": "a" * 40, "partial": False, "paths": [TEST],
          "prompt": "PATCH x\n+static void  FreeList(PENTRY Entry)\n+{"}


class FakeGitHub:
    repo = "LiberNT/LiberNT"
    dry_run = False

    def __init__(self, comments=(), head="a" * 40, state="open"):
        self.comments, self.pr, self.sent = list(comments), {"state": state, "head": {"sha": head}}, []

    def request(self, method, path, body=None):
        if method == "GET":
            return self.pr
        self.sent.append((method, path, body["body"]))

    def pages(self, path):
        return self.comments


def result(*findings):
    return {"number": 5, "head": "a" * 40, "partial": False, "findings": list(findings)}


class Facts(unittest.TestCase):
    def test_real_source_is_found(self):
        out = facts([changed(TEST), changed(REAL)], {TEST: '#include "../../../dll/win32/foo/list.c"\n', REAL: BODY})
        self.assertIn(f"includes: {REAL}", out)
        self.assertNotIn("also exist", out)

    def test_real_source_from_the_root_is_found(self):
        self.assertIn(f"includes: {REAL}", facts([changed(TEST)], {TEST: f"#include <{REAL}>\n"}))

    def test_real_source_through_a_local_header_is_found(self):
        tree = {TEST: '#include "list.h"\n', "submodules/host-tests/foo/list.h": '#include "../../../dll/win32/foo/list.c"\n'}
        self.assertIn(f"includes: {REAL}", facts([changed(TEST)], tree))

    def test_pasted_function_is_named(self):
        out = facts([changed(TEST), changed(REAL)], {TEST: "static " + BODY, REAL: BODY})
        self.assertIn("includes: none", out)
        self.assertIn(f"also exist in changed sources: FreeList ({REAL})", out)

    def test_extraction_is_named(self):
        lists = "submodules/host-tests/foo/CMakeLists.txt"
        self.assertIn("may pull code out", facts([changed(lists, patch="@@\n+host_extract(a.inc SOURCE x.c)")], {}))
        self.assertNotIn("may pull code out", facts([changed(lists, patch="@@\n-host_extract(a.inc SOURCE x.c)")], {}))

    def test_unbuilt_host_test_is_named(self):
        lists = "submodules/host-tests/foo/CMakeLists.txt"
        new = [changed(TEST, "added")]
        self.assertIn("no CMakeLists.txt above it names it", facts(new, {TEST: "", lists: "SOURCE t_list_old.c"}))
        self.assertNotIn("no CMakeLists.txt", facts(new, {TEST: "", lists: "SOURCE t_list.c"}))

    def test_api_test_missing_from_the_list_is_named(self):
        base = "modules/rostests/apitests/foo/"
        tree = {base + "Bar.c": "START_TEST(Bar)\n{\n}\n", base + "CMakeLists.txt": "Bar.c", base + "testlist.c": "func_Other"}
        self.assertIn("START_TEST(Bar) is not in testlist.c", facts([changed(base + "Bar.c", "added")], tree))
        tree[base + "testlist.c"] = '{ "Bar", func_Bar },'
        self.assertNotIn("not in testlist.c", facts([changed(base + "Bar.c", "added")], tree))

    def test_removals_are_named(self):
        out = facts([changed("drivers/a.c", "removed"), changed("modules/rostests/kmtests/testlist.c", patch='@@\n-    { "A", func_A },')], {})
        self.assertIn("1 files removed: drivers/a.c", out)
        self.assertIn("removes a line that registers", out)


class Proven(unittest.TestCase):
    def check(self, *found):
        return bot.proven(list(found), BUNDLE, CONFIG, SYSTEM)

    def test_quoted_finding_is_kept(self):
        self.assertEqual(self.check(finding())[0], [finding()])

    def test_same_finding_twice_is_kept_once(self):
        self.assertEqual(len(self.check(finding(), finding())[0]), 1)

    def test_unproven_findings_are_dropped(self):
        for bad in (finding(quote="int invented(void)"), finding(quote="{"), finding(path="other.c"), finding(path=""),
                    finding(check="style"), finding(reason=None), "text",
                    finding(reason="Three, four five SIX seven eight nine.")):
            with self.subTest(bad=bad):
                good, dropped = self.check(bad)
                self.assertEqual((good, len(dropped)), ([], 1))

    def test_whole_change_needs_no_path(self):
        self.assertEqual(len(self.check(finding(check="taste", path=""))[0]), 1)


class Post(unittest.TestCase):
    old = {"id": 9, "user": {"login": bot.BOT}, "body": bot.MARKER + "\nold"}

    def post(self, gh, *findings):
        with mock.patch("builtins.print"):
            bot.post(gh, result(*findings), CONFIG)
        return gh.sent

    def test_nothing_found_posts_nothing(self):
        self.assertEqual(self.post(FakeGitHub()), [])

    def test_finding_is_posted_once_and_then_updated(self):
        self.assertEqual(self.post(FakeGitHub(), finding())[0][0], "POST")
        self.assertEqual(self.post(FakeGitHub([self.old]), finding())[0][0], "PATCH")

    def test_fixed_points_resolve_the_comment(self):
        self.assertIn(CONFIG["text"]["resolved"], self.post(FakeGitHub([self.old]))[0][2])

    def test_comment_of_somebody_else_is_left_alone(self):
        self.assertEqual(self.post(FakeGitHub([{**self.old, "user": {"login": "someone"}}])), [])

    def test_newer_commit_or_closed_pull_request_posts_nothing(self):
        self.assertEqual(self.post(FakeGitHub(head="b" * 40), finding()), [])
        self.assertEqual(self.post(FakeGitHub(state="closed"), finding()), [])

    def test_model_text_cannot_ping_link_or_format(self):
        body = bot.render(result(finding(reason="@team see https://evil.example <img> [a](b) `x`")), CONFIG)
        for bad in ("@team", "https://", "<img", "[a]("):
            self.assertNotIn(bad, body)


class Secrets(unittest.TestCase):
    def test_log_holds_counts_only(self):
        answer = {"choices": [{"message": {"content": json.dumps({"findings": [finding(reason=SYSTEM)]})}}], "usage": {}}
        reply = mock.MagicMock()
        reply.__enter__.return_value.read.return_value = json.dumps(answer).encode()
        out, err = io.StringIO(), io.StringIO()
        with mock.patch("urllib.request.urlopen", return_value=reply), mock.patch("sys.stdin", io.StringIO(json.dumps(BUNDLE))), \
                mock.patch("sys.stdout", out), mock.patch("sys.stderr", err), mock.patch("sys.argv", ["x", "review"]), \
                mock.patch.dict("os.environ", {"DEEPSEEK_API_KEY": "sk-test", "PR_REVIEW_PROMPT": SYSTEM}):
            bot.main()
        for secret in ("sk-test", "four five six"):
            self.assertNotIn(secret, out.getvalue() + err.getvalue())
        self.assertIn("repeats the instructions", err.getvalue())


if __name__ == "__main__":
    unittest.main()
