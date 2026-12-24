# ordo.h

Generated from the public headers; do not edit.

Ordo orders graphs. Nodes are numbers 0..node_count-1; their meaning stays with the caller.

The caller owns a graph of numbered nodes and edges. ordo_order_compute puts the nodes that can
run into one deterministic order and says why each other node was left out. Levels and successors
are derived from that order; reachability is read from the graph alone.

**Layer:** above Nexus.

### `ORDO_NODE_NONE`

```c
#define ORDO_NODE_NONE 0xFFFFFFFFU
```

### `OrdoNodeList`

Summary: some nodes of a graph. Ownership: the array lives in the arena it was made in.

```c
typedef struct OrdoNodeList {
  const uint32 *nodes;
  uint32        count;
} OrdoNodeList;
```

## ORDERING

### `OrdoEdgeKind`

```c
typedef enum OrdoEdgeKind {
  OEK_REQUIRES, /* `to` needs `from`: comes after it, is blocked with it, and makes it needed */
  OEK_ORDERS,   /* `to` comes after `from`, never dropped, so it can form a cycle; neither blocks nor needs */
  OEK_PREFERS   /* `to` comes after `from` if possible; dropped when it would close a cycle ("after, if present") */
} OrdoEdgeKind;
```

### `OrdoEdge`

```c
typedef struct OrdoEdge {
  uint32       from; /* comes first: for a requires edge, what `to` needs */
  uint32       to;   /* comes after `from` */
  OrdoEdgeKind kind;
  uint32       priority; /* preferred edges only: higher is tried first; equal: earlier in the array */
} OrdoEdge;
```

### `OrdoGraph`

Summary: a graph in the caller's arrays. Ownership: borrowed and only read.

```c
typedef struct OrdoGraph {
  uint32          node_count;
  const uint32   *priorities; /* one per node: higher goes first among ready nodes; equal: lower number. NULL: all equal */
  uint32          edge_count;
  const OrdoEdge *edges; /* may be NULL when edge_count is 0 */
} OrdoGraph;
```

### `OrdoOrderOptions`

Summary: which nodes can and should run. Either mask may be NULL. Ownership: borrowed and only read.

```c
typedef struct OrdoOrderOptions {
  const boolean *unavailable; /* one per node: TRUE blocks everything that requires it */
  const boolean *wanted;      /* one per node: FALSE leaves it out as unneeded; NULL wants all */
} OrdoOrderOptions;
```

### `OrdoNodeState`

```c
typedef enum OrdoNodeState {
  ONS_ORDERED,
  ONS_UNNEEDED,
  ONS_UNAVAILABLE,
  ONS_IN_CYCLE,
  ONS_BLOCKED /* requires, directly or not, an unavailable node or one in a cycle */
} OrdoNodeState;
```

### `OrdoCycle`

```c
typedef struct OrdoCycle {
  const uint32 *path;
  uint32        path_length;
  const uint32 *members;
  uint32        member_count;
} OrdoCycle;
```

one tangle of requires and orders edges.

**Fields:**

- `path` one actual cycle: path\[i\] precedes path\[i + 1\], and the last precedes the first. It starts at
  the tangle's lowest number and is a shortest cycle through that node.
- `members` every node in the tangle, lowest number first

### `OrdoOrder`

Summary: the result of ordo_order_compute. Ownership: every array lives in the arena passed to it.

```c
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
```

### `ordo_node_state_name_get`

```c
extern const char *ordo_node_state_name_get(OrdoNodeState state);
```

a state in words, for a report: "ordered", "unneeded", "unavailable", "in a cycle" or "blocked".

**Returns:** the words, never NULL.

**Ownership:** a static string.

**Errors:** a value outside OrdoNodeState is a programmer error (asserts).

### `ordo_order_compute`

```c
extern OrdoOrder ordo_order_compute(NexusDataArena *arena, const OrdoGraph *graph, const OrdoOrderOptions *options);
```

ordo_order_compute orders every node of graph that can run and explains the others.

```text
A node is needed when it is wanted or a needed node requires it, directly or not. A needed node's
state is the first of these that holds, and is ordered otherwise:
  unavailable  the options say so
  in a cycle   it is in a tangle of requires and orders edges among needed nodes, available or not
  blocked      it requires, directly or not, a needed node that is unavailable or in a cycle
A node that is not needed is unneeded. An unavailable or cyclic node is its own cause. A blocked node's via
is one step along a shortest chain of requires edges to its cause, so following via ends there.
```

Edges order ordered nodes only; an edge to or from a node left out has no effect. Preferred edges
are tried one at a time, higher priority first, and one is dropped when the requires edges, orders
edges and preferred edges kept so far already lead from its \`to\` to its \`from\`.

Among nodes whose predecessors are all placed, the higher priority goes next, then the lower number.

**Params:**

- `options` may be NULL: every node is available and wanted

**Returns:** the order; see OrdoOrder.

**Ownership:**

graph and options are borrowed and only read. The result lives in arena until the caller
releases it.

**Errors:**

A NULL arena or graph, a NULL edges with a nonzero edge_count, an edge naming a node
outside the graph and an unknown edge kind are programmer errors (assert). There are no error codes.

**Thread-safety:** callers synchronize access to the arena; graphs may be shared between threads.

**Complexity:** O((n + e) log n) for n nodes and e edges, plus O(p \* (n + e)) for p preferred edges.

### `OrdoSuccessors`

```c
typedef struct OrdoSuccessors {
  const uint32 *offsets;
  const uint32 *nodes;
  const uint32 *predecessor_counts;
} OrdoSuccessors;
```

the accepted edges of an order as each node's successors, for running nodes in parallel.

An edge is accepted when it joins two ordered nodes and is not a dropped preferred edge. To run a graph, use an
OrdoReadySet, or these lists to do the counting yourself. The successors of node n
are nodes\[offsets\[n\]\] .. nodes\[offsets\[n + 1\] - 1\], each listed once, in the order of its first accepted edge in
the graph. To run the graph, copy predecessor_counts, start the nodes of the order whose count is 0, and as each
node finishes, count down its successors and start those that reach 0. Start only nodes of the order: a node left
out also has a count of 0. Of several ready nodes, take the one that comes first in order->nodes to keep the
priorities.
When a node fails, skip what ordo_reach_dependents marks for it, and still count each skipped node as finished
once it is ready: nodes that are only ordered or preferred after it can run.

**Fields:**

- `offsets` node_count + 1 entries
- `nodes` the successor lists, one after another
- `predecessor_counts` one per node: how many nodes list it as a successor

**Ownership:** every array lives in the arena passed to ordo_successor_compute.

### `ordo_successor_compute`

```c
extern OrdoSuccessors ordo_successor_compute(NexusDataArena *arena, const OrdoGraph *graph, const OrdoOrder *order);
```

ordo_successor_compute lists the successors of every node over the accepted edges of order.

**Params:**

- `order` the result of ordo_order_compute for this graph, unchanged

**Returns:** the successor lists; a node that is not ordered has none, and a count of 0.

**Ownership:** graph and order are borrowed and only read. The result lives in arena until the caller releases it.

**Errors:**

A NULL arena, graph or order, a NULL edges with a nonzero edge_count, an edge naming a node outside
the graph, an unknown edge kind and a dropped edge number outside the graph are programmer errors (assert).

**Thread-safety:** callers synchronize access to the arena; the graph and order may be shared between threads.

**Complexity:** O(n + e) for n nodes and e edges.

### `ordo_level_compute`

```c
extern const uint32 *ordo_level_compute(NexusDataArena *arena, const OrdoGraph *graph, const OrdoOrder *order);
```

ordo_level_compute gives each ordered node the length of the longest chain of accepted edges leading to it.

A node no accepted edge leads to is at level 0, and every other ordered node one above the highest of its
predecessors. Accepted edges are those of ordo_successor_compute, so preferred edges that were kept count.

**Params:**

- `order` the result of ordo_order_compute for this graph, unchanged

**Returns:** one level per node; ORDO_NODE_NONE for a node that is not ordered.

**Ownership:** graph and order are borrowed and only read. The result lives in arena until the caller releases it.

**Errors:** the same programmer errors as ordo_successor_compute (assert).

**Thread-safety:** callers synchronize access to the arena; the graph and order may be shared between threads.

**Complexity:** O(n + e) for n nodes and e edges.

### `OrdoLevelGroups`

```c
typedef struct OrdoLevelGroups {
  uint32        level_count;
  const uint32 *offsets;
  const uint32 *nodes;
} OrdoLevelGroups;
```

the ordered nodes grouped by level.

**Fields:**

- `level_count` 0 when no node is ordered
- `offsets` level_count + 1 entries: level n is nodes\[offsets\[n\]\] .. nodes\[offsets\[n + 1\] - 1\]
- `nodes` every ordered node, level 0 first; within a level in the order's sequence

**Ownership:** every array lives in the arena passed to ordo_level_group_compute.

### `ordo_level_group_compute`

```c
extern OrdoLevelGroups ordo_level_group_compute(NexusDataArena *arena, const OrdoGraph *graph, const OrdoOrder *order);
```

ordo_level_group_compute lists the nodes of each level of ordo_level_compute.

**Params:**

- `order` as for ordo_level_compute

**Returns:** the groups.

**Ownership:** graph and order are borrowed and only read. The result lives in arena until the caller releases it.

**Errors:** the same programmer errors as ordo_successor_compute (assert).

**Thread-safety:** as ordo_level_compute.

**Complexity:** O(n + e) for n nodes and e edges.

## RUNNING

### `OrdoReadySet`

Summary: which nodes of an order may start now, as others finish.

```c
typedef struct OrdoReadySet OrdoReadySet;
```

### `ordo_ready_set_create`

```c
extern OrdoReadySet *ordo_ready_set_create(NexusDataArena *arena, const OrdoGraph *graph, const OrdoOrder *order);
```

ordo_ready_set_create makes a ready set in which the nodes without predecessors are ready.

A node is ready when every node with an accepted edge to it has finished. While a worker is free, take; report each
taken node with finish when its work succeeds, or fail when it does not. When take gives FALSE and no taken node is
left to report, the run is over.

**Params:**

- `order` the result of ordo_order_compute for this graph, unchanged

**Returns:** the set, never NULL.

**Ownership:**

the set borrows graph, its arrays and order's arrays, which must stay unchanged and alive while it is
used. The set lives in arena and also holds memory of its own: call ordo_ready_set_destroy before releasing the
arena.

**Errors:** the same programmer errors as ordo_successor_compute (assert).

**Thread-safety:** callers synchronize access to each set and its arena.

**Complexity:** O(n + e) for n nodes and e edges.

**Example:**

```c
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
```

### `ordo_ready_set_destroy`

Summary: frees what the set holds outside its arena. Ownership: the set is invalid afterwards. Errors: NULL asserts.

```c
extern void ordo_ready_set_destroy(OrdoReadySet *set);
```

### `ordo_ready_set_take`

```c
extern boolean ordo_ready_set_take(OrdoReadySet *set, uint32 *out_node);
```

ordo_ready_set_take gives the ready node that comes first in the order, and removes it from the set.

**Params:**

- `out_node` out; ORDO_NODE_NONE when none is ready

**Returns:** FALSE when none is ready now.

**Ownership:** borrows set for the call.

**Errors:** a NULL argument is a programmer error (asserts).

**Complexity:** O(log n), and once per skipped node the work of finishing it.

### `ordo_ready_set_finish`

```c
extern void ordo_ready_set_finish(OrdoReadySet *set, uint32 node);
```

ordo_ready_set_finish says a taken node is done, which can make others ready.

**Ownership:** borrows set for the call.

**Errors:** a NULL set, or a node that was not taken or is finished already, is a programmer error (asserts).

**Complexity:** O(s log n) for s successors.

### `ordo_ready_set_fail`

```c
extern OrdoNodeList ordo_ready_set_fail(OrdoReadySet *set, uint32 node);
```

ordo_ready_set_fail says a taken node failed: what requires it is skipped.

Every node that requires it, directly or not, is skipped: take never gives it, and it counts as finished when its
turn comes, so nodes only ordered or preferred after it can still run. Failures add up.

**Returns:** the nodes this failure newly skips, lowest number first, without the failed node itself.

**Ownership:** the list lives in the set's arena.

**Errors:** as ordo_ready_set_finish.

**Complexity:** O((n + e) log n) for n nodes and e edges.

## REACHABILITY

### `ordo_reach_needs`

```c
extern const boolean *ordo_reach_needs(NexusDataArena *arena, const OrdoGraph *graph, const uint32 *nodes, uint32 count);
```

ordo_reach_needs marks the given nodes and everything they require, directly or not.

Only requires edges are followed. The order of a graph plays no part: an unavailable or cyclic node is marked like
any other.

**Params:**

- `nodes` count node numbers, repeats allowed; may be NULL when count is 0

**Returns:** one boolean per node.

**Ownership:** graph and nodes are borrowed and only read. The result lives in arena until the caller releases it.

**Errors:**

A NULL arena or graph, a NULL edges or nodes with a nonzero count, a given node or an edge naming a
node outside the graph and an unknown edge kind are programmer errors (assert).

**Thread-safety:** callers synchronize access to the arena; the graph may be shared between threads.

**Complexity:** O(n + e + count) for n nodes and e edges.

### `ordo_reach_dependents`

```c
extern const boolean *ordo_reach_dependents(NexusDataArena *arena, const OrdoGraph *graph, const uint32 *nodes, uint32 count);
```

ordo_reach_dependents marks the given nodes and everything that requires them, directly or not.

as ordo_reach_needs, along requires edges the other way.

**Params:**

- `nodes` count node numbers, repeats allowed; may be NULL when count is 0

**Returns:** one boolean per node.

**Ownership:** as ordo_reach_needs.

**Errors:** the same programmer errors as ordo_reach_needs (assert).

**Thread-safety:** as ordo_reach_needs.

**Complexity:** O(n + e + count) for n nodes and e edges.

### `ordo_reach_list_compute`

```c
extern OrdoNodeList ordo_reach_list_compute(NexusDataArena *arena, const boolean *marks, uint32 node_count);
```

ordo_reach_list_compute turns what ordo_reach_needs or ordo_reach_dependents marked into a list.

**Params:**

- `marks` one boolean per node

**Returns:** the marked nodes, lowest number first.

**Ownership:** marks is borrowed and only read. The list lives in arena until the caller releases it.

**Errors:** a NULL arena, or NULL marks with a node_count above 0, is a programmer error (asserts).

**Complexity:** O(node_count).
