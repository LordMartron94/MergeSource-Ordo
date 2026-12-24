#include <nexus.h>

#include "../ordo.h"

#include "./o_internal.h"

/*
The problem as clauses. The variables are the items first, then one selector per constraint a wish names (true:
the constraint must hold), then the helpers the encoding needs.
*/

#define O_SOLUTION_VARIABLE_CAPACITY 0x40000000U
/* Up to this many items, "at most one" is a clause per pair; beyond it, a counter with helper variables. */
#define O_SOLUTION_PAIRWISE_CAPACITY 16U

static void o_solution_items_validate(const OrdoItems *items, uint32 item_count) {
  uint32 i;

  NEXUS_PROGRAM_PRECONDITION(items->items != NULL || items->count == 0U, "solution_compute: an item set has a count but no items");

  for (i = 0U; i < items->count; i++) {
    NEXUS_PROGRAM_PRECONDITION(items->items[i] < item_count, "solution_compute: an item number is out of range");
  }

  (void)item_count;
}

static void o_solution_validate(const OrdoProblem *problem) {
  uint32 c;
  uint32 i;

  NEXUS_PROGRAM_PRECONDITION(problem != NULL, "solution_compute: problem is NULL");
  NEXUS_PROGRAM_PRECONDITION(problem->constraints != NULL || problem->constraint_count == 0U, "solution_compute: constraints is NULL");
  NEXUS_PROGRAM_PRECONDITION(problem->wishes != NULL || problem->wish_count == 0U, "solution_compute: wishes is NULL");

  for (c = 0U; c < problem->constraint_count; c++) {
    const OrdoConstraint *constraint = &problem->constraints[c];

    NEXUS_PROGRAM_PRECONDITION(constraint->kind == OCK_IMPLIES || constraint->kind == OCK_AT_MOST_ONE, "solution_compute: unknown constraint kind");
    o_solution_items_validate(&constraint->any, problem->item_count);

    if (constraint->kind != OCK_IMPLIES) {
      continue;
    }

    NEXUS_PROGRAM_PRECONDITION(constraint->when != NULL || constraint->when_count == 0U, "solution_compute: when is NULL");

    for (i = 0U; i < constraint->when_count; i++) {
      o_solution_items_validate(&constraint->when[i], problem->item_count);
    }
  }

  for (i = 0U; i < problem->wish_count; i++) {
    const OrdoWish *wish = &problem->wishes[i];

    NEXUS_PROGRAM_PRECONDITION(wish->kind == OWK_CHOSEN || wish->kind == OWK_UNCHOSEN || wish->kind == OWK_CONSTRAINT,
                               "solution_compute: unknown wish kind");
    NEXUS_PROGRAM_PRECONDITION(wish->index < (wish->kind == OWK_CONSTRAINT ? problem->constraint_count : problem->item_count),
                               "solution_compute: a wish's index is out of range");
    (void)wish;
  }
}

/* Summary: whether the constraint holds for a choice of items. */
static boolean o_solution_constraint_holds(const OrdoConstraint *constraint, const boolean *chosen) {
  uint32 first = O_VARIABLE_NONE;
  uint32 set_index;
  uint32 i;

  if (constraint->kind == OCK_AT_MOST_ONE) {
    for (i = 0U; i < constraint->any.count; i++) {
      const uint32 item = constraint->any.items[i];

      if (chosen[item] && first != O_VARIABLE_NONE && first != item) {
        return FALSE;
      }

      if (chosen[item]) {
        first = item;
      }
    }

    return TRUE;
  }

  for (set_index = 0U; set_index < constraint->when_count; set_index++) {
    for (i = 0U; i < constraint->when[set_index].count && !chosen[constraint->when[set_index].items[i]]; i++) {
    }

    if (i == constraint->when[set_index].count) {
      return TRUE;
    }
  }

  for (i = 0U; i < constraint->any.count; i++) {
    if (chosen[constraint->any.items[i]]) {
      return TRUE;
    }
  }

  return FALSE;
}

static boolean o_solution_wish_holds(const OrdoProblem *problem, const OrdoWish *wish, const boolean *chosen) {
  if (wish->kind == OWK_CHOSEN) {
    return chosen[wish->index];
  }

  if (wish->kind == OWK_UNCHOSEN) {
    return chosen[wish->index] ? FALSE : TRUE;
  }

  return o_solution_constraint_holds(&problem->constraints[wish->index], chosen);
}

/* Summary: the items of an at-most-one constraint without repeats. stamps holds one zero-initialized entry per item. */
static uint32 o_solution_distinct_collect(const OrdoItems *items, uint32 stamp, uint32 *stamps, uint32 *out_items) {
  uint32 count = 0U;
  uint32 i;

  for (i = 0U; i < items->count; i++) {
    if (stamps[items->items[i]] != stamp) {
      stamps[items->items[i]] = stamp;
      out_items[count++]      = items->items[i];
    }
  }

  return count;
}

/* selector is the constraint's selector variable, or O_VARIABLE_NONE. literals has room for the longest clause. */
static void o_solution_implies_encode(OSearch *search, const OrdoConstraint *constraint, uint32 selector, uint32 *next_helper, uint32 *literals) {
  uint32 count = 0U;
  uint32 pair[2];
  uint32 set_index;
  uint32 i;

  for (set_index = 0U; set_index < constraint->when_count; set_index++) {
    if (constraint->when[set_index].count == 0U) {
      return;
    }
  }

  if (selector != O_VARIABLE_NONE) {
    literals[count++] = (2U * selector) + 1U;
  }

  for (set_index = 0U; set_index < constraint->when_count; set_index++) {
    const OrdoItems *set = &constraint->when[set_index];

    if (set->count == 1U) {
      literals[count++] = (2U * set->items[0]) + 1U;
      continue;
    }

    /* A helper that any chosen item of the set makes true. */
    pair[1] = 2U * *next_helper;

    for (i = 0U; i < set->count; i++) {
      pair[0] = (2U * set->items[i]) + 1U;
      o_search_clause_add(search, pair, 2U);
    }

    literals[count++] = pair[1] + 1U;
    (*next_helper)++;
  }

  for (i = 0U; i < constraint->any.count; i++) {
    literals[count++] = 2U * constraint->any.items[i];
  }

  o_search_clause_add(search, literals, count);
}

/*
Few items get a clause per pair. More get a sequential counter: helper k is true once one of the first k + 1 items is
chosen, and item k + 1 excludes it; only the exclusions depend on the selector.
*/
static void o_solution_at_most_one_encode(OSearch *search, const uint32 *items, uint32 item_count, uint32 selector, uint32 *next_helper) {
  uint32 clause[3];
  uint32 j;
  uint32 k;

  if (item_count <= O_SOLUTION_PAIRWISE_CAPACITY) {
    for (j = 0U; j < item_count; j++) {
      for (k = j + 1U; k < item_count; k++) {
        clause[0] = (2U * items[j]) + 1U;
        clause[1] = (2U * items[k]) + 1U;
        clause[2] = selector == O_VARIABLE_NONE ? clause[1] : (2U * selector) + 1U;
        o_search_clause_add(search, clause, 3U);
      }
    }

    return;
  }

  for (k = 1U; k < item_count; k++) {
    const uint32 helper = (*next_helper)++;

    clause[0] = (2U * items[k - 1U]) + 1U;
    clause[1] = 2U * helper;
    o_search_clause_add(search, clause, 2U);

    if (k > 1U) {
      clause[0] = (2U * (helper - 1U)) + 1U;
      o_search_clause_add(search, clause, 2U);
    }

    clause[0] = (2U * items[k]) + 1U;
    clause[1] = (2U * helper) + 1U;
    clause[2] = selector == O_VARIABLE_NONE ? clause[1] : (2U * selector) + 1U;
    o_search_clause_add(search, clause, 3U);
  }
}

static void o_solution_chosen_read(const OSearch *search, uint32 item_count, boolean *out_chosen) {
  uint32 i;

  for (i = 0U; i < item_count; i++) {
    out_chosen[i] = o_search_value_get(search, 2U * i) > 0 ? TRUE : FALSE;
  }
}

OrdoSolution ordo_solution_compute(NexusDataArena *arena, const OrdoProblem *problem, uint64 step_limit) {
  NexusDataArena scratch;
  OrdoSolution   solution;
  OrdoWishState *states;
  OSearchResult  result;
  OSearch       *search;
  boolean       *chosen;
  uint32        *selectors; /* one per constraint */
  uint32        *stamps;    /* one per item */
  uint32        *distinct;
  uint32        *literals;
  uint_large     helper_count      = 0U;
  uint_large     literal_capacity  = 1U;
  uint_large     distinct_capacity = 1U;
  uint64         limit;
  uint32         selector_count = 0U;
  uint32         variable_count;
  uint32         next_helper;
  uint_large     preference_count;
  uint_large     preference;
  uint32         c;
  uint32         i;

  NEXUS_PROGRAM_PRECONDITION(arena != NULL, "solution_compute: arena is NULL");
  o_solution_validate(problem);

  limit                = step_limit == 0U ? (uint64)ORDO_STEP_LIMIT_DEFAULT : step_limit;
  solution.status      = OSS_IMPOSSIBLE;
  solution.chosen      = NULL;
  solution.wish_states = NULL;
  solution.steps       = 0U;

  nexus_data_arena_initialize(&scratch);

  selectors = (uint32 *)nexus_data_arena_allocate(&scratch, (uint_large)problem->constraint_count * NEXUS_SIZEOF(uint32));
  stamps    = (uint32 *)nexus_data_arena_allocate(&scratch, (uint_large)problem->item_count * NEXUS_SIZEOF(uint32));

  for (c = 0U; c < problem->constraint_count; c++) {
    selectors[c] = O_VARIABLE_NONE;
  }

  for (i = 0U; i < problem->wish_count; i++) {
    const OrdoWish *wish = &problem->wishes[i];

    if (wish->kind == OWK_CONSTRAINT && selectors[wish->index] == O_VARIABLE_NONE) {
      selectors[wish->index] = 0U; /* numbered below, once the items are known to fit */
      selector_count++;
    }
  }

  for (c = 0U; c < problem->constraint_count; c++) {
    const OrdoConstraint *constraint = &problem->constraints[c];

    if (constraint->kind == OCK_AT_MOST_ONE) {
      helper_count += constraint->any.count > O_SOLUTION_PAIRWISE_CAPACITY ? constraint->any.count : 0U;

      if (constraint->any.count > distinct_capacity) {
        distinct_capacity = constraint->any.count;
      }

      continue;
    }

    for (i = 0U; i < constraint->when_count; i++) {
      helper_count += constraint->when[i].count > 1U ? 1U : 0U;
    }

    if (1U + (uint_large)constraint->when_count + constraint->any.count > literal_capacity) {
      literal_capacity = 1U + (uint_large)constraint->when_count + constraint->any.count;
    }
  }

  NEXUS_PROGRAM_PRECONDITION((uint_large)problem->item_count + selector_count + helper_count <= O_SOLUTION_VARIABLE_CAPACITY &&
                                 literal_capacity <= O_SOLUTION_VARIABLE_CAPACITY,
                             "solution_compute: the problem is too large");

  variable_count = problem->item_count + selector_count + (uint32)helper_count;
  next_helper    = problem->item_count + selector_count;
  search         = o_search_create(&scratch, variable_count);
  literals       = (uint32 *)nexus_data_arena_allocate(&scratch, literal_capacity * NEXUS_SIZEOF(uint32));
  distinct       = (uint32 *)nexus_data_arena_allocate(&scratch, distinct_capacity * NEXUS_SIZEOF(uint32));

  for (c = 0U, i = problem->item_count; c < problem->constraint_count; c++) {
    if (selectors[c] != O_VARIABLE_NONE) {
      selectors[c] = i++;
    }
  }

  for (c = 0U; c < problem->constraint_count; c++) {
    const OrdoConstraint *constraint = &problem->constraints[c];

    if (constraint->kind == OCK_AT_MOST_ONE) {
      const uint32 count = o_solution_distinct_collect(&constraint->any, c + 1U, stamps, distinct);

      o_solution_at_most_one_encode(search, distinct, count, selectors[c], &next_helper);
    } else {
      o_solution_implies_encode(search, constraint, selectors[c], &next_helper, literals);
    }
  }

  /* Any valid selection first, every breakable constraint relaxed. */
  result = o_search_run(search, O_LITERAL_NONE, limit);

  if (result != OSR_FOUND) {
    solution.status = result == OSR_LIMIT ? OSS_GAVE_UP : OSS_IMPOSSIBLE;
    solution.steps  = o_search_steps_get(search);
    o_search_destroy(search);
    nexus_data_arena_release(&scratch);

    return solution;
  }

  chosen = (boolean *)nexus_data_arena_allocate(arena, (uint_large)problem->item_count * NEXUS_SIZEOF(boolean));
  states = (OrdoWishState *)nexus_data_arena_allocate(arena, (uint_large)problem->wish_count * NEXUS_SIZEOF(OrdoWishState));
  o_solution_chosen_read(search, problem->item_count, chosen);

  for (i = 0U; i < problem->wish_count; i++) {
    states[i] = OWS_UNTRIED;
  }

  solution.status = OSS_SOLVED;

  /*
  The preferences in rank order: the wishes, then every item left out, highest number first. Each is kept for good when
  it can hold with those before it. chosen always meets all that were kept, so one it meets already needs no search.
  */
  preference_count = (uint_large)problem->wish_count + problem->item_count;

  for (preference = 0U; preference < preference_count;) {
    const boolean is_wish = preference < problem->wish_count ? TRUE : FALSE;
    const uint32  item    = is_wish ? 0U : (uint32)(preference_count - 1U - preference);
    OrdoWishState state;
    uint32        literal;
    boolean       holds;
    int32         value;

    if (!is_wish) {
      literal = (2U * item) + 1U;
      holds   = chosen[item] ? FALSE : TRUE;
    } else {
      const OrdoWish *wish = &problem->wishes[preference];

      literal = wish->kind == OWK_CONSTRAINT ? 2U * selectors[wish->index] : (2U * wish->index) + (wish->kind == OWK_UNCHOSEN ? 1U : 0U);
      holds   = o_solution_wish_holds(problem, wish, chosen);
    }

    value = o_search_root_value_get(search, literal);

    if (value < 0) {
      state = OWS_REFUSED;
    } else if (value > 0 || holds) {
      o_search_unit_add(search, literal);
      state = OWS_GRANTED;
    } else {
      result = o_search_run(search, literal, limit);

      if (result == OSR_LIMIT) {
        solution.status = OSS_UNFINISHED;
        break;
      }

      if (result == OSR_FOUND) {
        o_solution_chosen_read(search, problem->item_count, chosen);
        continue; /* it holds now */
      }

      state = OWS_REFUSED;
    }

    if (is_wish) {
      states[preference] = state;
    }

    preference++;
  }

  solution.chosen      = chosen;
  solution.wish_states = states;
  solution.steps       = o_search_steps_get(search);
  o_search_destroy(search);
  nexus_data_arena_release(&scratch);

  return solution;
}
