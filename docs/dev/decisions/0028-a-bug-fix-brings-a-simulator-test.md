# 28. A bug fix brings a simulator test, and tests run on the daily build

- **Status:** Accepted
- **Date:** 2026-12-23
- **Decided by:** Owner

## Context

The deep review of 2026-12-23 found its two real bugs not by reading code but by running existing tests on the daily
build and by a stack analysis: crash and power panic had only been tested on a plainer build.

## Decision

Every bug fix adds a regression test to CI (`ci/sim_tests.py` or `ci/proto_tests.sh`) in the same pull request, one
that fails without the fix. Tests of behaviour run on the daily build, not only on the simplest one. Simple changes
(conflicts, docs, trivial fixes) skip the local simulator run and let CI do it.

## Consequences

A static stack check runs in CI (`ci/stack_check.py`).
