# Cutting a release

What a release is and how it is named: [ADR 16](decisions/0016-the-fork-is-called-mk3-5ish-and-a-release.md) and
[ADR 9](decisions/0009-the-daily-build-is-the-only-released-build.md). A release is public and happens only when the
owner asks for it; each public step (tag, publish, delete) needs his own words.

1. Bump the version in `Firmware/Configuration.h` (`FW_MAJOR`, `FW_MINOR`, `FW_REVISION`; comment out `FW_FLAVOR` and
   `FW_FLAVERSION` for a final; `FW_COMMITNR`) and the "Version:" line in `eeprom.h`, through a normal pull request.
   Do this **before** tagging: the firmware takes X.Y.Z from `Configuration.h`; a tag that says another one changes
   only the file name and is not noticed (`ENFORCE_VERSION_MATCH` is off).
2. Put an annotated tag `vX.Y.Z` on `MK3`. `build.yml` builds every variant and the daily build and makes a **draft**
   release with `MK3.5ish_FW_<version>_MULTILANG.hex` as the asset.
3. Write the notes (short, for users: what they get, with the test status), check the draft, publish.
4. Flash the published hex on the printer if the owner asks, without a backup ([printer-bench.md](printer-bench.md)).

A cloud session cannot push tags, edit releases or change repository settings; those steps run with `gh` on the
owner's PC.

The compiler is a release asset of its own (`avr-gcc-15.3.0-p1`), built by `.github/workflows/avr-gcc.yml`; see
`AGENTS.md` for how to bump it.
