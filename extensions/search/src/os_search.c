#include <nexus.h>

#include "../ordo_search.h"

/* The most assemblies one ask hands out, so that nothing is allocated after create. */
#define OS_SEARCH_BATCH_MAX          4096U
#define OS_SEARCH_EXHAUSTIVE_DEFAULT ((uint64)100000000U)
#define OS_SEARCH_PLACE_MAX          ((uint64)2147483647U)
/* 2 to the 52nd: the mantissa units between 1 and 2 of a real64. */
#define OS_SEARCH_MANTISSA_UNITS 4503599627370496.0
#define OS_SEARCH_BAND_WIDEST    ((uint64)1U << 63U)
/* The goodness of every value at or beyond its threshold, above that of any band. */
#define OS_SEARCH_GOOD_ENOUGH ((int64)(~(uint64)0U >> 1U))

typedef struct OsRole {
  uint32 *items; /* the allowed items, in the order they are tried */
  uint32  item_count;
  uint32  first; /* its first place */
  uint32  count;
} OsRole;

typedef struct OsRule {
  int64 minimum;
  int64 maximum;
  int64 lowest_weight; /* of any item, never above 0: bounds what the empty places can still add */
  int64 highest_weight;
} OsRule;

typedef struct OsObjective {
  uint32  measure;
  boolean lower;
  uint64  band_width; /* in units of the bit pattern of a real64 */
  boolean has_threshold;
  real64  threshold;
} OsObjective;

struct OrdoSearch {
  uint32 item_count;
  uint32 role_count;
  uint32 rule_count;
  uint32 measure_count;
  uint32 objective_count;
  uint32 place_count;
  uint32 short_role; /* the first role that allows fewer items than it has places */

  OsRole *roles;
  uint32 *place_roles; /* the role of each place */

  OsRule      *rules;
  int32       *weights; /* rule_count per item */
  OsObjective *objectives;

  /* The walk over every assembly: the first depth places are filled. */
  uint32  *cursors; /* per place, the next position of its role's items to try */
  uint32  *filled;
  int64   *sums; /* per rule, over the filled places */
  boolean *used; /* per item */
  uint32   depth;

  boolean enumerate; /* the ways to fill the roles are within the limit */
  boolean primed;    /* the walk has looked for its first assembly */
  boolean ready;     /* filled holds an assembly not handed out yet */
  boolean exhausted;

  uint32 *batch; /* the assemblies of the last ask */
  uint32  pending;
  uint64  scored;

  uint32  keep;
  uint32  kept_count;
  uint32 *kept_order; /* slots, best first */
  uint32 *kept_assemblies;
  real64 *kept_measures;
  uint8  *marks; /* per item, all 0 between uses */
};

/* -------------------------------------------------------------------------- */
/* PROBLEM                                                                     */
/* -------------------------------------------------------------------------- */

static boolean os_search_is_finite(real64 value) {
  return value >= -REAL64_MAX_VAL && value <= REAL64_MAX_VAL ? TRUE : FALSE;
}

static void *os_search_allocate(NexusDataArena *arena, uint_large count, uint_large size) {
  void *memory;

  memory = nexus_data_arena_allocate(arena, count * size);
  nexus_memory_bytes_clear(memory, count * size);

  return memory;
}

/* Summary: asserts that no item of the list is out of range or listed twice. */
static void os_search_list_check(uint8 *marks, const uint32 *items, uint32 count, uint32 item_count) {
  uint32 i;

  for (i = 0U; i < count; i++) {
    NEXUS_PROGRAM_PRECONDITION(items[i] < item_count, "search_create: an item number is out of range");
    NEXUS_PROGRAM_PRECONDITION(marks[items[i]] == 0U, "search_create: an item is listed twice");
    marks[items[i]] = 1U;
  }

  for (i = 0U; i < count; i++) {
    marks[items[i]] = 0U;
  }
}

static void os_search_roles_copy(OrdoSearch *search, NexusDataArena *arena, const OrdoSearchProblem *problem, uint64 seed) {
  NexusRandomGenerator generator;
  NexusError          *error;
  uint64               places = 0U;
  uint32               place  = 0U;
  uint32               i;
  uint32               role_at;

  NEXUS_PROGRAM_PRECONDITION(problem->roles != NULL && problem->role_count > 0U, "search_create: there is no role");

  nexus_random_generator_initialize_splitmix64(&generator, seed);
  search->roles = (OsRole *)os_search_allocate(arena, problem->role_count, NEXUS_SIZEOF(OsRole));

  for (role_at = 0U; role_at < problem->role_count; role_at++) {
    const OrdoSearchRole *given = &problem->roles[role_at];
    OsRole               *role  = &search->roles[role_at];

    NEXUS_PROGRAM_PRECONDITION(given->count > 0U, "search_create: a role has no place");
    NEXUS_PROGRAM_PRECONDITION(given->allowed.items != NULL || given->allowed.count == 0U, "search_create: a role's allowed items are NULL");
    NEXUS_PROGRAM_PRECONDITION(given->allowed.count <= problem->item_count, "search_create: a role allows more items than there are");
    os_search_list_check(search->marks, given->allowed.items, given->allowed.count, problem->item_count);

    role->item_count = given->allowed.count;
    role->count      = given->count;
    role->first      = (uint32)places;
    role->items      = (uint32 *)os_search_allocate(arena, role->item_count, NEXUS_SIZEOF(uint32));
    nexus_memory_bytes_copy(given->allowed.items, role->items, (uint_large)role->item_count * NEXUS_SIZEOF(uint32));

    error = nexus_data_shuffle(role->items, NEXUS_SIZEOF(uint32), role->item_count, &generator);

    if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
      NEXUS_PROGRAM_PANIC_ERROR(error);
    }

    places += given->count;
    NEXUS_PROGRAM_PRECONDITION(places <= OS_SEARCH_PLACE_MAX, "search_create: too many places");

    if (role->item_count < role->count && search->short_role == ORDO_SEARCH_NONE) {
      search->short_role = role_at;
    }
  }

  search->role_count  = problem->role_count;
  search->place_count = (uint32)places;
  search->place_roles = (uint32 *)os_search_allocate(arena, search->place_count, NEXUS_SIZEOF(uint32));

  for (role_at = 0U; role_at < search->role_count; role_at++) {
    for (i = 0U; i < search->roles[role_at].count; i++) {
      search->place_roles[place++] = role_at;
    }
  }
}

static void os_search_rules_copy(OrdoSearch *search, NexusDataArena *arena, const OrdoSearchProblem *problem) {
  uint32 i;
  uint32 rule_at;

  NEXUS_PROGRAM_PRECONDITION(problem->rules != NULL || problem->rule_count == 0U, "search_create: rules is NULL");

  search->rule_count = problem->rule_count;
  search->rules      = (OsRule *)os_search_allocate(arena, search->rule_count, NEXUS_SIZEOF(OsRule));
  search->sums       = (int64 *)os_search_allocate(arena, search->rule_count, NEXUS_SIZEOF(int64));
  search->weights    = (int32 *)os_search_allocate(arena, (uint_large)search->item_count * search->rule_count, NEXUS_SIZEOF(int32));

  for (rule_at = 0U; rule_at < search->rule_count; rule_at++) {
    const OrdoSearchRule *given = &problem->rules[rule_at];
    OsRule               *rule  = &search->rules[rule_at];

    NEXUS_PROGRAM_PRECONDITION(given->items.count <= search->item_count, "search_create: a rule lists more items than there are");

    if (given->items.items != NULL) {
      os_search_list_check(search->marks, given->items.items, given->items.count, search->item_count);
    }

    rule->minimum = given->minimum == ORDO_SEARCH_NO_MINIMUM ? -OS_SEARCH_GOOD_ENOUGH : (int64)given->minimum;
    rule->maximum = given->maximum == ORDO_SEARCH_NO_MAXIMUM ? OS_SEARCH_GOOD_ENOUGH : (int64)given->maximum;

    for (i = 0U; i < given->items.count; i++) {
      uint32 item   = given->items.items != NULL ? given->items.items[i] : i;
      int32  weight = given->weights != NULL ? given->weights[i] : 1;

      search->weights[((uint_large)item * search->rule_count) + rule_at] = weight;

      if (weight < rule->lowest_weight) {
        rule->lowest_weight = weight;
      }

      if (weight > rule->highest_weight) {
        rule->highest_weight = weight;
      }
    }
  }
}

static uint64 os_search_band_width(real64 tolerance) {
  real64 units = tolerance * OS_SEARCH_MANTISSA_UNITS;

  if (units >= (real64)OS_SEARCH_BAND_WIDEST) {
    return OS_SEARCH_BAND_WIDEST;
  }

  return units >= 1.0 ? (uint64)units : 1U;
}

static void os_search_objectives_copy(OrdoSearch *search, NexusDataArena *arena, const OrdoSearchProblem *problem) {
  uint32 objective_at;

  NEXUS_PROGRAM_PRECONDITION(problem->objectives != NULL || problem->objective_count == 0U, "search_create: objectives is NULL");

  search->objective_count = problem->objective_count;
  search->objectives      = (OsObjective *)os_search_allocate(arena, search->objective_count, NEXUS_SIZEOF(OsObjective));

  for (objective_at = 0U; objective_at < search->objective_count; objective_at++) {
    const OrdoSearchObjective *given     = &problem->objectives[objective_at];
    OsObjective               *objective = &search->objectives[objective_at];

    NEXUS_PROGRAM_PRECONDITION(given->measure < search->measure_count, "search_create: an objective's measure is out of range");
    NEXUS_PROGRAM_PRECONDITION(given->direction == OSD_HIGHER || given->direction == OSD_LOWER, "search_create: unknown direction");
    NEXUS_PROGRAM_PRECONDITION(given->tolerance >= 0.0 && os_search_is_finite(given->tolerance),
                               "search_create: a tolerance is negative or not finite");
    NEXUS_PROGRAM_PRECONDITION(!given->has_threshold || os_search_is_finite(given->threshold), "search_create: a threshold is not finite");

    objective->measure       = given->measure;
    objective->lower         = given->direction == OSD_LOWER ? TRUE : FALSE;
    objective->band_width    = os_search_band_width(given->tolerance);
    objective->has_threshold = given->has_threshold;
    objective->threshold     = given->has_threshold ? given->threshold : 0.0;
  }
}

/*
Summary: whether the product over the roles of the ways to pick each role's items on its own is
  at most limit.
*/
static boolean os_search_ways_within(const OrdoSearch *search, uint64 limit) {
  uint64 ways = 1U;
  uint32 i;
  uint32 role_at;

  if (search->short_role != ORDO_SEARCH_NONE) {
    return TRUE;
  }

  for (role_at = 0U; role_at < search->role_count; role_at++) {
    uint64 allowed = search->roles[role_at].item_count;
    uint64 places  = search->roles[role_at].count;
    uint64 picks   = 1U;

    if (places > allowed - places) {
      places = allowed - places;
    }

    /* picks grows with i up to the binomial, each step exact; past the limit it can stop. */
    for (i = 1U; i <= places; i++) {
      if (picks > (~(uint64)0U) / (allowed - places + i)) {
        return FALSE;
      }

      picks = picks * (allowed - places + i) / i;

      if (picks > limit) {
        return FALSE;
      }
    }

    if (ways > limit / picks) {
      return FALSE;
    }

    ways *= picks;
  }

  return ways <= limit ? TRUE : FALSE;
}

OrdoSearch *ordo_search_create(NexusDataArena *arena, const OrdoSearchProblem *problem, const OrdoSearchSettings *settings) {
  OrdoSearchSettings chosen = {0};
  OrdoSearch        *search;

  NEXUS_PROGRAM_PRECONDITION(arena != NULL, "search_create: arena is NULL");
  NEXUS_PROGRAM_PRECONDITION(problem != NULL, "search_create: problem is NULL");

  if (settings != NULL) {
    chosen = *settings;
  }

  /* Checked in every build: going on would answer a different question than the one asked. */
  NEXUS_PROGRAM_PRECONDITION_ALWAYS(problem->bound_count == 0U, "search_create: bounds are not supported yet");
  NEXUS_PROGRAM_PRECONDITION_ALWAYS(chosen.difference <= 1U, "search_create: a difference above 1 is not supported yet");
  NEXUS_PROGRAM_PRECONDITION_ALWAYS(chosen.spread == 0.0, "search_create: spread is not supported yet");
  NEXUS_PROGRAM_PRECONDITION(problem->measure_count > 0U, "search_create: there is no measure");

  search                = (OrdoSearch *)os_search_allocate(arena, 1U, NEXUS_SIZEOF(OrdoSearch));
  search->item_count    = problem->item_count;
  search->measure_count = problem->measure_count;
  search->short_role    = ORDO_SEARCH_NONE;
  search->keep          = chosen.keep > 0U ? chosen.keep : 1U;
  search->marks         = (uint8 *)os_search_allocate(arena, search->item_count, NEXUS_SIZEOF(uint8));

  os_search_roles_copy(search, arena, problem, chosen.seed);
  os_search_rules_copy(search, arena, problem);
  os_search_objectives_copy(search, arena, problem);

  search->enumerate = os_search_ways_within(search, chosen.exhaustive_limit > 0U ? chosen.exhaustive_limit : OS_SEARCH_EXHAUSTIVE_DEFAULT);
  search->exhausted = search->short_role != ORDO_SEARCH_NONE ? TRUE : FALSE;

  search->cursors = (uint32 *)os_search_allocate(arena, search->place_count, NEXUS_SIZEOF(uint32));
  search->filled  = (uint32 *)os_search_allocate(arena, search->place_count, NEXUS_SIZEOF(uint32));
  search->used    = (boolean *)os_search_allocate(arena, search->item_count, NEXUS_SIZEOF(boolean));
  search->batch   = (uint32 *)os_search_allocate(arena, (uint_large)OS_SEARCH_BATCH_MAX * search->place_count, NEXUS_SIZEOF(uint32));

  search->kept_order      = (uint32 *)os_search_allocate(arena, search->keep, NEXUS_SIZEOF(uint32));
  search->kept_assemblies = (uint32 *)os_search_allocate(arena, (uint_large)search->keep * search->place_count, NEXUS_SIZEOF(uint32));
  search->kept_measures   = (real64 *)os_search_allocate(arena, (uint_large)search->keep * search->measure_count, NEXUS_SIZEOF(real64));

  return search;
}

/* -------------------------------------------------------------------------- */
/* WALKING EVERY ASSEMBLY                                                      */
/* -------------------------------------------------------------------------- */

/* Summary: empties the last filled place. */
static void os_search_place_empty(OrdoSearch *search) {
  uint32 item;
  uint32 rule_at;

  item               = search->filled[--search->depth];
  search->used[item] = FALSE;

  for (rule_at = 0U; rule_at < search->rule_count; rule_at++) {
    search->sums[rule_at] -= search->weights[((uint_large)item * search->rule_count) + rule_at];
  }
}

/* Summary: fills the next place with item, unless some rule could then no longer be kept. */
static boolean os_search_place_fill(OrdoSearch *search, uint32 item) {
  const int32 *weights   = &search->weights[(uint_large)item * search->rule_count];
  int64        remaining = (int64)(search->place_count - search->depth - 1U);
  uint32       rule_at;

  for (rule_at = 0U; rule_at < search->rule_count; rule_at++) {
    const OsRule *rule = &search->rules[rule_at];
    int64         sum  = search->sums[rule_at] + weights[rule_at];

    if (sum + (remaining * rule->lowest_weight) > rule->maximum || sum + (remaining * rule->highest_weight) < rule->minimum) {
      return FALSE;
    }
  }

  for (rule_at = 0U; rule_at < search->rule_count; rule_at++) {
    search->sums[rule_at] += weights[rule_at];
  }

  search->used[item]              = TRUE;
  search->filled[search->depth++] = item;

  return TRUE;
}

/*
Summary: moves filled to the next assembly that keeps every rule; FALSE when none is left.
Description: within a role the positions rise, so each set of items is met once per way of
  sharing it between the roles.
*/
static boolean os_search_walk_advance(OrdoSearch *search) {
  if (search->depth == search->place_count) {
    os_search_place_empty(search);
  }

  for (;;) {
    const OsRole *role     = &search->roles[search->place_roles[search->depth]];
    uint32        position = search->cursors[search->depth];
    uint32        left     = role->first + role->count - search->depth; /* places of the role still empty */
    uint32        item;

    if ((uint64)position + left > role->item_count) {
      if (search->depth == 0U) {
        return FALSE;
      }

      os_search_place_empty(search);
      continue;
    }

    item = role->items[position];
    search->cursors[search->depth]++;

    if (search->used[item] || !os_search_place_fill(search, item)) {
      continue;
    }

    if (search->depth == search->place_count) {
      return TRUE;
    }

    search->cursors[search->depth] = left > 1U ? position + 1U : 0U;
  }
}

/* -------------------------------------------------------------------------- */
/* ASKING                                                                      */
/* -------------------------------------------------------------------------- */

static int32 os_search_item_compare(const void *left, const void *right, void *user_data) {
  uint32 a = *(const uint32 *)left;
  uint32 b = *(const uint32 *)right;

  (void)user_data;

  if (a == b) {
    return 0;
  }

  return a < b ? -1 : 1;
}

/* Summary: writes filled with the numbers of each role ascending. */
static void os_search_assembly_write(const OrdoSearch *search, uint32 *out_assembly) {
  uint32 role_at;

  nexus_memory_bytes_copy(search->filled, out_assembly, (uint_large)search->place_count * NEXUS_SIZEOF(uint32));

  for (role_at = 0U; role_at < search->role_count; role_at++) {
    NexusDataArray places;

    places = nexus_data_array_view_create(&out_assembly[search->roles[role_at].first], NEXUS_SIZEOF(uint32), search->roles[role_at].count);
    nexus_data_array_sort(&places, os_search_item_compare, NULL);
  }
}

uint32 ordo_search_ask(OrdoSearch *search, uint32 *out_assemblies, uint32 capacity) {
  uint32 count = 0U;

  NEXUS_PROGRAM_PRECONDITION(search != NULL, "search_ask: search is NULL");
  NEXUS_PROGRAM_PRECONDITION(out_assemblies != NULL, "search_ask: out_assemblies is NULL");
  NEXUS_PROGRAM_PRECONDITION(capacity > 0U, "search_ask: capacity is 0");
  NEXUS_PROGRAM_PRECONDITION(search->pending == 0U, "search_ask: the last batch was not told");

  if (!search->enumerate || search->exhausted) {
    return 0U;
  }

  if (!search->primed) {
    search->ready  = os_search_walk_advance(search);
    search->primed = TRUE;
  }

  if (capacity > OS_SEARCH_BATCH_MAX) {
    capacity = OS_SEARCH_BATCH_MAX;
  }

  /* The walk stays one ahead, so that the batch that ends it is known to be the last. */
  for (count = 0U; count < capacity; count++) {
    if (!search->ready) {
      break;
    }

    os_search_assembly_write(search, &search->batch[(uint_large)count * search->place_count]);
    search->ready = os_search_walk_advance(search);
  }

  nexus_memory_bytes_copy(search->batch, out_assemblies, (uint_large)count * search->place_count * NEXUS_SIZEOF(uint32));
  search->pending   = count;
  search->exhausted = search->ready ? FALSE : TRUE;

  return count;
}

/* -------------------------------------------------------------------------- */
/* RANKING                                                                     */
/* -------------------------------------------------------------------------- */

/* Summary: the band of value under objective, higher being better. */
static int64 os_search_goodness(const OsObjective *objective, real64 value) {
  uint64 size;
  int64  band;

  if (objective->has_threshold && (objective->lower ? value <= objective->threshold : value >= objective->threshold)) {
    return OS_SEARCH_GOOD_ENOUGH;
  }

  if (value == 0.0) {
    return 0;
  }

  /* The bit pattern of a positive real64 grows with it, evenly within each power of 2. */
  size = nexus_data_keys_real64_get(value < 0.0 ? -value : value) & ~((uint64)1U << 63U);
  band = (int64)(size / objective->band_width) + 1;

  if (value < 0.0) {
    band = -band;
  }

  return objective->lower ? -band : band;
}

/* Summary: whether the first assembly ranks above the second. */
static boolean os_search_ranks_above(const OrdoSearch *search, const uint32 *assembly, const real64 *measures, const uint32 *other,
                                     const real64 *other_measures) {
  uint32 objective_at;
  uint32 place;

  for (objective_at = 0U; objective_at < search->objective_count; objective_at++) {
    const OsObjective *objective = &search->objectives[objective_at];
    int64              mine      = os_search_goodness(objective, measures[objective->measure]);
    int64              theirs    = os_search_goodness(objective, other_measures[objective->measure]);

    if (mine != theirs) {
      return mine > theirs ? TRUE : FALSE;
    }
  }

  for (objective_at = 0U; objective_at < search->objective_count; objective_at++) {
    const OsObjective *objective = &search->objectives[objective_at];
    real64             mine      = measures[objective->measure];
    real64             theirs    = other_measures[objective->measure];

    if (mine < theirs || mine > theirs) {
      return (mine < theirs) == (objective->lower != FALSE) ? TRUE : FALSE;
    }
  }

  for (place = 0U; place < search->place_count; place++) {
    if (assembly[place] != other[place]) {
      return assembly[place] < other[place] ? TRUE : FALSE;
    }
  }

  return FALSE;
}

/* Summary: whether the kept assembly in slot ranks below this one. */
static boolean os_search_beats(const OrdoSearch *search, const uint32 *assembly, const real64 *measures, uint32 slot) {
  return os_search_ranks_above(search, assembly, measures, &search->kept_assemblies[(uint_large)slot * search->place_count],
                               &search->kept_measures[(uint_large)slot * search->measure_count]);
}

/* Summary: the rank of the kept assembly holding the same items, or kept_count. */
static uint32 os_search_same_items_find(OrdoSearch *search, const uint32 *assembly) {
  uint32 rank;
  uint32 place;

  for (place = 0U; place < search->place_count; place++) {
    search->marks[assembly[place]] = 1U;
  }

  for (rank = 0U; rank < search->kept_count; rank++) {
    const uint32 *kept = &search->kept_assemblies[(uint_large)search->kept_order[rank] * search->place_count];

    for (place = 0U; place < search->place_count; place++) {
      if (search->marks[kept[place]] == 0U) {
        break;
      }
    }

    if (place == search->place_count) {
      break;
    }
  }

  for (place = 0U; place < search->place_count; place++) {
    search->marks[assembly[place]] = 0U;
  }

  return rank;
}

/* Summary: puts a scored assembly into the results if it belongs there. */
static boolean os_search_offer(OrdoSearch *search, const uint32 *assembly, const real64 *measures) {
  uint32 same;
  uint32 slot;
  uint32 rank;

  if (search->kept_count == search->keep && !os_search_beats(search, assembly, measures, search->kept_order[search->keep - 1U])) {
    return FALSE;
  }

  same = os_search_same_items_find(search, assembly);

  /* Take the slot of the one it replaces: the same items, else the last of a full list. */
  if (same < search->kept_count) {
    if (!os_search_beats(search, assembly, measures, search->kept_order[same])) {
      return FALSE;
    }

    slot = search->kept_order[same];

    for (rank = same; rank + 1U < search->kept_count; rank++) {
      search->kept_order[rank] = search->kept_order[rank + 1U];
    }

    search->kept_count--;
  } else if (search->kept_count == search->keep) {
    slot = search->kept_order[--search->kept_count];
  } else {
    slot = search->kept_count;
  }

  for (rank = search->kept_count; rank > 0U; rank--) {
    if (!os_search_beats(search, assembly, measures, search->kept_order[rank - 1U])) {
      break;
    }

    search->kept_order[rank] = search->kept_order[rank - 1U];
  }

  search->kept_order[rank] = slot;
  search->kept_count++;

  nexus_memory_bytes_copy(assembly, &search->kept_assemblies[(uint_large)slot * search->place_count],
                          (uint_large)search->place_count * NEXUS_SIZEOF(uint32));
  nexus_memory_bytes_copy(measures, &search->kept_measures[(uint_large)slot * search->measure_count],
                          (uint_large)search->measure_count * NEXUS_SIZEOF(real64));

  return TRUE;
}

boolean ordo_search_tell(OrdoSearch *search, const real64 *measures) {
  boolean changed = FALSE;
  uint32  i;
  uint32  m;

  NEXUS_PROGRAM_PRECONDITION(search != NULL, "search_tell: search is NULL");
  NEXUS_PROGRAM_PRECONDITION(measures != NULL, "search_tell: measures is NULL");
  NEXUS_PROGRAM_PRECONDITION(search->pending > 0U, "search_tell: no batch is waiting");

  for (i = 0U; i < search->pending; i++) {
    const real64 *mine = &measures[(uint_large)i * search->measure_count];

    for (m = 0U; m < search->measure_count; m++) {
      NEXUS_PROGRAM_PRECONDITION(os_search_is_finite(mine[m]), "search_tell: a measure is not finite");
    }

    if (os_search_offer(search, &search->batch[(uint_large)i * search->place_count], mine)) {
      changed = TRUE;
    }
  }

  search->scored += search->pending;
  search->pending = 0U;

  return changed;
}

/* -------------------------------------------------------------------------- */
/* RESULTS                                                                     */
/* -------------------------------------------------------------------------- */

OrdoSearchResults ordo_search_results_get(NexusDataArena *arena, const OrdoSearch *search) {
  OrdoSearchResults results;
  uint32           *assemblies;
  real64           *measures;
  uint32            rank;

  NEXUS_PROGRAM_PRECONDITION(arena != NULL, "search_results_get: arena is NULL");
  NEXUS_PROGRAM_PRECONDITION(search != NULL, "search_results_get: search is NULL");

  nexus_memory_object_clear(results);
  assemblies = (uint32 *)nexus_data_arena_allocate(arena, (uint_large)search->kept_count * search->place_count * NEXUS_SIZEOF(uint32));
  measures   = (real64 *)nexus_data_arena_allocate(arena, (uint_large)search->kept_count * search->measure_count * NEXUS_SIZEOF(real64));

  for (rank = 0U; rank < search->kept_count; rank++) {
    uint32 slot = search->kept_order[rank];

    nexus_memory_bytes_copy(&search->kept_assemblies[(uint_large)slot * search->place_count], &assemblies[(uint_large)rank * search->place_count],
                            (uint_large)search->place_count * NEXUS_SIZEOF(uint32));
    nexus_memory_bytes_copy(&search->kept_measures[(uint_large)slot * search->measure_count], &measures[(uint_large)rank * search->measure_count],
                            (uint_large)search->measure_count * NEXUS_SIZEOF(real64));
  }

  results.count       = search->kept_count;
  results.place_count = search->place_count;
  results.assemblies  = assemblies;
  results.measures    = measures;
  results.scored      = search->scored;
  results.short_role  = search->short_role;
  results.complete    = search->exhausted && search->pending == 0U ? TRUE : FALSE;

  if (results.count > 0U) {
    results.status = OSST_FOUND;
  } else {
    results.status = results.complete ? OSST_IMPOSSIBLE : OSST_NONE_FOUND;
  }

  return results;
}
