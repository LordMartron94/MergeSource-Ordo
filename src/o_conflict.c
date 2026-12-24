#include <nexus.h>

#include "../ordo.h"

#include "./o_internal.h"

/*
A conflict is shrunk from everything that could take part in the clash. Members are numbered:
constraint c is member c, wish w is member constraint_count + w. Blocks of members are left out,
then ever smaller ones; a block stays out when the rest still clashes. The last pass tries each
member alone, so what remains needs every one of them.
*/

/* Summary: TRUE when member is kept and not among those of [first, end) left out on trial. */
static boolean o_conflict_member_stays(const boolean *kept, uint32 member, uint32 first, uint32 end) {
  return kept[member] && (member < first || member >= end);
}

/* Summary: whether the kept members outside [first, end) and the refused wish can all hold. */
static OSearchResult o_conflict_test(const OrdoProblem *problem, const boolean *kept, uint32 first, uint32 end, uint32 wish, uint64 step_limit,
                                     uint64 *steps) {
  NexusDataArena scratch;
  OSearchResult  result;
  OSearch       *search;
  uint32        *selectors; /* one per constraint */
  uint32         c;
  uint32         w;

  nexus_data_arena_initialize(&scratch);
  selectors = (uint32 *)nexus_data_arena_allocate(&scratch, (uint_large)problem->constraint_count * NEXUS_SIZEOF(uint32));

  for (c = 0U; c < problem->constraint_count; c++) {
    selectors[c] = o_conflict_member_stays(kept, c, first, end) ? O_VARIABLE_NONE : O_SELECTOR_OMITTED;
  }

  /* A wished constraint is stated by its wish. */
  for (w = 0U; w < problem->wish_count; w++) {
    if (problem->wishes[w].kind == OWK_CONSTRAINT && (w == wish || o_conflict_member_stays(kept, problem->constraint_count + w, first, end))) {
      selectors[problem->wishes[w].index] = O_VARIABLE_NONE;
    }
  }

  search = o_problem_search_create(&scratch, problem, selectors);

  for (w = 0U; w < problem->wish_count; w++) {
    if (problem->wishes[w].kind != OWK_CONSTRAINT && (w == wish || o_conflict_member_stays(kept, problem->constraint_count + w, first, end))) {
      const uint32 literal = o_wish_item_literal(&problem->wishes[w]);

      o_search_clause_add(search, &literal, 1U);
    }
  }

  result = o_search_run(search, NULL, 0U, step_limit - *steps);
  *steps += o_search_steps_get(search);

  o_search_destroy(search);
  nexus_data_arena_release(&scratch);

  return result;
}

OrdoConflict ordo_conflict_compute(NexusDataArena *arena, const OrdoProblem *problem, const OrdoSolution *solution, uint32 wish, uint64 step_limit) {
  NexusDataArena scratch;
  OrdoConflict   conflict;
  boolean       *kept; /* one per member */
  uint32        *constraints;
  uint32        *wishes;
  uint64         limit;
  uint64         steps   = 0U;
  boolean        reduced = TRUE;
  uint32         member_count;
  uint32         block;
  uint32         first;
  uint32         i;

  NEXUS_PROGRAM_PRECONDITION(arena != NULL, "conflict_compute: arena is NULL");
  o_problem_validate(problem);
  NEXUS_PROGRAM_PRECONDITION(solution != NULL, "conflict_compute: solution is NULL");
  NEXUS_PROGRAM_PRECONDITION(wish != ORDO_INDEX_NONE || solution->status == OSS_IMPOSSIBLE, "conflict_compute: the problem is not impossible");
  NEXUS_PROGRAM_PRECONDITION(wish == ORDO_INDEX_NONE ||
                                 (wish < problem->wish_count && solution->wish_states != NULL && solution->wish_states[wish] == OWS_REFUSED),
                             "conflict_compute: the wish was not refused");

  limit        = step_limit == 0U ? (uint64)ORDO_STEP_LIMIT_DEFAULT : step_limit;
  member_count = problem->constraint_count + problem->wish_count;

  nexus_data_arena_initialize(&scratch);
  kept = (boolean *)nexus_data_arena_allocate(&scratch, (uint_large)member_count * NEXUS_SIZEOF(boolean));

  for (i = 0U; i < problem->constraint_count; i++) {
    kept[i] = TRUE;
  }

  /* A wished constraint is no member itself: it takes part through a wish. */
  for (i = 0U; i < problem->wish_count; i++) {
    if (problem->wishes[i].kind == OWK_CONSTRAINT) {
      kept[problem->wishes[i].index] = FALSE;
    }
  }

  /* Of the wishes, only those granted above the refused one stand in its way. */
  for (i = 0U; i < problem->wish_count; i++) {
    kept[problem->constraint_count + i] = wish != ORDO_INDEX_NONE && i < wish && solution->wish_states[i] == OWS_GRANTED ? TRUE : FALSE;
  }

  for (block = member_count / 2U > 0U ? member_count / 2U : 1U; block > 0U && reduced; block /= 2U) {
    for (first = 0U; first < member_count && reduced; first += block) {
      const uint32  end = member_count - first > block ? first + block : member_count;
      OSearchResult result;

      for (i = first; i < end && !kept[i]; i++) {
      }

      if (i == end) {
        continue;
      }

      result = o_conflict_test(problem, kept, first, end, wish, limit, &steps);

      if (result == OSR_LIMIT) {
        reduced = FALSE;
      } else if (result == OSR_REFUSED) {
        for (i = first; i < end; i++) {
          kept[i] = FALSE;
        }
      }
    }
  }

  constraints               = (uint32 *)nexus_data_arena_allocate(arena, (uint_large)problem->constraint_count * NEXUS_SIZEOF(uint32));
  wishes                    = (uint32 *)nexus_data_arena_allocate(arena, (uint_large)problem->wish_count * NEXUS_SIZEOF(uint32));
  conflict.constraints      = constraints;
  conflict.constraint_count = 0U;
  conflict.wishes           = wishes;
  conflict.wish_count       = 0U;
  conflict.reduced          = reduced;

  for (i = 0U; i < problem->constraint_count; i++) {
    if (kept[i]) {
      constraints[conflict.constraint_count++] = i;
    }
  }

  for (i = 0U; i < problem->wish_count; i++) {
    if (i == wish || kept[problem->constraint_count + i]) {
      wishes[conflict.wish_count++] = i;
    }
  }

  nexus_data_arena_release(&scratch);

  return conflict;
}
