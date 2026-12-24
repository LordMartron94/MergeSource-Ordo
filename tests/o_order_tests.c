#include <setjmp.h>

#include <nexus.h>

#include "../ordo.h"

static int o_test_failures = 0;

static void o_test_failure_report(const char *file, int line, const char *condition) {
  NexusError *error;

  error = nexus_stdio_stderr_write_formatted("%s:%d: %s\n", file, line, condition);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    NEXUS_PROGRAM_PANIC_ERROR(error);
  }

  o_test_failures++;
}

#define O_TEST_REQUIRE(condition)                                                                                                                    \
  do {                                                                                                                                               \
    if (!(condition)) {                                                                                                                              \
      o_test_failure_report(__FILE__, __LINE__, #condition);                                                                                         \
    }                                                                                                                                                \
  } while (0)

/* The expected values are written out, so a mismatch names the first position that differs. */
static void o_test_nodes_require(const uint32 *actual, const uint32 *expected, uint32 count, int line) {
  uint32 i;

  for (i = 0U; i < count; i++) {
    if (actual[i] != expected[i]) {
      o_test_failure_report(__FILE__, line, "node arrays differ");

      return;
    }
  }
}

static void o_test_order_by_priority_then_number(NexusDataArena *arena) {
  const uint32 priorities[5] = {0U, 0U, 7U, 0U, 9U};
  const uint32 expected[5]   = {2U, 1U, 4U, 3U, 0U};
  OrdoEdge     edges[3]      = {{1U, 4U, OEK_REQUIRES, 0U}, {4U, 0U, OEK_ORDERS, 0U}, {3U, 0U, OEK_REQUIRES, 0U}};
  OrdoGraph    graph;
  OrdoOrder    order;

  graph.node_count = 5U;
  graph.priorities = priorities;
  graph.edge_count = 3U;
  graph.edges      = edges;

  order = ordo_order_compute(arena, &graph, NULL);

  O_TEST_REQUIRE(order.count == 5U);

  if (order.count == 5U) {
    o_test_nodes_require(order.nodes, expected, 5U, __LINE__);
  }
}

/* 0 wants nothing beyond 1, which needs 2 (unavailable), which needs 3; 4 is only ordered before 0; 5 is unwanted. */
static void o_test_unavailable_and_unwanted(NexusDataArena *arena) {
  const uint32        priorities[7]  = {0U, 0U, 0U, 0U, 0U, 0U, 0U};
  const boolean       unavailable[7] = {FALSE, FALSE, TRUE, FALSE, FALSE, TRUE, FALSE};
  const boolean       wanted[7]      = {TRUE, FALSE, FALSE, FALSE, FALSE, FALSE, TRUE};
  const OrdoNodeState states[7]      = {ONS_BLOCKED, ONS_BLOCKED, ONS_UNAVAILABLE, ONS_ORDERED, ONS_UNNEEDED, ONS_UNNEEDED, ONS_ORDERED};
  const uint32        causes[7]      = {2U, 2U, 2U, ORDO_NODE_NONE, ORDO_NODE_NONE, ORDO_NODE_NONE, ORDO_NODE_NONE};
  const uint32        via[7]         = {1U, 2U, ORDO_NODE_NONE, ORDO_NODE_NONE, ORDO_NODE_NONE, ORDO_NODE_NONE, ORDO_NODE_NONE};
  const uint32        expected[2]    = {3U, 6U};
  OrdoEdge            edges[5]       = {
      {1U, 0U, OEK_REQUIRES, 0U}, {2U, 1U, OEK_REQUIRES, 0U}, {3U, 2U, OEK_REQUIRES, 0U}, {4U, 0U, OEK_ORDERS, 0U}, {2U, 6U, OEK_ORDERS, 0U}};
  OrdoOrderOptions options;
  OrdoGraph        graph;
  OrdoOrder        order;
  uint32           i;

  graph.node_count    = 7U;
  graph.priorities    = priorities;
  graph.edge_count    = 5U;
  graph.edges         = edges;
  options.unavailable = unavailable;
  options.wanted      = wanted;

  order = ordo_order_compute(arena, &graph, &options);

  O_TEST_REQUIRE(order.count == 2U);

  if (order.count == 2U) {
    o_test_nodes_require(order.nodes, expected, 2U, __LINE__);
  }

  for (i = 0U; i < 7U; i++) {
    O_TEST_REQUIRE(order.states[i] == states[i]);
    O_TEST_REQUIRE(order.cycle_of[i] == ORDO_NODE_NONE);
  }

  o_test_nodes_require(order.causes, causes, 7U, __LINE__);
  o_test_nodes_require(order.via, via, 7U, __LINE__);
  O_TEST_REQUIRE(order.cycle_count == 0U);
  O_TEST_REQUIRE(order.dropped_count == 0U);
}

/*
Two tangles. 0, 1, 2, 3 hold a long cycle 0 1 2 3 and the shortcut 2 0, so the path is 0 1 2. 5 requires itself.
4 requires 2 and is blocked; 6 is only ordered after 2 and runs; 7 requires 4; 8 runs before the tangle.
*/
static void o_test_cycles(NexusDataArena *arena) {
  const uint32        priorities[9] = {0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U};
  const OrdoNodeState states[9]     = {ONS_IN_CYCLE, ONS_IN_CYCLE, ONS_IN_CYCLE, ONS_IN_CYCLE, ONS_BLOCKED,
                                       ONS_IN_CYCLE, ONS_ORDERED,  ONS_BLOCKED,  ONS_ORDERED};
  const uint32        causes[9]     = {0U, 1U, 2U, 3U, 2U, 5U, ORDO_NODE_NONE, 2U, ORDO_NODE_NONE};
  const uint32 via[9]      = {ORDO_NODE_NONE, ORDO_NODE_NONE, ORDO_NODE_NONE, ORDO_NODE_NONE, 2U, ORDO_NODE_NONE, ORDO_NODE_NONE, 4U, ORDO_NODE_NONE};
  const uint32 cycle_of[9] = {0U, 0U, 0U, 0U, ORDO_NODE_NONE, 1U, ORDO_NODE_NONE, ORDO_NODE_NONE, ORDO_NODE_NONE};
  const uint32 members[4]  = {0U, 1U, 2U, 3U};
  const uint32 path[3]     = {0U, 1U, 2U};
  const uint32 expected[2] = {6U, 8U};
  OrdoEdge     edges[10]   = {{0U, 1U, OEK_ORDERS, 0U},   {1U, 2U, OEK_REQUIRES, 0U}, {2U, 3U, OEK_ORDERS, 0U},   {3U, 0U, OEK_ORDERS, 0U},
                              {2U, 0U, OEK_REQUIRES, 0U}, {2U, 4U, OEK_REQUIRES, 0U}, {5U, 5U, OEK_REQUIRES, 0U}, {2U, 6U, OEK_ORDERS, 0U},
                              {4U, 7U, OEK_REQUIRES, 0U}, {8U, 0U, OEK_ORDERS, 0U}};
  OrdoGraph    graph;
  OrdoOrder    order;
  uint32       i;

  graph.node_count = 9U;
  graph.priorities = priorities;
  graph.edge_count = 10U;
  graph.edges      = edges;

  order = ordo_order_compute(arena, &graph, NULL);

  O_TEST_REQUIRE(order.count == 2U);

  if (order.count == 2U) {
    o_test_nodes_require(order.nodes, expected, 2U, __LINE__);
  }

  for (i = 0U; i < 9U; i++) {
    O_TEST_REQUIRE(order.states[i] == states[i]);
  }

  o_test_nodes_require(order.causes, causes, 9U, __LINE__);
  o_test_nodes_require(order.via, via, 9U, __LINE__);
  o_test_nodes_require(order.cycle_of, cycle_of, 9U, __LINE__);
  O_TEST_REQUIRE(order.cycle_count == 2U);

  if (order.cycle_count == 2U) {
    O_TEST_REQUIRE(order.cycles[0].member_count == 4U);
    O_TEST_REQUIRE(order.cycles[0].path_length == 3U);
    o_test_nodes_require(order.cycles[0].members, members, 4U, __LINE__);
    o_test_nodes_require(order.cycles[0].path, path, 3U, __LINE__);
    O_TEST_REQUIRE(order.cycles[1].member_count == 1U && order.cycles[1].members[0] == 5U);
    O_TEST_REQUIRE(order.cycles[1].path_length == 1U && order.cycles[1].path[0] == 5U);
  }
}

/*
0 requires 1's output. The preferences 1 after 0 (closes a cycle: dropped), then 2 before 3 (priority 5) wins over
3 before 2 (priority 1), and of the equal pair 4 and 5 the earlier in the array is kept. 6 prefers itself. 7 is
unavailable, so preferences to and from it have no effect.
*/
static void o_test_preferred_edges(NexusDataArena *arena) {
  const uint32     priorities[8]  = {0U, 0U, 0U, 9U, 0U, 9U, 0U, 0U};
  const boolean    unavailable[8] = {FALSE, FALSE, FALSE, FALSE, FALSE, FALSE, FALSE, TRUE};
  const uint32     expected[7]    = {0U, 1U, 2U, 3U, 4U, 5U, 6U};
  const uint32     dropped[4]     = {1U, 5U, 2U, 6U};
  OrdoEdge         edges[9]       = {{0U, 1U, OEK_REQUIRES, 0U}, {1U, 0U, OEK_PREFERS, 7U}, {3U, 2U, OEK_PREFERS, 1U},
                                     {2U, 3U, OEK_PREFERS, 5U},  {4U, 5U, OEK_PREFERS, 3U}, {5U, 4U, OEK_PREFERS, 3U},
                                     {6U, 6U, OEK_PREFERS, 0U},  {7U, 0U, OEK_PREFERS, 0U}, {6U, 7U, OEK_PREFERS, 0U}};
  OrdoOrderOptions options;
  OrdoGraph        graph;
  OrdoOrder        order;

  graph.node_count    = 8U;
  graph.priorities    = priorities;
  graph.edge_count    = 9U;
  graph.edges         = edges;
  options.unavailable = unavailable;
  options.wanted      = NULL;

  order = ordo_order_compute(arena, &graph, &options);

  O_TEST_REQUIRE(order.count == 7U);

  if (order.count == 7U) {
    o_test_nodes_require(order.nodes, expected, 7U, __LINE__);
  }

  O_TEST_REQUIRE(order.cycle_count == 0U);
  O_TEST_REQUIRE(order.dropped_count == 4U);

  if (order.dropped_count == 4U) {
    o_test_nodes_require(order.dropped, dropped, 4U, __LINE__);
  }
}

/* A preference that reaches back only through a chain of earlier preferences and orders edges is dropped. */
static void o_test_preferred_edge_closing_a_long_cycle(NexusDataArena *arena) {
  const uint32 priorities[4] = {0U, 0U, 0U, 0U};
  const uint32 expected[4]   = {3U, 0U, 1U, 2U};
  OrdoEdge     edges[4]      = {{2U, 3U, OEK_PREFERS, 0U}, {3U, 0U, OEK_PREFERS, 2U}, {0U, 1U, OEK_ORDERS, 0U}, {1U, 2U, OEK_PREFERS, 1U}};
  OrdoGraph    graph;
  OrdoOrder    order;

  graph.node_count = 4U;
  graph.priorities = priorities;
  graph.edge_count = 4U;
  graph.edges      = edges;

  order = ordo_order_compute(arena, &graph, NULL);

  O_TEST_REQUIRE(order.count == 4U);

  if (order.count == 4U) {
    o_test_nodes_require(order.nodes, expected, 4U, __LINE__);
  }

  O_TEST_REQUIRE(order.dropped_count == 1U && order.dropped[0] == 0U);
}

#if NEXUS_DEVELOPER_MODE
/* Each case is one broken precondition; control must come back through the recovery point. */
static void o_test_programmer_errors(NexusDataArena *arena) {
  jmp_buf         recovery_point;
  const uint32    priorities[2] = {0U, 0U};
  const uint32    case_count    = 6U;
  volatile uint32 refused       = 0U;
  volatile uint32 index;

  for (index = 0U; index < case_count; index++) {
    OrdoEdge  edge = {0U, 1U, OEK_REQUIRES, 0U};
    OrdoGraph graph;

    graph.node_count = 2U;
    graph.priorities = priorities;
    graph.edge_count = 1U;
    graph.edges      = index == 0U ? NULL : &edge;
    edge.from        = index == 1U ? 2U : 0U;
    edge.to          = index == 2U ? 2U : 1U;
    edge.kind        = index == 3U ? (OrdoEdgeKind)3 : OEK_REQUIRES;

    if (setjmp(recovery_point) == 0) {
      nexus_program_recovery_arm(&recovery_point);
      (void)ordo_order_compute(index == 4U ? NULL : arena, index == 5U ? NULL : &graph, NULL);
    } else {
      refused++;
    }

    nexus_program_recovery_disarm();
  }

  O_TEST_REQUIRE(refused == case_count);
}

/* The preconditions of the functions built on a graph or an order. */
static void o_test_derived_programmer_errors(NexusDataArena *arena) {
  jmp_buf         recovery_point;
  const uint32    priorities[2] = {0U, 0U};
  const uint32    outside[1]    = {2U};
  const uint32    case_count    = 10U;
  volatile uint32 refused       = 0U;
  volatile uint32 index;
  OrdoEdge        edge = {0U, 1U, OEK_REQUIRES, 0U};
  OrdoGraph       graph;
  OrdoOrder       order;

  graph.node_count = 2U;
  graph.priorities = priorities;
  graph.edge_count = 1U;
  graph.edges      = &edge;
  order            = ordo_order_compute(arena, &graph, NULL);

  for (index = 0U; index < case_count; index++) {
    static const uint32 dropped[1] = {1U};
    OrdoOrder           foreign    = order;

    foreign.dropped       = dropped;
    foreign.dropped_count = 1U;

    if (setjmp(recovery_point) == 0) {
      nexus_program_recovery_arm(&recovery_point);

      switch (index) {
      case 0U:
        (void)ordo_successor_compute(NULL, &graph, &order);
        break;
      case 1U:
        (void)ordo_successor_compute(arena, NULL, &order);
        break;
      case 2U:
        (void)ordo_successor_compute(arena, &graph, NULL);
        break;
      case 3U:
        (void)ordo_successor_compute(arena, &graph, &foreign);
        break;
      case 4U:
        (void)ordo_level_compute(NULL, &graph, &order);
        break;
      case 5U:
        (void)ordo_reach_needs(NULL, &graph, NULL, 0U);
        break;
      case 6U:
        (void)ordo_reach_needs(arena, NULL, NULL, 0U);
        break;
      case 7U:
        (void)ordo_reach_needs(arena, &graph, NULL, 1U);
        break;
      case 8U:
        (void)ordo_reach_needs(arena, &graph, outside, 1U);
        break;
      default:
        (void)ordo_reach_dependents(arena, &graph, outside, 1U);
        break;
      }
    } else {
      refused++;
    }

    nexus_program_recovery_disarm();
  }

  O_TEST_REQUIRE(refused == case_count);
}
#endif

static void o_test_empty_graph(NexusDataArena *arena) {
  const uint32 priorities[1] = {0U};
  OrdoGraph    graph;
  OrdoOrder    order;

  graph.node_count = 0U;
  graph.priorities = priorities;
  graph.edge_count = 0U;
  graph.edges      = NULL;

  order = ordo_order_compute(arena, &graph, NULL);

  O_TEST_REQUIRE(order.count == 0U);
  O_TEST_REQUIRE(order.cycle_count == 0U);
  O_TEST_REQUIRE(order.dropped_count == 0U);
}

/*
0 reaches 1 twice and 3 directly; 3 prefers 0, which is dropped. 4 is unavailable, so 5 is blocked and the edges at
either are not accepted. 6 is alone.
*/
static void o_test_successors_and_levels(NexusDataArena *arena) {
  const uint32     priorities[7]  = {0U, 0U, 0U, 0U, 0U, 0U, 0U};
  const boolean    unavailable[7] = {FALSE, FALSE, FALSE, FALSE, TRUE, FALSE, FALSE};
  const uint32     offsets[8]     = {0U, 3U, 4U, 5U, 5U, 5U, 5U, 5U};
  const uint32     nodes[5]       = {1U, 2U, 3U, 3U, 3U};
  const uint32     counts[7]      = {0U, 1U, 1U, 3U, 0U, 0U, 0U};
  const uint32     levels[7]      = {0U, 1U, 1U, 2U, ORDO_NODE_NONE, ORDO_NODE_NONE, 0U};
  const OrdoEdge   edges[9]       = {{0U, 1U, OEK_REQUIRES, 0U}, {0U, 2U, OEK_REQUIRES, 0U}, {0U, 1U, OEK_ORDERS, 0U},
                                     {1U, 3U, OEK_PREFERS, 0U},  {2U, 3U, OEK_ORDERS, 0U},   {3U, 0U, OEK_PREFERS, 0U},
                                     {0U, 3U, OEK_REQUIRES, 0U}, {4U, 5U, OEK_REQUIRES, 0U}, {3U, 5U, OEK_ORDERS, 0U}};
  OrdoOrderOptions options;
  OrdoSuccessors   successors;
  OrdoGraph        graph;
  OrdoOrder        order;

  graph.node_count    = 7U;
  graph.priorities    = priorities;
  graph.edge_count    = 9U;
  graph.edges         = edges;
  options.unavailable = unavailable;
  options.wanted      = NULL;

  order      = ordo_order_compute(arena, &graph, &options);
  successors = ordo_successor_compute(arena, &graph, &order);

  o_test_nodes_require(successors.offsets, offsets, 8U, __LINE__);
  o_test_nodes_require(successors.nodes, nodes, 5U, __LINE__);
  o_test_nodes_require(successors.predecessor_counts, counts, 7U, __LINE__);
  o_test_nodes_require(ordo_level_compute(arena, &graph, &order), levels, 7U, __LINE__);
}

/*
4 requires 3, which is wanted only through it; 0 needs 1, which needs 2 and 3. 5 is not wanted. Edges run both ways
between the two sets: needs walks requires edges backwards and dependents forwards, never orders or preferred ones.
*/
static void o_test_reachability(NexusDataArena *arena) {
  const uint32   priorities[7]    = {0U, 0U, 0U, 0U, 0U, 0U, 0U};
  const boolean  needs[7]         = {FALSE, TRUE, TRUE, TRUE, FALSE, FALSE, TRUE};
  const boolean  dependents[7]    = {TRUE, TRUE, FALSE, TRUE, TRUE, FALSE, TRUE};
  const boolean  none[7]          = {FALSE, FALSE, FALSE, FALSE, FALSE, FALSE, FALSE};
  const uint32   needs_of[3]      = {1U, 6U, 1U};
  const uint32   dependents_of[2] = {3U, 6U};
  const OrdoEdge edges[7]         = {{1U, 0U, OEK_REQUIRES, 0U}, {2U, 1U, OEK_REQUIRES, 0U}, {3U, 1U, OEK_REQUIRES, 0U}, {3U, 4U, OEK_REQUIRES, 0U},
                                     {5U, 1U, OEK_ORDERS, 0U},   {5U, 6U, OEK_PREFERS, 0U},  {6U, 6U, OEK_REQUIRES, 0U}};
  const boolean *reached;
  OrdoGraph      graph;
  uint32         i;

  graph.node_count = 7U;
  graph.priorities = priorities;
  graph.edge_count = 7U;
  graph.edges      = edges;

  reached = ordo_reach_needs(arena, &graph, needs_of, 3U);

  for (i = 0U; i < 7U; i++) {
    O_TEST_REQUIRE(reached[i] == needs[i]);
  }

  reached = ordo_reach_dependents(arena, &graph, dependents_of, 2U);

  for (i = 0U; i < 7U; i++) {
    O_TEST_REQUIRE(reached[i] == dependents[i]);
  }

  reached = ordo_reach_needs(arena, &graph, NULL, 0U);

  for (i = 0U; i < 7U; i++) {
    O_TEST_REQUIRE(reached[i] == none[i]);
  }
}

/* ---------------------------------------------------------------------------- */
/* RANDOM GRAPHS                                                                 */
/* ---------------------------------------------------------------------------- */

#define O_TEST_NODE_CAPACITY 12U
#define O_TEST_EDGE_CAPACITY 40U
#define O_TEST_GRAPH_COUNT   5000U
#define O_TEST_FAR           1000U

typedef struct OTestCase {
  uint32   node_count;
  uint32   edge_count;
  uint32   priorities[O_TEST_NODE_CAPACITY];
  boolean  unavailable[O_TEST_NODE_CAPACITY];
  boolean  wanted[O_TEST_NODE_CAPACITY];
  OrdoEdge edges[O_TEST_EDGE_CAPACITY];
} OTestCase;

static uint32 o_test_random(NexusRandomGenerator *generator, uint32 bound) {
  NexusError *error;
  uint32      value = 0U;

  error = nexus_random_generator_uint32_bounded_get(generator, bound, &value);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    NEXUS_PROGRAM_PANIC_ERROR(error);
  }

  return value;
}

/* Few priority values, so that ties are common. Edge kinds lean towards requires and prefers. */
static void o_test_case_generate(NexusRandomGenerator *generator, OTestCase *test) {
  uint32 i;

  test->node_count = 1U + o_test_random(generator, O_TEST_NODE_CAPACITY);
  test->edge_count = o_test_random(generator, (3U * test->node_count) + 1U);

  for (i = 0U; i < test->node_count; i++) {
    test->priorities[i]  = o_test_random(generator, 4U) == 3U ? 0xFFFFFFFFU : o_test_random(generator, 3U);
    test->unavailable[i] = o_test_random(generator, 10U) == 0U ? TRUE : FALSE;
    test->wanted[i]      = o_test_random(generator, 3U) != 0U ? TRUE : FALSE;
  }

  for (i = 0U; i < test->edge_count; i++) {
    const uint32 kind = o_test_random(generator, 7U);

    /* Edges mostly run upwards, so that enough graphs have long orders rather than one large tangle. */
    test->edges[i].from = o_test_random(generator, test->node_count);
    test->edges[i].to   = o_test_random(generator, test->node_count);

    if (test->edges[i].from > test->edges[i].to && o_test_random(generator, 4U) != 0U) {
      const uint32 from = test->edges[i].from;

      test->edges[i].from = test->edges[i].to;
      test->edges[i].to   = from;
    }

    test->edges[i].kind     = OEK_PREFERS;
    test->edges[i].priority = o_test_random(generator, 3U);

    if (kind < 3U) {
      test->edges[i].kind = OEK_REQUIRES;
    } else if (kind == 3U) {
      test->edges[i].kind = OEK_ORDERS;
    }
  }
}

/* The shortest number of edges from every node to every other, itself included, by Floyd and Warshall. */
static void o_test_distances_compute(uint32 distances[O_TEST_NODE_CAPACITY][O_TEST_NODE_CAPACITY]) {
  uint32 i;
  uint32 j;
  uint32 k;

  for (k = 0U; k < O_TEST_NODE_CAPACITY; k++) {
    for (i = 0U; i < O_TEST_NODE_CAPACITY; i++) {
      for (j = 0U; j < O_TEST_NODE_CAPACITY; j++) {
        if (distances[i][k] + distances[k][j] < distances[i][j]) {
          distances[i][j] = distances[i][k] + distances[k][j];
        }
      }
    }
  }
}

static boolean o_test_binding_edge_exists(const OTestCase *test, const boolean *needed, uint32 earlier, uint32 later) {
  uint32 i;

  for (i = 0U; i < test->edge_count; i++) {
    const OrdoEdge *edge = &test->edges[i];

    if (edge->from == earlier && edge->to == later && edge->kind != OEK_PREFERS && needed[earlier] && needed[later]) {
      return TRUE;
    }
  }

  return FALSE;
}

/* Checks a result against the rules, each worked out by brute force and independently of the Library. */
static void o_test_case_check(const OTestCase *test, const OrdoOrder *order) {
  uint32        binding[O_TEST_NODE_CAPACITY][O_TEST_NODE_CAPACITY];
  uint32        kept[O_TEST_NODE_CAPACITY][O_TEST_NODE_CAPACITY];
  uint32        cause_distance[O_TEST_NODE_CAPACITY];
  boolean       needed[O_TEST_NODE_CAPACITY];
  boolean       placed[O_TEST_NODE_CAPACITY];
  boolean       tried[O_TEST_EDGE_CAPACITY];
  OrdoNodeState states[O_TEST_NODE_CAPACITY];

  uint32 dropped_count = 0U;
  uint32 cycle_count   = 0U;
  uint32 ordered_count = 0U;
  uint32 pass;
  uint32 i;
  uint32 j;

  for (i = 0U; i < test->node_count; i++) {
    needed[i] = test->wanted[i];
    placed[i] = FALSE;
  }

  for (pass = 0U; pass < test->node_count; pass++) {
    for (i = 0U; i < test->edge_count; i++) {
      if (test->edges[i].kind == OEK_REQUIRES && needed[test->edges[i].to]) {
        needed[test->edges[i].from] = TRUE;
      }
    }
  }

  for (i = 0U; i < O_TEST_NODE_CAPACITY; i++) {
    for (j = 0U; j < O_TEST_NODE_CAPACITY; j++) {
      binding[i][j] = O_TEST_FAR;
      kept[i][j]    = O_TEST_FAR;
    }
  }

  for (i = 0U; i < test->node_count; i++) {
    for (j = 0U; j < test->node_count; j++) {
      if (o_test_binding_edge_exists(test, needed, i, j)) {
        binding[i][j] = 1U;
      }
    }
  }

  o_test_distances_compute(binding);

  /* States: the roots first, then whatever requires a root or a blocked node. */
  for (i = 0U; i < test->node_count; i++) {
    states[i] = ONS_ORDERED;

    if (!needed[i]) {
      states[i] = ONS_UNNEEDED;
    } else if (test->unavailable[i]) {
      states[i] = ONS_UNAVAILABLE;
    } else if (binding[i][i] != O_TEST_FAR) {
      states[i] = ONS_IN_CYCLE;
    }

    cause_distance[i] = states[i] == ONS_UNAVAILABLE || states[i] == ONS_IN_CYCLE ? 0U : O_TEST_FAR;
  }

  for (pass = 0U; pass < test->node_count; pass++) {
    for (i = 0U; i < test->edge_count; i++) {
      const OrdoEdge *edge = &test->edges[i];

      if (edge->kind == OEK_REQUIRES && needed[edge->to] && cause_distance[edge->from] != O_TEST_FAR &&
          cause_distance[edge->from] + 1U < cause_distance[edge->to] && (states[edge->to] == ONS_ORDERED || states[edge->to] == ONS_BLOCKED)) {
        states[edge->to]         = ONS_BLOCKED;
        cause_distance[edge->to] = cause_distance[edge->from] + 1U;
      }
    }
  }

  for (i = 0U; i < test->node_count; i++) {
    O_TEST_REQUIRE(order->states[i] == states[i]);

    if (states[i] == ONS_BLOCKED) {
      const uint32 via   = order->via[i];
      boolean      found = FALSE;

      for (j = 0U; j < test->edge_count; j++) {
        found = found || (test->edges[j].kind == OEK_REQUIRES && test->edges[j].from == via && test->edges[j].to == i) ? TRUE : FALSE;
      }

      O_TEST_REQUIRE(found);

      if (found) {
        O_TEST_REQUIRE(cause_distance[via] + 1U == cause_distance[i]);
        O_TEST_REQUIRE(order->causes[i] == order->causes[via]);
      }
    } else {
      O_TEST_REQUIRE(order->via[i] == ORDO_NODE_NONE);
      O_TEST_REQUIRE(order->causes[i] == (cause_distance[i] == 0U ? i : ORDO_NODE_NONE));
    }
  }

  /* Cycles: one per tangle, in the order of the lowest members, each with a shortest cycle through that member. */
  for (i = 0U; i < test->node_count; i++) {
    const OrdoCycle *cycle;
    uint32           member_count = 0U;

    if (binding[i][i] == O_TEST_FAR) {
      O_TEST_REQUIRE(order->cycle_of[i] == ORDO_NODE_NONE);
      continue;
    }

    for (j = 0U; j < i; j++) {
      if (binding[i][j] != O_TEST_FAR && binding[j][i] != O_TEST_FAR) {
        break;
      }
    }

    if (j < i) {
      O_TEST_REQUIRE(order->cycle_of[i] == order->cycle_of[j]);
      continue;
    }

    O_TEST_REQUIRE(order->cycle_of[i] == cycle_count);

    if (cycle_count >= order->cycle_count) {
      cycle_count++;
      continue;
    }

    cycle = &order->cycles[cycle_count++];

    for (j = 0U; j < test->node_count; j++) {
      if (binding[i][j] != O_TEST_FAR && binding[j][i] != O_TEST_FAR) {
        O_TEST_REQUIRE(member_count < cycle->member_count && cycle->members[member_count] == j);
        member_count++;
      }
    }

    O_TEST_REQUIRE(cycle->member_count == member_count);
    O_TEST_REQUIRE(cycle->path_length == binding[i][i]);
    O_TEST_REQUIRE(cycle->path[0] == i);

    for (j = 0U; j < cycle->path_length; j++) {
      O_TEST_REQUIRE(o_test_binding_edge_exists(test, needed, cycle->path[j], cycle->path[(j + 1U) % cycle->path_length]));
    }
  }

  O_TEST_REQUIRE(order->cycle_count == cycle_count);

  /* Preferred edges: the best untried one each time, kept unless its `to` already leads to its `from`. */
  for (i = 0U; i < test->edge_count; i++) {
    const OrdoEdge *edge = &test->edges[i];

    tried[i] = edge->kind != OEK_PREFERS || states[edge->from] != ONS_ORDERED || states[edge->to] != ONS_ORDERED ? TRUE : FALSE;

    if (edge->kind != OEK_PREFERS && states[edge->from] == ONS_ORDERED && states[edge->to] == ONS_ORDERED) {
      kept[edge->from][edge->to] = 1U;
    }
  }

  o_test_distances_compute(kept);

  for (pass = 0U; pass < test->edge_count; pass++) {
    const OrdoEdge *edge;
    uint32          best = O_TEST_EDGE_CAPACITY;

    for (i = 0U; i < test->edge_count; i++) {
      if (!tried[i] && (best == O_TEST_EDGE_CAPACITY || test->edges[i].priority > test->edges[best].priority)) {
        best = i;
      }
    }

    if (best == O_TEST_EDGE_CAPACITY) {
      break;
    }

    tried[best] = TRUE;
    edge        = &test->edges[best];

    if (edge->from == edge->to || kept[edge->to][edge->from] != O_TEST_FAR) {
      O_TEST_REQUIRE(dropped_count < order->dropped_count && order->dropped[dropped_count] == best);
      dropped_count++;
    } else {
      kept[edge->from][edge->to] = 1U;
      o_test_distances_compute(kept);
    }
  }

  O_TEST_REQUIRE(order->dropped_count == dropped_count);

  /* The order: at every position, the best node whose kept predecessors are all placed. */
  for (i = 0U; i < test->node_count; i++) {
    ordered_count += states[i] == ONS_ORDERED ? 1U : 0U;
  }

  O_TEST_REQUIRE(order->count == ordered_count);

  for (pass = 0U; pass < order->count && pass < ordered_count; pass++) {
    uint32 best = O_TEST_NODE_CAPACITY;

    for (i = 0U; i < test->node_count; i++) {
      if (states[i] != ONS_ORDERED || placed[i]) {
        continue;
      }

      for (j = 0U; j < test->node_count; j++) {
        if (j != i && kept[j][i] != O_TEST_FAR && !placed[j]) {
          break;
        }
      }

      if (j == test->node_count && (best == O_TEST_NODE_CAPACITY || test->priorities[i] > test->priorities[best])) {
        best = i;
      }
    }

    O_TEST_REQUIRE(order->nodes[pass] == best);

    if (best == O_TEST_NODE_CAPACITY) {
      break;
    }

    placed[best] = TRUE;
  }
}

/*
Levels, successors and reachability against brute force, then the graph is run off the successor data, taking a
random ready node each time.
*/
static void o_test_derived_check(NexusRandomGenerator *generator, NexusDataArena *arena, const OTestCase *test, const OrdoGraph *graph,
                                 const OrdoOrder *order) {
  boolean accepted[O_TEST_NODE_CAPACITY][O_TEST_NODE_CAPACITY];
  boolean closure[O_TEST_NODE_CAPACITY][O_TEST_NODE_CAPACITY];
  uint32  levels[O_TEST_NODE_CAPACITY];
  uint32  waiting[O_TEST_NODE_CAPACITY];
  uint32  ready[O_TEST_NODE_CAPACITY];
  boolean finished[O_TEST_NODE_CAPACITY];
  boolean given[O_TEST_NODE_CAPACITY];

  const uint32  *computed_levels;
  const boolean *needs;
  const boolean *dependents;
  OrdoSuccessors successors;
  uint32         given_nodes[O_TEST_NODE_CAPACITY];

  uint32 given_count    = 0U;
  uint32 ready_count    = 0U;
  uint32 finished_count = 0U;
  uint32 pass;
  uint32 i;
  uint32 j;
  uint32 k;

  for (i = 0U; i < test->node_count; i++) {
    given[i]    = o_test_random(generator, 4U) == 0U ? TRUE : FALSE;
    finished[i] = FALSE;
    levels[i]   = order->states[i] == ONS_ORDERED ? 0U : ORDO_NODE_NONE;

    if (given[i]) {
      given_nodes[given_count++] = i;
    }

    for (j = 0U; j < test->node_count; j++) {
      accepted[i][j] = FALSE;
      closure[i][j]  = i == j ? TRUE : FALSE;
    }
  }

  for (k = 0U; k < test->edge_count; k++) {
    const OrdoEdge *edge = &test->edges[k];

    for (i = 0U;; i++) {
      if (i >= order->dropped_count || order->dropped[i] == k) {
        break;
      }
    }

    if (i == order->dropped_count && order->states[edge->from] == ONS_ORDERED && order->states[edge->to] == ONS_ORDERED) {
      accepted[edge->from][edge->to] = TRUE;
    }

    if (edge->kind == OEK_REQUIRES) {
      closure[edge->from][edge->to] = TRUE;
    }
  }

  for (k = 0U; k < test->node_count; k++) {
    for (i = 0U; i < test->node_count; i++) {
      for (j = 0U; j < test->node_count; j++) {
        closure[i][j] = closure[i][j] || (closure[i][k] && closure[k][j]) ? TRUE : FALSE;
      }
    }
  }

  for (pass = 0U; pass < test->node_count; pass++) {
    for (i = 0U; i < test->node_count; i++) {
      for (j = 0U; j < test->node_count; j++) {
        if (accepted[i][j] && levels[j] < levels[i] + 1U) {
          levels[j] = levels[i] + 1U;
        }
      }
    }
  }

  computed_levels = ordo_level_compute(arena, graph, order);
  successors      = ordo_successor_compute(arena, graph, order);
  needs           = ordo_reach_needs(arena, graph, given_nodes, given_count);
  dependents      = ordo_reach_dependents(arena, graph, given_nodes, given_count);

  for (i = 0U; i < test->node_count; i++) {
    boolean listed[O_TEST_NODE_CAPACITY];
    boolean needed          = FALSE;
    boolean dependent       = FALSE;
    uint32  predecessors    = 0U;
    uint32  successor_count = 0U;

    O_TEST_REQUIRE(computed_levels[i] == levels[i]);

    for (j = 0U; j < test->node_count; j++) {
      needed    = needed || (given[j] && closure[i][j]) ? TRUE : FALSE;
      dependent = dependent || (given[j] && closure[j][i]) ? TRUE : FALSE;
      predecessors += accepted[j][i] ? 1U : 0U;
      successor_count += accepted[i][j] ? 1U : 0U;
      listed[j] = FALSE;
    }

    O_TEST_REQUIRE(needs[i] == needed);
    O_TEST_REQUIRE(dependents[i] == dependent);
    O_TEST_REQUIRE(successors.predecessor_counts[i] == predecessors);
    O_TEST_REQUIRE(successors.offsets[i + 1U] - successors.offsets[i] == successor_count);

    for (k = successors.offsets[i]; k < successors.offsets[i + 1U]; k++) {
      const uint32 next = successors.nodes[k];

      O_TEST_REQUIRE(accepted[i][next] && !listed[next]);
      listed[next] = TRUE;
    }

    waiting[i] = successors.predecessor_counts[i];
  }

  for (i = 0U; i < order->count; i++) {
    if (waiting[order->nodes[i]] == 0U) {
      ready[ready_count++] = order->nodes[i];
    }
  }

  for (; ready_count > 0U; finished_count++) {
    const uint32 chosen = o_test_random(generator, ready_count);
    const uint32 node   = ready[chosen];

    ready[chosen] = ready[--ready_count];

    for (j = 0U; j < test->node_count; j++) {
      O_TEST_REQUIRE(!accepted[j][node] || finished[j]);
    }

    finished[node] = TRUE;

    for (k = successors.offsets[node]; k < successors.offsets[node + 1U]; k++) {
      if (--waiting[successors.nodes[k]] == 0U) {
        ready[ready_count++] = successors.nodes[k];
      }
    }
  }

  O_TEST_REQUIRE(finished_count == order->count);
}

static void o_test_random_graphs(void) {
  NexusRandomGenerator generator;
  uint32               round;

  nexus_random_generator_initialize_pcg32(&generator, 175U, 1U);

  for (round = 0U; round < O_TEST_GRAPH_COUNT && o_test_failures == 0; round++) {
    NexusDataArena   arena;
    OrdoOrderOptions options;
    OrdoGraph        graph;
    OrdoOrder        order;
    OTestCase        test;

    o_test_case_generate(&generator, &test);

    graph.node_count    = test.node_count;
    graph.priorities    = test.priorities;
    graph.edge_count    = test.edge_count;
    graph.edges         = test.edges;
    options.unavailable = test.unavailable;
    options.wanted      = test.wanted;

    nexus_data_arena_initialize(&arena);
    order = ordo_order_compute(&arena, &graph, &options);
    o_test_case_check(&test, &order);
    o_test_derived_check(&generator, &arena, &test, &graph, &order);
    nexus_data_arena_release(&arena);

    if (o_test_failures != 0) {
      o_test_failure_report(__FILE__, __LINE__, "the failures above are from a random graph");
    }
  }
}

/* A chain far deeper than a recursive search would survive, first open and then closed into one tangle. */
/* The diamond 0 -> {1, 2} -> 3, with 4 unavailable and 5 requiring it, and no priorities. */
static void o_test_running_and_lists(NexusDataArena *arena) {
  const boolean  unavailable[6] = {FALSE, FALSE, FALSE, FALSE, TRUE, FALSE};
  const OrdoEdge edges[5]       = {
      {0U, 1U, OEK_REQUIRES, 0U}, {0U, 2U, OEK_REQUIRES, 0U}, {1U, 3U, OEK_REQUIRES, 0U}, {2U, 3U, OEK_REQUIRES, 0U}, {4U, 5U, OEK_REQUIRES, 0U}};
  const uint32     grouped[4] = {0U, 1U, 2U, 3U};
  OrdoOrderOptions options;
  OrdoGraph        graph;
  OrdoOrder        order;
  OrdoLevelGroups  groups;
  OrdoNodeList     list;
  OrdoReadySet    *set;
  uint32           first  = 0U;
  uint32           second = 0U;
  uint32           node   = 0U;

  graph.node_count    = 6U;
  graph.priorities    = NULL;
  graph.edge_count    = 5U;
  graph.edges         = edges;
  options.unavailable = unavailable;
  options.wanted      = NULL;
  order               = ordo_order_compute(arena, &graph, &options);

  O_TEST_REQUIRE(order.count == 4U);
  o_test_nodes_require(order.nodes, grouped, 4U, __LINE__);
  O_TEST_REQUIRE(nexus_strings_string_equals(ordo_node_state_name_get(order.states[0]), "ordered"));
  O_TEST_REQUIRE(nexus_strings_string_equals(ordo_node_state_name_get(order.states[4]), "unavailable"));
  O_TEST_REQUIRE(nexus_strings_string_equals(ordo_node_state_name_get(order.states[5]), "blocked"));

  groups = ordo_level_group_compute(arena, &graph, &order);
  O_TEST_REQUIRE(groups.level_count == 3U);
  O_TEST_REQUIRE(groups.offsets[0] == 0U && groups.offsets[1] == 1U && groups.offsets[2] == 3U && groups.offsets[3] == 4U);
  o_test_nodes_require(groups.nodes, grouped, 4U, __LINE__);

  set = ordo_ready_set_create(arena, &graph, &order);
  O_TEST_REQUIRE(ordo_ready_set_take(set, &node) && node == 0U);
  O_TEST_REQUIRE(!ordo_ready_set_take(set, &node) && node == ORDO_NODE_NONE);
  ordo_ready_set_finish(set, 0U);
  O_TEST_REQUIRE(ordo_ready_set_take(set, &first) && first == 1U);
  O_TEST_REQUIRE(ordo_ready_set_take(set, &second) && second == 2U);
  ordo_ready_set_finish(set, second);
  O_TEST_REQUIRE(!ordo_ready_set_take(set, &node));
  ordo_ready_set_finish(set, first);
  O_TEST_REQUIRE(ordo_ready_set_take(set, &node) && node == 3U);
  ordo_ready_set_finish(set, 3U);
  O_TEST_REQUIRE(!ordo_ready_set_take(set, &node));
  ordo_ready_set_destroy(set);

  /* 1 fails: 3 requires it and is skipped; 2 still runs. */
  set = ordo_ready_set_create(arena, &graph, &order);
  O_TEST_REQUIRE(ordo_ready_set_take(set, &node) && node == 0U);
  ordo_ready_set_finish(set, 0U);
  O_TEST_REQUIRE(ordo_ready_set_take(set, &first) && first == 1U);
  list = ordo_ready_set_fail(set, first);
  O_TEST_REQUIRE(list.count == 1U && list.nodes[0] == 3U);
  O_TEST_REQUIRE(ordo_ready_set_take(set, &second) && second == 2U);
  list = ordo_ready_set_fail(set, second);
  O_TEST_REQUIRE(list.count == 0U);
  O_TEST_REQUIRE(!ordo_ready_set_take(set, &node));
  ordo_ready_set_destroy(set);

  node = 1U;
  list = ordo_reach_list_compute(arena, ordo_reach_needs(arena, &graph, &node, 1U), graph.node_count);
  O_TEST_REQUIRE(list.count == 2U && list.nodes[0] == 0U && list.nodes[1] == 1U);
  list = ordo_reach_list_compute(arena, NULL, 0U);
  O_TEST_REQUIRE(list.count == 0U);
}

static void o_test_long_chain(NexusDataArena *arena) {
  const uint32 node_count = 200000U;
  uint32      *priorities;
  OrdoEdge    *edges;
  OrdoGraph    graph;
  OrdoOrder    order;
  uint32       i;

  priorities = (uint32 *)nexus_data_arena_allocate(arena, node_count * NEXUS_SIZEOF(uint32));
  edges      = (OrdoEdge *)nexus_data_arena_allocate(arena, node_count * NEXUS_SIZEOF(OrdoEdge));

  for (i = 0U; i < node_count; i++) {
    edges[i].from = i;
    edges[i].to   = (i + 1U) % node_count;
    edges[i].kind = OEK_REQUIRES;
  }

  graph.node_count = node_count;
  graph.priorities = priorities;
  graph.edge_count = node_count - 1U;
  graph.edges      = edges;

  order = ordo_order_compute(arena, &graph, NULL);

  O_TEST_REQUIRE(order.count == node_count && order.nodes[node_count - 1U] == node_count - 1U);
  O_TEST_REQUIRE(ordo_level_compute(arena, &graph, &order)[node_count - 1U] == node_count - 1U);
  O_TEST_REQUIRE(ordo_successor_compute(arena, &graph, &order).offsets[node_count] == node_count - 1U);

  i = node_count - 1U;
  O_TEST_REQUIRE(ordo_reach_needs(arena, &graph, &i, 1U)[0]);
  i = 0U;
  O_TEST_REQUIRE(ordo_reach_dependents(arena, &graph, &i, 1U)[node_count - 1U]);

  graph.edge_count = node_count;
  order            = ordo_order_compute(arena, &graph, NULL);

  O_TEST_REQUIRE(order.count == 0U && order.cycle_count == 1U);
  O_TEST_REQUIRE(order.cycles[0].member_count == node_count && order.cycles[0].path_length == node_count);
}

int main(void) {
  NexusDataArena arena;

  nexus_data_arena_initialize(&arena);

  o_test_empty_graph(&arena);
  o_test_order_by_priority_then_number(&arena);
  o_test_unavailable_and_unwanted(&arena);
  o_test_cycles(&arena);
  o_test_preferred_edges(&arena);
  o_test_preferred_edge_closing_a_long_cycle(&arena);
  o_test_successors_and_levels(&arena);
  o_test_reachability(&arena);
  o_test_long_chain(&arena);
  o_test_running_and_lists(&arena);
  o_test_random_graphs();

#if NEXUS_DEVELOPER_MODE
  o_test_programmer_errors(&arena);
  o_test_derived_programmer_errors(&arena);
#endif

  nexus_data_arena_release(&arena);

  return o_test_failures == 0 ? 0 : 1;
}
