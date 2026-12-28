# 37. Contributors agree to a CLA on their pull request

- **Status:** Accepted
- **Date:** 2026-12-28
- **Decided by:** Owner (that there is a check); the assistant chose its form

## Context

The owner asked for a CLA (Contributor License Agreement) check on all their public repositories, for pull requests of
everybody else, preferably something simple from GitHub itself. GitHub has none. The ready-made action
(`contributor-assistant/github-action`) is archived, and cla-assistant.io, the service Renode uses, is a third party
that needs access to the repositories and keeps the signatures.

## Decision

The workflow `cla.yml` sets the commit status `CLA`: red until the pull request's author posts the agreed sentence as
a comment, then green. The text is in [CLA.md](../../../CLA.md). It leaves the copyright with the author and lets the
owner relicense the contribution. Pull requests of the owner and of bots are skipped.

## Consequences

The author agrees once per pull request, and the comment and the status, which nobody can edit or delete, are the only
record. The status is not a required check: only the owner can merge, and a skipped pull request has no `CLA` status
to wait for. Anybody can start the workflow, so its token can only set a status, not comment or approve, and it never
checks out or runs a pull request's code.
