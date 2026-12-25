# extensions/search/ordo_search.h

Generated from the public headers; do not edit.

Ordo::Search finds the best assemblies of numbered items under a score the caller computes.

It fills roles with those items, with no callbacks and no threads.
An assembly is one filled set of places. The caller describes roles (how many places, which
items may fill them), fixed rules that are never broken, the measures it will compute for an
assembly and how they rank. The search then hands out batches of assemblies with
ordo_search_ask and is told their measures with ordo_search_tell, until the caller stops or
there is nothing left to ask. ordo_search_results_get reads the best so far at any time.

```text
  search = ordo_search_create(&arena, &problem, NULL);
  for (;;) {
    if (out_of_time()) { break; }
    count = ordo_search_ask(search, batch, BATCH);
    if (count == 0) { break; }
    for (i = 0; i < count; i++) { score(&batch[i * PLACES], &measures[i * MEASURES]); }
    ordo_search_tell(search, measures);
  }
  results = ordo_search_results_get(&arena, search);
```

An assembly is an array of item numbers, one per place: the places of the first role, then
of the second, and so on. Within a role the numbers ascend; order there means nothing. No
item is in one assembly twice. To let one thing fill two places, give it two item numbers.

The same problem, settings and calls, with the same batch capacities and measures, give the
same batches and results on every machine.
After the starting assemblies the search climbs: it changes one place or two of the best it
has reached, and when that stops finding better it goes on from a disturbed copy of the best
of all. It asks no assembly twice within its memory of the last 131072 (fewer above 8
places), so within exhaustive_limit, where it goes on to try every other one, none twice at
all.

**Layer:** an Ordo Extension, above the core.

### `ORDO_SEARCH_NO_MINIMUM`, `ORDO_SEARCH_NO_MAXIMUM`

A rule's minimum or maximum that does not limit.

```c
#define ORDO_SEARCH_NO_MINIMUM (-2147483647 - 1)
#define ORDO_SEARCH_NO_MAXIMUM 2147483647
```

### `ORDO_SEARCH_NONE`

A role or rule number that names none.

```c
#define ORDO_SEARCH_NONE 0xFFFFFFFFU
```

### `OrdoSearchRole`

```c
typedef struct OrdoSearchRole {
  OrdoItems allowed;
  uint32    count; /* at least 1 */
} OrdoSearchRole;
```

count places that the same items may fill.

each item in allowed is listed once. allowed.items is never NULL.

### `OrdoSearchRule`

```c
typedef struct OrdoSearchRule {
  OrdoItems    items;
  const int32 *weights; /* one per listed item; NULL: each 1 */
  int32        minimum;
  int32        maximum;
} OrdoSearchRule;
```

a fixed rule: a sum over the items of an assembly stays within a range.

```text
Each listed item in the assembly adds its weight; items not listed add nothing. An item is
listed at most once in one rule. A NULL items.items lists every item below items.count, so
that weights can be an array indexed by item.
  at most one of a group   weights NULL, minimum ORDO_SEARCH_NO_MINIMUM, maximum 1
  must hold this item      items = it, minimum 1
  price under a budget     items every item, weights = prices, maximum = budget
  two parts must match     +1 on one kind, -1 on the other, minimum 0, maximum 0
To keep items out, list them with maximum 0, or leave them out of the allowed lists. To
require an item in one role, also leave it out of the other roles' allowed lists.
```

### `OrdoSearchDirection`

```c
typedef enum OrdoSearchDirection {
  OSD_HIGHER, /* a higher value of the measure is better */
  OSD_LOWER
} OrdoSearchDirection;
```

### `OrdoSearchObjective`

```c
typedef struct OrdoSearchObjective {
  uint32              measure;
  OrdoSearchDirection direction;
  real64              tolerance; /* 0: only equal values tie */
  boolean             has_threshold;
  real64              threshold; /* read when has_threshold */
} OrdoSearchObjective;
```

one rank of the ordering.

Objectives are ranked, first highest: a later one decides only between assemblies that tie
on every earlier one. Two values tie when they fall in the same band, so an assembly's rank
never depends on which others were found.
Bands are fixed and relative to the size of a value: two values in one band differ by at most
tolerance times the smaller size (tolerance 0.03: a band is 1.5% to 3% wide). Negative values
have the same bands, mirrored. A band never spans 0, and 0 ties only with 0, so small values
around 0 are told apart however near they are: where that matters, give a threshold.
Values at or beyond the threshold all tie: good enough.
Assemblies that tie on every objective are ordered by the raw values in the same rank order,
then by item numbers, lower first at the first place that differs.

### `OrdoSearchBoundKind`

```c
typedef enum OrdoSearchBoundKind {
  OSBK_AT_LEAST,
  OSBK_AT_MOST
} OrdoSearchBoundKind;
```

### `OrdoSearchBound`

```c
typedef struct OrdoSearchBound {
  uint32              measure;
  OrdoSearchBoundKind kind;
  real64              value;
} OrdoSearchBound;
```

a value an assembly's measure should reach.

Unlike a rule, a bound can be missed. An assembly that meets every bound ranks above every
one that does not, and once one is found only such assemblies are listed. When none meets
every bound, the results are the closest ones: by fewest bounds missed, then smallest total
shortfall, each shortfall relative to the size of the bound's value (absolute when that is 0),
then by the objectives. The climb ranks the same way, so it moves towards meeting them.

### `OrdoSearchProblem`

Summary: what to search. Ownership: borrowed by ordo_search_create for the call; copied.

```c
typedef struct OrdoSearchProblem {
  uint32 item_count; /* items are numbered below this */

  const OrdoSearchRole *roles;
  uint32                role_count;
  const OrdoSearchRule *rules;
  uint32                rule_count;

  uint32                     measure_count; /* numbers the caller computes per assembly, at least 1 */
  const OrdoSearchObjective *objectives;
  uint32                     objective_count;
  const OrdoSearchBound     *bounds;
  uint32                     bound_count;
} OrdoSearchProblem;
```

### `OrdoSearchSettings`

```c
typedef struct OrdoSearchSettings {
  uint64 seed;
  uint32 keep; /* results listed at most; default 1 */
  /*
  A result differs from each one above it by at least this many items: items it holds that
  the other lacks, whatever their roles. So the same items in other roles are listed once.
  Default 1.
  Results are chosen among the assemblies the search keeps: 4 for each one listed, at least
  64, the listed ones among them. Fewer than keep may then be listed, though more that differ
  were scored earlier.
  */
  uint32 difference;
  /*
  Also listed, however few items it differs by: one whose value in some measure is at least
  this many standard deviations (of that measure over the assemblies kept) from that of each
  one above it. 0: off.
  */
  real64 spread;
  /*
  When roles can be filled in at most this many ways, the search tries good assemblies first
  and then every other one, after which ordo_search_ask returns 0. The ways are counted as the
  product over the roles of the ways to pick each role's items on its own, rules and shared
  items ignored. Default 100000000; 1 keeps the search from ever doing so, unless there is only
  one way.
  */
  uint64 exhaustive_limit;
} OrdoSearchSettings;
```

how to search. A field of 0 takes the default.

seed changes the order in which assemblies are asked, not which there are.

### `OrdoSearch`

```c
typedef struct OrdoSearch OrdoSearch;
```

### `ordo_search_create`

```c
extern OrdoSearch *ordo_search_create(NexusDataArena *arena, const OrdoSearchProblem *problem, const OrdoSearchSettings *settings);
```

ordo_search_create prepares a search.

**Params:**

- `settings` NULL: every default

**Returns:** the search, never NULL. An unsatisfiable problem shows in the results.

**Ownership:** problem and its arrays are copied. The search lives in arena and goes with it.

**Errors:**

programmer errors (assert): a NULL arena or problem, a NULL array with a count above 0;
no role, a role of 0 places, more than 2147483647 places in all; an item number of item_count
or more, an item listed twice in a list; measure_count 0, an objective's measure of
measure_count or more, an unknown direction, a tolerance that is negative or not finite, a
threshold that is not finite; a bound's measure of measure_count or more, an unknown kind or
a value that is not finite; a spread that is negative or not finite.

### `ordo_search_start_add`

```c
extern boolean ordo_search_start_add(OrdoSearch *search, const uint32 *assembly);
```

ordo_search_start_add names an assembly to try early, such as one found before.

It is handed out by a later ordo_search_ask and scored like any other, in the order added
and before the climb goes on. Places may be given in any order within a role. A place holding
ORDO_SEARCH_NONE is filled by the search, so that an assembly which lost an item can still
be started from. One already asked is not asked again, and once the search is trying every
assembly a start comes when that reaches it.

**Returns:**

FALSE, adding nothing, when the items given break a role or a rule that no filling of
the empty places can mend; also when the search for a filling gave up, after a million tries.

**Ownership:**

the items are copied into the search's arena, so do not release that arena to a mark
taken before this call while the search is in use.

**Errors:** a NULL argument or an item number of item_count or more is a programmer error (asserts).

### `ordo_search_ask`

```c
extern uint32 ordo_search_ask(OrdoSearch *search, uint32 *out_assemblies, uint32 capacity);
```

ordo_search_ask writes the next assemblies to score.

Every assembly written satisfies every role and rule. 0 means there is nothing more to ask:
every assembly has been scored, none can exist, or the search gave up finding one that
keeps the rules.

**Params:**

- `out_assemblies` room for capacity assemblies, one after another

**Returns:**

how many were written, at most capacity. It may be fewer while more remain: the
climb waits for the scores of the starting assemblies.

**Errors:**

a NULL argument, capacity 0, or asking again before ordo_search_tell, is a programmer
error (asserts).

### `ordo_search_tell`

```c
extern boolean ordo_search_tell(OrdoSearch *search, const real64 *measures);
```

ordo_search_tell gives the measures of the assemblies of the last ask.

**Params:**

- `measures` measure_count finite values per assembly, in the order asked

**Returns:** TRUE when other assemblies are listed, or in another order.

**Errors:**

a NULL argument, a value that is not finite, or no asked batch waiting is a programmer
error (asserts).

### `ordo_search_measures_update`

```c
extern boolean ordo_search_measures_update(OrdoSearch *search, const uint32 *assembly, const real64 *measures);
```

ordo_search_measures_update replaces the measures of an assembly in the results.

Such as after scoring it more thoroughly. Ranking, listing and missed bounds follow.
Every assembly listed since the last ordo_search_tell can be updated, so all those of one
ordo_search_results_get can be, one after another, even as an update takes some off the
list; one taken off returns when it ranks high enough again. The new measures are compared
with those of the others as they stand, which the caller has to keep comparable.
So an assembly may move up into the list with the measures it was told: to have every listed
one rescored, read the results again and update those not yet done, until none is left.

**Params:**

- `assembly` places in any order within a role
- `measures` measure_count finite values

**Returns:**

FALSE, changing nothing, when the assembly has not been listed since the last
ordo_search_tell.

**Errors:**

a NULL argument or a value that is not finite is a programmer error (asserts). scored
and complete do not change.

### `OrdoSearchStatus`

```c
typedef enum OrdoSearchStatus {
  OSST_FOUND,      /* the results meet every bound */
  OSST_CLOSEST,    /* none scored meets every bound; the results come closest */
  OSST_NONE_FOUND, /* nothing that keeps the rules has been scored yet */
  OSST_IMPOSSIBLE  /* nothing can keep the rules */
} OrdoSearchStatus;
```

### `OrdoSearchResults`

```c
typedef struct OrdoSearchResults {
  OrdoSearchStatus status;
  uint32           count;
  uint32           place_count;
  const uint32    *assemblies;
  const real64    *measures;
  const boolean   *missed;

  boolean complete;
  uint64  scored;

  const uint32 *broken_rules;
  uint32        broken_rule_count;
  uint32        short_role;
} OrdoSearchResults;
```

the best assemblies so far.

**Fields:**

- `place_count` places per assembly: the sum of the roles' counts
- `assemblies` count of them, best first
- `measures` measure_count values for each
- `missed` bound_count flags for each: the bounds it misses
- `complete` every assembly that keeps the rules has been scored: the first result is proven
  best (or closest); the others are the best that differ among those kept
- `scored` assemblies scored so far
- `broken_rules` numbers in the problem's rules, broken_rule_count of them. For
  OSST_NONE_FOUND, the rules that stopped the attempts which filled the most places, once an
  ask has found nothing. For OSST_IMPOSSIBLE, the rule that cannot be met, if one alone is
  the reason and the least and most its sum can be show it; a rule that only trying rules
  out is not named. Empty otherwise
- `short_role` for OSST_IMPOSSIBLE, a role with fewer allowed items than places, else
  ORDO_SEARCH_NONE

### `ordo_search_results_get`

```c
extern OrdoSearchResults ordo_search_results_get(NexusDataArena *arena, const OrdoSearch *search);
```

ordo_search_results_get reads the best assemblies so far.

**Ownership:**

a copy in arena, which stays valid as the search goes on. To poll, pass a scratch
arena and release it after reading.

**Errors:** a NULL argument is a programmer error (asserts).
