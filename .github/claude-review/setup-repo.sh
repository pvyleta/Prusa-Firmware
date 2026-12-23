#!/bin/bash
# One-time repository settings for the merge gate, run by the owner (an agent's token cannot change them).
# Needs gh logged in as the owner. Safe to run again: it updates the ruleset if it exists.
#
#   1. Install the Claude GitHub App on the repository (https://github.com/apps/claude).
#   2. claude setup-token, then: gh secret set CLAUDE_CODE_OAUTH_TOKEN -R pvyleta/Prusa-Firmware
#   3. bash .github/claude-review/setup-repo.sh
set -euo pipefail
R=${REPO:-pvyleta/Prusa-Firmware}

# squash (and merge commits for upstream merges), auto-merge, delete merged branches
gh api -X PATCH "repos/$R" -F allow_squash_merge=true -F allow_merge_commit=true -F allow_rebase_merge=false \
  -F allow_auto_merge=true -F delete_branch_on_merge=true --jq '"auto-merge: \(.allow_auto_merge)"'
# the Claude review approves as github-actions[bot]; the default token permission is left as it is (ci-build's
# release step relies on it)
gh api -X PUT "repos/$R/actions/permissions/workflow" -F can_approve_pull_request_reviews=true

ruleset=$(cat <<'JSON'
{
  "name": "merge gate",
  "target": "branch",
  "enforcement": "active",
  "conditions": {"ref_name": {"include": ["refs/heads/MK3", "refs/heads/claude/project-thread-pkweh9"], "exclude": []}},
  "bypass_actors": [{"actor_id": 5, "actor_type": "RepositoryRole", "bypass_mode": "pull_request"}],
  "rules": [
    {"type": "deletion"},
    {"type": "non_fast_forward"},
    {"type": "pull_request", "parameters": {
      "required_approving_review_count": 1,
      "dismiss_stale_reviews_on_push": true,
      "require_code_owner_review": false,
      "require_last_push_approval": false,
      "required_review_thread_resolution": true,
      "allowed_merge_methods": ["squash", "merge"]}},
    {"type": "required_status_checks", "parameters": {
      "strict_required_status_checks_policy": false,
      "required_status_checks": [
        {"context": "claude-review", "integration_id": 15368},
        {"context": "coderabbit-wait", "integration_id": 15368},
        {"context": "sim-core", "integration_id": 15368},
        {"context": "sim-firmware", "integration_id": 15368}]}}
  ]
}
JSON
)
id=$(gh api "repos/$R/rulesets" --jq '.[] | select(.name == "merge gate") | .id')
if [ -n "$id" ]; then
  echo "$ruleset" | gh api -X PUT "repos/$R/rulesets/$id" --input - --jq '"ruleset updated: \(.id)"'
else
  echo "$ruleset" | gh api -X POST "repos/$R/rulesets" --input - --jq '"ruleset created: \(.id)"'
fi
