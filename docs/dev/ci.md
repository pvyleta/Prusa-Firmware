# CI, reviews and repository settings

What the workflows in `.github/workflows/` do is in their own comments and in `AGENTS.md` ("Git workflow"). This
page holds what is not obvious from them.

- **The daily build's flags are written in four workflows**: `build.yml`, `sim-tests.yml`, `pr-size.yml` and
  `sonar.yml`. Change them together.
- **Size numbers for a pull request** come from the comment `pr-size.yml` posts (MK3S_MULTILANG with the daily and
  the default options, merge commit against its base), not from a local build. It runs only when firmware,
  language or build files change and is not a required check.
- **`sim-tests.yml` splits the MK404 runs** over five `sim-run` jobs; the required job `sim-firmware` checks their
  results. The `COST` table in `sim_tests.py` balances the parts: update it when adding a long run. CI runners are
  1.5 to 2 times slower than a developer machine, unevenly, so a test near a time limit can fail only there.
- **Required checks:** `sim-core`, `sim-firmware`, `claude-review`, `coderabbit-wait`. Rulesets, secrets, Pages,
  the repository description, tags and releases cannot be changed from a cloud session: they need the owner.
- **Third-party actions that are not verified do not start** on this repository (a run ends in `startup_failure`).
  Post comments with `gh api` instead.
- **CodeRabbit** reviews only when asked while the repository has fewer than 10 stars; `coderabbit.yml` asks with
  the owner's token (secret `CODERABBIT_TRIGGER_TOKEN`; if requests start failing, the token has expired). Its
  free limit is about one review an hour and at most 100 files a review. A failed request lets `coderabbit-wait`
  pass on purpose.
- **Conflicts:** `pr-conflicts.yml` runs on pushes to the base, dispatches itself on the default branch and pushes
  the resolution with the Claude app's token, so that CI runs on it. A pull request it labelled `conflict` is not
  retried.
- **`cla.yml`** sets the status `CLA` on pull requests of others than the owner
  ([decision 37](decisions/0037-contributors-agree-to-a-cla.md)). Anybody can start it, so its token must stay limited
  to `statuses: write` (`pull-requests: write` could approve), and it must never check out a pull request's code.
- **GitHub blocks `pull_request_target`** by default in public repositories; the run ends in `startup_failure`. An
  Actions policy (Settings > Actions > Policies) allows it for `cla.yml` only. The policy names the file and lists the
  events it may use, so renaming `cla.yml` or giving it another event needs the policy changed too, by the owner.
- **SonarQube Cloud** (`sonar.yml`, project `pvyleta_Prusa-Firmware`): analyses `Firmware/` with the compile
  commands of the daily build, without a secret. The rule about `volatile` in C++20 is ignored on purpose, and
  coverage is excluded so that the built-in quality gate can pass.
- **Known flakes, each seen once:** parallel `cmake` configures racing on generated files ("unknown target
  MK3S_ENGLISH"), and `apt` downloads taking the whole 30 minutes of a `sim-run`. Re-running the failed jobs fixed
  both.
- **The simulator patches** (`ci/mk404-*.patch`, `ci/simavr-*.patch`) stay until upstream takes the fixes
  (fork issues 85 to 87; EEPROM time, UART overrun and interrupts-off time were not offered yet).
