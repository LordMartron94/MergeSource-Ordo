#include <nexus.h>

#include "../ordo.h"

#include "./o_internal.h"

static int32 o_order_ready_compare(const void *left, const void *right, void *user_data) {
  const uint64 left_key  = *(const uint64 *)left;
  const uint64 right_key = *(const uint64 *)right;

  (void)user_data;

  if (left_key == right_key) {
    return 0;
  }

  return left_key < right_key ? -1 : 1;
}

/* A key that sorts ascending from the highest priority, then from the lowest number. */
static uint64 o_order_ready_key(uint32 priority, uint32 node) {
  return ((uint64)(0xFFFFFFFFU - priority) << 32) | (uint64)node;
}

/* A requires or orders edge between needed nodes, the only kind that can be part of a tangle. */
static boolean o_order_edge_is_binding(const OrdoEdge *edge, const boolean *needed) {
  return edge->kind != OEK_PREFERS && needed[edge->from] && needed[edge->to] ? TRUE : FALSE;
}

/* TRUE when the kept edges lead from start to target. visited[n] == stamp marks what this search has already queued. */
static boolean o_order_target_is_reachable(const OrdoGraph *graph, const OAdjacency *outgoing, const boolean *kept, uint32 start, uint32 target,
                                           uint32 *queue, uint32 *visited, uint32 stamp) {
  uint32 queue_length;
  uint32 head;
  uint32 i;

  if (start == target) {
    return TRUE;
  }

  queue[0]       = start;
  queue_length   = 1U;
  visited[start] = stamp;

  for (head = 0U; head < queue_length; head++) {
    for (i = outgoing->offsets[queue[head]]; i < outgoing->offsets[queue[head] + 1U]; i++) {
      const uint32 edge = outgoing->edges[i];
      const uint32 next = graph->edges[edge].to;

      if (!kept[edge] || visited[next] == stamp) {
        continue;
      }

      if (next == target) {
        return TRUE;
      }

      visited[next]         = stamp;
      queue[queue_length++] = next;
    }
  }

  return FALSE;
}

/*
Summary: numbers the strongly connected components of the binding edges, by Tarjan's algorithm without recursion.
  component holds one entry per node; returns the number of components.
  Blaze has its own Tarjan and it is not shared: Ordo depends on Nexus alone, and
  Blaze's walks the positive entries of a matrix, not adjacency lists.
*/
static uint32 o_order_components_find(NexusDataArena *scratch, const OrdoGraph *graph, const OAdjacency *outgoing, const boolean *needed,
                                      uint32 *component) {
  uint32  *visit; /* 1 + the order in which the search reached the node, 0 before */
  uint32  *lowest;
  uint32  *cursor;
  uint32  *path;  /* the nodes of the search's current branch */
  uint32  *stack; /* reached nodes whose component is still open */
  boolean *open;
  uint32   path_length;
  uint32   stack_length;
  uint32   visit_count;
  uint32   component_count;
  uint32   root;
  uint32   node;

  visit  = (uint32 *)o_array_allocate(scratch, graph->node_count, NEXUS_SIZEOF(uint32));
  lowest = (uint32 *)o_array_allocate(scratch, graph->node_count, NEXUS_SIZEOF(uint32));
  cursor = (uint32 *)o_array_allocate(scratch, graph->node_count, NEXUS_SIZEOF(uint32));
  path   = (uint32 *)o_array_allocate(scratch, graph->node_count, NEXUS_SIZEOF(uint32));
  stack  = (uint32 *)o_array_allocate(scratch, graph->node_count, NEXUS_SIZEOF(uint32));
  open   = (boolean *)o_array_allocate(scratch, graph->node_count, NEXUS_SIZEOF(boolean));

  stack_length    = 0U;
  visit_count     = 0U;
  component_count = 0U;

  for (root = 0U; root < graph->node_count; root++) {
    if (visit[root] != 0U) {
      continue;
    }

    path[0]               = root;
    path_length           = 1U;
    visit[root]           = ++visit_count;
    lowest[root]          = visit[root];
    cursor[root]          = outgoing->offsets[root];
    stack[stack_length++] = root;
    open[root]            = TRUE;

    for (; path_length > 0U;) {
      node = path[path_length - 1U];

      if (cursor[node] < outgoing->offsets[node + 1U]) {
        const OrdoEdge *edge = &graph->edges[outgoing->edges[cursor[node]++]];
        const uint32    next = edge->to;

        if (!o_order_edge_is_binding(edge, needed)) {
          continue;
        }

        if (visit[next] == 0U) {
          path[path_length++]   = next;
          visit[next]           = ++visit_count;
          lowest[next]          = visit[next];
          cursor[next]          = outgoing->offsets[next];
          stack[stack_length++] = next;
          open[next]            = TRUE;
        } else if (open[next] && visit[next] < lowest[node]) {
          lowest[node] = visit[next];
        }

        continue;
      }

      path_length--;

      if (path_length > 0U && lowest[node] < lowest[path[path_length - 1U]]) {
        lowest[path[path_length - 1U]] = lowest[node];
      }

      if (lowest[node] == visit[node]) {
        uint32 member;

        do {
          member            = stack[--stack_length];
          open[member]      = FALSE;
          component[member] = component_count;
        } while (member != node);

        component_count++;
      }
    }
  }

  return component_count;
}

OrdoOrder ordo_order_compute(NexusDataArena *arena, const OrdoGraph *graph, const OrdoOrderOptions *options) {
  NexusDataArena          scratch;
  NexusDataPriorityQueue *ready;
  OAdjacency              outgoing;
  OrdoOrder               order;
  OrdoCycle              *cycles;
  uint32                **members;
  OrdoNodeState          *states;
  boolean                *needed;
  boolean                *kept;
  uint64                 *preference_keys;
  uint64                 *scratch_keys;
  uint32                 *preferences;
  uint32                 *scratch_preferences;
  uint32                 *visited;
  uint32                 *dropped;
  uint32                  preference_count;
  uint32                  dropped_count;
  uint32                 *nodes;
  uint32                 *causes;
  uint32                 *via;
  uint32                 *cycle_of;
  uint32                 *queue;
  uint32                 *parent;
  uint32                 *waiting;
  uint32                 *component;
  uint32                 *component_size;
  uint32                 *component_cycle;
  boolean                *component_looped;
  uint32                  component_count;
  uint32                  node_count;
  uint32                  cycle_count;
  uint32                  queue_length;
  uint32                  count;
  uint32                  node;
  uint32                  i;
  uint32                  c;
  uint64                  key;

  NEXUS_PROGRAM_PRECONDITION(arena != NULL, "order_compute: arena is NULL");
  o_graph_validate(graph);

  node_count = graph->node_count;
  nexus_data_arena_initialize(&scratch);
  outgoing = o_adjacency_create(&scratch, graph, FALSE);

  nodes    = (uint32 *)o_array_allocate(arena, node_count, NEXUS_SIZEOF(uint32));
  states   = (OrdoNodeState *)o_array_allocate(arena, node_count, NEXUS_SIZEOF(OrdoNodeState));
  causes   = (uint32 *)o_array_allocate(arena, node_count, NEXUS_SIZEOF(uint32));
  via      = (uint32 *)o_array_allocate(arena, node_count, NEXUS_SIZEOF(uint32));
  cycle_of = (uint32 *)o_array_allocate(arena, node_count, NEXUS_SIZEOF(uint32));
  needed   = (boolean *)o_array_allocate(&scratch, node_count, NEXUS_SIZEOF(boolean));
  queue    = (uint32 *)o_array_allocate(&scratch, node_count, NEXUS_SIZEOF(uint32));

  /* Needed: the wanted nodes, then everything they require. */
  for (node = 0U; node < node_count; node++) {
    needed[node]   = options == NULL || options->wanted == NULL || options->wanted[node] ? TRUE : FALSE;
    causes[node]   = ORDO_NODE_NONE;
    via[node]      = ORDO_NODE_NONE;
    cycle_of[node] = ORDO_NODE_NONE;
  }

  if (options != NULL && options->wanted != NULL) {
    o_reach_spread(&scratch, graph, needed, FALSE);
  }

  /* A component is a tangle when it has several nodes, or one with an edge to itself. */
  component        = (uint32 *)o_array_allocate(&scratch, node_count, NEXUS_SIZEOF(uint32));
  component_count  = o_order_components_find(&scratch, graph, &outgoing, needed, component);
  component_size   = (uint32 *)o_array_allocate(&scratch, component_count, NEXUS_SIZEOF(uint32));
  component_cycle  = (uint32 *)o_array_allocate(&scratch, component_count, NEXUS_SIZEOF(uint32));
  component_looped = (boolean *)o_array_allocate(&scratch, component_count, NEXUS_SIZEOF(boolean));

  for (node = 0U; node < node_count; node++) {
    component_size[component[node]]++;
  }

  for (i = 0U; i < graph->edge_count; i++) {
    if (graph->edges[i].from == graph->edges[i].to && o_order_edge_is_binding(&graph->edges[i], needed)) {
      component_looped[component[graph->edges[i].from]] = TRUE;
    }
  }

  /* Cycles are numbered in the order their lowest member appears, and their members counted. */
  cycle_count = 0U;

  for (node = 0U; node < node_count; node++) {
    c = component[node];

    if (component_size[c] > 1U || component_looped[c]) {
      if (component_cycle[c] == 0U) {
        component_cycle[c] = ++cycle_count;
      }

      cycle_of[node] = component_cycle[c] - 1U;
    }
  }

  cycles = (OrdoCycle *)o_array_allocate(arena, cycle_count, NEXUS_SIZEOF(OrdoCycle));
  parent = (uint32 *)o_array_allocate(&scratch, node_count, NEXUS_SIZEOF(uint32));

  for (node = 0U; node < node_count; node++) {
    if (cycle_of[node] != ORDO_NODE_NONE) {
      cycles[cycle_of[node]].member_count++;
    }

    parent[node] = ORDO_NODE_NONE;
  }

  members = (uint32 **)o_array_allocate(&scratch, cycle_count, NEXUS_SIZEOF(uint32 *));

  for (c = 0U; c < cycle_count; c++) {
    members[c]             = (uint32 *)o_array_allocate(arena, cycles[c].member_count, NEXUS_SIZEOF(uint32));
    cycles[c].members      = members[c];
    cycles[c].member_count = 0U;
  }

  for (node = 0U; node < node_count; node++) {
    if (cycle_of[node] != ORDO_NODE_NONE) {
      c = cycle_of[node];

      members[c][cycles[c].member_count++] = node;
    }
  }

  /* One real cycle per tangle: search breadth first from the lowest member until an edge leads back to it. */
  for (c = 0U; c < cycle_count; c++) {
    const uint32 start = cycles[c].members[0];
    uint32       last  = ORDO_NODE_NONE;
    uint32      *path;
    uint32       length;
    uint32       head;

    queue[0]     = start;
    queue_length = 1U;

    for (head = 0U; last == ORDO_NODE_NONE; head++) {
      node = queue[head];

      for (i = outgoing.offsets[node]; i < outgoing.offsets[node + 1U]; i++) {
        const OrdoEdge *edge = &graph->edges[outgoing.edges[i]];

        if (!o_order_edge_is_binding(edge, needed) || cycle_of[edge->to] != c) {
          continue;
        }

        if (edge->to == start) {
          last = node;
          break;
        }

        if (parent[edge->to] == ORDO_NODE_NONE) {
          parent[edge->to]      = node;
          queue[queue_length++] = edge->to;
        }
      }
    }

    length = 1U;

    for (node = last; node != start; node = parent[node]) {
      length++;
    }

    path = (uint32 *)o_array_allocate(arena, length, NEXUS_SIZEOF(uint32));

    cycles[c].path        = path;
    cycles[c].path_length = length;

    for (node = last; length > 1U; node = parent[node]) {
      path[--length] = node;
    }

    path[0] = start;
  }

  /* Unavailable and cyclic nodes are the causes; whatever requires one of them is blocked, nearest first. */
  queue_length = 0U;

  for (node = 0U; node < node_count; node++) {
    if (!needed[node]) {
      states[node] = ONS_UNNEEDED;
    } else if (options != NULL && options->unavailable != NULL && options->unavailable[node]) {
      states[node] = ONS_UNAVAILABLE;
    } else if (cycle_of[node] != ORDO_NODE_NONE) {
      states[node] = ONS_IN_CYCLE;
    } else {
      states[node] = ONS_ORDERED;
      continue;
    }

    if (states[node] != ONS_UNNEEDED) {
      causes[node]          = node;
      queue[queue_length++] = node;
    }
  }

  for (c = 0U; c < queue_length; c++) {
    node = queue[c];

    for (i = outgoing.offsets[node]; i < outgoing.offsets[node + 1U]; i++) {
      const OrdoEdge *edge = &graph->edges[outgoing.edges[i]];

      if (edge->kind == OEK_REQUIRES && states[edge->to] == ONS_ORDERED) {
        states[edge->to]      = ONS_BLOCKED;
        causes[edge->to]      = causes[node];
        via[edge->to]         = node;
        queue[queue_length++] = edge->to;
      }
    }
  }

  /* An edge is kept when it joins two ordered nodes; a preferred one must also survive the test below. */
  kept                = (boolean *)o_array_allocate(&scratch, graph->edge_count, NEXUS_SIZEOF(boolean));
  preference_keys     = (uint64 *)o_array_allocate(&scratch, graph->edge_count, NEXUS_SIZEOF(uint64));
  scratch_keys        = (uint64 *)o_array_allocate(&scratch, graph->edge_count, NEXUS_SIZEOF(uint64));
  preferences         = (uint32 *)o_array_allocate(&scratch, graph->edge_count, NEXUS_SIZEOF(uint32));
  scratch_preferences = (uint32 *)o_array_allocate(&scratch, graph->edge_count, NEXUS_SIZEOF(uint32));
  preference_count    = 0U;

  for (i = 0U; i < graph->edge_count; i++) {
    const OrdoEdge *edge = &graph->edges[i];

    if (states[edge->from] != ONS_ORDERED || states[edge->to] != ONS_ORDERED) {
      continue;
    }

    if (edge->kind == OEK_PREFERS) {
      preference_keys[preference_count] = (uint64)(0xFFFFFFFFU - edge->priority);
      preferences[preference_count]     = i;
      preference_count++;
    } else {
      kept[i] = TRUE;
    }
  }

  /* The sort is stable, so equal priorities stay in array order. */
  nexus_data_keys_radix_sort(preference_keys, preferences, preference_count, scratch_keys, scratch_preferences);

  visited       = (uint32 *)o_array_allocate(&scratch, node_count, NEXUS_SIZEOF(uint32));
  dropped       = (uint32 *)o_array_allocate(arena, preference_count, NEXUS_SIZEOF(uint32));
  dropped_count = 0U;

  for (c = 0U; c < preference_count; c++) {
    const OrdoEdge *edge = &graph->edges[preferences[c]];

    if (o_order_target_is_reachable(graph, &outgoing, kept, edge->to, edge->from, queue, visited, c + 1U)) {
      dropped[dropped_count++] = preferences[c];
    } else {
      kept[preferences[c]] = TRUE;
    }
  }

  /* Kahn's algorithm over the kept edges, taking the ready node with the smallest key. */
  waiting = (uint32 *)o_array_allocate(&scratch, node_count, NEXUS_SIZEOF(uint32));

  for (i = 0U; i < graph->edge_count; i++) {
    if (kept[i]) {
      waiting[graph->edges[i].to]++;
    }
  }

  ready = nexus_data_priority_queue_create(NEXUS_SIZEOF(uint64), (uint_large)node_count + 1U, o_order_ready_compare, NULL);

  for (node = 0U; node < node_count; node++) {
    if (states[node] == ONS_ORDERED && waiting[node] == 0U) {
      key = o_order_ready_key(graph->priorities[node], node);
      (void)nexus_data_priority_queue_push(ready, &key);
    }
  }

  for (count = 0U; nexus_data_priority_queue_pop(ready, &key); count++) {
    node         = (uint32)key;
    nodes[count] = node;

    for (i = outgoing.offsets[node]; i < outgoing.offsets[node + 1U]; i++) {
      const uint32 next = graph->edges[outgoing.edges[i]].to;

      if (!kept[outgoing.edges[i]]) {
        continue;
      }

      waiting[next]--;

      if (waiting[next] == 0U) {
        key = o_order_ready_key(graph->priorities[next], next);
        (void)nexus_data_priority_queue_push(ready, &key);
      }
    }
  }

  nexus_data_priority_queue_destroy(ready);
  nexus_data_arena_release(&scratch);

  order.nodes         = nodes;
  order.count         = count;
  order.states        = states;
  order.causes        = causes;
  order.via           = via;
  order.cycle_of      = cycle_of;
  order.cycles        = cycles;
  order.cycle_count   = cycle_count;
  order.dropped       = dropped;
  order.dropped_count = dropped_count;

  return order;
}
