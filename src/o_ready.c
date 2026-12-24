#include <nexus.h>

#include "../ordo.h"

#include "./o_internal.h"

typedef enum OReadyNode {
  ORN_PENDING, /* waiting for predecessors, or ready and not yet taken */
  ORN_TAKEN,
  ORN_FINISHED
} OReadyNode;

struct OrdoReadySet {
  NexusDataPriorityQueue *ready; /* the positions in the order of the nodes that may be taken */
  const uint32           *order_nodes;
  OrdoSuccessors          successors;
  uint32                 *position_of; /* one per node: its place in the order */
  uint32                 *waiting;     /* one per node: predecessors not finished */
  OReadyNode             *nodes;       /* one per node */
  boolean                *skipped;     /* one per node: requires a failed node */
  const OrdoGraph        *graph;
  NexusDataArena         *arena;
};

OrdoReadySet *ordo_ready_set_create(NexusDataArena *arena, const OrdoGraph *graph, const OrdoOrder *order) {
  OrdoReadySet *set;
  uint32        position;
  uint32        node;

  NEXUS_PROGRAM_PRECONDITION(arena != NULL, "ready_set_create: arena is NULL");

  set              = (OrdoReadySet *)nexus_data_arena_allocate(arena, NEXUS_SIZEOF(*set));
  set->successors  = ordo_successor_compute(arena, graph, order);
  set->order_nodes = order->nodes;
  set->graph       = graph;
  set->arena       = arena;
  set->skipped     = (boolean *)nexus_data_arena_allocate(arena, (uint_large)graph->node_count * NEXUS_SIZEOF(boolean));
  set->position_of = (uint32 *)nexus_data_arena_allocate(arena, (uint_large)graph->node_count * NEXUS_SIZEOF(uint32));
  set->waiting     = (uint32 *)nexus_data_arena_allocate(arena, (uint_large)graph->node_count * NEXUS_SIZEOF(uint32));
  set->nodes       = (OReadyNode *)nexus_data_arena_allocate(arena, (uint_large)graph->node_count * NEXUS_SIZEOF(OReadyNode));
  set->ready       = nexus_data_priority_queue_create(NEXUS_SIZEOF(uint64), (uint_large)graph->node_count + 1U, o_key_compare, NULL);

  for (node = 0U; node < graph->node_count; node++) {
    set->waiting[node] = set->successors.predecessor_counts[node];
    /* A node that is left out is never taken. */
    set->nodes[node] = order->states[node] == ONS_ORDERED ? ORN_PENDING : ORN_FINISHED;
  }

  for (position = 0U; position < order->count; position++) {
    node                   = order->nodes[position];
    set->position_of[node] = position;

    if (set->waiting[node] == 0U) {
      const uint64 key = (uint64)position;

      (void)nexus_data_priority_queue_push(set->ready, &key);
    }
  }

  return set;
}

void ordo_ready_set_destroy(OrdoReadySet *set) {
  NEXUS_PROGRAM_PRECONDITION(set != NULL, "ready_set_destroy: set is NULL");

  nexus_data_priority_queue_destroy(set->ready);
  set->ready = NULL;
}

/* Summary: counts a node as done, which can make its successors ready. */
static void o_ready_release(OrdoReadySet *set, uint32 node) {
  uint32 i;

  set->nodes[node] = ORN_FINISHED;

  for (i = set->successors.offsets[node]; i < set->successors.offsets[node + 1U]; i++) {
    const uint32 next = set->successors.nodes[i];

    set->waiting[next]--;

    if (set->waiting[next] == 0U) {
      const uint64 key = (uint64)set->position_of[next];

      (void)nexus_data_priority_queue_push(set->ready, &key);
    }
  }
}

boolean ordo_ready_set_take(OrdoReadySet *set, uint32 *out_node) {
  uint64 position;

  NEXUS_PROGRAM_PRECONDITION(set != NULL && set->ready != NULL && out_node != NULL, "ready_set_take: NULL argument or a destroyed set");

  for (; nexus_data_priority_queue_pop(set->ready, &position);) {
    const uint32 node = set->order_nodes[position];

    if (set->skipped[node]) {
      o_ready_release(set, node);
      continue;
    }

    set->nodes[node] = ORN_TAKEN;
    *out_node        = node;

    return TRUE;
  }

  *out_node = ORDO_NODE_NONE;

  return FALSE;
}

void ordo_ready_set_finish(OrdoReadySet *set, uint32 node) {
  NEXUS_PROGRAM_PRECONDITION(set != NULL && set->ready != NULL, "ready_set_finish: NULL or destroyed set");
  NEXUS_PROGRAM_PRECONDITION(node < set->graph->node_count && set->nodes[node] == ORN_TAKEN, "ready_set_finish: the node is not one that was taken");

  o_ready_release(set, node);
}

OrdoNodeList ordo_ready_set_fail(OrdoReadySet *set, uint32 node) {
  NexusDataArena scratch;
  OrdoNodeList   list;
  boolean       *reached;
  uint32         i;

  NEXUS_PROGRAM_PRECONDITION(set != NULL && set->ready != NULL, "ready_set_fail: NULL or destroyed set");
  NEXUS_PROGRAM_PRECONDITION(node < set->graph->node_count && set->nodes[node] == ORN_TAKEN, "ready_set_fail: the node is not one that was taken");

  nexus_data_arena_initialize(&scratch);
  reached       = (boolean *)nexus_data_arena_allocate(&scratch, (uint_large)set->graph->node_count * NEXUS_SIZEOF(boolean));
  reached[node] = TRUE;
  o_reach_spread(&scratch, set->graph, reached, TRUE);

  for (i = 0U; i < set->graph->node_count; i++) {
    /* Only what is new and was going to run; nothing that requires a taken node can have been taken. */
    reached[i] = i != node && reached[i] && !set->skipped[i] && set->nodes[i] == ORN_PENDING ? TRUE : FALSE;

    if (reached[i]) {
      set->skipped[i] = TRUE;
    }
  }

  list = ordo_reach_list_compute(set->arena, reached, set->graph->node_count);
  nexus_data_arena_release(&scratch);
  o_ready_release(set, node);

  return list;
}
