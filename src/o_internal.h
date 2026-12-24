#pragma once

#include <nexus.h>

#include "../ordo.h"

/* The edges grouped by one end: edges[offsets[n]] .. edges[offsets[n + 1] - 1], in the caller's array order. */
typedef struct OAdjacency {
  uint32 *offsets;
  uint32 *edges;
} OAdjacency;

/* Summary: orders uint64 keys, smallest first, for a Nexus priority queue. */
static NEXUS_MAYBE_UNUSED int32 o_key_compare(const void *left, const void *right, void *user_data) {
  /* Ordo's until a second Library needs it. */

  const uint64 left_key  = *(const uint64 *)left;
  const uint64 right_key = *(const uint64 *)right;

  (void)user_data;

  if (left_key == right_key) {
    return 0;
  }

  return left_key < right_key ? -1 : 1;
}

/* Asserts the graph's arrays, edge ends and edge kinds. */
extern void o_graph_validate(const OrdoGraph *graph);

/* by_target groups the edges by the node they reach, otherwise by the node they leave. */
extern OAdjacency o_adjacency_create(NexusDataArena *arena, const OrdoGraph *graph, boolean by_target);

/* Extends the nodes marked in reached along requires edges: to what they require, or to their dependents. */
extern void o_reach_spread(NexusDataArena *scratch, const OrdoGraph *graph, boolean *reached, boolean dependents);

/* -------------------------------------------------------------------------- */
/* SEARCH                                                                     */
/* -------------------------------------------------------------------------- */

#define O_VARIABLE_NONE 0xFFFFFFFFU

/*
Summary: a clause-learning search over variables 0..variable_count-1.
Description:
  A literal is 2 * variable, plus 1 when it says the variable is false. A run first decides the
  literals of its order, in that order. Then it picks the variables of recent dead ends first
  and gives each the value it last had, false at the start, lower numbers last. What it finds
  depends only on the calls made.
*/
typedef struct OSearch OSearch;

/* Summary: how a search run ended. */
typedef enum OSearchResult {
  OSR_FOUND,   /* every variable has a value and no clause is broken */
  OSR_REFUSED, /* no model has order[0] true; with no order, the clauses cannot all hold */
  OSR_LIMIT    /* it gave up: the step limit, or too much work for a run with an order */
} OSearchResult;

extern OSearch *o_search_create(NexusDataArena *arena, uint32 variable_count);

/* Frees what the search holds outside its arena. */
extern void o_search_destroy(OSearch *search);

/* Adds one clause, repeats and tautologies allowed. Only before the first run. */
extern void o_search_clause_add(OSearch *search, const uint32 *literals, uint32 count);

/*
Summary: searches for the model that comes first in the order's preference.
Description:
  The model found has order[0] true if any model does, then order[1] true if that can go with
  it, and so on down the order. A variable may be in the order more than once; its first literal
  counts. A step is one conflict; step_limit counts them over all runs of this search. A run
  with more than one literal in its order also gives up when its dead ends make it redo too much
  of the problem. order may be NULL when order_count is 0.
*/
extern OSearchResult o_search_run(OSearch *search, const uint32 *order, uint_large order_count, uint64 step_limit);

/* 1 true, -1 false, 0 without a value. After OSR_FOUND every variable has one. */
extern int32 o_search_value_get(const OSearch *search, uint32 literal);

/* As o_search_value_get, but 0 unless the value holds in every model. */
extern int32 o_search_root_value_get(const OSearch *search, uint32 literal);

/* Makes literal hold from now on. Precondition: some model has it true. */
extern void o_search_unit_add(OSearch *search, uint32 literal);

extern uint64 o_search_steps_get(const OSearch *search);

/* -------------------------------------------------------------------------- */
/* PROBLEM                                                                    */
/* -------------------------------------------------------------------------- */

/* What to do with a constraint, in place of a variable: leave it out, or give it a selector. */
#define O_SELECTOR_OMITTED 0xFFFFFFFEU
#define O_SELECTOR_WANTED  0xFFFFFFFDU

/* Summary: the literal a wish for or against an item asks for. */
static NEXUS_MAYBE_UNUSED uint32 o_wish_item_literal(const OrdoWish *wish) {
  return (2U * wish->index) + (wish->kind == OWK_UNCHOSEN ? 1U : 0U);
}

/* Asserts the problem's arrays, kinds and numbers. */
extern void o_problem_validate(const OrdoProblem *problem);

/*
Summary: a search holding the clauses of a validated problem. Variable i is item i.
Params:
  selectors  one per constraint, in and out. O_VARIABLE_NONE: it must hold.
             O_SELECTOR_OMITTED: not stated. O_SELECTOR_WANTED: it must hold when its selector
             is true; replaced by that variable's number.
Ownership: the search lives in arena; call o_search_destroy before releasing it.
*/
extern OSearch *o_problem_search_create(NexusDataArena *arena, const OrdoProblem *problem, uint32 *selectors);
