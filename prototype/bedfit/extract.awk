# prints the bed calibration fit of mesh_bed_calibration.cpp: its constants, the point weights and
# calculate_machine_skew_and_offset_LS(), up to the closing brace of that function
/^#define (WEIGHT_FIRST_ROW|MACHINE_AXIS_SCALE|BED_CALIBRATION_POINT_OFFSET_MAX|Y_MIN_POS_CALIBRATION_POINT)/ { print; next }
/^const float bed_skew_angle_/ { print; next }
/^static inline float sqr\(/ { on = 1 }
on { print }
on && /calculate_machine_skew_and_offset_LS\(/ { infn = 1 }
infn && /^}/ { exit }
