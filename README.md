# Ordo

Ordo orders graphs. You give it numbered nodes and the edges between them; it returns one deterministic order and says why
each other node was left out. From that it derives levels and the successors for running nodes in parallel, and it answers
what a node needs and what depends on it. It also chooses among alternatives: given items, the constraints between them
and your ranked wishes, it gives one deterministic selection. What a node or item means stays with you.

```c
const uint32   priorities[3] = {0U, 0U, 0U};
const OrdoEdge edges[2]      = {{2U, 0U, OEK_REQUIRES, 0U},  /* 0 needs 2 */
                                {1U, 0U, OEK_PREFERS, 0U}};  /* 0 after 1, if possible */
OrdoGraph      graph;
OrdoOrder      order;

graph.node_count = 3U;
graph.priorities = priorities;
graph.edge_count = 2U;
graph.edges      = edges;

nexus_data_arena_initialize(&arena);
order = ordo_order_compute(&arena, &graph, NULL); /* order.nodes: 1, 2, 0 */
/* ... use the result, then */
nexus_data_arena_release(&arena);
```

- An edge **requires** (comes after, is blocked with it, makes it needed), **orders** (always after, can form a cycle) or
  **prefers** (after if possible, dropped when it would close a cycle).
- Among ready nodes the higher priority goes first, then the lower number.
- Everything not on or behind a cycle is still ordered. Each tangle is reported with all its members and one real cycle.
- Nodes may be marked unavailable or unwanted. Every left-out node has a state, and a blocked one also the node to blame.
- `ordo_level_compute` gives each ordered node the length of the longest chain leading to it.
- `ordo_successor_compute` gives each node its successors and a count of predecessors, so you can start a node when the
  count you hold for it reaches 0.
- `ordo_reach_needs` and `ordo_reach_dependents` mark everything some nodes require, or that requires them, and
  `ordo_reach_list_compute` turns the marks into a list.
- An `OrdoReadySet` hands out the nodes to run as their predecessors finish, and skips what requires a failed one;
  [`ordo.h`](./ordo.h) shows the loop.
- `ordo_level_group_compute` lists the nodes of each level.
- `ordo_node_state_name_get` puts a state in words.
- A graph's `priorities` may be `NULL`: all nodes are then equal.
- Results live in the Nexus arena you pass. There is no runtime, logging or global state.
- Each preferred edge costs one search of the graph, so very many of them on a large graph are slow.

### Solving

```c
static const uint32         versions[2]    = {0U, 1U};
static const OrdoConstraint constraints[2] = {{OCK_AT_MOST_ONE, NULL, 0U, {versions, 2U}},
                                              {OCK_IMPLIES, NULL, 0U, {versions, 2U}}}; /* one of them must be chosen */
static const OrdoWish       wishes[1]      = {{OWK_UNCHOSEN, 0U}};                      /* rather not the old one */
static const OrdoProblem    problem        = {2U, 2U, constraints, 1U, wishes};
OrdoSolution                solution;

solution = ordo_solution_compute(&arena, &problem, 0U); /* solution.chosen: FALSE, TRUE */
```

- A constraint says "if every one of these sets has a chosen item, choose one of those", or "at most one of these".
- Each wish is granted unless it cannot hold with those ranked above it. Only a constraint that a wish names is ever
  broken. Items nothing asks for are left out.
- The status tells a solved problem from an impossible one, and from a search that reached its step limit with or
  without a valid selection.
- A step limit of 0 means `ORDO_STEP_LIMIT_DEFAULT`, 10,000. Problems shaped like package sets took under 400 steps and
  under a third of a second at up to 50,000 versions.
- A step is one dead end of the search, so the same input gives the same answer on every machine. A step takes longer
  on a larger problem.
- `ordo_conflict_compute` says why: it gives the constraints and wishes that clash behind a refused wish or an
  impossible problem, each of them needed for the clash. It solves again, so call it for what you will show. A step
  limit can cut it short, and the conflict then says it may hold more than it needs.
- Solving ignores ordering: order the chosen items and solve again if they form a cycle.

See [`ordo.h`](./ordo.h) for the interface and its exact rules, [`GLOSSARY.md`](./GLOSSARY.md) for the terms and
[`examples/`](./examples) for a complete program.

## Choosing one of a list

`ordo_selection_compute` takes candidates with traits and metrics, and the traits you require or prefer and the minimum
for each metric. It gives the admissible candidates best first: higher primary, then more preferred traits, then higher
secondary, then lower number. For every candidate it reports the missing traits, the met preferences and the short
metrics. It needs nothing but an arena.

## Searching assemblies

The `search` Extension ([`ordo_search.h`](./extensions/search/ordo_search.h), CMake target `Ordo::Search`) fills roles
with your numbered items and finds the best assemblies under a score you compute. You describe the roles, the rules
that are never broken and the objectives that rank, then ask for batches and tell their measures:

```c
search = ordo_search_create(&arena, &problem, NULL);
for (;;) {
  count = ordo_search_ask(search, batch, BATCH);
  if (count == 0U) { break; }
  /* score each assembly of the batch into measures */
  ordo_search_tell(search, measures);
}
results = ordo_search_results_get(&arena, search);
```

Problems too large to try fully are searched by climbing from the best found, so stop on your own time limit. Where
the roles can be filled in at most `exhaustive_limit` ways, every assembly is tried after that and the best is proven.
A bound is a value a measure should reach: while none scored meets every bound, the closest are listed with what they
miss. `ordo_search_measures_update` gives a listed assembly better measures, such as after a slower, closer scoring.
[`extensions/search/examples/`](./extensions/search/examples) picks PC parts under a budget and fills a team in which
the listed ones differ.

## Dependencies and build

On Debian 12, run `sudo apt install build-essential cmake git libssl-dev`.
Other Linux systems need C and C++ compilers, CMake 3.20+, Git and OpenSSL 3
development files. Ordo depends on Nexus only. Nexus fetches stb, xxHash, BLAKE3
and Argon2 during configuration.

Start in a new directory containing this checkout named `ordo`.
Clone Nexus beside it.

```sh
git clone --branch public https://github.com/LordMartron94/MergeSource-Nexus.git nexus
```

Save this as `CMakeLists.txt` in the same parent directory.

```cmake
cmake_minimum_required(VERSION 3.20)
project(BuildOrdo LANGUAGES C)
include(CTest)
add_subdirectory(nexus)
add_subdirectory(ordo)
```

Build and test from that parent directory.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build --parallel 2
ctest --test-dir build --output-on-failure
```

## API reference

The [API reference](docs/api/README.md) is generated from the public headers. To read it in a browser, run
this from the Ordo directory and open the address it prints. It needs Python 3.9 or later and no packages.

```sh
python3 docs/api/serve.py
```
