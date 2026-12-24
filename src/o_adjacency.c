#include <nexus.h>

#include "../ordo.h"

#include "./o_internal.h"

OAdjacency o_adjacency_create(NexusDataArena *arena, const OrdoGraph *graph, boolean by_target) {
  OAdjacency adjacency;
  uint32    *filled;
  uint32     node;
  uint32     i;

  adjacency.offsets = (uint32 *)nexus_data_arena_allocate(arena, ((uint_large)graph->node_count + 1U) * NEXUS_SIZEOF(uint32));
  adjacency.edges   = (uint32 *)nexus_data_arena_allocate(arena, (uint_large)graph->edge_count * NEXUS_SIZEOF(uint32));
  filled            = (uint32 *)nexus_data_arena_allocate(arena, (uint_large)graph->node_count * NEXUS_SIZEOF(uint32));

  for (i = 0U; i < graph->edge_count; i++) {
    node = by_target ? graph->edges[i].to : graph->edges[i].from;

    adjacency.offsets[node + 1U]++;
  }

  for (node = 0U; node < graph->node_count; node++) {
    adjacency.offsets[node + 1U] += adjacency.offsets[node];
  }

  for (i = 0U; i < graph->edge_count; i++) {
    node = by_target ? graph->edges[i].to : graph->edges[i].from;

    adjacency.edges[adjacency.offsets[node] + filled[node]] = i;
    filled[node]++;
  }

  return adjacency;
}
