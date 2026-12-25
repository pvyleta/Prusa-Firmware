# 3. Every change merges through a gate: Claude review, simulator tests, auto-merge

- **Status:** Accepted; amended by [ADR 20](0020-coderabbit-reviews-as-an-advisor.md)
- **Date:** 2026-12-18
- **Decided by:** Owner

## Context

Many agent sessions change the firmware in parallel and the owner does not read every diff. The owner's espresso
machine project had a working merge gate.

## Decision

Nothing is pushed to `MK3` directly. A pull request merges by auto-merge (squash) once the required checks pass
(`sim-core`, `sim-firmware`, the Claude review, `coderabbit-wait`) and every review thread is resolved. Nobody merges
past the gate, and agents do not ask the owner to review.

## Consequences

Rulesets, secrets and repository settings can only be changed by the owner. A change of the gate itself goes through
the gate.
