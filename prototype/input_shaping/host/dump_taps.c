// Writes the taps for a shaper configuration as a C table for the AVR harness.
#include <stdio.h>
#include <stdlib.h>
#include "../fts_shapers.h"
int main(int argc, char **argv)
{
    if (argc < 5) return 2;
    fts_taps_t t[FTS_NUM_AXIS];
    if (!fts_compute_taps(atoi(argv[1]), atof(argv[2]), atoi(argv[3]), atof(argv[4]), 0.1f, t)) return 1;
    printf("static const fts_taps_t test_taps[FTS_NUM_AXIS] = {\n");
    for (int a = 0; a < FTS_NUM_AXIS; ++a) {
        printf(" {%u, {", t[a].ntaps);
        for (int j = 0; j < t[a].ntaps; ++j) printf("{%u,%u},", t[a].tap[j].delay, t[a].tap[j].weight);
        printf("}},\n");
    }
    printf("};\n");
    return 0;
}
