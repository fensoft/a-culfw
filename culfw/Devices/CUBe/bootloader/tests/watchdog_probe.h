#include <stdint.h>
void cube_test_watchdog_control(uint32_t value);
void cube_test_watchdog_mode(uint32_t value);
#define CUBE_AUTO_RECOVERY 1
#define CUBE_WATCHDOG_WRITE_CONTROL(value) cube_test_watchdog_control(value)
#define CUBE_WATCHDOG_WRITE_MODE(value) cube_test_watchdog_mode(value)
