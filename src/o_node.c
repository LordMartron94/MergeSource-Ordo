#include <nexus.h>

#include "../ordo.h"

const char *ordo_node_state_name_get(OrdoNodeState state) {
  static const char *const names[] = {"ordered", "unneeded", "unavailable", "in a cycle", "blocked"};

  NEXUS_PROGRAM_PRECONDITION((uint32)state < NEXUS_SIZEOF(names) / NEXUS_SIZEOF(names[0]), "node_state_name_get: unknown state");

  return names[state];
}
