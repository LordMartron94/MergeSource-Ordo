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

static const uint32 os_test_pool[20] = {0U, 1U, 2U, 3U, 4U, 5U, 6U, 7U, 8U, 9U, 10U, 11U, 12U, 13U, 14U, 15U, 16U, 17U, 18U, 19U};

static const OrdoSearchObjective os_test_highest = {0U, OSD_HIGHER, 0.0, FALSE, 0.0};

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
  OrdoSearchBound     bounds[2];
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
  test->problem.bounds          = test->bounds;
  test->problem.bound_count     = o_test_random(generator, 3U);

  for (at = 0U; at < test->problem.bound_count; at++) {
    test->bounds[at].measure = o_test_random(generator, 2U);
    test->bounds[at].kind    = o_test_random(generator, 2U) == 0U ? OSBK_AT_LEAST : OSBK_AT_MOST;
    test->bounds[at].value   = (real64)o_test_random(generator, 9U) - 4.0;
  }
}

/* Summary: how many bounds the measures miss, and by how much relative to their values. */
static uint32 os_test_case_missed(const OsTestCase *test, const real64 *measures, real64 *out_shortfall) {
  uint32 missed = 0U;
  uint32 at;

  *out_shortfall = 0.0;

  for (at = 0U; at < test->problem.bound_count; at++) {
    const OrdoSearchBound *bound = &test->bounds[at];
    real64                 gap   = bound->value - measures[bound->measure];
    real64                 size  = bound->value < 0.0 ? -bound->value : bound->value;

    if (bound->kind == OSBK_AT_MOST) {
      gap = -gap;
    }

    if (gap > 0.0) {
      missed++;
      *out_shortfall += size > 0.0 ? gap / size : gap;
    }
  }

  return missed;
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
  real64 shortfall;
  real64 other_shortfall;
  uint32 missed;
  uint32 other_missed;
  uint32 m;
  uint32 place;

  os_test_case_score(test, assembly, mine);
  os_test_case_score(test, other, theirs);

  missed       = os_test_case_missed(test, mine, &shortfall);
  other_missed = os_test_case_missed(test, theirs, &other_shortfall);

  if (missed != other_missed) {
    return missed < other_missed ? TRUE : FALSE;
  }

  if (shortfall < other_shortfall || shortfall > other_shortfall) {
    return shortfall < other_shortfall ? TRUE : FALSE;
  }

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
  uint8   seen[1U << OS_TEST_ITEMS] = {0};
  boolean met                       = FALSE;
  uint32  rank;
  uint32  i;

  for (rank = 0U; rank < keep; rank++) {
    const uint32 *best = NULL;

    for (i = 0U; i < valid_count; i++) {
      const uint32 *candidate = &valid[(size_t)i * OS_TEST_BF_PLACE];

      if (seen[os_test_items_mask(candidate, test->places)] == 0U && (best == NULL || os_test_case_above(test, candidate, best))) {
        best = candidate;
      }
    }

    /* Once the best meets every bound, only those that do are listed. */
    if (best != NULL) {
      real64 measures[2];
      real64 shortfall;

      os_test_case_score(test, best, measures);

      if (os_test_case_missed(test, measures, &shortfall) == 0U) {
        met = TRUE;
      } else if (met) {
        best = NULL;
      }

      if (rank == 0U) {
        O_TEST_REQUIRE(results->status == (met ? OSST_FOUND : OSST_CLOSEST));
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
  O_TEST_REQUIRE(valid_count > 0U || results.status == OSST_IMPOSSIBLE);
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
/* LARGE PROBLEMS                                                              */
/* -------------------------------------------------------------------------- */

#define OS_TEST_TEAM_ITEMS   120
#define OS_TEST_TEAM_OWNED   60
#define OS_TEST_TEAM_PLACES  7
#define OS_TEST_TEAM_NAMES   40
#define OS_TEST_TEAM_BATCH   64
#define OS_TEST_TEAM_ASKS    100
#define OS_TEST_TEAM_NUMBERS (OS_TEST_TEAM_ASKS * OS_TEST_TEAM_BATCH * OS_TEST_TEAM_PLACES)

/* A leader, five subs and a friend; at most one of each name among them; two measures. */
typedef struct OsTestTeam {
  OrdoSearchRole      roles[3];
  OrdoSearchRule      rules[OS_TEST_TEAM_NAMES];
  OrdoSearchObjective objectives[2];
  OrdoSearchProblem   problem;

  uint32 owned[OS_TEST_TEAM_OWNED];
  uint32 friends[OS_TEST_TEAM_ITEMS - OS_TEST_TEAM_OWNED];
  uint32 named[OS_TEST_TEAM_NAMES][3];
} OsTestTeam;

static void os_test_team_build(OsTestTeam *test) {
  uint32 i;

  nexus_memory_bytes_clear(test, NEXUS_SIZEOF(*test));

  for (i = 0U; i < OS_TEST_TEAM_OWNED; i++) {
    test->owned[i]   = i;
    test->friends[i] = OS_TEST_TEAM_OWNED + i;
  }

  test->roles[0].allowed.items = test->owned;
  test->roles[0].allowed.count = OS_TEST_TEAM_OWNED;
  test->roles[0].count         = 1U;
  test->roles[1]               = test->roles[0];
  test->roles[1].count         = 5U;
  test->roles[2].allowed.items = test->friends;
  test->roles[2].allowed.count = OS_TEST_TEAM_ITEMS - OS_TEST_TEAM_OWNED;
  test->roles[2].count         = 1U;

  for (i = 0U; i < OS_TEST_TEAM_OWNED; i++) {
    OrdoSearchRule *rule = &test->rules[i % OS_TEST_TEAM_NAMES];

    test->named[i % OS_TEST_TEAM_NAMES][rule->items.count++] = i;
    rule->items.items                                        = test->named[i % OS_TEST_TEAM_NAMES];
    rule->minimum                                            = ORDO_SEARCH_NO_MINIMUM;
    rule->maximum                                            = 1;
  }

  test->objectives[0].measure   = 0U;
  test->objectives[1].measure   = 1U;
  test->objectives[1].direction = OSD_LOWER;

  test->problem.item_count      = OS_TEST_TEAM_ITEMS;
  test->problem.roles           = test->roles;
  test->problem.role_count      = 3U;
  test->problem.rules           = test->rules;
  test->problem.rule_count      = OS_TEST_TEAM_NAMES;
  test->problem.measure_count   = 2U;
  test->problem.objectives      = test->objectives;
  test->problem.objective_count = 2U;
}

static void os_test_team_score(const uint32 *assembly, real64 *out_measures) {
  uint32 i;
  uint32 j;

  out_measures[0] = 0.0;
  out_measures[1] = 0.0;

  for (i = 0U; i < OS_TEST_TEAM_PLACES; i++) {
    out_measures[0] += (real64)((assembly[i] * 37U) % 101U);
    out_measures[1] += (real64)((assembly[i] * 11U) % 13U);

    for (j = 0U; j < i; j++) {
      out_measures[0] += ((assembly[i] * 7U) + (assembly[j] * 7U)) % 23U == 0U ? 40.0 : 0.0;
    }
  }
}

/* Summary: runs a set number of batches and writes every assembly asked; returns how many. */
static uint32 os_test_team_run(NexusDataArena *arena, const OsTestTeam *test, uint64 seed, uint32 *out_asked, uint32 *out_best) {
  OrdoSearchSettings settings = {0};
  real64             measures[OS_TEST_TEAM_BATCH * 2];
  OrdoSearch        *search;
  OrdoSearchResults  results;
  uint32             asked = 0U;
  uint32             ask;
  uint32             count;
  uint32             i;

  settings.seed = seed;
  search        = ordo_search_create(arena, &test->problem, &settings);

  for (ask = 0U; ask < OS_TEST_TEAM_ASKS; ask++) {
    uint32 *batch = &out_asked[(size_t)asked * OS_TEST_TEAM_PLACES];

    count = ordo_search_ask(search, batch, OS_TEST_TEAM_BATCH);

    if (count == 0U) {
      break;
    }

    for (i = 0U; i < count; i++) {
      os_test_team_score(&batch[(size_t)i * OS_TEST_TEAM_PLACES], &measures[(size_t)i * 2U]);
    }

    (void)ordo_search_tell(search, measures);
    asked += count;
  }

  results = ordo_search_results_get(arena, search);
  O_TEST_REQUIRE(results.status == OSST_FOUND && !results.complete && results.count == 1U && results.scored == asked);

  if (results.count == 1U) {
    nexus_memory_bytes_copy(results.assemblies, out_best, OS_TEST_TEAM_PLACES * NEXUS_SIZEOF(uint32));
  }

  return asked;
}

static void os_test_large_repeats(NexusDataArena *arena) {
  static uint32 first[OS_TEST_TEAM_NUMBERS];
  static uint32 again[OS_TEST_TEAM_NUMBERS];
  static uint32 other[OS_TEST_TEAM_NUMBERS];
  OsTestTeam    test;
  uint32        best[3][OS_TEST_TEAM_PLACES];
  uint32        asked;

  os_test_team_build(&test);
  asked = os_test_team_run(arena, &test, 5U, first, best[0]);

  O_TEST_REQUIRE(asked > OS_TEST_TEAM_ASKS * OS_TEST_TEAM_BATCH / 2U);
  O_TEST_REQUIRE(os_test_team_run(arena, &test, 5U, again, best[1]) == asked);
  (void)os_test_team_run(arena, &test, 6U, other, best[2]);

  o_test_numbers_require(again, first, asked * OS_TEST_TEAM_PLACES, "one seed, two runs", __LINE__);
  o_test_numbers_require(best[1], best[0], OS_TEST_TEAM_PLACES, "one seed, two results", __LINE__);
  O_TEST_REQUIRE(!nexus_memory_bytes_equal(first, other, OS_TEST_TEAM_PLACES * NEXUS_SIZEOF(uint32) * OS_TEST_TEAM_BATCH));
}

/* -------------------------------------------------------------------------- */
/* MID-SIZED PROBLEMS                                                          */
/* -------------------------------------------------------------------------- */

#define OS_TEST_MID_ITEMS  30
#define OS_TEST_MID_PLACES 5
#define OS_TEST_MID_GROUP  3
#define OS_TEST_MID_RULES  ((OS_TEST_MID_ITEMS / OS_TEST_MID_GROUP) + 1)
#define OS_TEST_MID_WAYS   142506U   /* 30 choose 5 */
#define OS_TEST_MID_CODES  24300000U /* 30^5 */

/*
Five of thirty items, at most one of each group of three, under a budget. The one measure adds
a value per item and a larger one per pair, so that the best is not a sum of good items.
*/
typedef struct OsTestMid {
  OrdoSearchRole    role;
  OrdoSearchRule    rules[OS_TEST_MID_RULES];
  OrdoSearchProblem problem;

  uint32 items[OS_TEST_MID_ITEMS];
  int32  prices[OS_TEST_MID_ITEMS];
  int32  values[OS_TEST_MID_ITEMS];
  int32  pairs[OS_TEST_MID_ITEMS][OS_TEST_MID_ITEMS];
} OsTestMid;

static void os_test_mid_build(OsTestMid *test, NexusRandomGenerator *generator) {
  uint32 i;
  uint32 j;

  nexus_memory_bytes_clear(test, NEXUS_SIZEOF(*test));

  for (i = 0U; i < OS_TEST_MID_ITEMS; i++) {
    OrdoSearchRule *rule = &test->rules[i / OS_TEST_MID_GROUP];

    test->items[i]  = i;
    test->prices[i] = (int32)o_test_random(generator, 100U);
    test->values[i] = (int32)o_test_random(generator, 100U);

    if (rule->items.count++ == 0U) {
      rule->items.items = &test->items[i];
    }

    rule->minimum = ORDO_SEARCH_NO_MINIMUM;
    rule->maximum = 1;

    for (j = 0U; j < i; j++) {
      test->pairs[i][j] = o_test_random(generator, 8U) == 0U ? (int32)o_test_random(generator, 200U) : 0;
    }
  }

  test->rules[OS_TEST_MID_RULES - 1].items.items = test->items;
  test->rules[OS_TEST_MID_RULES - 1].items.count = OS_TEST_MID_ITEMS;
  test->rules[OS_TEST_MID_RULES - 1].weights     = test->prices;
  test->rules[OS_TEST_MID_RULES - 1].minimum     = ORDO_SEARCH_NO_MINIMUM;
  test->rules[OS_TEST_MID_RULES - 1].maximum     = 220;

  test->role.allowed.items = test->items;
  test->role.allowed.count = OS_TEST_MID_ITEMS;
  test->role.count         = OS_TEST_MID_PLACES;

  test->problem.item_count      = OS_TEST_MID_ITEMS;
  test->problem.roles           = &test->role;
  test->problem.role_count      = 1U;
  test->problem.rules           = test->rules;
  test->problem.rule_count      = OS_TEST_MID_RULES;
  test->problem.measure_count   = 1U;
  test->problem.objectives      = &os_test_highest;
  test->problem.objective_count = 1U;
}

/* Summary: whether the ascending assembly keeps the groups and the budget. */
static boolean os_test_mid_admits(const OsTestMid *test, const uint32 *assembly) {
  int32  price = 0;
  uint32 i;

  for (i = 0U; i < OS_TEST_MID_PLACES; i++) {
    price += test->prices[assembly[i]];

    if (i > 0U && (assembly[i - 1U] >= assembly[i] || assembly[i - 1U] / OS_TEST_MID_GROUP == assembly[i] / OS_TEST_MID_GROUP)) {
      return FALSE;
    }
  }

  return price <= 220 ? TRUE : FALSE;
}

static real64 os_test_mid_score(const OsTestMid *test, const uint32 *assembly) {
  int32  sum = 0;
  uint32 i;
  uint32 j;

  for (i = 0U; i < OS_TEST_MID_PLACES; i++) {
    sum += test->values[assembly[i]];

    for (j = 0U; j < i; j++) {
      sum += test->pairs[assembly[i]][assembly[j]];
    }
  }

  return (real64)sum;
}

/* Summary: how many assemblies keep the rules, and the highest score among them. */
static uint32 os_test_mid_brute_force(const OsTestMid *test, real64 *out_best) {
  uint32 assembly[OS_TEST_MID_PLACES] = {0U, 1U, 2U, 3U, 4U};
  uint32 count                        = 0U;
  uint32 place;
  uint32 i;

  *out_best = 0.0;

  for (;;) {
    if (os_test_mid_admits(test, assembly)) {
      real64 score = os_test_mid_score(test, assembly);

      count++;

      if (score > *out_best) {
        *out_best = score;
      }
    }

    for (place = OS_TEST_MID_PLACES; place > 0U; place--) {
      if (assembly[place - 1U] < OS_TEST_MID_ITEMS - OS_TEST_MID_PLACES + place - 1U) {
        break;
      }
    }

    if (place == 0U) {
      break;
    }

    assembly[place - 1U]++;

    for (i = place; i < OS_TEST_MID_PLACES; i++) {
      assembly[i] = assembly[i - 1U] + 1U;
    }
  }

  return count;
}

static void os_test_climb_reaches_the_best(NexusDataArena *arena) {
  OsTestMid            test;
  NexusRandomGenerator generator;
  OrdoSearchSettings   settings = {0};
  uint32               round;
  uint32               i;

  nexus_random_generator_initialize_splitmix64(&generator, 427U);
  settings.exhaustive_limit = 1U;

  for (round = 0U; round < 8U; round++) {
    uint32            batch[64 * OS_TEST_MID_PLACES];
    real64            measures[64];
    real64            best;
    OrdoSearch       *search;
    OrdoSearchResults results;
    uint32            valid;
    uint32            asked = 0U;
    uint32            count;

    os_test_mid_build(&test, &generator);
    valid         = os_test_mid_brute_force(&test, &best);
    settings.seed = round;
    search        = ordo_search_create(arena, &test.problem, &settings);

    for (;;) {
      count = ordo_search_ask(search, batch, 64U);

      /* A tenth of the ways to pick: drawing at random would miss the best in some round. */
      if (count == 0U || asked >= OS_TEST_MID_WAYS / 10U) {
        break;
      }

      for (i = 0U; i < count; i++) {
        O_TEST_REQUIRE(os_test_mid_admits(&test, &batch[(size_t)i * OS_TEST_MID_PLACES]));
        measures[i] = os_test_mid_score(&test, &batch[(size_t)i * OS_TEST_MID_PLACES]);
      }

      asked += count;
      (void)ordo_search_tell(search, measures);
    }

    results = ordo_search_results_get(arena, search);

    O_TEST_REQUIRE(valid > 0U && results.count == 1U && !results.complete);
    O_TEST_REQUIRE(results.count == 1U && results.measures[0] >= best && results.measures[0] <= best);
  }
}

/* More ways than the search remembers, so that the climb hands over to the walk midway. */
static void os_test_climb_then_every_other(NexusDataArena *arena) {
  OsTestMid            test;
  NexusRandomGenerator generator;
  OrdoSearch          *search;
  OrdoSearchResults    results;
  uint8               *taken;

  uint32 batch[64 * OS_TEST_MID_PLACES];
  real64 measures[64];
  real64 best;

  uint32 valid;
  uint32 asked    = 0U;
  uint32 repeated = 0U;
  uint32 count;
  uint32 i;

  nexus_random_generator_initialize_splitmix64(&generator, 7U);
  os_test_mid_build(&test, &generator);
  test.problem.rule_count = 0U;
  valid                   = OS_TEST_MID_WAYS;
  taken                   = (uint8 *)nexus_data_arena_allocate(arena, OS_TEST_MID_CODES);
  nexus_memory_bytes_clear(taken, OS_TEST_MID_CODES);
  search = ordo_search_create(arena, &test.problem, NULL);

  for (;;) {
    count = ordo_search_ask(search, batch, 64U);

    if (count == 0U) {
      break;
    }

    for (i = 0U; i < count; i++) {
      const uint32 *assembly = &batch[(size_t)i * OS_TEST_MID_PLACES];
      uint32        code     = 0U;
      uint32        place;

      for (place = 0U; place < OS_TEST_MID_PLACES; place++) {
        code = (code * OS_TEST_MID_ITEMS) + assembly[place];
      }

      repeated += taken[code];
      taken[code] = 1U;
      measures[i] = os_test_mid_score(&test, assembly);
    }

    asked += count;
    (void)ordo_search_tell(search, measures);
  }

  results = ordo_search_results_get(arena, search);
  best    = results.count == 1U ? results.measures[0] : 0.0;

  O_TEST_REQUIRE(asked == valid && repeated == 0U);
  O_TEST_REQUIRE(results.complete && results.scored == valid && best > 0.0);
}

/* -------------------------------------------------------------------------- */
/* STARTS AND GIVING UP                                                        */
/* -------------------------------------------------------------------------- */

#define OS_TEST_NONE ORDO_SEARCH_NONE

/* Summary: whether the assembly holds the items of a team problem's roles, no name twice. */
static boolean os_test_team_admits(const uint32 *assembly) {
  uint32 i;
  uint32 j;

  for (i = 0U; i < OS_TEST_TEAM_PLACES; i++) {
    if (assembly[i] >= OS_TEST_TEAM_ITEMS || (assembly[i] >= OS_TEST_TEAM_OWNED) != (i == OS_TEST_TEAM_PLACES - 1U)) {
      return FALSE;
    }

    for (j = 0U; j < i; j++) {
      if (assembly[i] < OS_TEST_TEAM_OWNED && assembly[i] % OS_TEST_TEAM_NAMES == assembly[j] % OS_TEST_TEAM_NAMES) {
        return FALSE;
      }
    }
  }

  return TRUE;
}

static void os_test_starts_are_asked_first(NexusDataArena *arena) {
  /* Given in any order within a role; 0 and 40 share a name. */
  static const uint32 whole[OS_TEST_TEAM_PLACES]      = {9U, 5U, 4U, 3U, 2U, 1U, 70U};
  static const uint32 sorted[OS_TEST_TEAM_PLACES]     = {9U, 1U, 2U, 3U, 4U, 5U, 70U};
  static const uint32 gaps[OS_TEST_TEAM_PLACES]       = {OS_TEST_NONE, 8U, OS_TEST_NONE, 6U, OS_TEST_NONE, 7U, OS_TEST_NONE};
  static const uint32 refused[3][OS_TEST_TEAM_PLACES] = {
      {9U, 9U, 2U, 3U, 4U, 5U, 70U},                     /* one item twice */
      {70U, 1U, 2U, 3U, 4U, 5U, 71U},                    /* an item its role does not allow */
      {0U, 40U, 2U, OS_TEST_NONE, OS_TEST_NONE, 5U, 70U} /* two of one name */
  };
  OsTestTeam  test;
  OrdoSearch *search;
  uint32      batch[16 * OS_TEST_TEAM_PLACES];
  real64      measures[32];
  uint32      held = 0U;
  uint32      count;
  uint32      i;

  os_test_team_build(&test);
  search = ordo_search_create(arena, &test.problem, NULL);

  for (i = 0U; i < 3U; i++) {
    O_TEST_REQUIRE(!ordo_search_start_add(search, refused[i]));
  }

  O_TEST_REQUIRE(ordo_search_start_add(search, whole));
  O_TEST_REQUIRE(ordo_search_start_add(search, gaps));
  count = ordo_search_ask(search, batch, 16U);

  /* The starts alone: the climb waits for their scores. */
  O_TEST_REQUIRE(count == 2U);
  o_test_numbers_require(batch, sorted, OS_TEST_TEAM_PLACES, "the whole start differs", __LINE__);
  O_TEST_REQUIRE(os_test_team_admits(&batch[OS_TEST_TEAM_PLACES]));

  for (i = 1U; i < 6U; i++) {
    uint32 item = batch[OS_TEST_TEAM_PLACES + i];

    held += item >= 6U && item <= 8U ? 1U : 0U;
  }

  O_TEST_REQUIRE(held == 3U);

  for (i = 0U; i < count; i++) {
    os_test_team_score(&batch[(size_t)i * OS_TEST_TEAM_PLACES], &measures[(size_t)i * 2U]);
  }

  (void)ordo_search_tell(search, measures);
  O_TEST_REQUIRE(ordo_search_ask(search, batch, 16U) == 16U);
}

/* A start whose empty places cannot mend it, and one added to a search that tries everything. */
static void os_test_starts_and_rules(NexusDataArena *arena) {
  static const int32             prices[5]  = {5, 4, 3, 2, 1};
  static const OrdoSearchRole    role       = {{os_test_pool, 5U}, 3U};
  static const OrdoSearchRule    budget     = {{os_test_pool, 5U}, prices, ORDO_SEARCH_NO_MINIMUM, 9};
  static const OrdoSearchProblem problem    = {5U, &role, 1U, &budget, 1U, 1U, &os_test_highest, 1U, NULL, 0U};
  static const uint32            over[3]    = {0U, 1U, OS_TEST_NONE}; /* 9, and nothing is free */
  static const uint32            dearest[3] = {2U, 0U, 3U};           /* 10 */
  static const uint32            fits[3]    = {4U, 3U, 2U};
  static const uint32            sorted[3]  = {2U, 3U, 4U};

  OrdoSearch       *search;
  OrdoSearchResults results;
  uint32            batch[30];
  real64            measures[10];
  uint32            asked;
  uint32            met = 0U;
  uint32            i;

  search = ordo_search_create(arena, &problem, NULL);

  O_TEST_REQUIRE(!ordo_search_start_add(search, over));
  O_TEST_REQUIRE(!ordo_search_start_add(search, dearest));
  O_TEST_REQUIRE(ordo_search_start_add(search, fits));
  O_TEST_REQUIRE(ordo_search_start_add(search, fits));

  asked = ordo_search_ask(search, batch, 10U);

  for (i = 0U; i < asked; i++) {
    met += batch[(size_t)i * 3U] == 2U && batch[((size_t)i * 3U) + 1U] == 3U && batch[((size_t)i * 3U) + 2U] == 4U ? 1U : 0U;
    os_test_sum_score(&batch[(size_t)i * 3U], 3U, &measures[i]);
  }

  o_test_numbers_require(batch, sorted, 3U, "the start is not first", __LINE__);
  O_TEST_REQUIRE(met == 1U);
  (void)ordo_search_tell(search, measures);
  asked += (uint32)os_test_run(search, os_test_sum_score, 3U, 1U);
  results = ordo_search_results_get(arena, search);

  /* Ten picks, of which {0 1 2}, {0 1 3}, {0 1 4} and {0 2 3} are over the budget. */
  O_TEST_REQUIRE(asked == 6U && results.complete && results.scored == 6U);
}

/* Weights of 2 never add up to 3, which only trying shows. */
static void os_test_gives_up(NexusDataArena *arena) {
  static const int32             twos[20] = {2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2};
  static const OrdoSearchRole    role     = {{os_test_pool, 20U}, 10U};
  static const OrdoSearchRule    rules[2] = {{{os_test_pool, 20U}, twos, 19, 19}, {{os_test_pool, 1U}, NULL, 1, 0}};
  static const OrdoSearchProblem odd      = {20U, &role, 1U, &rules[0], 1U, 1U, &os_test_highest, 1U, NULL, 0U};
  static const OrdoSearchProblem torn     = {20U, &role, 1U, &rules[1], 1U, 1U, &os_test_highest, 1U, NULL, 0U};

  OrdoSearchSettings settings = {0};
  uint32             empty[10];
  uint32             batch[10];
  uint32             i;

  settings.exhaustive_limit = 1U;

  for (i = 0U; i < 10U; i++) {
    empty[i] = OS_TEST_NONE;
  }

  for (i = 0U; i < 2U; i++) {
    OrdoSearch       *search = ordo_search_create(arena, i == 0U ? &odd : &torn, &settings);
    OrdoSearchResults results;

    O_TEST_REQUIRE(!ordo_search_start_add(search, empty));
    O_TEST_REQUIRE(ordo_search_ask(search, batch, 1U) == 0U);
    O_TEST_REQUIRE(ordo_search_ask(search, batch, 1U) == 0U);
    results = ordo_search_results_get(arena, search);
    O_TEST_REQUIRE(results.status == OSST_NONE_FOUND && !results.complete && results.scored == 0U);
  }

  /* A start that was already asked does not revive a search that asked everything it found. */
  {
    static const OrdoSearchRole    three    = {{os_test_pool, 3U}, 2U};
    static const OrdoSearchProblem tiny     = {3U, &three, 1U, NULL, 0U, 1U, &os_test_highest, 1U, NULL, 0U};
    static const uint32            again[2] = {0U, 1U};

    OrdoSearch *search = ordo_search_create(arena, &tiny, &settings);

    O_TEST_REQUIRE(os_test_run(search, os_test_sum_score, 2U, 1U) == 3U);
    O_TEST_REQUIRE(ordo_search_start_add(search, again));
    O_TEST_REQUIRE(ordo_search_ask(search, batch, 4U) == 0U);
  }
}

/* -------------------------------------------------------------------------- */
/* RANKING                                                                     */
/* -------------------------------------------------------------------------- */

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
/* BOUNDS                                                                      */
/* -------------------------------------------------------------------------- */

/*
Summary: a search over one place filled by items 0 .. count - 1, each with two measures, run to
  its end with the first measure as the objective.
*/
static OrdoSearch *os_test_table_search(NexusDataArena *arena, const real64 *table, uint32 count, const OrdoSearchBound *bounds, uint32 bound_count,
                                        uint32 keep) {
  OrdoSearchRole     role     = {{NULL, 0U}, 1U};
  OrdoSearchProblem  problem  = {0};
  OrdoSearchSettings settings = {0};

  OrdoSearch *search;
  uint32      batch[8];
  real64      measures[16];
  uint32      asked;
  uint32      i;

  role.allowed.items      = os_test_pool;
  role.allowed.count      = count;
  problem.item_count      = count;
  problem.roles           = &role;
  problem.role_count      = 1U;
  problem.measure_count   = 2U;
  problem.objectives      = &os_test_highest;
  problem.objective_count = 1U;
  problem.bounds          = bounds;
  problem.bound_count     = bound_count;
  settings.keep           = keep;

  search = ordo_search_create(arena, &problem, &settings);

  for (;;) {
    asked = ordo_search_ask(search, batch, 8U);

    if (asked == 0U) {
      break;
    }

    for (i = 0U; i < asked; i++) {
      measures[(size_t)i * 2U]        = table[(size_t)batch[i] * 2U];
      measures[((size_t)i * 2U) + 1U] = table[((size_t)batch[i] * 2U) + 1U];
    }

    (void)ordo_search_tell(search, measures);
  }

  return search;
}

/* Summary: requires the listed items, their status and the bounds each misses. */
static void os_test_listed_require(NexusDataArena *arena, const OrdoSearch *search, OrdoSearchStatus status, const uint32 *expected, uint32 count,
                                   const boolean *missed, uint32 bound_count, int line) {
  OrdoSearchResults results;
  uint32            i;

  results = ordo_search_results_get(arena, search);

  if (results.status != status || results.count != count) {
    o_test_failure_report(__FILE__, line, "status or count differs");

    return;
  }

  o_test_numbers_require(results.assemblies, expected, count, "listed items differ", line);

  for (i = 0U; i < count * bound_count; i++) {
    if (results.missed[i] != missed[i]) {
      o_test_failure_report(__FILE__, line, "missed bounds differ");

      return;
    }
  }
}

static const real64 os_test_bound_table[8] = {9.0, 0.0, 1.0, 10.0, 5.0, 12.0, 8.0, 5.0};

static void os_test_met_bounds_alone_are_listed(NexusDataArena *arena) {
  static const OrdoSearchBound bounds[2] = {{1U, OSBK_AT_LEAST, 10.0}, {0U, OSBK_AT_LEAST, 4.0}};
  static const uint32          listed[1] = {2U};
  static const boolean         missed[2] = {FALSE, FALSE};

  OrdoSearch *search = os_test_table_search(arena, os_test_bound_table, 4U, bounds, 2U, 4U);

  os_test_listed_require(arena, search, OSST_FOUND, listed, 1U, missed, 2U, __LINE__);
}

static void os_test_the_closest_are_listed(NexusDataArena *arena) {
  static const OrdoSearchBound bounds[2] = {{1U, OSBK_AT_LEAST, 20.0}, {0U, OSBK_AT_LEAST, 6.0}};
  static const uint32          listed[4] = {3U, 0U, 2U, 1U};
  static const boolean         missed[8] = {TRUE, FALSE, TRUE, FALSE, TRUE, TRUE, TRUE, TRUE};

  /* At most 0 is missed by the value itself: a shortfall relative to 0 would mean nothing. */
  static const OrdoSearchBound none           = {0U, OSBK_AT_MOST, 0.0};
  static const uint32          least_first[4] = {1U, 2U, 3U, 0U};
  static const boolean         all_missed[4]  = {TRUE, TRUE, TRUE, TRUE};

  OrdoSearch *search = os_test_table_search(arena, os_test_bound_table, 4U, bounds, 2U, 4U);

  os_test_listed_require(arena, search, OSST_CLOSEST, listed, 4U, missed, 2U, __LINE__);

  search = os_test_table_search(arena, os_test_bound_table, 4U, &none, 1U, 4U);
  os_test_listed_require(arena, search, OSST_CLOSEST, least_first, 4U, all_missed, 1U, __LINE__);
}

static void os_test_an_update_reorders(NexusDataArena *arena) {
  static const OrdoSearchBound bounds[2] = {{1U, OSBK_AT_LEAST, 20.0}, {0U, OSBK_AT_LEAST, 6.0}};
  static const uint32          first[1]  = {0U};
  static const uint32          third[1]  = {2U};
  static const uint32          never[1]  = {7U};

  static const real64 nearer[2] = {9.0, 19.0};
  static const real64 enough[2] = {9.0, 25.0};
  static const real64 better[2] = {10.0, 30.0};

  static const uint32  after_nearer[4]  = {0U, 3U, 2U, 1U};
  static const boolean nearer_missed[8] = {TRUE, FALSE, TRUE, FALSE, TRUE, TRUE, TRUE, TRUE};
  static const uint32  met_first[1]     = {0U};
  static const uint32  met_both[2]      = {2U, 0U};
  static const boolean none_missed[4]   = {FALSE, FALSE, FALSE, FALSE};

  OrdoSearch       *search = os_test_table_search(arena, os_test_bound_table, 4U, bounds, 2U, 4U);
  OrdoSearchResults results;

  O_TEST_REQUIRE(ordo_search_measures_update(search, first, nearer));
  os_test_listed_require(arena, search, OSST_CLOSEST, after_nearer, 4U, nearer_missed, 2U, __LINE__);

  /* One that meets every bound drops the others from the list; they can still be updated. */
  O_TEST_REQUIRE(ordo_search_measures_update(search, first, enough));
  os_test_listed_require(arena, search, OSST_FOUND, met_first, 1U, none_missed, 2U, __LINE__);
  O_TEST_REQUIRE(ordo_search_measures_update(search, third, better));
  os_test_listed_require(arena, search, OSST_FOUND, met_both, 2U, none_missed, 2U, __LINE__);

  results = ordo_search_results_get(arena, search);
  O_TEST_REQUIRE(results.scored == 4U && results.complete);
  O_TEST_REQUIRE(results.measures[0] == 10.0 && results.measures[1] == 30.0);
  O_TEST_REQUIRE(!ordo_search_measures_update(search, never, better));
  os_test_listed_require(arena, search, OSST_FOUND, met_both, 2U, none_missed, 2U, __LINE__);
}

/* An assembly the search keeps in reserve is not in the results, so nothing changes. */
static void os_test_only_listed_ones_update(NexusDataArena *arena) {
  static const uint32  next[1]    = {3U};
  static const uint32  spare[1]   = {2U};
  static const real64  low[2]     = {0.0, 0.0};
  static const boolean unbound[1] = {FALSE};

  OrdoSearch *search    = os_test_table_search(arena, os_test_bound_table, 4U, NULL, 0U, 1U);
  uint32      listed[1] = {0U};

  O_TEST_REQUIRE(!ordo_search_measures_update(search, spare, low));
  os_test_listed_require(arena, search, OSST_FOUND, listed, 1U, unbound, 0U, __LINE__);

  /* The listed one falls below the reserve, which takes its place. */
  listed[0] = 0U;
  O_TEST_REQUIRE(!ordo_search_measures_update(search, next, low));
  O_TEST_REQUIRE(ordo_search_measures_update(search, listed, low));
  listed[0] = 3U;
  os_test_listed_require(arena, search, OSST_FOUND, listed, 1U, unbound, 0U, __LINE__);
}

/* Places are given in any order within a role. */
static void os_test_an_update_reads_roles(NexusDataArena *arena) {
  static const OrdoSearchRole    role        = {{os_test_pool, 3U}, 2U};
  static const OrdoSearchProblem problem     = {3U, &role, 1U, NULL, 0U, 1U, &os_test_highest, 1U, NULL, 0U};
  static const uint32            reversed[2] = {2U, 1U};
  static const real64            score       = 50.0;

  OrdoSearch *search = ordo_search_create(arena, &problem, NULL);

  O_TEST_REQUIRE(os_test_run(search, os_test_sum_score, 2U, 1U) == 3U);
  O_TEST_REQUIRE(ordo_search_measures_update(search, reversed, &score));
  O_TEST_REQUIRE(ordo_search_results_get(arena, search).measures[0] == score);
}

/* -------------------------------------------------------------------------- */
/* LISTING                                                                     */
/* -------------------------------------------------------------------------- */

/* Summary: the listed assemblies of 3 of the items 0 .. 5, the higher sum of numbers first. */
static void os_test_triples_require(NexusDataArena *arena, uint32 difference, real64 spread, const uint32 *expected, uint32 count, int line) {
  static const OrdoSearchRole    role    = {{os_test_pool, 6U}, 3U};
  static const OrdoSearchProblem problem = {6U, &role, 1U, NULL, 0U, 1U, &os_test_highest, 1U, NULL, 0U};

  OrdoSearchSettings settings = {0};
  OrdoSearchResults  results;
  OrdoSearch        *search;

  settings.keep       = 4U;
  settings.difference = difference;
  settings.spread     = spread;
  search              = ordo_search_create(arena, &problem, &settings);

  (void)os_test_run(search, os_test_sum_score, 3U, 1U);
  results = ordo_search_results_get(arena, search);

  if (results.count != count) {
    o_test_failure_report(__FILE__, line, "count differs");

    return;
  }

  o_test_numbers_require(results.assemblies, expected, count * 3U, "listed assemblies differ", line);
}

static void os_test_listed_ones_differ(NexusDataArena *arena) {
  /* 345; then, by falling sum, each first one that shares at most one item with each above it. */
  static const uint32 two_apart[12]  = {3U, 4U, 5U, 1U, 2U, 5U, 0U, 2U, 4U, 0U, 1U, 3U};
  static const uint32 three_apart[6] = {3U, 4U, 5U, 0U, 1U, 2U};
  static const uint32 one_apart[12]  = {3U, 4U, 5U, 2U, 4U, 5U, 1U, 4U, 5U, 2U, 3U, 5U};

  os_test_triples_require(arena, 1U, 0.0, one_apart, 4U, __LINE__);
  os_test_triples_require(arena, 2U, 0.0, two_apart, 4U, __LINE__);
  os_test_triples_require(arena, 3U, 0.0, three_apart, 2U, __LINE__);
  os_test_triples_require(arena, 4U, 0.0, one_apart, 1U, __LINE__);
}

/*
A spread also lists one that holds too few other items but whose measure stands apart. The sums
of three of 0 .. 5 are 3 to 12 with a variance of 5.25, so 2 standard deviations are 4.58: under
the 12 of 345 come the best at most 7, then the best at most 2, which there is none of.
*/
static void os_test_spread_lists_the_far_apart(NexusDataArena *arena) {
  static const uint32 expected[6] = {3U, 4U, 5U, 0U, 2U, 5U};

  os_test_triples_require(arena, 4U, 2.0, expected, 2U, __LINE__);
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

  /* Above the limit it climbs: it may meet every assembly, and still does not call that all. */
  for (i = 0U; i < 2U; i++) {
    settings.exhaustive_limit = below[i];
    search                    = ordo_search_create(arena, &problem, &settings);
    O_TEST_REQUIRE(os_test_run(search, os_test_sum_score, 3U, 1U) == 10U);
    results = ordo_search_results_get(arena, search);
    O_TEST_REQUIRE(results.status == OSST_FOUND && !results.complete);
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

static void os_test_broken_rules_are_named(NexusDataArena *arena) {
  static const int32             twos[20] = {2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2};
  static const OrdoSearchRole    role     = {{os_test_pool, 20U}, 10U};
  static const OrdoSearchRule    odd[2]   = {{{os_test_pool, 20U}, NULL, 0, ORDO_SEARCH_NO_MAXIMUM}, {{os_test_pool, 20U}, twos, 19, 19}};
  static const OrdoSearchProblem gives_up = {20U, &role, 1U, odd, 2U, 1U, &os_test_highest, 1U, NULL, 0U};

  static const OrdoSearchRole    pair      = {{os_test_pool, 4U}, 2U};
  static const OrdoSearchRule    two[2]    = {{{os_test_pool, 4U}, NULL, 0, 2}, {{os_test_pool, 4U}, twos, ORDO_SEARCH_NO_MINIMUM, 3}};
  static const OrdoSearchProblem one_alone = {4U, &pair, 1U, two, 2U, 1U, &os_test_highest, 1U, NULL, 0U};

  /* Each rule can be met by itself: only together can they not. */
  static const OrdoSearchRule    apart[2] = {{{os_test_pool, 2U}, NULL, 2, 2}, {{os_test_pool, 2U}, NULL, ORDO_SEARCH_NO_MINIMUM, 1}};
  static const OrdoSearchProblem together = {4U, &pair, 1U, apart, 2U, 1U, &os_test_highest, 1U, NULL, 0U};

  OrdoSearchSettings settings = {0};
  OrdoSearchResults  results;
  OrdoSearch        *search;
  uint32             batch[10];

  settings.exhaustive_limit = 1U;
  search                    = ordo_search_create(arena, &gives_up, &settings);
  results                   = ordo_search_results_get(arena, search);
  O_TEST_REQUIRE(results.status == OSST_NONE_FOUND && results.broken_rule_count == 0U);
  O_TEST_REQUIRE(ordo_search_ask(search, batch, 1U) == 0U);
  results = ordo_search_results_get(arena, search);
  O_TEST_REQUIRE(results.status == OSST_NONE_FOUND && results.broken_rule_count == 1U);
  O_TEST_REQUIRE(results.broken_rule_count == 1U && results.broken_rules[0] == 1U);

  search = ordo_search_create(arena, &one_alone, NULL);
  O_TEST_REQUIRE(ordo_search_ask(search, batch, 1U) == 0U);
  results = ordo_search_results_get(arena, search);
  O_TEST_REQUIRE(results.status == OSST_IMPOSSIBLE && results.broken_rule_count == 1U);
  O_TEST_REQUIRE(results.broken_rule_count == 1U && results.broken_rules[0] == 1U);

  search = ordo_search_create(arena, &together, NULL);
  O_TEST_REQUIRE(ordo_search_ask(search, batch, 1U) == 0U);
  results = ordo_search_results_get(arena, search);
  O_TEST_REQUIRE(results.status == OSST_IMPOSSIBLE && results.broken_rule_count == 0U);
}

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
    problem.bound_count = 1U;
    break;
  case 18U:
  case 19U:
  case 20U:
    bound.measure       = which == 18U ? 1U : 0U;
    bound.kind          = which == 19U ? (OrdoSearchBoundKind)2 : OSBK_AT_LEAST;
    bound.value         = which == 20U ? REAL64_MAX_VAL * 2.0 : 0.0;
    problem.bounds      = &bound;
    problem.bound_count = 1U;
    break;
  default:
    settings.spread = -1.0;
    break;
  }

  (void)ordo_search_create(arena, &problem, &settings);
}

/* What would answer another question than the one asked is refused by every build, not by Debug ones alone. */
static void os_test_every_build_refuses(NexusDataArena *arena) {
  static const uint32 cases[2] = {11U, 21U}; /* no measure, a negative spread */

  jmp_buf         recovery_point;
  volatile uint32 refused = 0U;
  volatile uint32 index;

  for (index = 0U; index < 2U; index += 1U) {
    if (setjmp(recovery_point) == 0) {
      nexus_program_recovery_arm(&recovery_point);
      os_test_create_refusal(arena, cases[index]);
      nexus_program_recovery_disarm();
    } else {
      refused += 1U;
    }
  }

  O_TEST_REQUIRE(refused == 2U);
}

#if NEXUS_DEVELOPER_MODE
static void os_test_programmer_errors(NexusDataArena *arena) {
  /* Each case is one broken precondition; control must come back through the recovery point. */

  static const OrdoSearchRole    role    = {{os_test_pool, 3U}, 2U};
  static const OrdoSearchProblem problem = {3U, &role, 1U, NULL, 0U, 1U, &os_test_highest, 1U, NULL, 0U};

  jmp_buf         recovery_point;
  const uint32    case_count = 32U; /* 22 of create, then ask, tell, results_get and measures_update */
  volatile uint32 refused    = 0U;
  volatile uint32 index;

  for (index = 0U; index < case_count; index++) {
    OrdoSearch *search      = ordo_search_create(arena, &problem, NULL);
    uint32      batch[2]    = {0U, 0U};
    real64      measures[1] = {0.0};

    if (index == 25U || index == 27U) {
      (void)ordo_search_ask(search, batch, 1U);
    }

    if (index == 27U || index == 31U) {
      measures[0] = REAL64_MAX_VAL * 2.0;
    }

    if (setjmp(recovery_point) == 0) {
      nexus_program_recovery_arm(&recovery_point);

      switch (index) {
      case 22U:
        (void)ordo_search_ask(search, batch, 0U);
        break;
      case 23U:
        (void)ordo_search_tell(search, measures); /* nothing asked */
        break;
      case 24U:
        (void)ordo_search_ask(search, NULL, 1U);
        break;
      case 25U:
        (void)ordo_search_ask(search, batch, 1U); /* not told yet */
        break;
      case 26U:
        (void)ordo_search_results_get(arena, NULL);
        break;
      case 27U:
        (void)ordo_search_tell(search, measures);
        break;
      case 28U:
        (void)ordo_search_measures_update(NULL, batch, measures);
        break;
      case 29U:
        (void)ordo_search_measures_update(search, NULL, measures);
        break;
      case 30U:
        (void)ordo_search_measures_update(search, batch, NULL);
        break;
      case 31U:
        (void)ordo_search_measures_update(search, batch, measures);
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
  os_test_large_repeats(&arena);
  os_test_climb_reaches_the_best(&arena);
  os_test_climb_then_every_other(&arena);
  os_test_starts_are_asked_first(&arena);
  os_test_starts_and_rules(&arena);
  os_test_gives_up(&arena);
  os_test_bands_tie(&arena);
  os_test_thresholds_tie(&arena);
  os_test_seed_sets_the_order(&arena);
  os_test_exhaustive_limit(&arena);
  os_test_shared_items_are_listed_once(&arena);
  os_test_impossible(&arena);
  os_test_broken_rules_are_named(&arena);
  os_test_met_bounds_alone_are_listed(&arena);
  os_test_the_closest_are_listed(&arena);
  os_test_an_update_reorders(&arena);
  os_test_only_listed_ones_update(&arena);
  os_test_an_update_reads_roles(&arena);
  os_test_listed_ones_differ(&arena);
  os_test_spread_lists_the_far_apart(&arena);

  os_test_every_build_refuses(&arena);

#if NEXUS_DEVELOPER_MODE
  os_test_programmer_errors(&arena);
#endif

  nexus_data_arena_release(&arena);

  return o_test_failures == 0 ? 0 : 1;
}
