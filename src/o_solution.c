#include <nexus.h>

#include "../ordo.h"

#include "./o_internal.h"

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
  uint64         limit;
  uint_large     preference_count;
  uint_large     preference;
  uint32         c;
  uint32         i;

  NEXUS_PROGRAM_PRECONDITION(arena != NULL, "solution_compute: arena is NULL");
  o_problem_validate(problem);

  limit                = step_limit == 0U ? (uint64)ORDO_STEP_LIMIT_DEFAULT : step_limit;
  solution.status      = OSS_IMPOSSIBLE;
  solution.chosen      = NULL;
  solution.wish_states = NULL;
  solution.steps       = 0U;

  nexus_data_arena_initialize(&scratch);

  selectors = (uint32 *)nexus_data_arena_allocate(&scratch, (uint_large)problem->constraint_count * NEXUS_SIZEOF(uint32));

  for (c = 0U; c < problem->constraint_count; c++) {
    selectors[c] = O_VARIABLE_NONE;
  }

  for (i = 0U; i < problem->wish_count; i++) {
    const OrdoWish *wish = &problem->wishes[i];

    if (wish->kind == OWK_CONSTRAINT) {
      selectors[wish->index] = O_SELECTOR_WANTED;
    }
  }

  search = o_problem_search_create(&scratch, problem, selectors);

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

      literal = wish->kind == OWK_CONSTRAINT ? 2U * selectors[wish->index] : o_wish_item_literal(wish);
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
