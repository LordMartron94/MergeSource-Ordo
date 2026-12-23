/* Orders four plugins: two require storage, one would rather load after another, and one is missing. */
#include <nexus.h>

#include <ordo.h>

int main(void) {
  static const char *const names[4]       = {"storage", "ledger", "charts", "bank"};
  const uint32             priorities[4]  = {0U, 0U, 0U, 0U};
  const boolean            unavailable[4] = {FALSE, FALSE, FALSE, TRUE};
  const OrdoEdge           edges[4] = {{0U, 1U, OEK_REQUIRES, 0U}, {0U, 2U, OEK_REQUIRES, 0U}, {2U, 1U, OEK_PREFERS, 0U}, {3U, 2U, OEK_PREFERS, 0U}};
  NexusDataArena           arena;
  NexusError              *error;
  OrdoOrderOptions         options;
  OrdoGraph                graph;
  OrdoOrder                order;
  uint32                   i;

  graph.node_count    = 4U;
  graph.priorities    = priorities;
  graph.edge_count    = 4U;
  graph.edges         = edges;
  options.unavailable = unavailable;
  options.wanted      = NULL;

  nexus_data_arena_initialize(&arena);
  order = ordo_order_compute(&arena, &graph, &options);

  for (i = 0U; i < order.count; i++) {
    error = nexus_stdio_stdout_write_formatted("%s\n", names[order.nodes[i]]);

    if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
      NEXUS_PROGRAM_PANIC_ERROR(error);
    }
  }

  nexus_data_arena_release(&arena);

  return 0;
}
