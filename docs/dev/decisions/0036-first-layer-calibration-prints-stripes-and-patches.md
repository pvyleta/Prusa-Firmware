# 36. First layer calibration prints stripes and patches from left to right, and the knob ends it

- **Status:** Accepted
- **Date:** 2026-12-25
- **Decided by:** Owner (issue 277)

## Context

The stock pattern (a zig-zag line that starts at the back, then one small square) is hard to see while it prints, and
the square, the part that shows the height best, comes when it is too late to adjust.

## Decision

All builds print groups of 4 stripes along Y, 6 mm apart, with a solid patch in front of them, from the left to the
right edge of the bed (10 groups, about 8 minutes). The purge line starts at the front left, runs along the left edge
to the back and returns to the front, where the pattern starts. "Save and finish?" is on the screen all the time: one
press of the knob saves Live Z and stops the print at once, in the middle of a line. There is no Yes / No menu. The
stock pattern is gone, not kept as an option.

## Consequences

If the pattern ends before the knob is pressed, the heaters go off and the question waits; nothing is stored until
then. The pictures in Prusa's handbook show the old pattern.
