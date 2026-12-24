#include <nexus.h>

#include "../ordo.h"

#include "./o_internal.h"

/*
The problem as clauses. The variables are the items first, then one selector per constraint that
a selector was asked for (true: the constraint must hold), then the helpers the encoding needs.
*/

#define O_PROBLEM_VARIABLE_CAPACITY 0x40000000U
/*
Up to this many items, "at most one" is a clause per pair; beyond it, a counter with helper
variables.
*/
#define O_PROBLEM_PAIRWISE_CAPACITY 16U

static void o_problem_items_validate(const OrdoItems *items, uint32 item_count) {
  uint32 i;

  NEXUS_PROGRAM_PRECONDITION(items->items != NULL || items->count == 0U, "problem: an item set has a count but no items");

  for (i = 0U; i < items->count; i++) {
    NEXUS_PROGRAM_PRECONDITION(items->items[i] < item_count, "problem: an item number is out of range");
  }

  (void)item_count;
}

void o_problem_validate(const OrdoProblem *problem) {
  uint32 c;
  uint32 i;

  NEXUS_PROGRAM_PRECONDITION(problem != NULL, "problem: problem is NULL");
  NEXUS_PROGRAM_PRECONDITION(problem->constraints != NULL || problem->constraint_count == 0U, "problem: constraints is NULL");
  NEXUS_PROGRAM_PRECONDITION(problem->wishes != NULL || problem->wish_count == 0U, "problem: wishes is NULL");

  for (c = 0U; c < problem->constraint_count; c++) {
    const OrdoConstraint *constraint = &problem->constraints[c];

    NEXUS_PROGRAM_PRECONDITION(constraint->kind == OCK_IMPLIES || constraint->kind == OCK_AT_MOST_ONE, "problem: unknown constraint kind");
    o_problem_items_validate(&constraint->any, problem->item_count);

    if (constraint->kind != OCK_IMPLIES) {
      continue;
    }

    NEXUS_PROGRAM_PRECONDITION(constraint->when != NULL || constraint->when_count == 0U, "problem: when is NULL");

    for (i = 0U; i < constraint->when_count; i++) {
      o_problem_items_validate(&constraint->when[i], problem->item_count);
    }
  }

  for (i = 0U; i < problem->wish_count; i++) {
    const OrdoWish *wish    = &problem->wishes[i];
    const boolean   of_item = wish->kind == OWK_CHOSEN || wish->kind == OWK_UNCHOSEN ? TRUE : FALSE;

    NEXUS_PROGRAM_PRECONDITION(of_item || wish->kind == OWK_CONSTRAINT, "problem: unknown wish kind");
    NEXUS_PROGRAM_PRECONDITION(wish->index < (wish->kind == OWK_CONSTRAINT ? problem->constraint_count : problem->item_count),
                               "problem: a wish's index is out of range");
    (void)wish;
    (void)of_item;
  }
}

/* Summary: the items of an at-most-one constraint without repeats. */
static uint32 o_problem_distinct_collect(const OrdoItems *items, uint32 stamp, uint32 *stamps, uint32 *out_items) {
  /* stamps holds one zero-initialized entry per item. */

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

/* Summary: adds the clause of one implication, behind its selector if it has one. */
static void o_problem_implies_encode(OSearch *search, const OrdoConstraint *constraint, uint32 selector, uint32 *next_helper, uint32 *literals) {
  /*
  selector is the constraint's selector variable, or O_VARIABLE_NONE. literals has room for the
  longest clause.
  */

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

/* Summary: adds the clauses that keep all but one of the items out. */
static void o_problem_at_most_one_encode(OSearch *search, const uint32 *items, uint32 item_count, uint32 selector, uint32 *next_helper) {
  /*
  Few items get a clause per pair. More get a sequential counter: helper k is true once one of
  the first k + 1 items is chosen, and item k + 1 excludes it; only the exclusions depend on the
  selector.
  */

  uint32 clause[3];
  uint32 j;
  uint32 k;

  if (item_count <= O_PROBLEM_PAIRWISE_CAPACITY) {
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

OSearch *o_problem_search_create(NexusDataArena *arena, const OrdoProblem *problem, uint32 *selectors) {
  OSearch *search;
  uint32  *stamps; /* one per item */
  uint32  *distinct;
  uint32  *literals;

  uint_large helper_count      = 0U;
  uint_large literal_capacity  = 1U;
  uint_large distinct_capacity = 1U;
  uint32     selector_count    = 0U;
  uint32     next_selector;
  uint32     next_helper;
  uint32     c;
  uint32     i;

  for (c = 0U; c < problem->constraint_count; c++) {
    const OrdoConstraint *constraint = &problem->constraints[c];

    if (selectors[c] == O_SELECTOR_OMITTED) {
      continue;
    }

    selector_count += selectors[c] == O_SELECTOR_WANTED ? 1U : 0U;

    if (constraint->kind == OCK_AT_MOST_ONE) {
      helper_count += constraint->any.count > O_PROBLEM_PAIRWISE_CAPACITY ? constraint->any.count : 0U;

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

  NEXUS_PROGRAM_PRECONDITION((uint_large)problem->item_count + selector_count + helper_count <= O_PROBLEM_VARIABLE_CAPACITY &&
                                 literal_capacity <= O_PROBLEM_VARIABLE_CAPACITY,
                             "problem: the problem is too large");

  next_selector = problem->item_count;
  next_helper   = problem->item_count + selector_count;
  search        = o_search_create(arena, next_helper + (uint32)helper_count);
  stamps        = (uint32 *)nexus_data_arena_allocate(arena, (uint_large)problem->item_count * NEXUS_SIZEOF(uint32));
  literals      = (uint32 *)nexus_data_arena_allocate(arena, literal_capacity * NEXUS_SIZEOF(uint32));
  distinct      = (uint32 *)nexus_data_arena_allocate(arena, distinct_capacity * NEXUS_SIZEOF(uint32));

  for (c = 0U; c < problem->constraint_count; c++) {
    const OrdoConstraint *constraint = &problem->constraints[c];

    if (selectors[c] == O_SELECTOR_OMITTED) {
      continue;
    }

    if (selectors[c] == O_SELECTOR_WANTED) {
      selectors[c] = next_selector++;
    }

    if (constraint->kind == OCK_AT_MOST_ONE) {
      const uint32 count = o_problem_distinct_collect(&constraint->any, c + 1U, stamps, distinct);

      o_problem_at_most_one_encode(search, distinct, count, selectors[c], &next_helper);
    } else {
      o_problem_implies_encode(search, constraint, selectors[c], &next_helper, literals);
    }
  }

  return search;
}
