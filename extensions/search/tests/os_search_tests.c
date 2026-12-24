#include <nexus.h>

#include <ordo_search.h>

#include "../../../tests/o_test.h"

#define OS_TEST_BATCH    7
#define OS_TEST_PLACES   8
#define OS_TEST_MEASURES 3

typedef void OsTestScore(const uint32 *assembly, uint32 places, real64 *out_measures);

/* Summary: asks and tells until nothing is left; returns how many assemblies were asked. */
static uint64 os_test_run(OrdoSearch *search, OsTestScore *score, uint32 places, uint32 measure_count) {
  uint32 batch[OS_TEST_BATCH * OS_TEST_PLACES];
  real64 measures[OS_TEST_BATCH * OS_TEST_MEASURES];
  uint64 asked = 0U;
  uint32 count;
  uint32 i;

  for (;;) {
    count = ordo_search_ask(search, batch, OS_TEST_BATCH);

    if (count == 0U) {
      break;
    }

    for (i = 0U; i < count; i++) {
      score(&batch[(size_t)i * places], places, &measures[(size_t)i * measure_count]);
    }

    asked += count;
    (void)ordo_search_tell(search, measures);
  }

  return asked;
}

static void os_test_sum_score(const uint32 *assembly, uint32 places, real64 *out_measures) {
  uint32 place;

  out_measures[0] = 0.0;

  for (place = 0U; place < places; place++) {
    out_measures[0] += assembly[place];
  }
}

static void os_test_one_role_finds_the_best(NexusDataArena *arena) {
  static const uint32              items[5]    = {4U, 0U, 3U, 1U, 2U};
  static const uint32              expected[3] = {2U, 3U, 4U};
  static const OrdoSearchRole      role        = {{items, 5U}, 3U};
  static const OrdoSearchObjective objective   = {0U, OSD_HIGHER, 0.0, FALSE, 0.0};
  static const OrdoSearchProblem   problem     = {5U, &role, 1U, NULL, 0U, 1U, &objective, 1U, NULL, 0U};
  OrdoSearch                      *search;
  OrdoSearchResults                results;

  search  = ordo_search_create(arena, &problem, NULL);
  results = ordo_search_results_get(arena, search);

  O_TEST_REQUIRE(results.status == OSST_NONE_FOUND && !results.complete && results.count == 0U);
  O_TEST_REQUIRE(os_test_run(search, os_test_sum_score, 3U, 1U) == 10U);

  results = ordo_search_results_get(arena, search);

  O_TEST_REQUIRE(results.status == OSST_FOUND && results.complete && results.scored == 10U);
  O_TEST_REQUIRE(results.count == 1U && results.place_count == 3U);
  O_TEST_REQUIRE(results.short_role == ORDO_SEARCH_NONE && results.broken_rule_count == 0U);

  if (results.count == 1U) {
    o_test_numbers_require(results.assemblies, expected, 3U, "best differs", __LINE__);
    O_TEST_REQUIRE(results.measures[0] == 9.0);
  }
}

int main(void) {
  NexusDataArena arena;

  nexus_data_arena_initialize(&arena);

  os_test_one_role_finds_the_best(&arena);

  nexus_data_arena_release(&arena);

  return o_test_failures == 0 ? 0 : 1;
}
