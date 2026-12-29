"""Tests of .github/workflows/pr-conflicts.sh with a fake gh: a failed request must not pass as "nothing to do".

Run: python3 -m unittest discover -s .github/pr-conflicts -p "test_pr_conflicts.py"
"""
import json
import os
import pathlib
import subprocess
import tempfile
import unittest

SCRIPT = pathlib.Path(__file__).resolve().parents[1] / "workflows" / "pr-conflicts.sh"

# Logs every call; one whose arguments contain $FAIL fails. A list request gives pull request 7 on its first page.
FAKE_GH = """#!/usr/bin/env bash
echo "$*" | head -1 >>"$LOG"
[[ -n "$FAIL" && "$*" == *"$FAIL"* ]] && { echo "gh: HTTP 502" >&2; exit 1; }
case "$*" in
  *"state=open&base="*"&page=1 "*) echo 7 ;;
  *"/pulls/7") echo "$PR_JSON" ;;
esac
exit 0
"""


def pull(mergeable, labels=()):
    return {"state": "open", "mergeable": mergeable, "labels": [{"name": name} for name in labels],
            "head": {"repo": {"full_name": "someone/fork"}}, "base": {"ref": "MK3"}, "author_association": "NONE"}


class PrConflicts(unittest.TestCase):
    def run_script(self, *args, fail="", pr=None):
        with tempfile.TemporaryDirectory() as tmp:
            gh, log = pathlib.Path(tmp, "gh"), pathlib.Path(tmp, "log")
            gh.write_text(FAKE_GH)
            gh.chmod(0o755)
            log.touch()
            env = {**os.environ, "PATH": f"{tmp}:{os.environ['PATH']}", "LOG": str(log), "FAIL": fail, "TRIES": "1",
                   "PR_JSON": json.dumps(pr or pull(True)), "GITHUB_REPOSITORY": "o/r", "GITHUB_OUTPUT": "",
                   "RESOLVE": "", "DRY_RUN": ""}
            done = subprocess.run(["bash", SCRIPT, *args], env=env, capture_output=True, text=True)
            return done, log.read_text()

    def test_clean_pull_request_loses_its_label(self):
        done, log = self.run_script("branch", "MK3", pr=pull(True, ["conflict"]))
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertIn("1 open pull request(s)", done.stdout)
        self.assertIn("-X DELETE repos/o/r/issues/7/labels/conflict", log)

    def test_conflict_is_flagged_comment_first(self):
        done, log = self.run_script("pr", "7", pr=pull(False))
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertIn("issues/7/labels", log)
        self.assertLess(log.index("issues/7/comments"), log.index("issues/7/labels"))

    def test_failed_comment_sets_no_label(self):
        done, log = self.run_script("pr", "7", fail="issues/7/comments", pr=pull(False))
        self.assertNotEqual(done.returncode, 0)
        self.assertNotIn("issues/7/labels", log)

    def test_failed_list_fails_the_run(self):
        self.assertNotEqual(self.run_script("branch", "MK3", fail="state=open")[0].returncode, 0)

    def test_failed_later_page_fails_the_run(self):
        self.assertNotEqual(self.run_script("branch", "MK3", fail="&page=2")[0].returncode, 0)

    def test_failed_state_fails_the_run(self):
        self.assertNotEqual(self.run_script("pr", "7", fail="pulls/7")[0].returncode, 0)


if __name__ == "__main__":
    unittest.main()
