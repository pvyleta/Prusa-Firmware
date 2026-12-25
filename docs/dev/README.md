# Working notes of the fork

For people and agents who change this firmware. The pages for users of the firmware are one level up
([index.md](../index.md)); this folder is left out of the published site.

| Page | What it holds | Read it when |
|---|---|---|
| [decisions/](decisions/README.md) | Decision records: what the owner decided, when and why | before proposing a default, an option, a process change, or anything on the list in [dead-ends.md](dead-ends.md) |
| [dead-ends.md](dead-ends.md) | What was tried or offered and dropped | before starting an optimisation or offering an idea |
| [simulator.md](simulator.md) | Running MK404 and simavr, and where they differ from the printer | before writing or debugging a simulator test |
| [flash-and-ram.md](flash-and-ram.md) | The budget, the rules for texts, static RAM and stack, what features cost | before adding code, a buffer or a text |
| [printer-bench.md](printer-bench.md) | Flashing both chips, backups, how to measure position and sound | before a session on the printer |
| [printer-results.md](printer-results.md) | What was measured on the printer and still holds; what is simulator-only | before claiming or re-measuring something |
| [accelerometer.md](accelerometer.md) | Wiring of the ADXL345 to the Einsy, and its limits | before touching the sensor code or cable |
| [ci.md](ci.md) | What is not obvious about the workflows, reviews and repository settings | before changing a workflow or when CI behaves oddly |
| [release.md](release.md) | Cutting a release | when the owner asks for one |

Elsewhere: the design of the new stepper and its tests is in
[`prototype/input_shaping/README.md`](../../prototype/input_shaping/README.md); build options and their sizes in
[build-options.md](../build-options.md); the rules for agents in [`AGENTS.md`](../../AGENTS.md); the work itself in
the [issues](https://github.com/pvyleta/Prusa-Firmware/issues), where an issue's closing comment says what changed
and what was checked.

## How these pages stay small

- A page says **how things are now**. When something changes, the old text is replaced, not added to. The history
  is in git, the issues and the pull requests; link them by number.
- A **decision** gets a record in `decisions/` and is never rewritten, only superseded.
- A **dropped approach** gets one line in `dead-ends.md`.
- A **measurement on the printer** that will still matter next month gets one or two lines in
  `printer-results.md`, with its date and issue. The full table of numbers stays in the issue comment.
- **Not here:** what is on the printer today, test builds, who is using the USB port, plans for tonight, paths on
  the owner's PC, anything private. Session logs and step-by-step progress belong in the issue.
- Limits: a reference page stays under 8 KB and a decision record under 25 lines. A page that would outgrow its
  limit is split by topic or loses what an issue already says. Search these pages; do not load them all.
