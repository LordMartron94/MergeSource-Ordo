#include <nexus.h>

#include "../ordo.h"

#include "./o_internal.h"

void o_graph_validate(const OrdoGraph *graph) {
  uint32 i;

  NEXUS_PROGRAM_PRECONDITION(graph != NULL, "graph is NULL");
  NEXUS_PROGRAM_PRECONDITION(graph->priorities != NULL, "graph priorities is NULL");
  NEXUS_PROGRAM_PRECONDITION(graph->edges != NULL || graph->edge_count == 0U, "graph edges is NULL");

  for (i = 0U; i < graph->edge_count; i++) {
    NEXUS_PROGRAM_PRECONDITION(graph->edges[i].from < graph->node_count, "an edge leaves a node outside the graph");
    NEXUS_PROGRAM_PRECONDITION(graph->edges[i].to < graph->node_count, "an edge reaches a node outside the graph");
    NEXUS_PROGRAM_PRECONDITION(graph->edges[i].kind == OEK_REQUIRES || graph->edges[i].kind == OEK_ORDERS || graph->edges[i].kind == OEK_PREFERS,
                               "unknown edge kind");
  }
}
