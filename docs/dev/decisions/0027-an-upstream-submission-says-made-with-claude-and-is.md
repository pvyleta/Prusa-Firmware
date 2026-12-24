# 27. An upstream submission says "Made with Claude" and is short

- **Status:** Accepted
- **Date:** 2026-12-19
- **Decided by:** Owner

## Context

Fixes for simavr, MK404 and GCC are sent upstream under the owner's name.

## Decision

Every pull request, issue or bug report sent upstream says plainly that it was made with Claude, and holds only what a
reviewer needs: the bug, the fix, the test. The owner sees the draft first. GCC bug 129696 carries no note, because
the owner reviewed it himself.

## Consequences

Upstream's own contribution rules are followed. Cloud sessions cannot open pull requests on other people's
repositories.
