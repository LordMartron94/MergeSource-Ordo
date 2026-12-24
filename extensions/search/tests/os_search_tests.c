#include <setjmp.h>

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

/* -------------------------------------------------------------------------- */
/* BRUTE FORCE                                                                 */
/* -------------------------------------------------------------------------- */

#define OS_TEST_ITEMS    7
#define OS_TEST_ROLES    3
#define OS_TEST_RULES    3
#define OS_TEST_VALID    16807 /* 7^5 */
#define OS_TEST_KEEP     6
#define OS_TEST_BF_PLACE 5

/* A random problem with exact objectives, so that the order is plain to state a second time. */
typedef struct OsTestCase {
  OrdoSearchRole      roles[OS_TEST_ROLES];
  OrdoSearchRule      rules[OS_TEST_RULES];
  OrdoSearchObjective objectives[2];
  OrdoSearchProblem   problem;

  uint32 allowed[OS_TEST_ROLES][OS_TEST_ITEMS];
  int32  weights[OS_TEST_RULES][OS_TEST_ITEMS];
  int32  values[2][OS_TEST_ITEMS];
  uint32 places;
} OsTestCase;

static void os_test_case_build(OsTestCase *test, NexusRandomGenerator *generator) {
  uint32 at;
  uint32 i;

  nexus_memory_bytes_clear(test, NEXUS_SIZEOF(*test));
  test->problem.item_count = OS_TEST_ITEMS;
  test->problem.roles      = test->roles;
  test->problem.role_count = 1U + o_test_random(generator, OS_TEST_ROLES);

  for (at = 0U; at < test->problem.role_count; at++) {
    uint32 count = 0U;

    for (i = 0U; i < OS_TEST_ITEMS; i++) {
      if (o_test_random(generator, 4U) != 0U) {
        test->allowed[at][count++] = i;
      }
    }

    test->roles[at].allowed.items = test->allowed[at];
    test->roles[at].allowed.count = count;
    test->roles[at].count         = 1U + o_test_random(generator, 2U);

    if (test->places + test->roles[at].count > OS_TEST_BF_PLACE) {
      test->roles[at].count = 1U;
    }

    test->places += test->roles[at].count;
  }

  test->problem.rules      = test->rules;
  test->problem.rule_count = o_test_random(generator, OS_TEST_RULES + 1U);

  for (at = 0U; at < test->problem.rule_count; at++) {
    for (i = 0U; i < OS_TEST_ITEMS; i++) {
      test->weights[at][i] = (int32)o_test_random(generator, 7U) - 3;
    }

    test->rules[at].items.count = OS_TEST_ITEMS;
    test->rules[at].weights     = test->weights[at];
    test->rules[at].minimum     = o_test_random(generator, 2U) == 0U ? ORDO_SEARCH_NO_MINIMUM : (int32)o_test_random(generator, 5U) - 3;
    test->rules[at].maximum     = o_test_random(generator, 2U) == 0U ? ORDO_SEARCH_NO_MAXIMUM : (int32)o_test_random(generator, 5U) - 1;
  }

  for (at = 0U; at < 2U; at++) {
    for (i = 0U; i < OS_TEST_ITEMS; i++) {
      test->values[at][i] = (int32)o_test_random(generator, 5U) - 2;
    }

    test->objectives[at].measure   = at;
    test->objectives[at].direction = o_test_random(generator, 2U) == 0U ? OSD_HIGHER : OSD_LOWER;
  }

  test->problem.measure_count   = 2U;
  test->problem.objectives      = test->objectives;
  test->problem.objective_count = 2U;
}

static void os_test_case_score(const OsTestCase *test, const uint32 *assembly, real64 *out_measures) {
  uint32 m;
  uint32 place;

  for (m = 0U; m < 2U; m++) {
    out_measures[m] = 0.0;

    for (place = 0U; place < test->places; place++) {
      out_measures[m] += test->values[m][assembly[place]];
    }
  }
}

/* Summary: whether the assembly keeps every role and rule, its numbers ascending within a role. */
static boolean os_test_case_admits(const OsTestCase *test, const uint32 *assembly) {
  uint32 place = 0U;
  uint32 at;
  uint32 i;
  uint32 j;

  for (at = 0U; at < test->problem.role_count; at++) {
    for (i = 0U; i < test->roles[at].count; i++, place++) {
      for (j = 0U; j < test->roles[at].allowed.count; j++) {
        if (test->allowed[at][j] == assembly[place]) {
          break;
        }
      }

      if (j == test->roles[at].allowed.count || (i > 0U && assembly[place - 1U] >= assembly[place])) {
        return FALSE;
      }
    }
  }

  for (i = 0U; i < test->places; i++) {
    for (j = i + 1U; j < test->places; j++) {
      if (assembly[i] == assembly[j]) {
        return FALSE;
      }
    }
  }

  for (at = 0U; at < test->problem.rule_count; at++) {
    int32 sum = 0;

    for (i = 0U; i < test->places; i++) {
      sum += test->weights[at][assembly[i]];
    }

    if (sum < test->rules[at].minimum || sum > test->rules[at].maximum) {
      return FALSE;
    }
  }

  return TRUE;
}

static uint32 os_test_items_mask(const uint32 *assembly, uint32 places) {
  uint32 mask = 0U;
  uint32 place;

  for (place = 0U; place < places; place++) {
    mask |= 1U << assembly[place];
  }

  return mask;
}

/* Summary: the number an assembly's places read as, in base OS_TEST_ITEMS. */
static uint32 os_test_code(const uint32 *assembly, uint32 places) {
  uint32 code = 0U;
  uint32 place;

  for (place = 0U; place < places; place++) {
    code = (code * OS_TEST_ITEMS) + assembly[place];
  }

  return code;
}

/* Summary: the order the header states, for objectives of tolerance 0. */
static boolean os_test_case_above(const OsTestCase *test, const uint32 *assembly, const uint32 *other) {
  real64 mine[2];
  real64 theirs[2];
  uint32 m;
  uint32 place;

  os_test_case_score(test, assembly, mine);
  os_test_case_score(test, other, theirs);

  for (m = 0U; m < 2U; m++) {
    if (mine[m] < theirs[m] || mine[m] > theirs[m]) {
      return (mine[m] > theirs[m]) == (test->objectives[m].direction == OSD_HIGHER) ? TRUE : FALSE;
    }
  }

  for (place = 0U; place < test->places; place++) {
    if (assembly[place] != other[place]) {
      return assembly[place] < other[place] ? TRUE : FALSE;
    }
  }

  return FALSE;
}

/* Summary: every valid assembly, found by trying every string of item numbers. */
static uint32 os_test_case_enumerate(const OsTestCase *test, uint32 *out_valid) {
  uint32 assembly[OS_TEST_BF_PLACE] = {0};
  uint32 count                      = 0U;
  uint32 place;

  for (;;) {
    if (os_test_case_admits(test, assembly)) {
      nexus_memory_bytes_copy(assembly, &out_valid[(size_t)count * OS_TEST_BF_PLACE], NEXUS_SIZEOF(assembly));
      count++;
    }

    for (place = 0U; place < test->places; place++) {
      if (++assembly[place] < OS_TEST_ITEMS) {
        break;
      }

      assembly[place] = 0U;
    }

    if (place == test->places) {
      break;
    }
  }

  return count;
}

/* Summary: the results must be, again and again, the best whose items are not listed yet. */
static void os_test_case_results_check(const OsTestCase *test, const OrdoSearchResults *results, uint32 keep, const uint32 *valid,
                                       uint32 valid_count) {
  uint8  seen[1U << OS_TEST_ITEMS] = {0};
  uint32 rank;
  uint32 i;

  for (rank = 0U; rank < keep; rank++) {
    const uint32 *best = NULL;

    for (i = 0U; i < valid_count; i++) {
      const uint32 *candidate = &valid[(size_t)i * OS_TEST_BF_PLACE];

      if (seen[os_test_items_mask(candidate, test->places)] == 0U && (best == NULL || os_test_case_above(test, candidate, best))) {
        best = candidate;
      }
    }

    if (best == NULL || rank >= results->count) {
      O_TEST_REQUIRE(best == NULL && rank == results->count);
      break;
    }

    seen[os_test_items_mask(best, test->places)] = 1U;
    o_test_numbers_require(&results->assemblies[(size_t)rank * test->places], best, test->places, "ranking differs from brute force", __LINE__);
  }
}

static void os_test_case_check(NexusDataArena *arena, const OsTestCase *test, const OrdoSearchSettings *settings) {
  static uint32 valid[OS_TEST_VALID * OS_TEST_BF_PLACE];
  uint8         taken[OS_TEST_VALID] = {0};
  uint32        batch[OS_TEST_BATCH * OS_TEST_BF_PLACE];
  real64        measures[OS_TEST_BATCH * 2];

  OrdoSearch       *search;
  OrdoSearchResults results;
  uint32            valid_count;
  uint32            asked = 0U;
  uint32            count;
  uint32            i;

  valid_count = os_test_case_enumerate(test, valid);
  search      = ordo_search_create(arena, &test->problem, settings);

  for (;;) {
    count = ordo_search_ask(search, batch, 1U + (asked % OS_TEST_BATCH));

    if (count == 0U) {
      break;
    }

    for (i = 0U; i < count; i++) {
      const uint32 *assembly = &batch[(size_t)i * test->places];
      uint32        code     = os_test_code(assembly, test->places);

      O_TEST_REQUIRE(os_test_case_admits(test, assembly));
      O_TEST_REQUIRE(taken[code] == 0U);
      taken[code] = 1U;
      os_test_case_score(test, assembly, &measures[(size_t)i * 2U]);
    }

    asked += count;
    (void)ordo_search_tell(search, measures);
    results = ordo_search_results_get(arena, search);

    O_TEST_REQUIRE(results.complete == (asked == valid_count ? TRUE : FALSE));
    O_TEST_REQUIRE(results.scored == asked);
  }

  results = ordo_search_results_get(arena, search);

  O_TEST_REQUIRE(asked == valid_count);
  O_TEST_REQUIRE(results.complete);
  O_TEST_REQUIRE(results.status == (valid_count > 0U ? OSST_FOUND : OSST_IMPOSSIBLE));
  os_test_case_results_check(test, &results, settings->keep, valid, valid_count);
}

static void os_test_matches_brute_force(void) {
  NexusRandomGenerator generator;
  OsTestCase           test;
  OrdoSearchSettings   settings = {0};
  uint32               round;

  nexus_random_generator_initialize_splitmix64(&generator, 426U);

  for (round = 0U; round < 400U; round++) {
    NexusDataArena scratch;

    os_test_case_build(&test, &generator);
    settings.seed = round;
    settings.keep = 1U + o_test_random(&generator, OS_TEST_KEEP);

    nexus_data_arena_initialize(&scratch);
    os_test_case_check(&scratch, &test, &settings);
    nexus_data_arena_release(&scratch);
  }
}

/* -------------------------------------------------------------------------- */
/* RANKING                                                                     */
/* -------------------------------------------------------------------------- */

static const uint32 os_test_pool[20] = {0U, 1U, 2U, 3U, 4U, 5U, 6U, 7U, 8U, 9U, 10U, 11U, 12U, 13U, 14U, 15U, 16U, 17U, 18U, 19U};

static const OrdoSearchObjective os_test_highest = {0U, OSD_HIGHER, 0.0, FALSE, 0.0};

/* Summary: ranks items 0 .. count - 1, each with two measures, and requires the expected order. */
static void os_test_order_require(NexusDataArena *arena, const OrdoSearchObjective *objectives, const real64 *table, uint32 count,
                                  const uint32 *expected, int line) {
  OrdoSearchRole     role     = {{NULL, 0U}, 1U};
  OrdoSearchProblem  problem  = {0};
  OrdoSearchSettings settings = {0};

  OrdoSearch       *search;
  OrdoSearchResults results;
  uint32            batch[4];
  real64            measures[8];
  uint32            asked;
  uint32            i;

  role.allowed.items      = os_test_pool;
  role.allowed.count      = count;
  problem.item_count      = count;
  problem.roles           = &role;
  problem.role_count      = 1U;
  problem.measure_count   = 2U;
  problem.objectives      = objectives;
  problem.objective_count = 2U;
  settings.keep           = count;

  search = ordo_search_create(arena, &problem, &settings);
  asked  = ordo_search_ask(search, batch, 4U);

  for (i = 0U; i < asked; i++) {
    measures[(size_t)i * 2U]        = table[(size_t)batch[i] * 2U];
    measures[((size_t)i * 2U) + 1U] = table[((size_t)batch[i] * 2U) + 1U];
  }

  (void)ordo_search_tell(search, measures);
  results = ordo_search_results_get(arena, search);

  if (results.count != count) {
    o_test_failure_report(__FILE__, line, "not every item is listed");

    return;
  }

  o_test_numbers_require(results.assemblies, expected, count, "order differs", line);
}

static void os_test_bands_tie(NexusDataArena *arena) {
  static const OrdoSearchObjective higher[2] = {{0U, OSD_HIGHER, 0.03, FALSE, 0.0}, {1U, OSD_HIGHER, 0.0, FALSE, 0.0}};
  static const OrdoSearchObjective lower[2]  = {{0U, OSD_LOWER, 0.03, FALSE, 0.0}, {1U, OSD_HIGHER, 0.0, FALSE, 0.0}};

  /* 100 and 100.4 share a band, so the second measure decides; 110 is far above both. */
  static const real64 near[6]      = {100.4, 1.0, 100.0, 5.0, 110.0, 0.0};
  static const uint32 near_high[3] = {2U, 1U, 0U};
  static const uint32 near_low[3]  = {1U, 0U, 2U};

  static const real64 negative[6]      = {-100.4, 5.0, -100.0, 1.0, -110.0, 9.0};
  static const uint32 negative_high[3] = {0U, 1U, 2U};
  static const uint32 negative_low[3]  = {2U, 0U, 1U};

  /* 0 ties only with 0, however near another value is; -0 is 0. */
  static const real64 zero[8]      = {0.0, 1.0, 1e-30, 0.0, -0.0, 2.0, -1e-30, 9.0};
  static const uint32 zero_high[4] = {1U, 2U, 0U, 3U};

  /* Equal bands and equal second measure: the raw first measure decides, then the numbers. */
  static const real64 tied[6]      = {100.0, 5.0, 100.4, 5.0, 100.0, 5.0};
  static const uint32 tied_high[3] = {1U, 0U, 2U};

  os_test_order_require(arena, higher, near, 3U, near_high, __LINE__);
  os_test_order_require(arena, lower, near, 3U, near_low, __LINE__);
  os_test_order_require(arena, higher, negative, 3U, negative_high, __LINE__);
  os_test_order_require(arena, lower, negative, 3U, negative_low, __LINE__);
  os_test_order_require(arena, higher, zero, 4U, zero_high, __LINE__);
  os_test_order_require(arena, higher, tied, 3U, tied_high, __LINE__);
}

static void os_test_thresholds_tie(NexusDataArena *arena) {
  static const OrdoSearchObjective higher[2] = {{0U, OSD_HIGHER, 0.0, TRUE, 10.0}, {1U, OSD_HIGHER, 0.0, FALSE, 0.0}};
  static const OrdoSearchObjective lower[2]  = {{0U, OSD_LOWER, 0.0, TRUE, 10.0}, {1U, OSD_HIGHER, 0.0, FALSE, 0.0}};

  /* At or beyond 10 all are good enough, so the second measure decides among them. */
  static const real64 table[8]      = {50.0, 1.0, 10.0, 3.0, 9.0, 9.0, 12.0, 2.0};
  static const uint32 high_order[4] = {1U, 3U, 0U, 2U};
  static const uint32 low_order[4]  = {2U, 1U, 3U, 0U};

  os_test_order_require(arena, higher, table, 4U, high_order, __LINE__);
  os_test_order_require(arena, lower, table, 4U, low_order, __LINE__);
}

/* -------------------------------------------------------------------------- */
/* SETTINGS AND STATUSES                                                       */
/* -------------------------------------------------------------------------- */

static void os_test_seed_sets_the_order(NexusDataArena *arena) {
  static const OrdoSearchRole    role    = {{os_test_pool, 20U}, 3U};
  static const OrdoSearchProblem problem = {20U, &role, 1U, NULL, 0U, 1U, &os_test_highest, 1U, NULL, 0U};

  OrdoSearchSettings settings = {0};
  uint32             first[30];
  uint32             again[30];
  uint32             other[30];
  boolean            differs = FALSE;
  uint32             i;

  settings.seed = 5U;
  O_TEST_REQUIRE(ordo_search_ask(ordo_search_create(arena, &problem, &settings), first, 10U) == 10U);
  O_TEST_REQUIRE(ordo_search_ask(ordo_search_create(arena, &problem, &settings), again, 10U) == 10U);
  settings.seed = 6U;
  O_TEST_REQUIRE(ordo_search_ask(ordo_search_create(arena, &problem, &settings), other, 10U) == 10U);

  o_test_numbers_require(first, again, 30U, "one seed, two orders", __LINE__);

  for (i = 0U; i < 30U; i++) {
    differs = differs || first[i] != other[i] ? TRUE : FALSE;
  }

  O_TEST_REQUIRE(differs);
}

static void os_test_exhaustive_limit(NexusDataArena *arena) {
  static const OrdoSearchRole    role     = {{os_test_pool, 5U}, 3U}; /* 10 ways */
  static const OrdoSearchProblem problem  = {5U, &role, 1U, NULL, 0U, 1U, &os_test_highest, 1U, NULL, 0U};
  static const OrdoSearchRole    huge     = {{os_test_pool, 20U}, 10U};
  static const OrdoSearchProblem large    = {20U, &huge, 1U, NULL, 0U, 1U, &os_test_highest, 1U, NULL, 0U};
  static const uint64            below[2] = {9U, 1U};

  OrdoSearchSettings settings = {0};
  OrdoSearchResults  results;
  OrdoSearch        *search;
  uint32             batch[30];
  uint32             i;

  settings.exhaustive_limit = 10U;
  O_TEST_REQUIRE(os_test_run(ordo_search_create(arena, &problem, &settings), os_test_sum_score, 3U, 1U) == 10U);

  for (i = 0U; i < 2U; i++) {
    settings.exhaustive_limit = below[i];
    search                    = ordo_search_create(arena, &problem, &settings);
    O_TEST_REQUIRE(ordo_search_ask(search, batch, 10U) == 0U);
    results = ordo_search_results_get(arena, search);
    O_TEST_REQUIRE(results.status == OSST_NONE_FOUND && !results.complete);
  }

  /* 184756 ways, within the default. */
  O_TEST_REQUIRE(ordo_search_ask(ordo_search_create(arena, &large, NULL), batch, 3U) == 3U);
}

static void os_test_shared_items_are_listed_once(NexusDataArena *arena) {
  static const OrdoSearchRole    roles[2]    = {{{os_test_pool, 3U}, 1U}, {{os_test_pool, 3U}, 1U}};
  static const OrdoSearchProblem problem     = {3U, roles, 2U, NULL, 0U, 1U, &os_test_highest, 1U, NULL, 0U};
  static const uint32            expected[6] = {1U, 2U, 0U, 2U, 0U, 1U};

  OrdoSearchSettings settings = {0};
  OrdoSearchResults  results;
  OrdoSearch        *search;

  settings.keep = 10U;
  search        = ordo_search_create(arena, &problem, &settings);

  O_TEST_REQUIRE(os_test_run(search, os_test_sum_score, 2U, 1U) == 6U);
  results = ordo_search_results_get(arena, search);
  O_TEST_REQUIRE(results.count == 3U);

  if (results.count == 3U) {
    o_test_numbers_require(results.assemblies, expected, 6U, "the same items twice", __LINE__);
  }
}

static void os_test_impossible(NexusDataArena *arena) {
  static const OrdoSearchRole    roles[2] = {{{os_test_pool, 3U}, 1U}, {{os_test_pool, 2U}, 3U}};
  static const OrdoSearchRule    rule     = {{os_test_pool, 3U}, NULL, 2, ORDO_SEARCH_NO_MAXIMUM};
  static const OrdoSearchProblem ruled    = {3U, roles, 1U, &rule, 1U, 1U, &os_test_highest, 1U, NULL, 0U};
  static const OrdoSearchProblem short_of = {3U, roles, 2U, NULL, 0U, 1U, &os_test_highest, 1U, NULL, 0U};

  OrdoSearchResults results;
  OrdoSearch       *search;
  uint32            batch[4];

  search  = ordo_search_create(arena, &ruled, NULL);
  results = ordo_search_results_get(arena, search);
  O_TEST_REQUIRE(results.status == OSST_NONE_FOUND);
  O_TEST_REQUIRE(ordo_search_ask(search, batch, 1U) == 0U);
  results = ordo_search_results_get(arena, search);
  O_TEST_REQUIRE(results.status == OSST_IMPOSSIBLE && results.complete && results.short_role == ORDO_SEARCH_NONE);

  search  = ordo_search_create(arena, &short_of, NULL);
  results = ordo_search_results_get(arena, search);
  O_TEST_REQUIRE(results.status == OSST_IMPOSSIBLE && results.short_role == 1U);
  O_TEST_REQUIRE(ordo_search_ask(search, batch, 1U) == 0U);
}

#if NEXUS_DEVELOPER_MODE
/* Summary: breaks one precondition of create, chosen by number. */
static void os_test_create_refusal(NexusDataArena *arena, uint32 which) {
  static const uint32 twice[2] = {1U, 1U};

  OrdoSearchRole      role     = {{NULL, 3U}, 2U};
  OrdoSearchRule      rule     = {{NULL, 3U}, NULL, 0, 1};
  OrdoSearchObjective goal     = {0U, OSD_HIGHER, 0.0, FALSE, 0.0};
  OrdoSearchBound     bound    = {0U, OSBK_AT_LEAST, 0.0};
  OrdoSearchProblem   problem  = {3U, NULL, 1U, NULL, 1U, 1U, NULL, 1U, NULL, 0U};
  OrdoSearchSettings  settings = {0};

  role.allowed.items = os_test_pool;
  rule.items.items   = os_test_pool;
  problem.roles      = &role;
  problem.rules      = &rule;
  problem.objectives = &goal;

  switch (which) {
  case 0U:
    (void)ordo_search_create(NULL, &problem, NULL);

    return;
  case 1U:
    (void)ordo_search_create(arena, NULL, NULL);

    return;
  case 2U:
    problem.roles = NULL;
    break;
  case 3U:
    problem.role_count = 0U;
    break;
  case 4U:
    role.count = 0U;
    break;
  case 5U:
    role.allowed.items = NULL;
    break;
  case 6U:
    problem.item_count = 2U;
    break;
  case 7U:
    role.allowed.items = twice;
    role.allowed.count = 2U;
    break;
  case 8U:
    problem.rules = NULL;
    break;
  case 9U:
    rule.items.items = twice;
    rule.items.count = 2U;
    break;
  case 10U:
    rule.items.items = NULL;
    rule.items.count = 4U;
    break;
  case 11U:
    problem.measure_count = 0U;
    break;
  case 12U:
    problem.objectives = NULL;
    break;
  case 13U:
    goal.measure = 1U;
    break;
  case 14U:
    goal.direction = (OrdoSearchDirection)2;
    break;
  case 15U:
    goal.tolerance = -0.1;
    break;
  case 16U:
    goal.has_threshold = TRUE;
    goal.threshold     = REAL64_MAX_VAL * 2.0;
    break;
  case 17U:
    problem.bounds      = &bound;
    problem.bound_count = 1U;
    break;
  case 18U:
    settings.difference = 2U;
    break;
  default:
    settings.spread = 1.0;
    break;
  }

  (void)ordo_search_create(arena, &problem, &settings);
}

static void os_test_programmer_errors(NexusDataArena *arena) {
  /* Each case is one broken precondition; control must come back through the recovery point. */

  static const OrdoSearchRole    role    = {{os_test_pool, 3U}, 2U};
  static const OrdoSearchProblem problem = {3U, &role, 1U, NULL, 0U, 1U, &os_test_highest, 1U, NULL, 0U};

  jmp_buf         recovery_point;
  const uint32    case_count = 26U; /* 20 of create, then ask, tell and results_get */
  volatile uint32 refused    = 0U;
  volatile uint32 index;

  for (index = 0U; index < case_count; index++) {
    OrdoSearch *search      = ordo_search_create(arena, &problem, NULL);
    uint32      batch[2]    = {0U, 0U};
    real64      measures[1] = {0.0};

    if (index == 23U || index == 25U) {
      (void)ordo_search_ask(search, batch, 1U);
    }

    if (index == 25U) {
      measures[0] = REAL64_MAX_VAL * 2.0;
    }

    if (setjmp(recovery_point) == 0) {
      nexus_program_recovery_arm(&recovery_point);

      switch (index) {
      case 20U:
        (void)ordo_search_ask(search, batch, 0U);
        break;
      case 21U:
        (void)ordo_search_tell(search, measures); /* nothing asked */
        break;
      case 22U:
        (void)ordo_search_ask(search, NULL, 1U);
        break;
      case 23U:
        (void)ordo_search_ask(search, batch, 1U); /* not told yet */
        break;
      case 24U:
        (void)ordo_search_results_get(arena, NULL);
        break;
      case 25U:
        (void)ordo_search_tell(search, measures);
        break;
      default:
        os_test_create_refusal(arena, index);
        break;
      }
    } else {
      refused++;
    }

    nexus_program_recovery_disarm();
  }

  O_TEST_REQUIRE(refused == case_count);
}
#endif

int main(void) {
  NexusDataArena arena;

  nexus_data_arena_initialize(&arena);

  os_test_one_role_finds_the_best(&arena);
  os_test_matches_brute_force();
  os_test_bands_tie(&arena);
  os_test_thresholds_tie(&arena);
  os_test_seed_sets_the_order(&arena);
  os_test_exhaustive_limit(&arena);
  os_test_shared_items_are_listed_once(&arena);
  os_test_impossible(&arena);

#if NEXUS_DEVELOPER_MODE
  os_test_programmer_errors(&arena);
#endif

  nexus_data_arena_release(&arena);

  return o_test_failures == 0 ? 0 : 1;
}
