// Builds the third-party OV02C10 driver (ov02c10_sensor.inc, see OV02C10_NOTICE.md) as part of this board.
// It was written outside ESP-IDF's -Werror build, so its harmless warnings are not treated as errors here.
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-variable"
#pragma GCC diagnostic ignored "-Wunused-but-set-variable"
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#pragma GCC diagnostic ignored "-Wformat"

#include "ov02c10_sensor.inc"
