#include <setjmp.h>

#include <nexus.h>

#include "../ordo.h"

#include "./o_test.h"

/* Summary: expected holds one '1' or '0' per item. */
static void o_test_chosen_require(const OrdoSolution *solution, const char *expected, int line) {
  uint32 i;

  if (solution->status != OSS_SOLVED || solution->chosen == NULL) {
    o_test_failure_report(__FILE__, line, "not solved");

    return;
  }

  for (i = 0U; expected[i] != '\0'; i++) {
    if (solution->chosen[i] != (expected[i] == '1' ? TRUE : FALSE)) {
      o_test_failure_report(__FILE__, line, "chosen items differ");

      return;
    }
  }
}

static void o_test_requirements_and_incompatibility(NexusDataArena *arena) {
  static const uint32    zero[1]      = {0U};
  static const uint32    providers[2] = {1U, 2U};
  static const uint32    one[1]       = {1U};
  static const OrdoItems when_zero[1] = {{zero, 1U}};
  static const OrdoItems both[2]      = {{zero, 1U}, {one, 1U}};
  OrdoConstraint         constraints[3];
  OrdoProblem            problem;
  OrdoSolution           solution;

  constraints[0].kind       = OCK_IMPLIES; /* 0 must be chosen */
  constraints[0].when       = NULL;
  constraints[0].when_count = 0U;
  constraints[0].any.items  = zero;
  constraints[0].any.count  = 1U;
  constraints[1].kind       = OCK_IMPLIES; /* 0 needs 1 or 2 */
  constraints[1].when       = when_zero;
  constraints[1].when_count = 1U;
  constraints[1].any.items  = providers;
  constraints[1].any.count  = 2U;

  problem.item_count       = 3U;
  problem.constraint_count = 2U;
  problem.constraints      = constraints;
  problem.wish_count       = 0U;
  problem.wishes           = NULL;

  /* 2 is left out first, so the lower number 1 wins the tie. */
  solution = ordo_solution_compute(arena, &problem, 0U);
  o_test_chosen_require(&solution, "110", __LINE__);

  constraints[2].kind       = OCK_IMPLIES; /* 0 and 1 are incompatible */
  constraints[2].when       = both;
  constraints[2].when_count = 2U;
  constraints[2].any.items  = NULL;
  constraints[2].any.count  = 0U;
  problem.constraint_count  = 3U;

  solution = ordo_solution_compute(arena, &problem, 0U);
  o_test_chosen_require(&solution, "101", __LINE__);
}

static void o_test_at_most_one_and_impossible(NexusDataArena *arena) {
  static const uint32 repeated[4] = {0U, 0U, 1U, 0U};
  static const uint32 zero[1]     = {0U};
  static const uint32 one[1]      = {1U};
  OrdoConstraint      constraints[3];
  OrdoProblem         problem;
  OrdoSolution        solution;

  constraints[0].kind       = OCK_AT_MOST_ONE;
  constraints[0].when       = NULL;
  constraints[0].when_count = 0U;
  constraints[0].any.items  = repeated;
  constraints[0].any.count  = 4U;
  constraints[1].kind       = OCK_IMPLIES;
  constraints[1].when       = NULL;
  constraints[1].when_count = 0U;
  constraints[1].any.items  = zero;
  constraints[1].any.count  = 1U;

  problem.item_count       = 2U;
  problem.constraint_count = 2U;
  problem.constraints      = constraints;
  problem.wish_count       = 0U;
  problem.wishes           = NULL;

  /* A repeated item counts once, so choosing 0 is allowed. */
  solution = ordo_solution_compute(arena, &problem, 0U);
  o_test_chosen_require(&solution, "10", __LINE__);

  constraints[2]           = constraints[1];
  constraints[2].any.items = one;
  problem.constraint_count = 3U;

  solution = ordo_solution_compute(arena, &problem, 0U);
  O_TEST_REQUIRE(solution.status == OSS_IMPOSSIBLE);
  O_TEST_REQUIRE(solution.chosen == NULL && solution.wish_states == NULL);

  problem.item_count       = 0U;
  problem.constraint_count = 0U;
  problem.constraints      = NULL;
  solution                 = ordo_solution_compute(arena, &problem, 0U);
  O_TEST_REQUIRE(solution.status == OSS_SOLVED && solution.chosen != NULL && solution.steps == 0U);
}

static void o_test_states_require(const OrdoSolution *solution, const OrdoWishState *expected, uint32 count, int line) {
  uint32 i;

  if (solution->wish_states == NULL) {
    o_test_failure_report(__FILE__, line, "no wish states");

    return;
  }

  for (i = 0U; i < count; i++) {
    if (solution->wish_states[i] != expected[i]) {
      o_test_failure_report(__FILE__, line, "wish states differ");

      return;
    }
  }
}

static void o_test_wishes_and_breakable_constraints(NexusDataArena *arena) {
  /*
  0 must be chosen and needs 1 (a version range); it also needs 1 or 2 (the requirement without
  the range).
  */

  static const uint32         zero[1]        = {0U};
  static const uint32         one[1]         = {1U};
  static const uint32         providers[2]   = {1U, 2U};
  static const OrdoItems      when_zero[1]   = {{zero, 1U}};
  static const OrdoConstraint constraints[4] = {{OCK_IMPLIES, NULL, 0U, {zero, 1U}},
                                                {OCK_IMPLIES, when_zero, 1U, {one, 1U}},
                                                {OCK_IMPLIES, when_zero, 1U, {providers, 2U}},
                                                {OCK_AT_MOST_ONE, NULL, 0U, {providers, 2U}}};
  const OrdoWishState         states[3]      = {OWS_GRANTED, OWS_REFUSED, OWS_GRANTED}; /* the same for both rankings */
  OrdoWish                    wishes[3];
  OrdoProblem                 problem;
  OrdoSolution                solution;

  problem.item_count       = 3U;
  problem.constraint_count = 4U;
  problem.constraints      = constraints;
  problem.wish_count       = 3U;
  problem.wishes           = wishes;

  /* Keeping the range first: 1 is chosen, so 2 cannot be. */
  wishes[0].kind  = OWK_CONSTRAINT;
  wishes[0].index = 1U;
  wishes[1].kind  = OWK_CHOSEN;
  wishes[1].index = 2U;
  wishes[2].kind  = OWK_UNCHOSEN;
  wishes[2].index = 2U;
  solution        = ordo_solution_compute(arena, &problem, 0U);
  o_test_chosen_require(&solution, "110", __LINE__);
  o_test_states_require(&solution, states, 3U, __LINE__);

  /* Wishing 2 first breaks the range. */
  wishes[0].kind  = OWK_CHOSEN;
  wishes[0].index = 2U;
  wishes[1].kind  = OWK_CONSTRAINT;
  wishes[1].index = 1U;
  wishes[2].kind  = OWK_CHOSEN;
  wishes[2].index = 2U;
  solution        = ordo_solution_compute(arena, &problem, 0U);
  o_test_chosen_require(&solution, "101", __LINE__);
  o_test_states_require(&solution, states, 3U, __LINE__);
}

static void o_test_version_preference(NexusDataArena *arena) {
  /*
  The recipe of the header: three versions 0 (oldest) to 2, exactly one wanted by something
  else.
  */

  static const uint32         versions[3]    = {0U, 1U, 2U};
  static const uint32         newest[1]      = {2U};
  static const OrdoConstraint constraints[3] = {
      {OCK_AT_MOST_ONE, NULL, 0U, {versions, 3U}}, {OCK_IMPLIES, NULL, 0U, {versions, 3U}}, {OCK_IMPLIES, NULL, 0U, {newest, 1U}}};
  static const OrdoWish wishes[2] = {{OWK_UNCHOSEN, 0U}, {OWK_UNCHOSEN, 1U}};
  OrdoProblem           problem;
  OrdoSolution          solution;

  problem.item_count       = 3U;
  problem.constraint_count = 2U;
  problem.constraints      = constraints;
  problem.wish_count       = 2U;
  problem.wishes           = wishes;

  solution = ordo_solution_compute(arena, &problem, 0U);
  o_test_chosen_require(&solution, "001", __LINE__);

  /* Without the requirement, the wishes force nothing. */
  problem.constraint_count = 1U;
  solution                 = ordo_solution_compute(arena, &problem, 0U);
  o_test_chosen_require(&solution, "000", __LINE__);
}

static void o_test_large_at_most_one(NexusDataArena *arena) {
  /*
  A set larger than any the random problems make, so that each pair of a long list is shown to
  exclude each other.
  */

  uint32         items[41];
  OrdoConstraint constraints[3];
  OrdoWish       wishes[1];
  OrdoProblem    problem;
  OrdoSolution   solution;
  uint32         pair[2];
  uint32         first;
  uint32         second;
  uint32         i;

  for (i = 0U; i < 40U; i++) {
    items[i] = i;
  }

  items[40]                 = 7U; /* a repeat */
  constraints[0].kind       = OCK_AT_MOST_ONE;
  constraints[0].when       = NULL;
  constraints[0].when_count = 0U;
  constraints[0].any.items  = items;
  constraints[0].any.count  = 41U;

  for (i = 1U; i < 3U; i++) {
    constraints[i].kind       = OCK_IMPLIES;
    constraints[i].when       = NULL;
    constraints[i].when_count = 0U;
    constraints[i].any.items  = &pair[i - 1U];
    constraints[i].any.count  = 1U;
  }

  problem.item_count       = 40U;
  problem.constraint_count = 3U;
  problem.constraints      = constraints;
  problem.wish_count       = 0U;
  problem.wishes           = NULL;

  for (first = 0U; first < 40U; first++) {
    for (second = first; second < 40U; second++) {
      pair[0]  = first;
      pair[1]  = second;
      solution = ordo_solution_compute(arena, &problem, 0U);
      O_TEST_REQUIRE(solution.status == (first == second ? OSS_SOLVED : OSS_IMPOSSIBLE));
    }
  }

  /* Wished relaxed, the set holds two items. */
  pair[0]            = 3U;
  pair[1]            = 39U;
  wishes[0].kind     = OWK_CONSTRAINT;
  wishes[0].index    = 0U;
  problem.wish_count = 1U;
  problem.wishes     = wishes;
  solution           = ordo_solution_compute(arena, &problem, 0U);
  O_TEST_REQUIRE(solution.status == OSS_SOLVED && solution.wish_states[0] == OWS_REFUSED);
  O_TEST_REQUIRE(solution.chosen[3] && solution.chosen[39] && !solution.chosen[7]);
}

static void o_test_many_unmet_wishes(NexusDataArena *arena) {
  /*
  A problem the size of a large package set, two versions of each package and the old one wished
  away: every wish needs the search to change its first answer. A search for each on its own
  would not finish in the test's time.
  */

  const uint32    package_count = 50000U;
  uint32         *items         = (uint32 *)nexus_data_arena_allocate(arena, 2U * (uint_large)package_count * NEXUS_SIZEOF(uint32));
  OrdoConstraint *constraints   = (OrdoConstraint *)nexus_data_arena_allocate(arena, (uint_large)package_count * NEXUS_SIZEOF(OrdoConstraint));
  OrdoWish       *wishes        = (OrdoWish *)nexus_data_arena_allocate(arena, (uint_large)package_count * NEXUS_SIZEOF(OrdoWish));
  OrdoProblem     problem;
  OrdoSolution    solution;
  uint32          granted = 0U;
  uint32          newest  = 0U;
  uint32          i;

  for (i = 0U; i < package_count; i++) {
    items[2U * (uint_large)i]        = 2U * i;
    items[(2U * (uint_large)i) + 1U] = (2U * i) + 1U;
    constraints[i].kind              = OCK_IMPLIES;
    constraints[i].when              = NULL;
    constraints[i].when_count        = 0U;
    constraints[i].any.items         = &items[2U * (uint_large)i];
    constraints[i].any.count         = 2U;
    wishes[i].kind                   = OWK_UNCHOSEN;
    wishes[i].index                  = 2U * i;
  }

  problem.item_count       = 2U * package_count;
  problem.constraint_count = package_count;
  problem.constraints      = constraints;
  problem.wish_count       = package_count;
  problem.wishes           = wishes;

  solution = ordo_solution_compute(arena, &problem, 0U);
  O_TEST_REQUIRE(solution.status == OSS_SOLVED && solution.steps == 0U);

  for (i = 0U; solution.status == OSS_SOLVED && i < package_count; i++) {
    granted += solution.wish_states[i] == OWS_GRANTED ? 1U : 0U;
    newest += !solution.chosen[2U * (uint_large)i] && solution.chosen[(2U * (uint_large)i) + 1U] ? 1U : 0U;
  }

  O_TEST_REQUIRE(granted == package_count && newest == package_count);
}

static void o_test_list_require(const uint32 *list, uint32 count, const char *expected, int line) {
  uint32 i;

  for (i = 0U; expected[i] != '\0' && i < count; i++) {
    if (list[i] != (uint32)(expected[i] - '0')) {
      break;
    }
  }

  if (expected[i] != '\0' || i != count) {
    o_test_failure_report(__FILE__, line, "conflict members differ");
  }
}

/* Summary: constraints and wishes hold one digit per expected member. */
static void o_test_conflict_require(const OrdoConflict *conflict, const char *constraints, const char *wishes, int line) {
  o_test_list_require(conflict->constraints, conflict->constraint_count, constraints, line);
  o_test_list_require(conflict->wishes, conflict->wish_count, wishes, line);

  if (!conflict->reduced) {
    o_test_failure_report(__FILE__, line, "conflict not reduced");
  }
}

static void o_test_conflict_of_impossible(NexusDataArena *arena) {
  /* 0 and 1 must both be chosen but exclude each other; 2 has nothing to do with it. */

  static const uint32         items[3]       = {0U, 1U, 2U};
  static const OrdoConstraint constraints[4] = {{OCK_IMPLIES, NULL, 0U, {&items[2], 1U}},
                                                {OCK_AT_MOST_ONE, NULL, 0U, {items, 2U}},
                                                {OCK_IMPLIES, NULL, 0U, {&items[0], 1U}},
                                                {OCK_IMPLIES, NULL, 0U, {&items[1], 1U}}};
  static const OrdoWish       wishes[1]      = {{OWK_CHOSEN, 2U}};
  static const OrdoProblem    problem        = {3U, 4U, constraints, 1U, wishes};
  OrdoSolution                solution;
  OrdoConflict                conflict;

  solution = ordo_solution_compute(arena, &problem, 0U);
  O_TEST_REQUIRE(solution.status == OSS_IMPOSSIBLE);

  conflict = ordo_conflict_compute(arena, &problem, &solution, ORDO_INDEX_NONE, 0U);
  o_test_conflict_require(&conflict, "123", "", __LINE__);
}

static void o_test_conflict_of_refused_wish(NexusDataArena *arena) {
  /*
  0 must be chosen; keeping its version range (1) then forbids 2, which an earlier wish asks
  for.
  */

  static const uint32         items[4]       = {0U, 1U, 2U, 3U};
  static const OrdoItems      when_zero[1]   = {{items, 1U}};
  static const OrdoConstraint constraints[4] = {{OCK_IMPLIES, NULL, 0U, {&items[0], 1U}},
                                                {OCK_IMPLIES, when_zero, 1U, {&items[1], 1U}},
                                                {OCK_IMPLIES, when_zero, 1U, {&items[1], 2U}},
                                                {OCK_AT_MOST_ONE, NULL, 0U, {&items[1], 2U}}};
  static const OrdoWish       wishes[5]      = {{OWK_CHOSEN, 2U}, {OWK_UNCHOSEN, 3U}, {OWK_CONSTRAINT, 1U}, {OWK_UNCHOSEN, 0U}, {OWK_CHOSEN, 1U}};
  static const OrdoProblem    problem        = {4U, 4U, constraints, 5U, wishes};
  OrdoSolution                solution;
  OrdoConflict                conflict;

  solution = ordo_solution_compute(arena, &problem, 0U);
  O_TEST_REQUIRE(solution.status == OSS_SOLVED && solution.wish_states[2] == OWS_REFUSED && solution.wish_states[3] == OWS_REFUSED);

  conflict = ordo_conflict_compute(arena, &problem, &solution, 2U, 0U);
  o_test_conflict_require(&conflict, "03", "02", __LINE__);

  /* The constraints alone stand in the way of leaving 0 out. */
  conflict = ordo_conflict_compute(arena, &problem, &solution, 3U, 0U);
  o_test_conflict_require(&conflict, "0", "3", __LINE__);
}

#if NEXUS_DEVELOPER_MODE
static void o_test_conflict_programmer_errors(NexusDataArena *arena) {
  /* Each case is one broken precondition; control must come back through the recovery point. */

  jmp_buf                     recovery_point;
  static const uint32         zero[1]        = {0U};
  static const OrdoConstraint constraints[1] = {{OCK_IMPLIES, NULL, 0U, {zero, 1U}}};
  static const OrdoWish       wishes[2]      = {{OWK_CHOSEN, 0U}, {OWK_UNCHOSEN, 0U}};
  static const OrdoProblem    problem        = {1U, 1U, constraints, 2U, wishes};
  const uint32                case_count     = 7U;
  volatile uint32             refused        = 0U;
  volatile uint32             index;
  OrdoSolution                solved;
  OrdoSolution                gave_up;

  solved = ordo_solution_compute(arena, &problem, 0U);
  O_TEST_REQUIRE(solved.status == OSS_SOLVED);
  gave_up             = solved;
  gave_up.status      = OSS_GAVE_UP;
  gave_up.chosen      = NULL;
  gave_up.wish_states = NULL;

  /*
  A granted wish, a wish that does not exist, a solved problem, a gave-up one (both ways) and
  NULL arguments.
  */
  for (index = 0U; index < case_count; index++) {
    NexusDataArena     *used_arena    = arena;
    const OrdoProblem  *used_problem  = &problem;
    const OrdoSolution *used_solution = &solved;
    uint32              wish          = 1U;

    switch (index) {
    case 0U:
      used_arena = NULL;
      break;
    case 1U:
      used_problem = NULL;
      break;
    case 2U:
      used_solution = NULL;
      break;
    case 3U:
      wish = 0U;
      break;
    case 4U:
      wish = 2U;
      break;
    case 5U:
      used_solution = &gave_up;
      break;
    default:
      used_solution = &gave_up;
      wish          = ORDO_INDEX_NONE;
      break;
    }

    if (setjmp(recovery_point) == 0) {
      nexus_program_recovery_arm(&recovery_point);
      (void)ordo_conflict_compute(used_arena, used_problem, used_solution, wish, 0U);
    } else {
      refused++;
    }

    nexus_program_recovery_disarm();
  }

  O_TEST_REQUIRE(refused == case_count);

  refused = 0U;

  if (setjmp(recovery_point) == 0) {
    nexus_program_recovery_arm(&recovery_point);
    (void)ordo_conflict_compute(arena, &problem, &solved, ORDO_INDEX_NONE, 0U);
  } else {
    refused++;
  }

  nexus_program_recovery_disarm();
  O_TEST_REQUIRE(refused == 1U);
}
#endif

/* Small enough to try every selection; large enough for wishes to get in each other's way. */
#define O_TEST_ITEM_CAPACITY       9U
#define O_TEST_CONSTRAINT_CAPACITY 16U
#define O_TEST_WISH_CAPACITY       8U
#define O_TEST_SET_CAPACITY        3U
#define O_TEST_DENSE_ITEM_COUNT    14U
#define O_TEST_DENSE_COUNT         60U
#define O_TEST_DENSE_PROBLEM_COUNT 600U
#define O_TEST_PROBLEM_COUNT       20000U

typedef struct OTestProblem {
  OrdoProblem    problem;
  OrdoConstraint constraints[O_TEST_DENSE_COUNT];
  OrdoItems      when[O_TEST_DENSE_COUNT][O_TEST_SET_CAPACITY];
  uint32         when_items[O_TEST_DENSE_COUNT][O_TEST_SET_CAPACITY][O_TEST_SET_CAPACITY];
  uint32         any_items[O_TEST_DENSE_COUNT][O_TEST_SET_CAPACITY + 1U];
  OrdoWish       wishes[O_TEST_WISH_CAPACITY];
} OTestProblem;

static void o_test_items_generate(NexusRandomGenerator *generator, uint32 item_count, uint32 *items, uint32 count) {
  uint32 i;

  for (i = 0U; i < count; i++) {
    items[i] = o_test_random(generator, item_count);
  }
}

static void o_test_problem_generate(NexusRandomGenerator *generator, OTestProblem *test) {
  uint32 c;
  uint32 set_index;
  uint32 i;

  test->problem.item_count       = 1U + o_test_random(generator, O_TEST_ITEM_CAPACITY);
  test->problem.constraint_count = o_test_random(generator, O_TEST_CONSTRAINT_CAPACITY + 1U);
  test->problem.constraints      = test->constraints;
  test->problem.wish_count       = o_test_random(generator, O_TEST_WISH_CAPACITY + 1U);
  test->problem.wishes           = test->wishes;

  for (c = 0U; c < test->problem.constraint_count; c++) {
    OrdoConstraint *constraint = &test->constraints[c];

    constraint->kind       = o_test_random(generator, 4U) == 0U ? OCK_AT_MOST_ONE : OCK_IMPLIES;
    constraint->when       = test->when[c];
    constraint->when_count = o_test_random(generator, O_TEST_SET_CAPACITY);
    constraint->any.items  = test->any_items[c];
    constraint->any.count  = o_test_random(generator, O_TEST_SET_CAPACITY + 2U);
    o_test_items_generate(generator, test->problem.item_count, test->any_items[c], constraint->any.count);

    for (set_index = 0U; set_index < constraint->when_count; set_index++) {
      test->when[c][set_index].items = test->when_items[c][set_index];
      test->when[c][set_index].count = o_test_random(generator, 12U) == 0U ? 0U : 1U + o_test_random(generator, O_TEST_SET_CAPACITY);
      o_test_items_generate(generator, test->problem.item_count, test->when_items[c][set_index], test->when[c][set_index].count);
    }
  }

  for (i = 0U; i < test->problem.wish_count; i++) {
    OrdoWish *wish = &test->wishes[i];

    wish->kind = (OrdoWishKind)o_test_random(generator, 3U);

    if (wish->kind == OWK_CONSTRAINT && test->problem.constraint_count == 0U) {
      wish->kind = OWK_CHOSEN;
    }

    wish->index = o_test_random(generator, wish->kind == OWK_CONSTRAINT ? test->problem.constraint_count : test->problem.item_count);
  }
}

/* Summary: a selection is a bit per item. */
static boolean o_test_items_any(const OrdoItems *items, uint32 selection) {
  uint32 i;

  for (i = 0U; i < items->count; i++) {
    if ((selection >> items->items[i]) & 1U) {
      return TRUE;
    }
  }

  return FALSE;
}

static boolean o_test_constraint_holds(const OrdoConstraint *constraint, uint32 selection) {
  uint32 chosen = 0U;
  uint32 i;
  uint32 set_index;

  if (constraint->kind == OCK_AT_MOST_ONE) {
    for (i = 0U; i < constraint->any.count; i++) {
      chosen |= selection & (1U << constraint->any.items[i]);
    }

    return (chosen & (chosen - 1U)) == 0U ? TRUE : FALSE;
  }

  for (set_index = 0U; set_index < constraint->when_count; set_index++) {
    if (!o_test_items_any(&constraint->when[set_index], selection)) {
      return TRUE;
    }
  }

  return o_test_items_any(&constraint->any, selection);
}

static boolean o_test_wish_holds(const OrdoProblem *problem, const OrdoWish *wish, uint32 selection) {
  if (wish->kind == OWK_CONSTRAINT) {
    return o_test_constraint_holds(&problem->constraints[wish->index], selection);
  }

  return ((selection >> wish->index) & 1U) == (wish->kind == OWK_CHOSEN ? 1U : 0U) ? TRUE : FALSE;
}

/* Summary: whether every constraint that no wish names holds. */
static boolean o_test_selection_valid(const OrdoProblem *problem, uint32 selection) {
  uint32 c;
  uint32 i;

  for (c = 0U; c < problem->constraint_count; c++) {
    for (i = 0U; i < problem->wish_count; i++) {
      if (problem->wishes[i].kind == OWK_CONSTRAINT && problem->wishes[i].index == c) {
        break;
      }
    }

    if (i == problem->wish_count && !o_test_constraint_holds(&problem->constraints[c], selection)) {
      return FALSE;
    }
  }

  return TRUE;
}

/* Summary: the best valid selection, found by trying every one. */
static boolean o_test_exhaustive_search(const OrdoProblem *problem, uint32 *out_selection) {
  /*
  Every selection is tried. The best one is valid, grants the wishes of the highest ranks, and
  among those is the smallest number: leaving items out from the highest number down.
  */

  boolean found      = FALSE;
  uint32  best_score = 0U;
  uint32  selection;
  uint32  i;

  for (selection = 0U; selection < (1U << problem->item_count); selection++) {
    uint32 score = 0U;

    if (!o_test_selection_valid(problem, selection)) {
      continue;
    }

    for (i = 0U; i < problem->wish_count; i++) {
      score = (score << 1U) | (o_test_wish_holds(problem, &problem->wishes[i], selection) ? 1U : 0U);
    }

    if (!found || score > best_score) {
      found          = TRUE;
      best_score     = score;
      *out_selection = selection;
    }
  }

  return found;
}

static uint32 o_test_selection_of(const OrdoSolution *solution, uint32 item_count) {
  uint32 selection = 0U;
  uint32 i;

  for (i = 0U; i < item_count; i++) {
    selection |= solution->chosen[i] ? 1U << i : 0U;
  }

  return selection;
}

/* Summary: random three-literal clauses, about half of the problems impossible. */
static void o_test_dense_generate(NexusRandomGenerator *generator, OTestProblem *test) {
  /*
  Clauses of three random literals near the density where half are impossible, so that the
  search must learn and jump back.
  */

  uint32 c;
  uint32 i;

  test->problem.item_count       = O_TEST_DENSE_ITEM_COUNT;
  test->problem.constraint_count = 50U + o_test_random(generator, O_TEST_DENSE_COUNT - 50U + 1U);
  test->problem.constraints      = test->constraints;
  test->problem.wish_count       = O_TEST_WISH_CAPACITY;
  test->problem.wishes           = test->wishes;

  for (c = 0U; c < test->problem.constraint_count; c++) {
    OrdoConstraint *constraint = &test->constraints[c];

    constraint->kind       = OCK_IMPLIES;
    constraint->when       = test->when[c];
    constraint->when_count = 0U;
    constraint->any.items  = test->any_items[c];
    constraint->any.count  = 0U;

    for (i = 0U; i < 3U; i++) {
      const uint32 item = o_test_random(generator, O_TEST_DENSE_ITEM_COUNT);

      if (o_test_random(generator, 2U) == 0U) {
        test->any_items[c][constraint->any.count++] = item;
      } else {
        test->when_items[c][constraint->when_count][0] = item;
        test->when[c][constraint->when_count].items    = test->when_items[c][constraint->when_count];
        test->when[c][constraint->when_count].count    = 1U;
        constraint->when_count++;
      }
    }
  }

  for (i = 0U; i < test->problem.wish_count; i++) {
    OrdoWish *wish = &test->wishes[i];

    wish->kind  = (OrdoWishKind)o_test_random(generator, 3U);
    wish->index = o_test_random(generator, wish->kind == OWK_CONSTRAINT ? test->problem.constraint_count : test->problem.item_count);
  }
}

static boolean o_test_constraint_wished(const OrdoProblem *problem, uint32 constraint) {
  uint32 i;

  for (i = 0U; i < problem->wish_count; i++) {
    if (problem->wishes[i].kind == OWK_CONSTRAINT && problem->wishes[i].index == constraint) {
      return TRUE;
    }
  }

  return FALSE;
}

/* Summary: whether the conflict still clashes without the member at position dropped. */
static boolean o_test_conflict_clashes(const OrdoProblem *problem, const OrdoConflict *conflict, uint32 dropped) {
  uint32 selection;
  uint32 i;

  for (selection = 0U; selection < (1U << problem->item_count); selection++) {
    for (i = 0U; i < conflict->constraint_count + conflict->wish_count; i++) {
      if (i == dropped) {
        continue;
      }

      if (i < conflict->constraint_count
              ? !o_test_constraint_holds(&problem->constraints[conflict->constraints[i]], selection)
              : !o_test_wish_holds(problem, &problem->wishes[conflict->wishes[i - conflict->constraint_count]], selection)) {
        break;
      }
    }

    if (i == conflict->constraint_count + conflict->wish_count) {
      return FALSE;
    }
  }

  return TRUE;
}

/* Summary: the members of a conflict clash, and a reduced one needs each of them. */
static void o_test_conflict_check(const OrdoProblem *problem, const OrdoSolution *solution, uint32 wish, const OrdoConflict *conflict) {
  /*
  The members are unbreakable constraints, granted wishes above the refused one and that one,
  and together they clash. A reduced conflict needs every one of them.
  */

  boolean refused_listed = FALSE;
  uint32  i;

  for (i = 0U; i < conflict->constraint_count; i++) {
    O_TEST_REQUIRE(!o_test_constraint_wished(problem, conflict->constraints[i]));
  }

  for (i = 0U; i < conflict->wish_count; i++) {
    const uint32 member = conflict->wishes[i];

    refused_listed = refused_listed || member == wish ? TRUE : FALSE;
    O_TEST_REQUIRE(member == wish || (wish != ORDO_INDEX_NONE && member < wish && solution->wish_states[member] == OWS_GRANTED));
  }

  O_TEST_REQUIRE(refused_listed == (wish != ORDO_INDEX_NONE ? TRUE : FALSE));
  O_TEST_REQUIRE(o_test_conflict_clashes(problem, conflict, ORDO_INDEX_NONE));

  for (i = 0U; conflict->reduced && i < conflict->constraint_count + conflict->wish_count; i++) {
    O_TEST_REQUIRE(!o_test_conflict_clashes(problem, conflict, i));
  }
}

/* Summary: explains every refusal; returns how many conflicts were not reduced. */
static uint32 o_test_conflicts_check(NexusDataArena *arena, const OrdoProblem *problem, const OrdoSolution *solution, uint64 step_limit) {
  uint32 unreduced = 0U;
  uint32 wish;

  if (solution->status == OSS_IMPOSSIBLE) {
    const OrdoConflict conflict = ordo_conflict_compute(arena, problem, solution, ORDO_INDEX_NONE, step_limit);

    o_test_conflict_check(problem, solution, ORDO_INDEX_NONE, &conflict);

    return conflict.reduced ? 0U : 1U;
  }

  for (wish = 0U; solution->wish_states != NULL && wish < problem->wish_count; wish++) {
    if (solution->wish_states[wish] == OWS_REFUSED) {
      const OrdoConflict conflict = ordo_conflict_compute(arena, problem, solution, wish, step_limit);

      o_test_conflict_check(problem, solution, wish, &conflict);
      unreduced += conflict.reduced ? 0U : 1U;
    }
  }

  return unreduced;
}

static void o_test_problem_check(const OTestProblem *test, uint32 *impossible) {
  NexusDataArena arena;
  OrdoSolution   solution;
  uint32         expected = 0U;
  uint32         i;

  nexus_data_arena_initialize(&arena);
  solution = ordo_solution_compute(&arena, &test->problem, 0U);

  if (!o_test_exhaustive_search(&test->problem, &expected)) {
    (*impossible)++;
    O_TEST_REQUIRE(solution.status == OSS_IMPOSSIBLE);
  } else if (solution.status != OSS_SOLVED) {
    o_test_failure_report(__FILE__, __LINE__, "not solved");
  } else {
    O_TEST_REQUIRE(o_test_selection_of(&solution, test->problem.item_count) == expected);

    for (i = 0U; i < test->problem.wish_count; i++) {
      O_TEST_REQUIRE(solution.wish_states[i] == (o_test_wish_holds(&test->problem, &test->wishes[i], expected) ? OWS_GRANTED : OWS_REFUSED));
    }
  }

  /* No small step limit is set, so every conflict is reduced. */
  O_TEST_REQUIRE(o_test_conflicts_check(&arena, &test->problem, &solution, 0U) == 0U);
  nexus_data_arena_release(&arena);
}

static void o_test_random_problems(void) {
  NexusRandomGenerator generator;
  OTestProblem         test;
  uint32               impossible = 0U;
  uint32               round;

  nexus_random_generator_initialize_pcg32(&generator, 288U, 1U);

  for (round = 0U; round < O_TEST_PROBLEM_COUNT && o_test_failures == 0; round++) {
    o_test_problem_generate(&generator, &test);
    o_test_problem_check(&test, &impossible);
  }

  /* Both outcomes are exercised. */
  O_TEST_REQUIRE(impossible > 100U && impossible < O_TEST_PROBLEM_COUNT / 2U);
  impossible = 0U;

  for (round = 0U; round < O_TEST_DENSE_PROBLEM_COUNT && o_test_failures == 0; round++) {
    o_test_dense_generate(&generator, &test);
    o_test_problem_check(&test, &impossible);
  }

  O_TEST_REQUIRE(impossible > 50U && impossible < O_TEST_DENSE_PROBLEM_COUNT - 50U);
}

static void o_test_impossible_and_gave_up(NexusDataArena *arena) {
  /*
  Eight pigeons each needing one of seven holes of their own: impossible, and only a long search
  can show it, long enough that what was learned is thinned on the way.
  */

  uint32         rows[8][7];
  uint32         columns[7][8];
  OrdoConstraint constraints[15];
  OrdoProblem    problem;
  OrdoSolution   solution;
  uint32         pigeon;
  uint32         hole;

  for (pigeon = 0U; pigeon < 8U; pigeon++) {
    for (hole = 0U; hole < 7U; hole++) {
      rows[pigeon][hole]    = (pigeon * 7U) + hole;
      columns[hole][pigeon] = (pigeon * 7U) + hole;
    }

    constraints[pigeon].kind       = OCK_IMPLIES;
    constraints[pigeon].when       = NULL;
    constraints[pigeon].when_count = 0U;
    constraints[pigeon].any.items  = rows[pigeon];
    constraints[pigeon].any.count  = 7U;
  }

  for (hole = 0U; hole < 7U; hole++) {
    constraints[8U + hole].kind       = OCK_AT_MOST_ONE;
    constraints[8U + hole].when       = NULL;
    constraints[8U + hole].when_count = 0U;
    constraints[8U + hole].any.items  = columns[hole];
    constraints[8U + hole].any.count  = 8U;
  }

  problem.item_count       = 56U;
  problem.constraint_count = 15U;
  problem.constraints      = constraints;
  problem.wish_count       = 0U;
  problem.wishes           = NULL;

  solution = ordo_solution_compute(arena, &problem, 100000U);
  O_TEST_REQUIRE(solution.status == OSS_IMPOSSIBLE && solution.steps > ORDO_STEP_LIMIT_DEFAULT);

  solution = ordo_solution_compute(arena, &problem, 0U);
  O_TEST_REQUIRE(solution.status == OSS_GAVE_UP && solution.steps == ORDO_STEP_LIMIT_DEFAULT);

  solution = ordo_solution_compute(arena, &problem, 100U);
  O_TEST_REQUIRE(solution.status == OSS_GAVE_UP && solution.steps == 100U);
  O_TEST_REQUIRE(solution.chosen == NULL && solution.wish_states == NULL);
}

static void o_test_step_limits(void) {
  /* Each random problem under every small limit, twice. */

  NexusRandomGenerator generator;
  uint32               unfinished = 0U;
  uint32               gave_up    = 0U;
  uint32               round;

  nexus_random_generator_initialize_pcg32(&generator, 288U, 2U);

  for (round = 0U; round < O_TEST_PROBLEM_COUNT / 10U && o_test_failures == 0; round++) {
    NexusDataArena arena;
    OTestProblem   test;
    uint64         limit;

    /* Dense problems run into dead ends often enough for the limits to bite. */
    o_test_dense_generate(&generator, &test);
    nexus_data_arena_initialize(&arena);

    for (limit = 1U; limit <= 24U; limit++) {
      const OrdoSolution first  = ordo_solution_compute(&arena, &test.problem, limit);
      const OrdoSolution second = ordo_solution_compute(&arena, &test.problem, limit);
      uint32             selection;
      uint32             untried = 0U;
      uint32             i;

      O_TEST_REQUIRE(first.status == second.status && first.steps == second.steps);
      O_TEST_REQUIRE(first.steps <= limit);

      if (first.status == OSS_GAVE_UP || first.status == OSS_IMPOSSIBLE) {
        gave_up += first.status == OSS_GAVE_UP ? 1U : 0U;
        O_TEST_REQUIRE(first.chosen == NULL && first.wish_states == NULL);
        continue;
      }

      selection = o_test_selection_of(&first, test.problem.item_count);
      O_TEST_REQUIRE(selection == o_test_selection_of(&second, test.problem.item_count));
      O_TEST_REQUIRE(o_test_selection_valid(&test.problem, selection));

      for (i = 0U; i < test.problem.wish_count; i++) {
        O_TEST_REQUIRE(first.wish_states[i] == second.wish_states[i]);

        if (first.wish_states[i] == OWS_UNTRIED) {
          untried++;
          continue;
        }

        /*
        A wish that was tried is reported as the selection has it, and none follows an untried
        one.
        */
        O_TEST_REQUIRE((first.wish_states[i] == OWS_GRANTED) == o_test_wish_holds(&test.problem, &test.wishes[i], selection));
        O_TEST_REQUIRE(untried == 0U);
      }

      /* The limit can also hit after the last wish, while items are being left out. */
      O_TEST_REQUIRE(first.status == OSS_UNFINISHED || untried == 0U);
      unfinished += first.status == OSS_UNFINISHED ? 1U : 0U;
    }

    nexus_data_arena_release(&arena);
  }

  O_TEST_REQUIRE(unfinished > 100U);
  O_TEST_REQUIRE(gave_up > 100U);
}

static void o_test_conflict_step_limits(void) {
  /*
  A limit cuts shrinking short: the conflict still clashes, and says that it may hold more than
  it needs.
  */

  NexusRandomGenerator generator;
  uint32               unreduced = 0U;
  uint32               round;

  nexus_random_generator_initialize_pcg32(&generator, 289U, 1U);

  for (round = 0U; round < O_TEST_DENSE_PROBLEM_COUNT / 4U && o_test_failures == 0; round++) {
    NexusDataArena arena;
    OTestProblem   test;
    OrdoSolution   solution;
    uint64         limit;

    o_test_dense_generate(&generator, &test);
    nexus_data_arena_initialize(&arena);
    solution = ordo_solution_compute(&arena, &test.problem, 0U);

    for (limit = 1U; limit <= 8U; limit++) {
      unreduced += o_test_conflicts_check(&arena, &test.problem, &solution, limit);
    }

    nexus_data_arena_release(&arena);
  }

  O_TEST_REQUIRE(unreduced > 100U);
}

int main(void) {
  NexusDataArena arena;

  nexus_data_arena_initialize(&arena);
  o_test_requirements_and_incompatibility(&arena);
  o_test_at_most_one_and_impossible(&arena);
  o_test_wishes_and_breakable_constraints(&arena);
  o_test_version_preference(&arena);
  o_test_large_at_most_one(&arena);
  o_test_many_unmet_wishes(&arena);
  o_test_impossible_and_gave_up(&arena);
  o_test_conflict_of_impossible(&arena);
  o_test_conflict_of_refused_wish(&arena);
#if NEXUS_DEVELOPER_MODE
  o_test_conflict_programmer_errors(&arena);
#endif
  o_test_random_problems();
  o_test_step_limits();
  o_test_conflict_step_limits();
  nexus_data_arena_release(&arena);

  return o_test_failures == 0 ? 0 : 1;
}
