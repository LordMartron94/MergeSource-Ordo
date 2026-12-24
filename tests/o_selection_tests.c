#include <setjmp.h>

#include <nexus.h>

#include "../ordo.h"

static int o_test_failures = 0;

static void o_test_failure_report(const char *file, int line, const char *condition) {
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

static void o_test_required_traits_reject(NexusDataArena *arena) {
  OrdoCandidate    candidates[3] = {0};
  OrdoRequirements requirements  = {0};
  OrdoSelection    selection;

  ordo_trait_set_add(&requirements.required, 0U);
  ordo_trait_set_add(&requirements.required, 127U);
  ordo_trait_set_add(&candidates[0].traits, 0U);
  ordo_trait_set_add(&candidates[0].traits, 127U);
  ordo_trait_set_add(&candidates[1].traits, 0U);
  ordo_trait_set_add(&candidates[2].traits, 127U);
  ordo_trait_set_add(&candidates[2].traits, 0U);
  ordo_trait_set_add(&candidates[2].traits, 64U);

  selection = ordo_selection_compute(arena, candidates, 3U, &requirements);

  O_TEST_REQUIRE(selection.count == 2U);

  if (selection.count == 2U) {
    O_TEST_REQUIRE(selection.ranked[0] == 0U && selection.ranked[1] == 2U);
  }
}

static void o_test_selection_require(const OrdoSelection *selection, const uint32 *expected, uint32 count, int line) {
  uint32 i;

  if (selection->count != count) {
    o_test_failure_report(__FILE__, line, "selection count differs");

    return;
  }

  for (i = 0U; i < count; i++) {
    if (selection->ranked[i] != expected[i]) {
      o_test_failure_report(__FILE__, line, "ranking differs");

      return;
    }
  }
}

/* Each rule is opposed by every rule below it, so only the order of the rules gives the expected ranking. */
static void o_test_primary_ranks_first(NexusDataArena *arena) {
  const uint32     expected[2]   = {1U, 0U};
  OrdoCandidate    candidates[2] = {0};
  OrdoRequirements requirements  = {0};
  OrdoSelection    selection;

  ordo_trait_set_add(&requirements.preferred, 1U);
  ordo_trait_set_add(&candidates[0].traits, 1U);
  candidates[0].secondary = 9U;
  candidates[0].primary   = (uint64)1U << 32;
  candidates[1].primary   = ~(uint64)0U;

  selection = ordo_selection_compute(arena, candidates, 2U, &requirements);

  o_test_selection_require(&selection, expected, 2U, __LINE__);
}

static void o_test_preferred_count_ranks_second(NexusDataArena *arena) {
  const uint32     expected[3]   = {2U, 1U, 0U};
  OrdoCandidate    candidates[3] = {0};
  OrdoRequirements requirements  = {0};
  OrdoSelection    selection;

  ordo_trait_set_add(&requirements.preferred, 3U);
  ordo_trait_set_add(&requirements.preferred, 40U);
  ordo_trait_set_add(&requirements.preferred, 127U);

  /* Traits that are not preferred do not count. */
  ordo_trait_set_add(&candidates[0].traits, 5U);
  ordo_trait_set_add(&candidates[0].traits, 6U);
  ordo_trait_set_add(&candidates[0].traits, 127U);
  candidates[0].secondary = 9U;

  ordo_trait_set_add(&candidates[1].traits, 3U);
  ordo_trait_set_add(&candidates[1].traits, 40U);
  candidates[1].secondary = 5U;

  ordo_trait_set_add(&candidates[2].traits, 3U);
  ordo_trait_set_add(&candidates[2].traits, 40U);
  ordo_trait_set_add(&candidates[2].traits, 127U);

  selection = ordo_selection_compute(arena, candidates, 3U, &requirements);

  o_test_selection_require(&selection, expected, 3U, __LINE__);
}

static void o_test_secondary_ranks_third(NexusDataArena *arena) {
  const uint32     expected[3]   = {2U, 1U, 0U};
  OrdoCandidate    candidates[3] = {0};
  OrdoRequirements requirements  = {0};
  OrdoSelection    selection;

  candidates[1].secondary = (uint64)1U << 32;
  candidates[2].secondary = ~(uint64)0U;

  selection = ordo_selection_compute(arena, candidates, 3U, &requirements);

  o_test_selection_require(&selection, expected, 3U, __LINE__);
}

static void o_test_lower_number_breaks_ties(NexusDataArena *arena) {
  const uint32     expected[4]   = {1U, 3U, 0U, 2U};
  OrdoCandidate    candidates[4] = {0};
  OrdoRequirements requirements  = {0};
  OrdoSelection    selection;

  candidates[1].primary = 7U;
  candidates[3].primary = 7U;

  selection = ordo_selection_compute(arena, candidates, 4U, &requirements);

  o_test_selection_require(&selection, expected, 4U, __LINE__);
}

static void o_test_metrics_below_a_minimum_reject(NexusDataArena *arena) {
  const uint32     expected[2]   = {0U, 3U};
  OrdoCandidate    candidates[4] = {0};
  OrdoRequirements requirements  = {0};
  OrdoSelection    selection;

  requirements.metric_minimums[0] = 10U;
  requirements.metric_minimums[3] = (uint64)1U << 32;

  /* At both minimums; below the first; below the last; above both. */
  candidates[0].metrics[0] = 10U;
  candidates[0].metrics[3] = (uint64)1U << 32;
  candidates[1].metrics[0] = 9U;
  candidates[1].metrics[3] = (uint64)1U << 32;
  candidates[1].primary    = 100U;
  candidates[2].metrics[0] = 10U;
  candidates[2].metrics[3] = 0xFFFFFFFFU;
  candidates[3].metrics[0] = 11U;
  candidates[3].metrics[3] = ((uint64)1U << 32) + 1U;

  selection = ordo_selection_compute(arena, candidates, 4U, &requirements);

  o_test_selection_require(&selection, expected, 2U, __LINE__);
}

static void o_test_every_candidate_is_assessed(NexusDataArena *arena) {
  OrdoCandidate    candidates[2] = {0};
  OrdoRequirements requirements  = {0};
  OrdoSelection    selection;
  uint32           trait;

  ordo_trait_set_add(&requirements.required, 2U);
  ordo_trait_set_add(&requirements.required, 33U);
  ordo_trait_set_add(&requirements.required, 96U);
  ordo_trait_set_add(&requirements.preferred, 4U);
  ordo_trait_set_add(&requirements.preferred, 70U);
  requirements.metric_minimums[1] = 5U;
  requirements.metric_minimums[2] = 5U;

  ordo_trait_set_add(&candidates[0].traits, 33U);
  ordo_trait_set_add(&candidates[0].traits, 70U);
  ordo_trait_set_add(&candidates[0].traits, 71U);
  candidates[0].metrics[1] = 4U;
  candidates[0].metrics[2] = 4U;

  ordo_trait_set_add(&candidates[1].traits, 2U);
  ordo_trait_set_add(&candidates[1].traits, 4U);
  ordo_trait_set_add(&candidates[1].traits, 33U);
  ordo_trait_set_add(&candidates[1].traits, 96U);
  candidates[1].metrics[1] = 5U;
  candidates[1].metrics[2] = 5U;

  selection = ordo_selection_compute(arena, candidates, 2U, &requirements);

  O_TEST_REQUIRE(!selection.assessments[0].admissible);
  O_TEST_REQUIRE(selection.assessments[0].short_metrics == 6U);
  O_TEST_REQUIRE(selection.assessments[1].admissible);
  O_TEST_REQUIRE(selection.assessments[1].short_metrics == 0U);

  for (trait = 0U; trait < ORDO_TRAIT_CAPACITY; trait++) {
    O_TEST_REQUIRE(ordo_trait_set_has(&selection.assessments[0].missing, trait) == (trait == 2U || trait == 96U ? TRUE : FALSE));
    O_TEST_REQUIRE(ordo_trait_set_has(&selection.assessments[0].preferred_met, trait) == (trait == 70U ? TRUE : FALSE));
    O_TEST_REQUIRE(!ordo_trait_set_has(&selection.assessments[1].missing, trait));
    O_TEST_REQUIRE(ordo_trait_set_has(&selection.assessments[1].preferred_met, trait) == (trait == 4U ? TRUE : FALSE));
  }
}

static void o_test_nothing_admissible(NexusDataArena *arena) {
  OrdoCandidate    candidates[1] = {0};
  OrdoRequirements requirements  = {0};
  OrdoSelection    selection;

  requirements.metric_minimums[0] = 1U;

  selection = ordo_selection_compute(arena, candidates, 1U, &requirements);

  O_TEST_REQUIRE(selection.count == 0U);
  O_TEST_REQUIRE(selection.assessments[0].short_metrics == 1U);

  selection = ordo_selection_compute(arena, NULL, 0U, &requirements);

  O_TEST_REQUIRE(selection.count == 0U);
}

#if NEXUS_DEVELOPER_MODE
/* Each case is one broken precondition; control must come back through the recovery point. */
static void o_test_selection_programmer_errors(NexusDataArena *arena) {
  jmp_buf         recovery_point;
  const uint32    case_count = 7U;
  volatile uint32 refused    = 0U;
  volatile uint32 index;

  for (index = 0U; index < case_count; index++) {
    OrdoCandidate    candidate    = {0};
    OrdoRequirements requirements = {0};
    OrdoTraitSet     traits       = {0};

    if (setjmp(recovery_point) == 0) {
      nexus_program_recovery_arm(&recovery_point);

      switch (index) {
      case 0U:
        (void)ordo_selection_compute(NULL, &candidate, 1U, &requirements);
        break;
      case 1U:
        (void)ordo_selection_compute(arena, NULL, 1U, &requirements);
        break;
      case 2U:
        (void)ordo_selection_compute(arena, &candidate, 1U, NULL);
        break;
      case 3U:
        ordo_trait_set_add(&traits, ORDO_TRAIT_CAPACITY);
        break;
      case 4U:
        (void)ordo_trait_set_has(&traits, ORDO_TRAIT_CAPACITY);
        break;
      case 5U:
        ordo_trait_set_add(NULL, 0U);
        break;
      default:
        (void)ordo_trait_set_has(NULL, 0U);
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

  o_test_required_traits_reject(&arena);
  o_test_primary_ranks_first(&arena);
  o_test_preferred_count_ranks_second(&arena);
  o_test_secondary_ranks_third(&arena);
  o_test_lower_number_breaks_ties(&arena);
  o_test_metrics_below_a_minimum_reject(&arena);
  o_test_every_candidate_is_assessed(&arena);
  o_test_nothing_admissible(&arena);

#if NEXUS_DEVELOPER_MODE
  o_test_selection_programmer_errors(&arena);
#endif

  nexus_data_arena_release(&arena);

  return o_test_failures == 0 ? 0 : 1;
}
