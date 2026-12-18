#include "Marlin.h"
#include "mesh_bed_calibration.h"

#ifdef MESH_BED_LEVELING

class mesh_bed_leveling {
public:
    uint8_t active;
    // Mesh heights in micrometres. INT16_MIN marks a not-yet-known (NaN) point.
    int16_t z_values[MESH_NUM_Y_POINTS][MESH_NUM_X_POINTS];

    mesh_bed_leveling() { reset(); }

    void reset();

    static float get_x(int i) { return BED_X(i) + X_PROBE_OFFSET_FROM_EXTRUDER; }
    static float get_y(int i) { return BED_Y(i) + Y_PROBE_OFFSET_FROM_EXTRUDER; }
    float get_z(float x, float y);
    // Store a height in mm (rounded to um, clamped; NAN becomes the sentinel).
    void set_z(uint8_t ix, uint8_t iy, float z);
    // Height of a mesh point in mm (NAN if unknown).
    float get_point(uint8_t ix, uint8_t iy) const {
        const int16_t v = z_values[iy][ix];
        return (v == INT16_MIN) ? NAN : float(v) * 0.001f;
    }
    // The z_values memory (98 B) can be reused as a float scratch buffer of 24 floats by the calibration routines.
    float* scratch() { return reinterpret_cast<float*>(static_cast<void*>(z_values)); }
    void upsample_3x3();
    void print();
};

extern mesh_bed_leveling mbl;

#endif  // MESH_BED_LEVELING
