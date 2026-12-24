#pragma once

#include <nexus.h>

#include "../ordo.h"

/* The edges grouped by one end: edges[offsets[n]] .. edges[offsets[n + 1] - 1], in the caller's array order. */
typedef struct OAdjacency {
  uint32 *offsets;
  uint32 *edges;
} OAdjacency;

/*
A zeroed array of count elements and one spare, so the arena is never asked for zero bytes, which a fresh Nexus
arena refuses; an empty graph still gets its arrays. Kept here because it only works around that for Ordo.
*/
static NEXUS_MAYBE_UNUSED void *o_array_allocate(NexusDataArena *arena, uint_large count, uint_large element_size) {
  return nexus_data_arena_allocate(arena, (count + 1U) * element_size);
}

/* Asserts the graph's arrays, edge ends and edge kinds. */
extern void o_graph_validate(const OrdoGraph *graph);

/* by_target groups the edges by the node they reach, otherwise by the node they leave. */
extern OAdjacency o_adjacency_create(NexusDataArena *arena, const OrdoGraph *graph, boolean by_target);

/* Extends the nodes marked in reached along requires edges: to what they require, or to their dependents. */
extern void o_reach_spread(NexusDataArena *scratch, const OrdoGraph *graph, boolean *reached, boolean dependents);
