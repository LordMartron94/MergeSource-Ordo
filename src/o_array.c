#include <nexus.h>

#include "./o_internal.h"

/*
One spare element, so the arena is never asked for zero bytes, which a fresh Nexus arena refuses; an empty graph
still gets its arrays. Kept here because it only works around that for Ordo.
*/
void *o_array_allocate(NexusDataArena *arena, uint_large count, uint_large element_size) {
  return nexus_data_arena_allocate(arena, (count + 1U) * element_size);
}
