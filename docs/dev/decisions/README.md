# Decision records

One file per decision, with the reasons for it. A record says what was decided at its date and is not rewritten when
things change: a later decision that replaces it sets its status to **Superseded by** the new record, and one that
changes part of it to **Accepted; amended by**. What is true now is in the reference pages of
[`docs/dev/`](../README.md); what was tried and dropped, in [dead-ends.md](../dead-ends.md).

"Owner" is the repository's owner, who prints on the printer this fork is made for.

## Adding a record

1. Write one when the owner decides something that will still bind work a month from now: a goal, a default, a rule
   of the process, a design chosen over another, a thing not to do. A bug fix, a measurement or a tuning value is not
   a decision.
2. Take the next number and the file name `NNNN-short-title.md`. Keep the parts below, in plain sentences and with
   absolute dates, in at most 25 lines. Detail belongs in the issue or the pull request: link it by number.
3. If it replaces or changes an earlier record, change only that record's status line, and name it in the new Context.
4. Add a row to the index.

```
# N. Title

- **Status:** Accepted | Superseded by [ADR M](...) | Accepted; amended by [ADR M](...)
- **Date:** YYYY-MM-DD
- **Decided by:** Owner | Owner and assistant

## Context
## Decision
## Consequences
```

Records 1 to 29 were written on 2026-12-24 from the notes of the sessions that did the work, with the date of each
decision as noted there.

## Index

| ADR | Decision | Status | Date |
|---|---|---|---|
| [1](0001-input-shaping-by-improving-the-stock-firmware-klipper-is.md) | Input shaping by improving the stock firmware; Klipper is the fallback | Accepted | 2026-12-18 |
| [2](0002-the-new-stepper-sits-behind-a-build-option.md) | The new stepper sits behind a build option; the default build is stock | Accepted | 2026-12-18 |
| [3](0003-every-change-merges-through-a-gate.md) | Every change merges through a gate: Claude review, simulator tests, auto-merge | Accepted; amended by [ADR 20](0020-coderabbit-reviews-as-an-advisor.md) | 2026-12-18 |
| [4](0004-no-feature-is-removed-from-the-firmware-just-to.md) | No feature is removed from the firmware just to save flash | Accepted | 2026-12-19 |
| [5](0005-linux-and-ci-build-with-a-patched-avr-gcc.md) | Linux and CI build with a patched avr-gcc 15.3 | Accepted | 2026-12-19 |
| [6](0006-pressure-advance-is-computed-in-the-step-generator.md) | Pressure advance is computed in the step generator, not ported from Linear Advance 1.5 | Accepted; amended by [ADR 18](0018-linear-advance-is-removed-from-input-shaping-builds.md) | 2026-12-19 |
| [7](0007-steps-are-placed-at-their-exact-time.md) | Steps are placed at their exact time (event stepping) | Accepted; the older variants are deleted by [ADR 24](0024-all-input-shaping-builds-home-on-the-new-stepper.md) | 2026-12-19 |
| [8](0008-motor-driver-settings-normal-mode-constant-torque-linearity-25.md) | Motor driver settings: normal mode, constant-torque linearity 25, currents X16 Y20 | Accepted; amended by [ADR 40](0040-x-19-and-y-24-for-nearly-stock-torque.md) | 2026-12-19 |
| [9](0009-the-daily-build-is-the-only-released-build.md) | The daily build is the owner's build and the only released one | Accepted | 2026-12-23 |
| [10](0010-work-is-tracked-in-github-issues-with-a-priority.md) | Work is tracked in GitHub issues with a priority label and the issue's own status | Accepted | 2026-12-20 |
| [11](0011-resonance-calibration-runs-on-the-printer-one-adxl345-software.md) | Resonance calibration runs on the printer: one ADXL345, software I2C, MZV only | Accepted | 2026-12-19 |
| [12](0012-tone-cancelling-is-on-by-default-on-x-and-y.md) | Tone cancelling is on by default on X and Y, off on Z | Accepted; amended by [ADR 31](0031-z-tone-cancelling-is-on-below-14-mm-s.md) | 2026-12-20 |
| [13](0013-junction-deviation-is-on-by-default.md) | Junction deviation is on by default | Accepted | 2026-12-20 |
| [14](0014-g2-g3-arcs-are-cut-by-chord-error-limited.md) | G2/G3 arcs are cut by chord error, limited by what the CPU can plan | Accepted | 2026-12-20 |
| [15](0015-z-moves-at-up-to-16-mm-s-and.md) | Z moves at up to 16 mm/s, and homing respects M203 | Accepted | 2026-12-20 |
| [16](0016-the-fork-is-called-mk3-5ish-and-a-release.md) | The fork is called MK3.5ish and a release has one firmware | Accepted | 2026-12-20 |
| [17](0017-the-slicer-profile-is-prusaslicer-s-stock-mk3-5.md) | The slicer profile is PrusaSlicer's stock MK3.5 profile; G-code for MK3S and MK3.5 both print | Accepted | 2026-12-20 |
| [18](0018-linear-advance-is-removed-from-input-shaping-builds.md) | Linear Advance is removed from input shaping builds | Accepted | 2026-12-23 |
| [19](0019-all-texts-live-in-the-external-flash.md) | All texts live in the external flash, in every language | Accepted | 2026-12-23 |
| [20](0020-coderabbit-reviews-as-an-advisor.md) | CodeRabbit reviews as an advisor | Accepted; amends [ADR 3](0003-every-change-merges-through-a-gate.md) | 2026-12-23 |
| [21](0021-the-mmu-stays-out-of-the-daily-build.md) | The MMU stays out of the daily build | Accepted | 2026-12-23 |
| [22](0022-from-upstream-s-open-pull-requests-only-two-were.md) | From upstream's open pull requests only two were taken | Accepted | 2026-12-23 |
| [23](0023-binary-g-code-is-converted-on-the-printer.md) | Binary G-code is converted on the printer | Accepted | 2026-12-24 |
| [24](0024-all-input-shaping-builds-home-on-the-new-stepper.md) | All input shaping builds home and probe on the new stepper; the stock firmware stays as the reference | Accepted; landed with pull request 256 (power panic passed on the printer with `FAST_POWER_PANIC` and a cold nozzle, issue 266) | 2026-12-24 |
| [25](0025-the-hotend-heater-follows-the-print-fan-feed-forward.md) | The hotend heater follows the print fan (feed-forward), at half the model's prediction | Accepted | 2026-12-23 |
| [26](0026-safety-and-fault-texts-and-eeprom-defaults-stay-in.md) | Safety and fault texts and EEPROM defaults stay in the main flash | Accepted | 2026-12-24 |
| [27](0027-an-upstream-submission-says-made-with-claude-and-is.md) | An upstream submission says "Made with Claude" and is short | Accepted | 2026-12-19 |
| [28](0028-a-bug-fix-brings-a-simulator-test.md) | A bug fix brings a simulator test, and tests run on the daily build | Accepted | 2026-12-23 |
| [29](0029-sound-is-judged-as-people-hear-it.md) | Sound is judged as people hear it | Accepted | 2026-12-24 |
| [30](0030-decisions-and-lasting-knowledge-are-kept-in-the-repository.md) | Decisions and lasting knowledge are kept in the repository | Accepted | 2026-12-24 |
| [31](0031-z-tone-cancelling-is-on-below-14-mm-s.md) | Z tone cancelling is on by default, below 14 mm/s | Accepted; amends [ADR 12](0012-tone-cancelling-is-on-by-default-on-x-and-y.md) | 2026-12-25 |
| [32](0032-self-tuning-homing-is-on-in-the-daily-build.md) | Self-tuning X/Y homing is on in the daily build | Accepted | 2026-12-25 |
| [33](0033-a-power-panic-cuts-the-power-use-then-saves-to-the.md) | A power panic cuts the power use, then saves to the external flash, then lifts | Accepted | 2026-12-25 |
| [34](0034-test-only-serial-messages-stay-out-of-the-daily.md) | Test-only serial messages stay out of the daily build | Accepted | 2026-12-25 |
| [35](0035-the-printer-is-not-backed-up-before-flashing.md) | The printer is not backed up before flashing | Accepted | 2026-12-25 |
| [36](0036-first-layer-calibration-prints-stripes-and-patches.md) | First layer calibration prints stripes and patches from left to right, and the knob ends it | Accepted | 2026-12-25 |
| [37](0037-contributors-agree-to-a-cla.md) | Contributors agree to a CLA on their pull request | Accepted | 2026-12-28 |
| [38](0038-y-runs-at-current-22.md) | Y runs at current 22 by default | Superseded by [ADR 40](0040-x-19-and-y-24-for-nearly-stock-torque.md) | 2026-12-30 |
| [39](0039-x-runs-at-current-18.md) | X runs at current 18 by default, E stays at 30 | Superseded by [ADR 40](0040-x-19-and-y-24-for-nearly-stock-torque.md) | 2026-12-30 |
| [40](0040-x-19-and-y-24-for-nearly-stock-torque.md) | X runs at 19 and Y at 24, for about 5 % less torque than stock motors | Accepted; amends [ADR 8](0008-motor-driver-settings-normal-mode-constant-torque-linearity-25.md) | 2026-12-30 |
