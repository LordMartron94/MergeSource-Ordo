#include <nexus.h>

#include "../ordo.h"

#include "./o_internal.h"

OrdoSuccessors ordo_successor_compute(NexusDataArena *arena, const OrdoGraph *graph, const OrdoOrder *order) {
  NexusDataArena scratch;
  OrdoSuccessors successors;
  OAdjacency     outgoing;

  boolean *dropped;
  uint32  *offsets;
  uint32  *nodes;
  uint32  *predecessor_counts;
  uint32  *last_predecessor; /* 1 + the node whose list last took this one, 0 before */

  uint32 count;
  uint32 node;
  uint32 i;

  NEXUS_PROGRAM_PRECONDITION(arena != NULL, "successor_compute: arena is NULL");
  NEXUS_PROGRAM_PRECONDITION(order != NULL, "successor_compute: order is NULL");
  o_graph_validate(graph);

  nexus_data_arena_initialize(&scratch);
  outgoing         = o_adjacency_create(&scratch, graph, FALSE);
  dropped          = (boolean *)nexus_data_arena_allocate(&scratch, (uint_large)graph->edge_count * NEXUS_SIZEOF(boolean));
  last_predecessor = (uint32 *)nexus_data_arena_allocate(&scratch, (uint_large)graph->node_count * NEXUS_SIZEOF(uint32));

  offsets            = (uint32 *)nexus_data_arena_allocate(arena, ((uint_large)graph->node_count + 1U) * NEXUS_SIZEOF(uint32));
  nodes              = (uint32 *)nexus_data_arena_allocate(arena, (uint_large)graph->edge_count * NEXUS_SIZEOF(uint32));
  predecessor_counts = (uint32 *)nexus_data_arena_allocate(arena, (uint_large)graph->node_count * NEXUS_SIZEOF(uint32));

  for (i = 0U; i < order->dropped_count; i++) {
    NEXUS_PROGRAM_PRECONDITION(order->dropped[i] < graph->edge_count, "successor_compute: the order is not of this graph");

    dropped[order->dropped[i]] = TRUE;
  }

  /* Accepted edges join two ordered nodes and were not dropped. */
  count = 0U;

  for (node = 0U; node < graph->node_count; node++) {
    offsets[node] = count;

    if (order->states[node] != ONS_ORDERED) {
      continue;
    }

    for (i = outgoing.offsets[node]; i < outgoing.offsets[node + 1U]; i++) {
      const uint32 edge = outgoing.edges[i];
      const uint32 next = graph->edges[edge].to;

      if (dropped[edge] || order->states[next] != ONS_ORDERED || last_predecessor[next] == node + 1U) {
        continue;
      }

      last_predecessor[next] = node + 1U;
      nodes[count++]         = next;
      predecessor_counts[next]++;
    }
  }

  offsets[graph->node_count] = count;

  nexus_data_arena_release(&scratch);

  successors.offsets            = offsets;
  successors.nodes              = nodes;
  successors.predecessor_counts = predecessor_counts;

  return successors;
}
