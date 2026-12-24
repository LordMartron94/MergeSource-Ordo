#pragma once

/*
Summary: Ordo orders graphs and solves choices. Nodes and items are numbers; their meaning stays
  with the caller.
Description:
  The caller owns a graph of numbered nodes and edges. ordo_order_compute puts the nodes that
  can run into one deterministic order and says why each other node was left out. Levels and
  successors are derived from that order; reachability is read from the graph alone.
  Apart from that, ordo_solution_compute chooses which of a set of items to take, under
  constraints between them and ranked wishes, ordo_conflict_compute says why a wish or the whole
  problem could not be met, and ordo_selection_compute ranks a list of candidates by their
  traits.
Layer: above Nexus.
*/

#include <nexus.h>

#define ORDO_NODE_NONE 0xFFFFFFFFU

/* Summary: some nodes of a graph. Ownership: the array lives in the arena it was made in. */
typedef struct OrdoNodeList {
  const uint32 *nodes;
  uint32        count;
} OrdoNodeList;

/* -------------------------------------------------------------------------- */
/* ORDERING                                                                   */
/* -------------------------------------------------------------------------- */

typedef enum OrdoEdgeKind {
  OEK_REQUIRES, /* `to` needs `from`: comes after it, is blocked with it, and makes it needed */
  OEK_ORDERS,   /* `to` comes after `from`, never dropped, so it can form a cycle; neither blocks nor needs */
  OEK_PREFERS   /* `to` comes after `from` if possible; dropped when it would close a cycle ("after, if present") */
} OrdoEdgeKind;

typedef struct OrdoEdge {
  uint32       from; /* comes first: for a requires edge, what `to` needs */
  uint32       to;   /* comes after `from` */
  OrdoEdgeKind kind;
  uint32       priority; /* preferred edges only: higher is tried first; equal: earlier in the array */
} OrdoEdge;

/* Summary: a graph in the caller's arrays. Ownership: borrowed and only read. */
typedef struct OrdoGraph {
  uint32          node_count;
  const uint32   *priorities; /* one per node: higher goes first among ready nodes; equal: lower number. NULL: all equal */
  uint32          edge_count;
  const OrdoEdge *edges; /* may be NULL when edge_count is 0 */
} OrdoGraph;

/* Summary: which nodes can and should run. Either mask may be NULL. Ownership: borrowed and only read. */
typedef struct OrdoOrderOptions {
  const boolean *unavailable; /* one per node: TRUE blocks everything that requires it */
  const boolean *wanted;      /* one per node: FALSE leaves it out as unneeded; NULL wants all */
} OrdoOrderOptions;

typedef enum OrdoNodeState {
  ONS_ORDERED,
  ONS_UNNEEDED,
  ONS_UNAVAILABLE,
  ONS_IN_CYCLE,
  ONS_BLOCKED /* requires, directly or not, an unavailable node or one in a cycle */
} OrdoNodeState;

/*
Summary: one tangle of requires and orders edges.
Fields:
  path     one actual cycle: path[i] precedes path[i + 1], and the last precedes the first. It starts at
    the tangle's lowest number and is a shortest cycle through that node.
  members  every node in the tangle, lowest number first
*/
typedef struct OrdoCycle {
  const uint32 *path;
  uint32        path_length;
  const uint32 *members;
  uint32        member_count;
} OrdoCycle;

/* Summary: the result of ordo_order_compute. Ownership: every array lives in the arena passed to it. */
typedef struct OrdoOrder {
  const uint32        *nodes; /* ordered nodes, first to last */
  uint32               count;
  const OrdoNodeState *states;   /* one per node */
  const uint32        *causes;   /* one per node: the unavailable or cyclic node to blame, else ORDO_NODE_NONE */
  const uint32        *via;      /* one per blocked node: the required node that blocked it, else ORDO_NODE_NONE */
  const uint32        *cycle_of; /* one per node: index into cycles, else ORDO_NODE_NONE */

  const OrdoCycle *cycles; /* by their lowest member */
  uint32           cycle_count;

  const uint32 *dropped; /* indices of preferred edges that would have closed a cycle, in the order tried */
  uint32        dropped_count;
} OrdoOrder;

/*
Summary: a state in words, for a report: "ordered", "unneeded", "unavailable", "in a cycle" or "blocked".
Returns: the words, never NULL.
Ownership: a static string.
Errors: a value outside OrdoNodeState is a programmer error (asserts).
*/
extern const char *ordo_node_state_name_get(OrdoNodeState state);

/*
Summary: ordo_order_compute orders every node of graph that can run and explains the others.
Description:
  A node is needed when it is wanted or a needed node requires it, directly or not. A needed node's
  state is the first of these that holds, and is ordered otherwise:
    unavailable  the options say so
    in a cycle   it is in a tangle of requires and orders edges among needed nodes, available or not
    blocked      it requires, directly or not, a needed node that is unavailable or in a cycle
  A node that is not needed is unneeded. An unavailable or cyclic node is its own cause. A blocked node's via
  is one step along a shortest chain of requires edges to its cause, so following via ends there.

  Edges order ordered nodes only; an edge to or from a node left out has no effect. Preferred edges
  are tried one at a time, higher priority first, and one is dropped when the requires edges, orders
  edges and preferred edges kept so far already lead from its `to` to its `from`.

  Among nodes whose predecessors are all placed, the higher priority goes next, then the lower number.
Params:
  options  may be NULL: every node is available and wanted
Returns: the order; see OrdoOrder.
Ownership: graph and options are borrowed and only read. The result lives in arena until the caller
  releases it.
Errors:
  A NULL arena or graph, a NULL edges with a nonzero edge_count, an edge naming a node
  outside the graph and an unknown edge kind are programmer errors (assert). There are no error codes.
Thread-safety: callers synchronize access to the arena; graphs may be shared between threads.
Complexity: O((n + e) log n) for n nodes and e edges, plus O(p * (n + e)) for p preferred edges.
*/
extern OrdoOrder ordo_order_compute(NexusDataArena *arena, const OrdoGraph *graph, const OrdoOrderOptions *options);

/*
Summary: the accepted edges of an order as each node's successors, for running nodes in parallel.
Description:
  An edge is accepted when it joins two ordered nodes and is not a dropped preferred edge. To run a graph, use an
  OrdoReadySet, or these lists to do the counting yourself. The successors of node n
  are nodes[offsets[n]] .. nodes[offsets[n + 1] - 1], each listed once, in the order of its first accepted edge in
  the graph. To run the graph, copy predecessor_counts, start the nodes of the order whose count is 0, and as each
  node finishes, count down its successors and start those that reach 0. Start only nodes of the order: a node left
  out also has a count of 0. Of several ready nodes, take the one that comes first in order->nodes to keep the
  priorities.
  When a node fails, skip what ordo_reach_dependents marks for it, and still count each skipped node as finished
  once it is ready: nodes that are only ordered or preferred after it can run.
Fields:
  offsets             node_count + 1 entries
  nodes               the successor lists, one after another
  predecessor_counts  one per node: how many nodes list it as a successor
Ownership: every array lives in the arena passed to ordo_successor_compute.
*/
typedef struct OrdoSuccessors {
  const uint32 *offsets;
  const uint32 *nodes;
  const uint32 *predecessor_counts;
} OrdoSuccessors;

/*
Summary: ordo_successor_compute lists the successors of every node over the accepted edges of order.
Params:
  order  the result of ordo_order_compute for this graph, unchanged
Returns: the successor lists; a node that is not ordered has none, and a count of 0.
Ownership: graph and order are borrowed and only read. The result lives in arena until the caller releases it.
Errors:
  A NULL arena, graph or order, a NULL edges with a nonzero edge_count, an edge naming a node outside
  the graph, an unknown edge kind and a dropped edge number outside the graph are programmer errors (assert).
Thread-safety: callers synchronize access to the arena; the graph and order may be shared between threads.
Complexity: O(n + e) for n nodes and e edges.
*/
extern OrdoSuccessors ordo_successor_compute(NexusDataArena *arena, const OrdoGraph *graph, const OrdoOrder *order);

/*
Summary: ordo_level_compute gives each ordered node the length of the longest chain of accepted edges leading to it.
Description:
  A node no accepted edge leads to is at level 0, and every other ordered node one above the highest of its
  predecessors. Accepted edges are those of ordo_successor_compute, so preferred edges that were kept count.
Params:
  order  the result of ordo_order_compute for this graph, unchanged
Returns: one level per node; ORDO_NODE_NONE for a node that is not ordered.
Ownership: graph and order are borrowed and only read. The result lives in arena until the caller releases it.
Errors: the same programmer errors as ordo_successor_compute (assert).
Thread-safety: callers synchronize access to the arena; the graph and order may be shared between threads.
Complexity: O(n + e) for n nodes and e edges.
*/
extern const uint32 *ordo_level_compute(NexusDataArena *arena, const OrdoGraph *graph, const OrdoOrder *order);

/*
Summary: the ordered nodes grouped by level.
Fields:
  level_count  0 when no node is ordered
  offsets      level_count + 1 entries: level n is nodes[offsets[n]] .. nodes[offsets[n + 1] - 1]
  nodes        every ordered node, level 0 first; within a level in the order's sequence
Ownership: every array lives in the arena passed to ordo_level_group_compute.
*/
typedef struct OrdoLevelGroups {
  uint32        level_count;
  const uint32 *offsets;
  const uint32 *nodes;
} OrdoLevelGroups;

/*
Summary: ordo_level_group_compute lists the nodes of each level of ordo_level_compute.
Params:
  order  as for ordo_level_compute
Returns: the groups.
Ownership: graph and order are borrowed and only read. The result lives in arena until the caller releases it.
Errors: the same programmer errors as ordo_successor_compute (assert).
Thread-safety: as ordo_level_compute.
Complexity: O(n + e) for n nodes and e edges.
*/
extern OrdoLevelGroups ordo_level_group_compute(NexusDataArena *arena, const OrdoGraph *graph, const OrdoOrder *order);

/* -------------------------------------------------------------------------- */
/* RUNNING                                                                    */
/* -------------------------------------------------------------------------- */

/* Summary: which nodes of an order may start now, as others finish. */
typedef struct OrdoReadySet OrdoReadySet;

/*
Summary: ordo_ready_set_create makes a ready set in which the nodes without predecessors are ready.
Description:
  A node is ready when every node with an accepted edge to it has finished. While a worker is free, take; report each
  taken node with finish when its work succeeds, or fail when it does not. When take gives FALSE and no taken node is
  left to report, the run is over.
Params:
  order  the result of ordo_order_compute for this graph, unchanged
Returns: the set, never NULL.
Ownership: the set borrows graph, its arrays and order's arrays, which must stay unchanged and alive while it is
  used. The set lives in arena and also holds memory of its own: call ordo_ready_set_destroy before releasing the
  arena.
Errors: the same programmer errors as ordo_successor_compute (assert).
Thread-safety: callers synchronize access to each set and its arena.
Complexity: O(n + e) for n nodes and e edges.
Example:
    set = ordo_ready_set_create(&arena, &graph, &order);
    for (;;) {
      for (; running < workers && ordo_ready_set_take(set, &node); running++) {
        start(node);
      }
      if (running == 0U) {
        break;
      }
      node = wait_for_one(&succeeded);
      running--;
      if (succeeded) {
        ordo_ready_set_finish(set, node);
      } else {
        skipped = ordo_ready_set_fail(set, node);
      }
    }
    ordo_ready_set_destroy(set);
*/
extern OrdoReadySet *ordo_ready_set_create(NexusDataArena *arena, const OrdoGraph *graph, const OrdoOrder *order);

/* Summary: frees what the set holds outside its arena. Ownership: the set is invalid afterwards. Errors: NULL asserts. */
extern void ordo_ready_set_destroy(OrdoReadySet *set);

/*
Summary: ordo_ready_set_take gives the ready node that comes first in the order, and removes it from the set.
Params:
  out_node  out; ORDO_NODE_NONE when none is ready
Returns: FALSE when none is ready now.
Ownership: borrows set for the call.
Errors: a NULL argument is a programmer error (asserts).
Complexity: O(log n), and once per skipped node the work of finishing it.
*/
extern boolean ordo_ready_set_take(OrdoReadySet *set, uint32 *out_node);

/*
Summary: ordo_ready_set_finish says a taken node is done, which can make others ready.
Ownership: borrows set for the call.
Errors: a NULL set, or a node that was not taken or is finished already, is a programmer error (asserts).
Complexity: O(s log n) for s successors.
*/
extern void ordo_ready_set_finish(OrdoReadySet *set, uint32 node);

/*
Summary: ordo_ready_set_fail says a taken node failed: what requires it is skipped.
Description:
  Every node that requires it, directly or not, is skipped: take never gives it, and it counts as finished when its
  turn comes, so nodes only ordered or preferred after it can still run. Failures add up.
Returns: the nodes this failure newly skips, lowest number first, without the failed node itself.
Ownership: the list lives in the set's arena.
Errors: as ordo_ready_set_finish.
Complexity: O((n + e) log n) for n nodes and e edges.
*/
extern OrdoNodeList ordo_ready_set_fail(OrdoReadySet *set, uint32 node);

/* -------------------------------------------------------------------------- */
/* REACHABILITY                                                               */
/* -------------------------------------------------------------------------- */

/*
Summary: ordo_reach_needs marks the given nodes and everything they require, directly or not.
Description:
  Only requires edges are followed. The order of a graph plays no part: an unavailable or cyclic node is marked like
  any other.
Params:
  nodes  count node numbers, repeats allowed; may be NULL when count is 0
Returns: one boolean per node.
Ownership: graph and nodes are borrowed and only read. The result lives in arena until the caller releases it.
Errors:
  A NULL arena or graph, a NULL edges or nodes with a nonzero count, a given node or an edge naming a
  node outside the graph and an unknown edge kind are programmer errors (assert).
Thread-safety: callers synchronize access to the arena; the graph may be shared between threads.
Complexity: O(n + e + count) for n nodes and e edges.
*/
extern const boolean *ordo_reach_needs(NexusDataArena *arena, const OrdoGraph *graph, const uint32 *nodes, uint32 count);

/*
Summary: ordo_reach_dependents marks the given nodes and everything that requires them, directly or not.
Description: as ordo_reach_needs, along requires edges the other way.
Params:
  nodes  count node numbers, repeats allowed; may be NULL when count is 0
Returns: one boolean per node.
Ownership: as ordo_reach_needs.
Errors: the same programmer errors as ordo_reach_needs (assert).
Thread-safety: as ordo_reach_needs.
Complexity: O(n + e + count) for n nodes and e edges.
*/
extern const boolean *ordo_reach_dependents(NexusDataArena *arena, const OrdoGraph *graph, const uint32 *nodes, uint32 count);

/*
Summary: ordo_reach_list_compute turns what ordo_reach_needs or ordo_reach_dependents marked into a list.
Params:
  marks  one boolean per node
Returns: the marked nodes, lowest number first.
Ownership: marks is borrowed and only read. The list lives in arena until the caller releases it.
Errors: a NULL arena, or NULL marks with a node_count above 0, is a programmer error (asserts).
Complexity: O(node_count).
*/
extern OrdoNodeList ordo_reach_list_compute(NexusDataArena *arena, const boolean *marks, uint32 node_count);

/* -------------------------------------------------------------------------- */
/* SOLVING                                                                    */
/* -------------------------------------------------------------------------- */

/* Summary: in place of a wish number, asks ordo_conflict_compute why nothing can be chosen. */
#define ORDO_INDEX_NONE 0xFFFFFFFFU

/*
Search steps used when step_limit is 0. Problems shaped like package sets took under 400 at up
to 50000 items; a hard problem of 4000 items gives up after some seconds at the most.
*/
#define ORDO_STEP_LIMIT_DEFAULT 10000U

/*
Summary: some items.
Description: an item is a number below the problem's item_count.
Ownership: borrowed and only read.
*/
typedef struct OrdoItems {
  const uint32 *items;
  uint32        count;
} OrdoItems;

/* Summary: what a constraint asks of the chosen items. */
typedef enum OrdoConstraintKind {
  OCK_IMPLIES,    /* if every set in `when` has a chosen item, at least one item of `any` is chosen */
  OCK_AT_MOST_ONE /* at most one item of `any` is chosen, `any` being a set: a repeated item counts once; `when` is unused */
} OrdoConstraintKind;

/*
Summary: one rule about which items are chosen together.
Description:
  IMPLIES covers:  requirement        when = {{a}},        any = providers of what a needs
                   incompatibility    when = {setA, setB}, any = what resolves it (none: forbidden)
                   must be chosen     when_count = 0,      any = {a}
  A set of `when` with no item never has a chosen item, so such a constraint always holds.
Ownership: borrowed and only read.
*/
typedef struct OrdoConstraint { /* NOLINT(clang-analyzer-optin.performance.Padding): the specified field order */
  OrdoConstraintKind kind;
  const OrdoItems   *when;
  uint32             when_count;
  OrdoItems          any;
} OrdoConstraint;

/* Summary: what a wish asks for. */
typedef enum OrdoWishKind {
  OWK_CHOSEN,    /* index is an item: have it chosen */
  OWK_UNCHOSEN,  /* index is an item: leave it out */
  OWK_CONSTRAINT /* index is a constraint: keep it. A constraint named by a wish may be broken; all others never are */
} OrdoWishKind;

/* Summary: one thing to grant if it can hold with the constraints and the wishes above it. */
typedef struct OrdoWish {
  OrdoWishKind kind;
  uint32       index;
} OrdoWish;

/*
Summary: items, their constraints and the ranked wishes that decide among the answers.
Description:
  Wishes are ranked, first highest: each is granted unless it cannot hold together with the
  constraints and the granted wishes above it. A broken constraint imposes nothing: to relax a
  version range, also state the requirement without the range as its own constraint. Then every
  item not decided yet is left unchosen if possible, tried from the highest number down, so
  lower numbers win ties.
  To prefer the newest of several versions without forcing any, wish the older ones
  OWK_UNCHOSEN, oldest first; this only says which version, so something else must require one.
  Naming constraint numbers with an enum keeps wishes right when constraints are added.
Ownership: borrowed and only read.
*/
typedef struct OrdoProblem {
  uint32                item_count;
  uint32                constraint_count;
  const OrdoConstraint *constraints; /* may be NULL when constraint_count is 0 */
  uint32                wish_count;
  const OrdoWish       *wishes; /* may be NULL when wish_count is 0 */
} OrdoProblem;

/* Summary: how far solving got. */
typedef enum OrdoSolutionStatus {
  OSS_SOLVED,
  OSS_UNFINISHED, /* every unbreakable constraint holds, but the limit hit before all wishes and items were tried */
  OSS_IMPOSSIBLE, /* the unbreakable constraints cannot all hold */
  OSS_GAVE_UP     /* the limit hit before any valid selection was found */
} OrdoSolutionStatus;

/* Summary: what became of one wish. */
typedef enum OrdoWishState {
  OWS_GRANTED,
  OWS_REFUSED, /* for OWK_CONSTRAINT: that constraint is broken */
  OWS_UNTRIED  /* OSS_UNFINISHED only; it may hold by chance */
} OrdoWishState;

/*
Summary: the result of ordo_solution_compute.
Ownership: every array lives in the arena passed to it.
*/
typedef struct OrdoSolution {
  OrdoSolutionStatus   status;
  const boolean       *chosen;      /* one per item; NULL when impossible or gave up */
  const OrdoWishState *wish_states; /* one per wish; NULL when impossible or gave up */
  uint64               steps;       /* search steps used, never more than the limit */
} OrdoSolution;

/*
Summary: ordo_solution_compute chooses items by the constraints and the ranked wishes.
Description:
  The answer is the one OrdoProblem describes. A step is one dead end the search runs into and
  learns from: a problem without any takes none, however large. step_limit counts steps, not
  time, so the same input always gives the same answer. A search that reaches
  the limit gives OSS_GAVE_UP, or OSS_UNFINISHED once it holds a valid selection; chosen then
  satisfies every unbreakable constraint and every granted wish, and need not leave out all that
  it could. Items are left out after the wishes are settled, so an OSS_UNFINISHED solution can
  have no untried wish.
  Orderings play no part: order the result and solve again if it has a cycle.
Params:
  step_limit  0: ORDO_STEP_LIMIT_DEFAULT
Returns: the solution.
Ownership: problem and its arrays are borrowed and only read. The result lives in arena until
  the caller releases it.
Errors:
  A NULL arena or problem, a NULL array with a nonzero count, an unknown constraint or wish
  kind, an item or constraint number out of range and more than 2^30 items, extra variables of
  the encoding and wished constraints together are programmer errors (assert). There are no
  error codes.
Thread-safety: callers synchronize access to the arena; problems may be shared between threads.
Complexity: exponential in the worst case; step_limit bounds that part. What is left after the
  dead ends is a few passes over the problem for one shaped like a package set. A problem with
  too many dead ends for that costs, besides its steps, one pass for each wish and item that the
  selection at hand does not already meet. What is learned is thinned as it grows.
*/
extern OrdoSolution ordo_solution_compute(NexusDataArena *arena, const OrdoProblem *problem, uint64 step_limit);

/*
Summary: constraints and wishes that cannot all hold.
Description:
  A constraint that a wish names is never listed in constraints: it takes part through that wish.
Ownership: every array lives in the arena passed to ordo_conflict_compute.
*/
typedef struct OrdoConflict {
  const uint32 *constraints; /* lowest number first */
  uint32        constraint_count;
  const uint32 *wishes; /* higher wishes that stand in the way, and the refused one; empty for OSS_IMPOSSIBLE; lowest number first */
  uint32        wish_count;
  boolean       reduced; /* FALSE: the limit hit while shrinking; the set still clashes but may hold extra members */
} OrdoConflict;

/*
Summary: ordo_conflict_compute says why a wish was refused, or why a problem is impossible.
Description:
  A reduced conflict clashes, and stops clashing when any one member is dropped. There may be
  other such sets, and smaller ones; the same input always gives the same one. It costs further
  solving: the problem is solved again for each part left out on trial, so call it for what will
  be shown.
Params:
  solution    what ordo_solution_compute returned for this same problem, unchanged; that it did
    is not checked
  wish        the number of a refused wish, or ORDO_INDEX_NONE when the status is OSS_IMPOSSIBLE
  step_limit  counts the steps of all the trials together; 0: ORDO_STEP_LIMIT_DEFAULT
Returns: the conflict. When the limit is reached it still clashes, and reduced is FALSE.
Ownership: problem and solution are borrowed and only read. The result lives in arena until the
  caller releases it.
Errors:
  The programmer errors of ordo_solution_compute, a NULL solution, a wish that is not
  OWS_REFUSED and ORDO_INDEX_NONE for a status other than OSS_IMPOSSIBLE are programmer errors
  (assert). There are no error codes.
Thread-safety: as ordo_solution_compute.
Complexity: for a conflict of k members among n constraints and wishes, about k log n trials,
  each one pass over the problem and a search; step_limit bounds the searches.
*/
extern OrdoConflict ordo_conflict_compute(NexusDataArena *arena, const OrdoProblem *problem, const OrdoSolution *solution, uint32 wish,
                                          uint64 step_limit);

/* -------------------------------------------------------------------------- */
/* SELECTION: one of a list, each candidate judged alone.                     */
/* -------------------------------------------------------------------------- */

#define ORDO_TRAIT_CAPACITY  128U
#define ORDO_METRIC_CAPACITY 4U

/*
Summary: a set of traits; a trait is a number the caller defines, below ORDO_TRAIT_CAPACITY.
Description:
  A zeroed set is empty. Fill it with ordo_trait_set_add. It holds its words itself, so that
  candidates are plain values; NexusDataBitset is a view over words elsewhere, which a const set
  could only give by casting const away.
*/
typedef struct OrdoTraitSet {
  uint32 words[4];
} OrdoTraitSet;

/* Summary: ordo_trait_set_add puts trait in the set; asserts on NULL or a trait out of range. */
static NEXUS_MAYBE_UNUSED void ordo_trait_set_add(OrdoTraitSet *set, uint32 trait) {
  NEXUS_PROGRAM_PRECONDITION(set != NULL, "trait_set_add: set is NULL");
  NEXUS_PROGRAM_PRECONDITION(trait < ORDO_TRAIT_CAPACITY, "trait is outside the set's capacity");

  set->words[trait / 32U] |= 1U << (trait % 32U);
}

/* Summary: ordo_trait_set_has says whether trait is in the set. Asserts as ordo_trait_set_add. */
static NEXUS_MAYBE_UNUSED boolean ordo_trait_set_has(const OrdoTraitSet *set, uint32 trait) {
  NEXUS_PROGRAM_PRECONDITION(set != NULL, "trait_set_has: set is NULL");
  NEXUS_PROGRAM_PRECONDITION(trait < ORDO_TRAIT_CAPACITY, "trait is outside the set's capacity");

  return (set->words[trait / 32U] >> (trait % 32U)) & 1U ? TRUE : FALSE;
}

/* Summary: one of the things to choose from. */
typedef struct OrdoCandidate {
  OrdoTraitSet traits;
  uint64       metrics[ORDO_METRIC_CAPACITY];
  uint64       primary;   /* higher ranks first */
  uint64       secondary; /* higher ranks first, after the preferred trait count */
} OrdoCandidate;

/* Summary: what a candidate must have to be admissible, and what is preferred. */
typedef struct OrdoRequirements {
  OrdoTraitSet required;
  OrdoTraitSet preferred;
  uint64       metric_minimums[ORDO_METRIC_CAPACITY]; /* 0: none */
} OrdoRequirements;

/* Summary: how one candidate meets the requirements. */
typedef struct OrdoAssessment {
  boolean      admissible;    /* nothing is missing and no metric is short */
  OrdoTraitSet missing;       /* required traits it lacks */
  OrdoTraitSet preferred_met; /* preferred traits it has */
  uint32       short_metrics; /* bit m set: metric m is below its minimum */
} OrdoAssessment;

/* Summary: the admissible candidates in rank order, and an assessment of every candidate. */
typedef struct OrdoSelection {
  const uint32         *ranked;      /* admissible candidate numbers, best first: primary, preferred count, secondary, lower number */
  uint32                count;       /* 0: none is admissible */
  const OrdoAssessment *assessments; /* one per candidate, admissible or not */
} OrdoSelection;

/*
Summary: ordo_selection_compute rejects unfit candidates and ranks the others.
Description:
  A candidate is admissible when it has every required trait and every metric reaches its
  minimum. Admissible candidates are ranked by higher primary, then more preferred traits, then
  higher secondary, then lower number. It needs nothing from solving or ordering.
Params:
  candidates  candidate_count of them, numbered by position; may be NULL when candidate_count is
    0
Returns: the selection.
Ownership: candidates and requirements are borrowed and only read. The result lives in arena
  until the caller releases it.
Errors: a NULL arena or requirements, or NULL candidates with a nonzero count, is a programmer
  error (asserts).
Thread-safety: callers synchronize access to the arena; the inputs may be shared between
  threads.
Complexity: O(candidate_count).
*/
extern OrdoSelection ordo_selection_compute(NexusDataArena *arena, const OrdoCandidate *candidates, uint32 candidate_count,
                                            const OrdoRequirements *requirements);
