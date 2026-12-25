# 10. Work is tracked in GitHub issues with a priority label and the issue's own status

- **Status:** Accepted
- **Date:** 2026-12-20
- **Decided by:** Owner

## Context

Work was tracked in chat threads and private notes. A project board was made and deleted on the owner's request, and
an "in progress" label was rejected.

## Decision

Code and bug work has an issue. Every issue gets one of `p1` (important), `p2` (normal), `p3` (shelved). Its state is
the issue's native status (Backlog, Todo, In progress, In review). A pull request says `Fixes #n` or `Part of #n`;
findings and partial results go into issue comments; the closing comment says what merged and what was checked where.
An issue is closed as not planned only on the owner's word.

## Consequences

Labels `enhancement` and `shelved` do not exist. Quick questions need no issue.
