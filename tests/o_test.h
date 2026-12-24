#pragma once

#include <nexus.h>

/*
What Ordo's test programs share. Each program is one translation unit, so each has its own
failure count.
*/

static int o_test_failures = 0;

static NEXUS_MAYBE_UNUSED void o_test_failure_report(const char *file, int line, const char *condition) {
  NexusError *error;

  error = nexus_stdio_stderr_write_formatted("%s:%d: %s\n", file, line, condition);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    NEXUS_PROGRAM_PANIC_ERROR(error);
  }

  o_test_failures++;
}

#define O_TEST_REQUIRE(condition)                                                                                                                    \
  do {                                                                                                                                               \
    if (!(condition)) {                                                                                                                              \
      o_test_failure_report(__FILE__, __LINE__, #condition);                                                                                         \
    }                                                                                                                                                \
  } while (0)

/* Summary: a number below bound. */
static NEXUS_MAYBE_UNUSED uint32 o_test_random(NexusRandomGenerator *generator, uint32 bound) {
  NexusError *error;
  uint32      value = 0U;

  error = nexus_random_generator_uint32_bounded_get(generator, bound, &value);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    NEXUS_PROGRAM_PANIC_ERROR(error);
  }

  return value;
}

/* Summary: fails with what when the arrays differ. */
static NEXUS_MAYBE_UNUSED void o_test_numbers_require(const uint32 *actual, const uint32 *expected, uint32 count, const char *what, int line) {
  uint32 i;

  for (i = 0U; i < count; i++) {
    if (actual[i] != expected[i]) {
      o_test_failure_report(__FILE__, line, what);

      return;
    }
  }
}
