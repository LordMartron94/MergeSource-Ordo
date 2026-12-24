#include <nexus.h>

#include "../ordo.h"

#include "./o_internal.h"

void o_reach_spread(NexusDataArena *scratch, const OrdoGraph *graph, boolean *reached, boolean dependents) {
  OAdjacency adjacency;
  uint32    *queue;
  uint32     queue_length;
  uint32     head;
  uint32     node;
  uint32     i;

  adjacency    = o_adjacency_create(scratch, graph, dependents ? FALSE : TRUE);
  queue        = (uint32 *)nexus_data_arena_allocate(scratch, (uint_large)graph->node_count * NEXUS_SIZEOF(uint32));
  queue_length = 0U;

  for (node = 0U; node < graph->node_count; node++) {
    if (reached[node]) {
      queue[queue_length++] = node;
    }
  }

  for (head = 0U; head < queue_length; head++) {
    for (i = adjacency.offsets[queue[head]]; i < adjacency.offsets[queue[head] + 1U]; i++) {
      const OrdoEdge *edge = &graph->edges[adjacency.edges[i]];
      const uint32    next = dependents ? edge->to : edge->from;

      if (edge->kind == OEK_REQUIRES && !reached[next]) {
        reached[next]         = TRUE;
        queue[queue_length++] = next;
      }
    }
  }
}

/* The body of both public functions, which differ only in the direction taken. */
static const boolean *o_reach_compute(NexusDataArena *arena, const OrdoGraph *graph, const uint32 *nodes, uint32 count, boolean dependents) {
  NexusDataArena scratch;
  boolean       *reached;
  uint32         i;

  NEXUS_PROGRAM_PRECONDITION(arena != NULL, "reach: arena is NULL");
  NEXUS_PROGRAM_PRECONDITION(nodes != NULL || count == 0U, "reach: nodes is NULL");
  o_graph_validate(graph);

  reached = (boolean *)nexus_data_arena_allocate(arena, (uint_large)graph->node_count * NEXUS_SIZEOF(boolean));

  for (i = 0U; i < count; i++) {
    NEXUS_PROGRAM_PRECONDITION(nodes[i] < graph->node_count, "reach: a given node is outside the graph");

    reached[nodes[i]] = TRUE;
  }

  nexus_data_arena_initialize(&scratch);
  o_reach_spread(&scratch, graph, reached, dependents);
  nexus_data_arena_release(&scratch);

  return reached;
}

const boolean *ordo_reach_needs(NexusDataArena *arena, const OrdoGraph *graph, const uint32 *nodes, uint32 count) {
  return o_reach_compute(arena, graph, nodes, count, FALSE);
}

const boolean *ordo_reach_dependents(NexusDataArena *arena, const OrdoGraph *graph, const uint32 *nodes, uint32 count) {
  return o_reach_compute(arena, graph, nodes, count, TRUE);
}

OrdoNodeList ordo_reach_list_compute(NexusDataArena *arena, const boolean *marks, uint32 node_count) {
  OrdoNodeList list;
  uint32      *nodes;
  uint32       node;

  NEXUS_PROGRAM_PRECONDITION(arena != NULL && (marks != NULL || node_count == 0U), "reach_list_compute: NULL argument");

  nodes      = (uint32 *)nexus_data_arena_allocate(arena, (uint_large)node_count * NEXUS_SIZEOF(uint32));
  list.count = 0U;

  for (node = 0U; node < node_count; node++) {
    if (marks[node]) {
      nodes[list.count++] = node;
    }
  }

  list.nodes = nodes;

  return list;
}
