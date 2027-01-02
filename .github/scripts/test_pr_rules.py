#!/usr/bin/env python3
# PROJECT:     LiberNT GitHub automation
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Tests of the pull request rules
# COPYRIGHT:   Copyright 2026 LiberNT

import contextlib
import io
import os
import unittest
import urllib.error

import pr_rules

HERE = os.path.dirname(os.path.abspath(__file__))
CONFIG = pr_rules.load_config(pr_rules.CONFIG)
TEMPLATE = open(os.path.join(HERE, "..", "PULL_REQUEST_TEMPLATE.md"), encoding="utf-8").read()
TABLE = """| Test | Windows 11 | LiberNT before | LiberNT after |
|---|---|---|---|
| `ntdll_apitest RtlFoo` | 12 / 0 | 12 / 3 | 12 / 0 |
"""
CODE = [{"filename": "ntos/mm/foo.c", "additions": 3}]


def ai(body):
    return pr_rules.ai_declaration(body, CONFIG)


def table(body, files=CODE):
    return pr_rules.check_table(body, pr_rules.needs_table(files, CONFIG), pr_rules.changed_dll(files, CONFIG))


def commit(message, parents=1):
    return {"sha": "0123456789abcdef", "commit": {"message": message}, "parents": [{}] * parents}


def commits(*messages):
    return [key for key, _ in pr_rules.check_commits([commit(m) for m in messages], CONFIG)]


class Title(unittest.TestCase):
    def test_component(self):
        self.assertEqual(pr_rules.check_title("[NTOS:MM] Free the page table"), [])
        self.assertEqual(pr_rules.check_title("[CI][SDK] Add the check"), [])

    def test_no_component(self):
        self.assertEqual(pr_rules.check_title("Fix the page table"), ["title_bad"])
        self.assertEqual(pr_rules.check_title("[NTOS]Free"), ["title_bad"])
        self.assertEqual(pr_rules.check_title("[] Free"), ["title_bad"])


class Ai(unittest.TestCase):
    def test_section_names_tool(self):
        self.assertEqual(ai("Fix.\n\n## AI assistance\n\nAI-assisted with Claude."), ("ok", "Claude"))
        self.assertEqual(ai("## AI use\nCodex wrote the test, Claude Code the fix."), ("ok", "Codex, Claude"))

    def test_section_says_none(self):
        self.assertEqual(ai("## AI assistance\n\nNo AI tools were used."), ("ok", "no AI tools were used"))
        self.assertEqual(ai("## AI assistance\n\nNone"), ("ok", "no AI tools were used"))

    def test_section_without_tool(self):
        self.assertEqual(ai("## AI assistance\n\nAI tools helped with the test."), ("unnamed", None))

    def test_empty_section(self):
        self.assertEqual(ai("Fix.\n\n## AI assistance\n\n"), ("missing", None))

    def test_line_at_the_end(self):
        self.assertEqual(ai("Fix.\n\nAI-assisted with Claude."), ("ok", "Claude"))
        self.assertEqual(ai("Fix.\n\nGenerated with Devin."), ("ok", "Devin"))
        self.assertEqual(ai("Fix.\n\nNo AI tools were used."), ("ok", "no AI tools were used"))

    def test_unnamed_line(self):
        self.assertEqual(ai("Fix.\n\n- AI assistance was used in developing this PR."), ("unnamed", None))

    def test_tool_word_without_declaration(self):
        self.assertEqual(ai("Fix.\n\nThe cursor keeps its shape on a GPT disk."), ("missing", None))

    def test_declaration_only_at_the_end(self):
        body = "Written with Claude.\n" + "\n".join(f"Line {i}." for i in range(10))
        self.assertEqual(ai(body), ("misplaced", "Claude"))
        body = "AI tools helped.\n" + "\n".join(f"Line {i}." for i in range(10))
        self.assertEqual(ai(body), ("missing", None))

    def test_code_blocks_do_not_count(self):
        self.assertEqual(ai("Fix.\n\n```\nAI-assisted with Claude.\n```\n"), ("missing", None))

    def test_ci_section_is_skipped(self):
        body = "Fix.\n\nAI-assisted with Claude.\n\n## LiberNT CI\n\n" + "\n".join(f"- [ ] {a}" for a in range(9))
        self.assertEqual(ai(body), ("ok", "Claude"))

    def test_template_hints_do_not_count(self):
        self.assertEqual(ai(TEMPLATE), ("missing", None))
        self.assertEqual(ai(TEMPLATE + "\nAI-assisted with Claude.\n"), ("ok", "Claude"))


class Table(unittest.TestCase):
    def test_complete(self):
        self.assertEqual(table(TABLE), ([], ("table_ok", "Windows 11, LiberNT before, LiberNT after")))

    def test_missing(self):
        self.assertEqual(table("Fix."), ([("table_missing", None)], None))

    def test_not_needed(self):
        self.assertEqual(table("Fix.", [{"filename": "README.md", "additions": 3}])[0], [])
        self.assertEqual(table("Fix.", [{"filename": "ntos/mm/foo.c", "additions": 0}])[0], [])
        self.assertEqual(table("Fix.", [{"filename": "submodules/host-tests/mm/t.c", "additions": 9}])[0], [])

    def test_dll_needs_a_windows_result(self):
        dll = [{"filename": "dll/win32/foo/foo.c", "additions": 3}]
        host = TABLE.replace("12 / 0 | 12 / 3", "n/a (host-native) | 12 / 3")
        self.assertEqual(table(host, dll)[0], [("table_dll", "dll/win32/foo/foo.c")])
        self.assertEqual(table(host)[0], [])
        self.assertEqual(table(TABLE, dll)[0], [])
        self.assertEqual(table(host + "| `foo_apitest Bar` | **3 / 0** | 3 / 1 | 3 / 0 |\n", dll)[0], [])
        self.assertEqual(table(host + "\n" + TABLE, dll)[0], [])
        self.assertEqual(table(host + "\nNo Windows 11 test: the DLL is not part of Windows.\n", dll)[0], [])
        self.assertEqual(table(host + "\nNo Windows 11 test:\n", dll)[0], [("table_dll", "dll/win32/foo/foo.c")])

    def test_dll_rule_starts_with_new_pull_requests(self):
        host = TABLE.replace("12 / 0 | 12 / 3", "n/a (host-native) | 12 / 3")
        dll = [{"filename": "dll/win32/foo/foo.c", "additions": 3}]
        last = CONFIG["table"]["dll_after"]
        for number, wanted in ((last, []), (last + 1, [("table_dll", "dll/win32/foo/foo.c")])):
            pr = {"number": number, "title": "[FOO] Fix", "body": host}
            self.assertEqual(pr_rules.evaluate(pr, dll, [], CONFIG)["table"], wanted)

    def test_dll_without_code_needs_no_windows_result(self):
        host = TABLE.replace("12 / 0 | 12 / 3", "n/a (host-native) | 12 / 3")
        for name, additions in (("dll/win32/foo/lang/de-DE.rc", 3), ("dll/win32/foo/CMakeLists.txt", 3), ("dll/win32/foo/foo.c", 0)):
            files = CODE + [{"filename": name, "additions": additions}]
            self.assertEqual(table(host, files)[0], [], name)

    def test_exempt(self):
        self.assertEqual(table("No test table: the change only removes a driver."),
                         ([], ("table_exempt", "the change only removes a driver.")))

    def test_no_windows_column(self):
        body = "| Test | LiberNT before | LiberNT after |\n|---|---|---|\n| t | 3 / 1 | 3 / 0 |\n"
        self.assertEqual(table(body)[0], [("table_no_windows", None)])
        self.assertEqual(table(body + "\nWindows 11 is not applicable: the test is a host test.\n")[0],
                         [("table_no_windows", None)])

    def test_libernt_cells_are_checks_and_failures(self):
        self.assertEqual(table(TABLE.replace("12 / 3", "3 failures"))[0], [("table_format", "3 failures")])
        self.assertEqual(table(TABLE.replace("| 12 / 0 |\n", "| |\n"))[0], [("table_empty_cell", None)])
        self.assertEqual(table(TABLE.replace("12 / 3", "8,819 / 202"))[0], [])
        self.assertEqual(table(TABLE.replace("12 / 3", "12/3"))[0], [])

    def test_windows_cell_is_never_empty(self):
        for blank in ("", "-", "\u2014"):
            self.assertEqual(table(TABLE.replace("| 12 / 0 | 12 / 3", "| %s | 12 / 3" % blank))[0],
                             [("table_windows_empty", "ntdll_apitest RtlFoo")])

    def test_table_needs_a_row(self):
        body = "| Test | Windows 11 | LiberNT before | LiberNT after |\n|---|---|---|---|\n"
        self.assertEqual(table(body)[0], [("table_no_rows", None)])

    def test_before_and_after_are_two_columns(self):
        body = "| Test | Windows 11 | LiberNT before / after |\n|---|---|---|\n| t | 3 / 0 | 3 / 2 |\n"
        self.assertEqual(table(body), ([("table_columns", None)], None))

    def test_row_needs_a_test_name(self):
        self.assertEqual(table(TABLE.replace("`ntdll_apitest RtlFoo`", ""))[0], [("table_no_name", None)])

    def test_windows_cell_needs_a_reason(self):
        for bare in ("n/a", "N/A", "na", "n/a.", "none", "skipped", "not applicable"):
            self.assertEqual(table(TABLE.replace("| 12 / 0 | 12 / 3", "| %s | 12 / 3" % bare))[0],
                             [("table_windows_reason", "ntdll_apitest RtlFoo")])
        for reason in ("n/a (host-native)", "n/a: compiles LiberNT's own driver", "skipped: visual styles are off"):
            self.assertEqual(table(TABLE.replace("| 12 / 0 | 12 / 3", "| %s | 12 / 3" % reason))[0], [])

    def test_template_row_reports_only_the_placeholders(self):
        body = ("| Test | Windows 11 | LiberNT before | LiberNT after |\n|---|---|---|---|\n"
                "| | checks / failures | checks / failures | checks / failures |\n")
        self.assertEqual(table(body)[0], [("table_placeholder", "checks / failures")])

    def test_windows_cell_gives_the_reason(self):
        body = ("| Test | Windows 11 | LiberNT before | LiberNT after |\n|---|---|---|---|\n"
                "| host test | n/a: compiles LiberNT's own driver | 3 / 1 | 3 / 0 |\n")
        self.assertEqual(table(body)[0], [])

    def test_not_run(self):
        self.assertEqual(table(TABLE.replace("12 / 0 |\n", "not run |\n"))[0], [("table_not_run", "not run")])
        self.assertEqual(table(TABLE.replace("| 12 / 0 | 12 / 3", "| n/a (host) | 12 / 3"))[0], [])

    def test_template_placeholders(self):
        self.assertEqual(table(TEMPLATE)[0], [("table_placeholder", "checks / failures")])

    def test_synonyms(self):
        body = "| Test | Windows 11 | LiberNT master | With the fix |\n|---|---|---|---|\n| t | 3 / 0 | 3 / 1 | 3 / 0 |\n"
        self.assertEqual(table(body)[0], [])

    def test_no_before_after_columns(self):
        body = "| Test | Windows 11 | LiberNT |\n|---|---|---|\n| t | 3 / 0 | 3 / 0 |\n"
        self.assertEqual(table(body)[0], [("table_columns", None)])

    def test_other_tables_are_skipped(self):
        body = "| Criticality | Priority | Fix before RC1 |\n|---|---|---|\n| High | P1 | yes |\n"
        self.assertEqual(table(body)[0], [("table_missing", None)])


class Commits(unittest.TestCase):
    def test_good(self):
        self.assertEqual(commits(
            "[NTOS:MM] Free the page table\n\nProblem: it leaked.\n\nWhy: the error path.\n\nHow: free it.",
            "[SHELL] Add the page\n\nfeat: the page lists the adapters.",
            "[DOC] Fix a typo"), [])

    def test_bad_body(self):
        self.assertEqual(commits("[NTOS:MM] Free the page table\n\nThe error path leaked it."), ["commit_body"])

    def test_bad_subject(self):
        self.assertEqual(commits("Address review"), ["commit_subject"])

    def test_ai_trailer_is_kept(self):
        self.assertEqual(commits("[DOC] Fix a typo\n\nCo-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>"), [])
        self.assertEqual(commits("[DOC] Fix a typo\n\nGenerated with [Devin](https://devin.ai)"), [])
        self.assertEqual(commits(
            "[NTOS:MM] Free the page table\n\nProblem: it leaked.\n\nWhy: the error path.\n\nHow: free it.\n\n"
            "Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>"), [])
        self.assertEqual(commits("[NTOS:MM] Free the page table\n\nThe error path leaked it.\n\n"
                                 "Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>"), ["commit_body"])
        self.assertEqual(commits("[DOC] Fix a typo\n\nSigned-off-by: A Person <a@example.org>"), ["commit_body"])

    def test_merge_commit_is_skipped(self):
        result = pr_rules.check_commits([commit("Merge branch 'master' into topic", parents=2)], CONFIG)
        self.assertEqual(result, [])


class FakeGitHub:
    repo = "o/r"
    dry_run = False

    def __init__(self, reviews, fail=()):
        self.reviews = {r["id"]: dict(r) for r in reviews}
        self.fail = list(fail)
        self.calls = []

    def pages(self, path):
        if path == "/repos/o/r/issues/1/comments":
            return iter([{"id": 9, "user": {"login": pr_rules.BOT}, "body": pr_rules.MARKER,
                          "html_url": "https://example/c"}])
        return iter([dict(r) for r in self.reviews.values()])

    def step(self, path, body):
        rid = path.rsplit("/reviews/", 1)[-1].split("/")[0]
        if path == "/graphql":
            return "hide " + body["variables"]["id"] if "minimizeComment" in body["query"] else "read hidden"
        if path.endswith("/dismissals"):
            return "dismiss " + rid
        if "/reviews/" in path:
            return "edit " + rid
        return "review" if path.endswith("/reviews") else "comment"

    def request(self, method, path, body=None):
        step = self.step(path, body)
        self.calls.append(step)
        if step in self.fail:
            self.fail.remove(step)
            raise urllib.error.HTTPError(path, 502, "bad gateway", None, None)
        if step == "read hidden":
            return {"data": {"nodes": [{"id": r["node_id"], "isMinimized": r.get("hidden", False)}
                                       for r in self.reviews.values() if r["node_id"] in body["variables"]["ids"]]}}
        if step.startswith("hide "):
            next(r for r in self.reviews.values() if r["node_id"] == body["variables"]["id"])["hidden"] = True
        elif step.startswith("dismiss "):
            self.reviews[int(step.split()[1])]["state"] = "DISMISSED"
        elif step.startswith("edit "):
            self.reviews[int(step.split()[1])]["body"] = body["body"]
        elif step == "review":
            rid = max(self.reviews, default=0) + 1
            self.reviews[rid] = bot_review("CHANGES_REQUESTED", body["body"], rid)
        return {"id": 9, "html_url": "https://example/c", "data": {}}


def bot_review(state, body, rid=5, login=pr_rules.BOT):
    return {"id": rid, "node_id": "R%d" % rid, "state": state, "body": body, "user": {"login": login}}


class Reviews(unittest.TestCase):
    OLD = "Please fix the points of the [pull request checks](https://example/c)."
    RESOLVED = CONFIG["text"]["dismiss"] + "\n\n" + pr_rules.MARKER
    PASS = TABLE + "\nAI-assisted with Claude."

    def run_apply(self, gh, body):
        pr = {"number": 1, "user": {"login": "someone"}, "author_association": "CONTRIBUTOR"}
        result = pr_rules.evaluate({"title": "[DOC] Fix", "body": body}, CODE, [], CONFIG)
        start = len(gh.calls)
        with contextlib.redirect_stdout(io.StringIO()):
            pr_rules.apply(gh, pr, result, pr_rules.render(pr, result, CONFIG), CONFIG)
        return [c for c in gh.calls[start:] if c != "comment"]

    def assertResolved(self, review):
        self.assertEqual((review["state"], review["body"], review.get("hidden")), ("DISMISSED", self.RESOLVED, True))

    def test_passing_pull_request_resolves_the_change_request(self):
        gh = FakeGitHub([bot_review("CHANGES_REQUESTED", self.OLD)])
        self.assertEqual(self.run_apply(gh, self.PASS), ["read hidden", "dismiss 5", "edit 5", "hide R5"])
        self.assertResolved(gh.reviews[5])
        self.assertEqual(self.run_apply(gh, self.PASS), ["read hidden"])

    def test_dismissed_request_loses_its_old_text(self):
        gh = FakeGitHub([bot_review("DISMISSED", self.OLD)])
        self.assertEqual(self.run_apply(gh, self.PASS), ["read hidden", "edit 5", "hide R5"])
        self.assertResolved(gh.reviews[5])

    def test_failed_dismissal_is_retried(self):
        gh = FakeGitHub([bot_review("CHANGES_REQUESTED", self.OLD)], fail=["dismiss 5"])
        self.assertEqual(self.run_apply(gh, self.PASS), ["read hidden", "dismiss 5", "edit 5", "hide R5"])
        self.assertEqual(gh.reviews[5]["state"], "CHANGES_REQUESTED")
        self.assertEqual(self.run_apply(gh, self.PASS), ["read hidden", "dismiss 5"])
        self.assertResolved(gh.reviews[5])

    def test_failed_edit_is_retried(self):
        gh = FakeGitHub([bot_review("DISMISSED", self.OLD)], fail=["edit 5"])
        self.assertEqual(self.run_apply(gh, self.PASS), ["read hidden", "edit 5", "hide R5"])
        self.assertEqual(self.run_apply(gh, self.PASS), ["read hidden", "edit 5"])
        self.assertResolved(gh.reviews[5])

    def test_failed_hiding_is_retried(self):
        gh = FakeGitHub([bot_review("CHANGES_REQUESTED", self.OLD)], fail=["hide R5"])
        self.run_apply(gh, self.PASS)
        self.assertFalse(gh.reviews[5].get("hidden"))
        self.assertEqual(self.run_apply(gh, self.PASS), ["read hidden", "hide R5"])
        self.assertResolved(gh.reviews[5])

    def test_failed_read_of_hidden_state_hides_again(self):
        gh = FakeGitHub([bot_review("DISMISSED", self.RESOLVED)], fail=["read hidden"])
        gh.reviews[5]["hidden"] = True
        self.assertEqual(self.run_apply(gh, self.PASS), ["read hidden", "hide R5"])
        self.assertResolved(gh.reviews[5])

    def test_new_resolved_text_replaces_the_previous_one(self):
        gh = FakeGitHub([bot_review("DISMISSED", "All checks passed.\n\n" + pr_rules.MARKER)])
        gh.reviews[5]["hidden"] = True
        self.assertEqual(self.run_apply(gh, self.PASS), ["read hidden", "edit 5"])
        self.assertResolved(gh.reviews[5])

    def test_failing_pull_request_keeps_old_requests_and_asks_again(self):
        gh = FakeGitHub([bot_review("DISMISSED", self.OLD)])
        self.assertEqual(self.run_apply(gh, "Fix."), ["review"])
        self.assertEqual(gh.reviews[5]["body"], self.OLD)
        self.assertIn(pr_rules.MARKER, gh.reviews[6]["body"])
        self.assertEqual(self.run_apply(gh, "Fix."), [])
        self.assertEqual(self.run_apply(gh, self.PASS),
                         ["read hidden", "edit 5", "hide R5", "dismiss 6", "edit 6", "hide R6"])
        self.assertResolved(gh.reviews[6])

    def test_reviews_of_other_workflows_are_left_alone(self):
        gh = FakeGitHub([bot_review("DISMISSED", "The preview build failed.", 5),
                         bot_review("CHANGES_REQUESTED", "Please rebase.", 6)])
        self.assertEqual(self.run_apply(gh, self.PASS), [])
        self.assertEqual(self.run_apply(gh, "Fix."), ["review"])

    def test_other_reviewers_are_left_alone(self):
        gh = FakeGitHub([bot_review("CHANGES_REQUESTED", self.OLD, login="lpi")])
        self.assertEqual(self.run_apply(gh, self.PASS), [])


class Comment(unittest.TestCase):
    def pr(self, association):
        return {"number": 1, "title": "[DOC] Fix", "body": "", "user": {"login": "someone"},
                "author_association": association}

    def result(self, body):
        return pr_rules.evaluate({"title": "[DOC] Fix", "body": body}, CODE, [], CONFIG)

    def test_newcomer_gets_thanks_and_welcome(self):
        text = pr_rules.render(self.pr("FIRST_TIME_CONTRIBUTOR"), self.result(TABLE), CONFIG)
        self.assertTrue(text.startswith(pr_rules.MARKER + "\nThanks for the PR, @someone!"))
        self.assertIn("discord.gg", text)
        self.assertIn("matrix.to", text)
        self.assertLess(text.index("Once that's sorted"), text.index("Welcome to LiberNT!"))

    def test_contributor_gets_thanks_only(self):
        text = pr_rules.render(self.pr("CONTRIBUTOR"), self.result(TABLE), CONFIG)
        self.assertIn("Thanks for the PR, @someone!", text)
        self.assertNotIn("discord.gg", text)

    def test_passing_pull_request_says_everything_is_in_order(self):
        text = pr_rules.render(self.pr("CONTRIBUTOR"), self.result(TABLE + "\nAI-assisted with Claude.\n"), CONFIG)
        self.assertEqual(text.splitlines()[1],
                         "Thanks a lot for the PR, @someone, really appreciate the work. Everything's in order:")
        self.assertEqual(text.count(":white_check_mark:"), 4)
        self.assertNotIn(":x:", text)
        self.assertTrue(text.endswith("\nA reviewer will take it from there, they may approve it, "
                                      "request changes, or close the PR."))

    def test_failing_check_names_itself_and_says_what_to_fix(self):
        text = pr_rules.render(self.pr("CONTRIBUTOR"), self.result(TABLE), CONFIG)
        lines = text.splitlines()
        self.assertIn("While waiting on a maintainer, please consider fixing the checks that need attention:", lines[1])
        at = lines.index("- :x: AI use is declared")
        self.assertTrue(lines[at + 1].startswith("  - End the description with an **AI assistance** section"))
        self.assertEqual(text.count(":white_check_mark:"), 3)
        self.assertTrue(text.endswith("\nOnce that's sorted, a reviewer will take it from there, they may approve it, "
                                      "request changes, or close the PR."))

    def test_long_problem_stays_inside_its_check(self):
        text = pr_rules.render(self.pr("CONTRIBUTOR"), self.result("AI-assisted with Claude."), CONFIG)
        lines = text.splitlines()
        at = lines.index("- :x: Test table")
        self.assertTrue(lines[at + 1].startswith("  - This change adds code"))
        self.assertIn("    | Test | Windows 11 | LiberNT before | LiberNT after |", lines)
        end = next(i for i in range(at + 1, len(lines)) if lines[i].startswith("- "))
        self.assertTrue(lines[end].startswith("- :white_check_mark: Commit messages follow"))
        self.assertTrue(all(line.startswith("  ") for line in lines[at + 1:end]))

    def test_maintainer_gets_no_thanks(self):
        text = pr_rules.render(self.pr("MEMBER"), self.result(TABLE), CONFIG)
        self.assertEqual(text.splitlines()[1], "Please consider fixing the checks that need attention:")
        self.assertNotIn("Thanks", text)

    def test_maintainer_gets_no_comment_when_all_pass(self):
        good = self.result(TABLE + "\nAI-assisted with Claude.\n")
        self.assertFalse(pr_rules.failed(good))
        for association in ("OWNER", "MEMBER"):
            self.assertFalse(pr_rules.wanted(self.pr(association), good, None))
            self.assertTrue(pr_rules.wanted(self.pr(association), good, {"body": ""}))
            self.assertTrue(pr_rules.wanted(self.pr(association), self.result(TABLE), None))
            self.assertNotIn("Thanks", pr_rules.render(self.pr(association), self.result(TABLE), CONFIG))
        self.assertTrue(pr_rules.wanted(self.pr("COLLABORATOR"), good, None))

    def test_commit_list_is_capped(self):
        result = pr_rules.evaluate({"title": "[DOC] Fix", "body": TABLE}, [], [commit("Fix")] * 25, CONFIG)
        text = pr_rules.render(self.pr("CONTRIBUTOR"), result, CONFIG)
        self.assertEqual(text.count("the title must start with the component"), pr_rules.COMMITS_SHOWN)
        self.assertIn("15 more commit message problems", text)

    def test_commit_subject_cannot_break_out_of_code(self):
        result = pr_rules.evaluate({"title": "[DOC] Fix", "body": TABLE},
                                   [], [commit("x` @everyone `y")], CONFIG)
        text = pr_rules.render(self.pr("CONTRIBUTOR"), result, CONFIG)
        self.assertIn("`x' @everyone 'y`", text)


if __name__ == "__main__":
    unittest.main()
