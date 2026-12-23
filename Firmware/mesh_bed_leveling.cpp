#include "mesh_bed_leveling.h"
#include "bglend.h"
#include "mesh_bed_calibration.h"
#include "Configuration.h"

#ifdef MESH_BED_LEVELING

BG_LEND mesh_bed_leveling mbl;

void mesh_bed_leveling::reset() {
    active = 0;
    memset(z_values, 0, sizeof(z_values));
}

// Store a height in mm, rounded to the nearest micrometre and clamped to +-32.767 mm. NAN is stored as the INT16_MIN sentinel.
void mesh_bed_leveling::set_z(uint8_t ix, uint8_t iy, float z) {
    if (isnan(z)) { z_values[iy][ix] = INT16_MIN; return; }
    z = floor(z * 1000.f + 0.5f);
    z_values[iy][ix] = (z > 32767.f) ? 32767 : (z < -32767.f) ? -32767 : int16_t(z);
}

float mesh_bed_leveling::get_z(float x, float y) {
    int   i, j;
    float s, t;

    i = int(floor((x - (BED_X0 + X_PROBE_OFFSET_FROM_EXTRUDER)) / x_mesh_density));
    if (i < 0) {
        i = 0;
        s = (x - (BED_X0 + X_PROBE_OFFSET_FROM_EXTRUDER)) / x_mesh_density;
    } else {
        if (i > MESH_NUM_X_POINTS - 2) {
            i = MESH_NUM_X_POINTS - 2;
        }
        s = (x - get_x(i)) / x_mesh_density;
    }

    j = int(floor((y - (BED_Y0 + Y_PROBE_OFFSET_FROM_EXTRUDER)) / y_mesh_density));
    if (j < 0) {
        j = 0;
        t = (y - (BED_Y0 + Y_PROBE_OFFSET_FROM_EXTRUDER)) / y_mesh_density;
    } else {
        if (j > MESH_NUM_Y_POINTS - 2) {
            j = MESH_NUM_Y_POINTS - 2;
        }
        t = (y - get_y(j)) / y_mesh_density;
    }

    float si = 1.f-s;
    // Interpolate in micrometres, convert to mm once.
    float z0 = si * z_values[j  ][i] + s * z_values[j  ][i+1];
    float z1 = si * z_values[j+1][i] + s * z_values[j+1][i+1];
    return ((1.f-t) * z0 + t * z1) * 0.001f;
}
// Works for an odd number of MESH_NUM_X_POINTS and MESH_NUM_Y_POINTS

void mesh_bed_leveling::upsample_3x3()
{
    int idx0 = 0;
    int idx1 = MESH_NUM_X_POINTS / 2;
    int idx2 = MESH_NUM_X_POINTS - 1;
    {
        // First interpolate the points in X axis.
        static const float x0 = (BED_X0 + X_PROBE_OFFSET_FROM_EXTRUDER);
        static const float x1 = 0.5f * float(BED_X0 + BED_Xn) + X_PROBE_OFFSET_FROM_EXTRUDER;
        static const float x2 = BED_Xn + X_PROBE_OFFSET_FROM_EXTRUDER;
        for (int j = 0; j < MESH_NUM_Y_POINTS; ++ j) {
            // Interpolate the remaining values by Largrangian polynomials.
            for (int i = 0; i < MESH_NUM_X_POINTS; ++ i) {
                if (z_values[j][i] != INT16_MIN)
                    continue;
                float x = get_x(i);
                set_z(i, j,
                    get_point(idx0, j) * (x - x1) * (x - x2) / ((x0 - x1) * (x0 - x2)) +
                    get_point(idx1, j) * (x - x0) * (x - x2) / ((x1 - x0) * (x1 - x2)) +
                    get_point(idx2, j) * (x - x0) * (x - x1) / ((x2 - x0) * (x2 - x1)));
            }
        }
    }
    {
        // Second interpolate the points in Y axis.
        static const float y0 = (BED_Y0 + Y_PROBE_OFFSET_FROM_EXTRUDER);
        static const float y1 = 0.5f * float(BED_Y0 + BED_Yn) + Y_PROBE_OFFSET_FROM_EXTRUDER;
        static const float y2 = BED_Yn + Y_PROBE_OFFSET_FROM_EXTRUDER;
        for (int i = 0; i < MESH_NUM_X_POINTS; ++ i) {
            // Interpolate the remaining values by Largrangian polynomials.
            for (int j = 1; j + 1 < MESH_NUM_Y_POINTS; ++ j) {
                if (z_values[j][i] != INT16_MIN)
                    continue;
                float y = get_y(j);
                set_z(i, j,
                    get_point(i, idx0) * (y - y1) * (y - y2) / ((y0 - y1) * (y0 - y2)) +
                    get_point(i, idx1) * (y - y0) * (y - y2) / ((y1 - y0) * (y1 - y2)) +
                    get_point(i, idx2) * (y - y0) * (y - y1) / ((y2 - y0) * (y2 - y1)));
            }
        }
    }
}

void mesh_bed_leveling::print() {
    SERIAL_PROTOCOLLNPGM("Num X,Y: " STRINGIFY(MESH_NUM_X_POINTS) "," STRINGIFY(MESH_NUM_Y_POINTS));
    SERIAL_PROTOCOLLNPGM("Z search height: " STRINGIFY(MESH_HOME_Z_SEARCH));
    SERIAL_PROTOCOLLNPGM("Measured points:");
    for (uint8_t y = MESH_NUM_Y_POINTS; y-- > 0;) {
        for (uint8_t x = 0; x < MESH_NUM_X_POINTS; x++) {
            SERIAL_PROTOCOLPGM("  ");
            SERIAL_PROTOCOL_F(get_point(x, y), 5);
        }
        SERIAL_PROTOCOLLN();
    }
}

#endif  // MESH_BED_LEVELING
