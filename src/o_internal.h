#pragma once

#include <nexus.h>

#include "../ordo.h"

/* The edges grouped by one end: edges[offsets[n]] .. edges[offsets[n + 1] - 1], in the caller's array order. */
typedef struct OAdjacency {
  uint32 *offsets;
  uint32 *edges;
} OAdjacency;

/* Orders uint64 keys, smallest first, for a Nexus priority queue. Ordo's until a second Library needs it. */
static NEXUS_MAYBE_UNUSED int32 o_key_compare(const void *left, const void *right, void *user_data) {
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
