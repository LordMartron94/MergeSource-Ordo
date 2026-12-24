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
  levels     = (uint32 *)nexus_data_arena_allocate(arena, (uint_large)graph->node_count * NEXUS_SIZEOF(uint32));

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

OrdoLevelGroups ordo_level_group_compute(NexusDataArena *arena, const OrdoGraph *graph, const OrdoOrder *order) {
  OrdoLevelGroups groups;
  const uint32   *levels;
  uint32         *offsets;
  uint32         *nodes;
  uint32         *filled;
  uint32          position;
  uint32          level;

  levels             = ordo_level_compute(arena, graph, order);
  groups.level_count = 0U;

  for (position = 0U; position < order->count; position++) {
    if (levels[order->nodes[position]] >= groups.level_count) {
      groups.level_count = levels[order->nodes[position]] + 1U;
    }
  }

  offsets = (uint32 *)nexus_data_arena_allocate(arena, ((uint_large)groups.level_count + 1U) * NEXUS_SIZEOF(uint32));
  filled  = (uint32 *)nexus_data_arena_allocate(arena, (uint_large)groups.level_count * NEXUS_SIZEOF(uint32));
  nodes   = (uint32 *)nexus_data_arena_allocate(arena, (uint_large)order->count * NEXUS_SIZEOF(uint32));

  for (position = 0U; position < order->count; position++) {
    offsets[levels[order->nodes[position]] + 1U]++;
  }

  for (level = 0U; level < groups.level_count; level++) {
    offsets[level + 1U] += offsets[level];
  }

  for (position = 0U; position < order->count; position++) {
    level = levels[order->nodes[position]];

    nodes[offsets[level] + filled[level]] = order->nodes[position];
    filled[level]++;
  }

  groups.offsets = offsets;
  groups.nodes   = nodes;

  return groups;
}
