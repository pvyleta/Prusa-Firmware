# 20. CodeRabbit reviews as an advisor

- **Status:** Accepted; amends [ADR 3](0003-every-change-merges-through-a-gate.md)
- **Date:** 2026-12-23
- **Decided by:** Owner

## Context

A second, independent reviewer finds things the Claude review misses. CodeRabbit's free plan allows about one review
an hour, shared with the owner's other project.

## Decision

CodeRabbit reviews every pull request into `MK3`. Its threads must be answered and resolved; its approval is not
required. The required check `coderabbit-wait` holds the merge until the review is done, the limit is hit or 15
minutes have passed. A nightly run has it review what merged without a review and fixes what is worth fixing.

## Consequences

Its summary into the pull request description is off, because the Claude review reads the description as the owner's
words.
