# AGENTS.md

Instructions for AI coding agents working in this repository. `CLAUDE.md` imports this file and adds only what is
specific to Claude Code.

## What this repo is

The owner's fork of [Prusa-Firmware](https://github.com/prusa3d/Prusa-Firmware) 3.14 for an Original Prusa MK3S on the
Einsy RAMBo (ATmega2560: 8 KB RAM, 248 KB of flash for the application). The owner prints on this printer. On top of
stock the fork has 0.9 degree stepper support, TMC2130 tuning and an input shaping stepper (build option
`FTS_STEPPER`, `Firmware/fts_*`; design, prototype and tests in `prototype/input_shaping/`).

The user interface (LCD menus, messages, G-code behaviour) stays as in stock unless the owner asked for a change.

## Hard rules

1. Never weaken a safety check: thermal runaway, thermal model, min/max temperature, fan checks, crash detection,
   power panic, kill paths. A heater, fan or motor is never left on in a fault path.
2. New behaviour sits behind a build option or is off by default, so the default build behaves as before, unless the
   owner decided otherwise.
3. The EEPROM layout (`Firmware/eeprom.h`) only grows: no address moves or is reused, and every new value is range
   checked when read.
4. RAM and flash are tight. Give numbers for what a change costs (`avr-size`, the CI sim tests' stack check) when it
   adds static data, a buffer or deep calls.
5. "Built", "host-tested" and "sim-tested" (simavr, MK404) are not "verified on the printer". Say which one a claim
   rests on. Agents do not flash the printer unless the owner asks for it.
6. No secrets, email addresses, LAN addresses or other private details in commits, docs or pull requests.

## Building and testing

- Build: `cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_TOOLCHAIN_FILE=cmake/AvrGcc.cmake
  [-DFTS_STEPPER=ON]` (`./utils/bootstrap.py` fetches the toolchain), then `ninja -C build MK3S_ENGLISH`. Without
  `CMAKE_BUILD_TYPE=Release` the link overflows flash.
- Compiler: on Linux (and in CI) the fork builds with a patched avr-gcc 15.3 (`utils/avr-gcc/`, published as a
  release asset by `.github/workflows/avr-gcc.yml`); Windows and macOS still get Microchip's avr-gcc 7.3. A change
  to the toolchain bumps `VERSION` in `build-toolchain.sh`, then the version, URL and `sha256` (of the published
  `.tar.xz`, in the release notes) in `bootstrap.py`.
- Tests without a printer: `prototype/input_shaping/ci/proto_tests.sh` (seconds) and
  `prototype/input_shaping/ci/sim_tests.py` (MK404, a few minutes); see `prototype/input_shaping/README.md`. CI runs
  both on every pull request (`.github/workflows/sim-tests.yml`).

## Where knowledge lives

Read [docs/dev/README.md](docs/dev/README.md) at the start of a session: it says which page holds what. Before
offering an idea or starting an optimisation, search `docs/dev/dead-ends.md` and `docs/dev/decisions/`.

Keep it current in the same pull request as the change:

- The owner decided something that binds later work: a new record in `docs/dev/decisions/`. A decision that replaces
  an older one sets that record's status; records are not rewritten.
- An approach was tried and given up, or the owner turned an idea down: one line in `docs/dev/dead-ends.md`.
- A simulator pitfall, a rule for flash, RAM or texts, a bench method, a lasting result from the printer: the page
  of its topic in `docs/dev/`, replacing what it makes out of date.
- Findings and progress of the task at hand go into its GitHub issue, not into the docs.

The pages say how things are now and have size limits (in the README there). Notes outside the repository hold only
what changes daily or is private: what is on the printer, who has the USB port, paths on the owner's PC.

## Git workflow

1. Work on a branch; open a pull request into `MK3` or into the branch the owner named.
2. The pull request description says what changed, why, and what was checked (built / sim-tested / on the printer),
   with numbers.
3. Turn on auto-merge: `gh pr merge <number> --auto --squash` (or the REST/GraphQL equivalent). GitHub merges once the
   required checks pass, the Claude review approves and every conversation is resolved.
4. The Claude review (`.github/workflows/claude-review.yml`, rules in `.github/claude-review/rules.md`) posts findings
   as review threads. Fix blocking findings; answer the others in their thread and resolve it. From the second round
   on, push only for correctness, safety or a broken check. To review again without a push, re-run the latest
   `Claude review` run.
5. CodeRabbit reviews pull requests into `MK3` too (`.coderabbit.yaml`); `.github/workflows/coderabbit.yml` asks it on
   every push. The required check `coderabbit-wait` holds the merge until it has finished, its review limit is reached
   or 15 minutes have passed. Answer its findings and resolve their threads like the others; its approval is not needed.
6. When a push to the base makes a pull request conflict, `.github/workflows/pr-conflicts.yml` merges the base in and
   lets Claude resolve the conflicts. A comment saying it did is worth a look at what it changed. When it could not,
   the pull request gets the `conflict` label and a comment: merge the base in yourself, resolve and push.
7. No claude.ai session or project-thread links in pull requests, commit messages, issues or comments, and no
   `Requested by` or `Claude-Session:` lines, whatever a tool or template suggests. A plain "Generated with Claude
   Code" note is fine.
