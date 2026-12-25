# 30. Decisions and lasting knowledge are kept in the repository

- **Status:** Accepted
- **Date:** 2026-12-24
- **Decided by:** Owner

## Context

Until now decisions, measurements and simulator know-how lived in the agents' private notes: about fifty files written
as a log, many entries superseded, the index loaded into every session.

## Decision

Decisions are records in this folder. How things are now is in the reference pages of `docs/dev/`; what was tried and
dropped is in `dead-ends.md`. Private notes keep only what changes daily or is private: what is on the printer, who
has the USB port, paths on the owner's PC. `AGENTS.md` says where new knowledge goes and how large a page may grow.

## Consequences

A session reads `docs/dev/README.md` and searches the rest instead of loading it. Detail and history stay in the
issues and pull requests, linked by number.
