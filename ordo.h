#pragma once

/*
Summary: Ordo orders graphs. Nodes are numbers 0..node_count-1; their meaning stays with the caller.
Description:
  The caller owns a graph of numbered nodes and edges. ordo_order_compute puts the nodes that can
  run into one deterministic order and says why each other node was left out.
Layer: above Nexus.
*/

#include <nexus.h>

#define ORDO_NODE_NONE 0xFFFFFFFFU

/* -------------------------------------------------------------------------- */
/* ORDERING                                                                   */
/* -------------------------------------------------------------------------- */

typedef enum OrdoEdgeKind {
  OEK_REQUIRES, /* `to` needs `from`: comes after it, is blocked with it, and makes it needed */
  OEK_ORDERS,   /* `to` comes after `from`, never dropped, so it can form a cycle; neither blocks nor needs */
  OEK_PREFERS   /* `to` comes after `from` if possible; dropped when it would close a cycle ("after, if present") */
} OrdoEdgeKind;

typedef struct OrdoEdge {
  uint32       from;
  uint32       to;
  OrdoEdgeKind kind;
  uint32       priority; /* preferred edges only: higher is tried first; equal: earlier in the array */
} OrdoEdge;

/* Summary: a graph in the caller's arrays. Ownership: borrowed and only read. */
typedef struct OrdoGraph {
  uint32          node_count;
  const uint32   *priorities; /* one per node, never NULL: higher goes first among ready nodes; equal: lower number */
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
  const OrdoCycle     *cycles;   /* by their lowest member */
  uint32               cycle_count;
  const uint32        *dropped; /* indices of preferred edges that would have closed a cycle, in the order tried */
  uint32               dropped_count;
} OrdoOrder;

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
  A NULL arena, graph or priorities, a NULL edges with a nonzero edge_count, an edge naming a node
  outside the graph and an unknown edge kind are programmer errors (assert). There are no error codes.
Thread-safety: callers synchronize access to the arena; graphs may be shared between threads.
Complexity: O((n + e) log n) for n nodes and e edges, plus O(p * (n + e)) for p preferred edges.
*/
extern OrdoOrder ordo_order_compute(NexusDataArena *arena, const OrdoGraph *graph, const OrdoOrderOptions *options);
