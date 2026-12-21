/* Darwin pieces mesboot uses that rt/sdkfree does not declare (values from the public headers). Included with -include. */
#pragma once
#include <stdint.h>
#ifndef SIGHUP
#define SIGHUP 1
#define SIGINT 2
#define SIGTERM 15
#endif
#define CLOCK_UPTIME_RAW 8
unsigned int sleep(unsigned int);
uint64_t clock_gettime_nsec_np(int clock_id);
