#include <nexus.h>

#include "../ordo.h"

#include "./o_internal.h"

const uint32 *ordo_level_compute(NexusDataArena *arena, const OrdoGraph *graph, const OrdoOrder *order) {
  NexusDataArena scratch;
  OrdoSuccessors successors;
  uint32        *levels;
  uint32         position;
  uint32         node;
  uint32         i;

  NEXUS_PROGRAM_PRECONDITION(arena != NULL, "level_compute: arena is NULL");

  nexus_data_arena_initialize(&scratch);
  successors = ordo_successor_compute(&scratch, graph, order);
  levels     = (uint32 *)o_array_allocate(arena, graph->node_count, NEXUS_SIZEOF(uint32));

  for (node = 0U; node < graph->node_count; node++) {
    levels[node] = order->states[node] == ONS_ORDERED ? 0U : ORDO_NODE_NONE;
  }

  /* The order places every node after its predecessors, so a node's level is final when it is reached. */
  for (position = 0U; position < order->count; position++) {
    node = order->nodes[position];

    for (i = successors.offsets[node]; i < successors.offsets[node + 1U]; i++) {
      const uint32 next = successors.nodes[i];

      if (levels[next] <= levels[node]) {
        levels[next] = levels[node] + 1U;
      }
    }
  }

  nexus_data_arena_release(&scratch);

  return levels;
}
