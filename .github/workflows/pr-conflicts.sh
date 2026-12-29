#!/usr/bin/env bash
# Finds open pull requests that GitHub cannot merge into their base branch. GitHub sends no event when a pull request
# becomes conflicted, so the workflow pr-conflicts.yml runs this after every push.
#
#   pr-conflicts.sh branch <branch>     every open pull request into or from <branch>
#   pr-conflicts.sh pr <number>         one pull request
#   pr-conflicts.sh flag <number> TEXT  label <number> and comment TEXT, so that whoever owns it hears about it
#
# branch and pr take the label off a pull request that merges cleanly again. A conflicted one that is not labelled yet
# goes to the resolve job when it comes from this repository and its owner (RESOLVE=1), and is flagged otherwise. A
# labelled one is left to its owner: the resolve job already failed on it, or could not try.
# GitHub computes mergeability in the background after a push, so an unknown state is asked again for a while.
# Needs GH_TOKEN and GITHUB_REPOSITORY; writes resolve=<JSON list> to GITHUB_OUTPUT when set. DRY_RUN=1 changes nothing.
set -euo pipefail

LABEL=conflict
MARKER='<!-- pr-conflicts -->'
TRIES=${TRIES:-20}
WAIT=${WAIT:-15}
repo=${GITHUB_REPOSITORY:?}
to_resolve=()

run() {
  if [[ ${DRY_RUN:-} == 1 ]]; then echo "  dry run: $*"; else "$@" >/dev/null; fi
}

flag() {
  local pr=$1 text=$2
  gh api "repos/$repo/labels/$LABEL" >/dev/null 2>&1 ||
    run gh api -X POST "repos/$repo/labels" -f name="$LABEL" -f color=b60205 \
      -f description="Conflicts with its base branch: merge the base in" || true
  # The comment first: a labelled pull request is not looked at again, so a label without its comment tells nobody.
  run gh api -X POST "repos/$repo/issues/$pr/comments" -f body="$MARKER
$text"
  run gh api -X POST "repos/$repo/issues/$pr/labels" -f "labels[]=$LABEL"
}

# Prints "<mergeable> <labelled> <ours> <base ref>" once GitHub knows whether the pull request merges, with mergeable
# "unknown" after TRIES attempts. ours is true for a pull request from this repository by its owner.
# shellcheck disable=SC2016 # $l and $r are jq variables
pr_state() {
  local pr=$1 i json filter
  filter='"\(if .mergeable == null then "unknown" else .mergeable end) \([.labels[].name] | index($l) != null) '
  filter+='\(.head.repo.full_name == $r and .author_association == "OWNER") \(.base.ref)"'
  for ((i = 1; i <= TRIES; i++)); do
    json=$(gh api "repos/$repo/pulls/$pr") || return # set -e does not reach into a command substitution
    if [[ $(jq -r .state <<<"$json") != open ]]; then echo closed; return; fi
    [[ $(jq -r .mergeable <<<"$json") != null ]] && break
    ((i < TRIES)) && sleep "$WAIT"
  done
  jq -r --arg l "$LABEL" --arg r "$repo" "$filter" <<<"$json"
}

check_pr() {
  local pr=$1 state mergeable labelled ours base
  state=$(pr_state "$pr")
  read -r mergeable labelled ours base <<<"$state"
  echo "#$pr: mergeable=$mergeable labelled=${labelled:-} ours=${ours:-} base=${base:-}"
  case $mergeable in
    false)
      [[ $labelled == true ]] && return
      if [[ ${RESOLVE:-} == 1 && $ours == true ]]; then
        to_resolve+=("$pr")
      else
        flag "$pr" "This pull request conflicts with \`$base\`: GitHub cannot merge it. Merge \`$base\` into the branch, resolve the conflicts and push. The \`$LABEL\` label comes off once it merges cleanly."
      fi
      ;;
    true)
      [[ $labelled == true ]] || return 0
      run gh api -X DELETE "repos/$repo/issues/$pr/labels/$LABEL" || true
      ;;
    unknown)
      echo "::warning::#$pr: GitHub did not work out in time whether it merges; the next push checks it again."
      ;;
  esac
}

case ${1:-} in
  branch)
    branch=${2:?branch}
    prs=()
    for query in "base=$branch" "head=${repo%%/*}:$branch"; do
      for ((page = 1; ; page++)); do
        batch=$(gh api "repos/$repo/pulls?state=open&$query&per_page=100&page=$page" --jq '.[].number')
        [[ -n $batch ]] || break
        mapfile -t -O "${#prs[@]}" prs <<<"$batch"
      done
    done
    echo "${#prs[@]} open pull request(s) into or from $branch"
    for pr in "${prs[@]}"; do check_pr "$pr"; done
    ;;
  pr) check_pr "${2:?number}" ;;
  flag) flag "${2:?number}" "${3:?text}"; exit ;;
  *) echo "usage: $0 branch <branch> | pr <number> | flag <number> <text>" >&2; exit 2 ;;
esac

list=$(printf '%s\n' "${to_resolve[@]}" | jq -Rsc 'split("\n") | map(select(. != "") | tonumber)')
echo "to resolve: $list"
[[ -n ${GITHUB_OUTPUT:-} ]] && echo "resolve=$list" >>"$GITHUB_OUTPUT"
exit 0
