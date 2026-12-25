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

/* Assemblies scored without a better one before the climb restarts from the best. */
#define OS_SEARCH_STALE_MAX 6000U
/* Places changed to disturb the best. */
#define OS_SEARCH_DISTURB_PLACES 4U
/* Tries for an assembly not asked before: first one change from the current one, then
   disturbed copies of the best, then random ones; after the last the climb gives up. */
#define OS_SEARCH_NEAR_TRIES      32U
#define OS_SEARCH_DISTURBED_TRIES 256U
#define OS_SEARCH_TRIES           1000U
/* Items looked at to fill empty places: by the climb, and for a start, which is asked once. */
#define OS_SEARCH_FILL_STEPS  2048U
#define OS_SEARCH_START_STEPS 1000000U
/* The assemblies remembered as asked, and the most places they may take together. */
#define OS_SEARCH_SEEN_MAX    131072U
#define OS_SEARCH_SEEN_PLACES 1048576U
/* Assemblies held for the results: this many for each one listed, and at least the second. What
   is not listed stands by for when a listed one falls. */
#define OS_SEARCH_RESERVE     4U
#define OS_SEARCH_RESERVE_MIN 64U
/* The climb draws its own numbers, apart from the order the walk tries items in. */
#define OS_SEARCH_CLIMB_STREAM ((uint64)0x636c696d62000000U)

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

typedef struct OsBound {
  uint32  measure;
  boolean at_most;
  real64  value;
} OsBound;

/* Places being filled: what their items add to each rule, and which items they hold. */
typedef struct OsPartial {
  uint32  *filled; /* per place */
  int64   *sums;   /* per rule */
  boolean *used;   /* per item */
  uint32   count;  /* places filled */
} OsPartial;

/* A starting assembly not asked yet. */
typedef struct OsStart {
  struct OsStart *next;
  uint32         *assembly;
} OsStart;

struct OrdoSearch {
  NexusDataArena *arena;

  uint32 item_count;
  uint32 role_count;
  uint32 rule_count;
  uint32 measure_count;
  uint32 objective_count;
  uint32 bound_count;
  uint32 place_count;
  uint32 short_role; /* the first role that allows fewer items than it has places */

  OsRole *roles;
  uint32 *place_roles; /* the role of each place */

  OsRule      *rules;
  int32       *weights; /* rule_count per item */
  OsObjective *objectives;
  OsBound     *bounds;

  /* The one rule that no filling of the roles can meet on its own, when there is just one. */
  uint32 unmet_rule;

  /*
  The rules that stopped the attempts which filled the most places, noted while nothing that
  keeps the rules has been found.
  */
  boolean *blocked;
  uint32   blocked_depth;
  boolean  noting;

  boolean *allowed; /* item_count per role */

  /* The walk over every assembly: the first walk.count places are filled. */
  OsPartial walk;
  uint32   *cursors;    /* per place, the next position of its role's items to try */
  uint32   *walk_ready; /* the walked assembly as it is asked */

  boolean enumerate; /* the ways to fill the roles are within the limit */
  boolean primed;    /* the walk has looked for its first assembly */
  boolean ready;     /* walk_ready holds an assembly not handed out yet */
  boolean walking;   /* the climb is over and the walk asks the rest */
  boolean stopped;   /* the climb gave up and no walk follows */
  boolean exhausted; /* every assembly has been asked */

  /* Filling empty places at random, for the climb and for starts. */
  OsPartial fill;
  uint32   *holes;   /* the places to fill */
  uint32   *offsets; /* per hole, the position of its role's items tried first */
  uint32   *tries;   /* per hole, the positions tried */
  uint32   *built;   /* an assembly as it is asked */
  uint64    random;

  /* The climb: changes are made to current, the best it has reached since it last restarted. */
  uint32 *current;
  real64 *current_measures;
  boolean has_current;
  boolean current_scored;
  boolean restart;
  uint32  stale;      /* assemblies scored since current improved */
  uint32  climb_from; /* the first of the batch that the climb may move to */

  OsStart *first_start;
  OsStart *last_start;

  /* The assemblies asked: an open table of numbers into seen_assemblies, plus 1. */
  uint32 *seen_table;
  uint32 *seen_assemblies;
  uint32  seen_mask;
  uint32  seen_count;
  uint32  seen_capacity;

  uint32 *batch; /* the assemblies of the last ask */
  uint32  pending;
  uint64  scored;

  /*
  The assemblies held, each in a slot: kept_order has their slots, best first. There are
  kept_capacity + 1 slots, so that a new one is placed before the one that goes is chosen.
  */
  uint32   kept_capacity;
  uint32   kept_count;
  uint32   kept_free; /* the unused slot, once kept_capacity are held */
  uint32  *kept_order;
  uint32  *kept_assemblies;
  real64  *kept_measures;
  boolean *kept_listed;    /* per slot */
  boolean *kept_updatable; /* per slot, listed since the last tell */

  /* The slots of the results, best first. */
  uint32  keep;
  uint32  difference;
  real64  spread;
  real64 *variances; /* of each measure over the assemblies held; only with a spread */
  uint32 *listed;
  uint32 *listed_before;
  uint32  listed_count;

  uint8 *marks; /* per item, all 0 between uses */
};

/* -------------------------------------------------------------------------- */
/* PROBLEM                                                                     */
/* -------------------------------------------------------------------------- */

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
  search->roles   = (OsRole *)nexus_data_arena_allocate(arena, (uint_large)problem->role_count * NEXUS_SIZEOF(OsRole));
  search->allowed = (boolean *)nexus_data_arena_allocate(arena, (uint_large)problem->role_count * search->item_count * NEXUS_SIZEOF(boolean));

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
    role->items      = (uint32 *)nexus_data_arena_allocate(arena, (uint_large)role->item_count * NEXUS_SIZEOF(uint32));
    nexus_memory_bytes_copy(given->allowed.items, role->items, (uint_large)role->item_count * NEXUS_SIZEOF(uint32));

    error = nexus_data_shuffle(role->items, NEXUS_SIZEOF(uint32), role->item_count, &generator);

    if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
      NEXUS_PROGRAM_PANIC_ERROR(error);
    }

    for (i = 0U; i < role->item_count; i++) {
      search->allowed[((uint_large)role_at * search->item_count) + role->items[i]] = TRUE;
    }

    places += given->count;
    NEXUS_PROGRAM_PRECONDITION(places <= OS_SEARCH_PLACE_MAX, "search_create: too many places");

    if (role->item_count < role->count && search->short_role == ORDO_SEARCH_NONE) {
      search->short_role = role_at;
    }
  }

  search->role_count  = problem->role_count;
  search->place_count = (uint32)places;
  search->place_roles = (uint32 *)nexus_data_arena_allocate(arena, (uint_large)search->place_count * NEXUS_SIZEOF(uint32));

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
  search->rules      = (OsRule *)nexus_data_arena_allocate(arena, (uint_large)search->rule_count * NEXUS_SIZEOF(OsRule));
  search->weights    = (int32 *)nexus_data_arena_allocate(arena, (uint_large)search->item_count * search->rule_count * NEXUS_SIZEOF(int32));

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

static int32 os_search_weight_compare(const void *left, const void *right, void *user_data) {
  int32 a = *(const int32 *)left;
  int32 b = *(const int32 *)right;

  (void)user_data;

  if (a == b) {
    return 0;
  }

  return a < b ? -1 : 1;
}

/*
Summary: finds the rules that the roles' allowed items cannot meet: the least and the most their
  sum can be, taking each role's places on its own, lies outside the range.
Description: a rule that only its exact sums rule out, or only with another, is not found.
*/
static void os_search_unmet_find(OrdoSearch *search, NexusDataArena *arena) {
  NexusDataArray sorted;
  int32         *weights;
  uint32         unmet = 0U;
  uint32         rule_at;
  uint32         role_at;
  uint32         i;

  search->unmet_rule = ORDO_SEARCH_NONE;

  if (search->short_role != ORDO_SEARCH_NONE) {
    return;
  }

  weights = (int32 *)nexus_data_arena_allocate(arena, (uint_large)search->item_count * NEXUS_SIZEOF(int32));

  for (rule_at = 0U; rule_at < search->rule_count; rule_at++) {
    int64 least = 0;
    int64 most  = 0;

    for (role_at = 0U; role_at < search->role_count; role_at++) {
      const OsRole *role = &search->roles[role_at];

      for (i = 0U; i < role->item_count; i++) {
        weights[i] = search->weights[((uint_large)role->items[i] * search->rule_count) + rule_at];
      }

      sorted = nexus_data_array_view_create(weights, NEXUS_SIZEOF(int32), role->item_count);
      nexus_data_array_sort(&sorted, os_search_weight_compare, NULL);

      for (i = 0U; i < role->count; i++) {
        least += weights[i];
        most += weights[role->item_count - 1U - i];
      }
    }

    if (least > search->rules[rule_at].maximum || most < search->rules[rule_at].minimum) {
      search->unmet_rule = rule_at;
      unmet++;
    }
  }

  if (unmet != 1U) {
    search->unmet_rule = ORDO_SEARCH_NONE;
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
  search->objectives      = (OsObjective *)nexus_data_arena_allocate(arena, (uint_large)search->objective_count * NEXUS_SIZEOF(OsObjective));

  for (objective_at = 0U; objective_at < search->objective_count; objective_at++) {
    const OrdoSearchObjective *given     = &problem->objectives[objective_at];
    OsObjective               *objective = &search->objectives[objective_at];

    NEXUS_PROGRAM_PRECONDITION(given->measure < search->measure_count, "search_create: an objective's measure is out of range");
    NEXUS_PROGRAM_PRECONDITION(given->direction == OSD_HIGHER || given->direction == OSD_LOWER, "search_create: unknown direction");
    NEXUS_PROGRAM_PRECONDITION(given->tolerance >= 0.0 && nexus_real64_is_finite(given->tolerance),
                               "search_create: a tolerance is negative or not finite");
    NEXUS_PROGRAM_PRECONDITION(!given->has_threshold || nexus_real64_is_finite(given->threshold), "search_create: a threshold is not finite");

    objective->measure       = given->measure;
    objective->lower         = given->direction == OSD_LOWER ? TRUE : FALSE;
    objective->band_width    = os_search_band_width(given->tolerance);
    objective->has_threshold = given->has_threshold;
    objective->threshold     = given->has_threshold ? given->threshold : 0.0;
  }
}

static void os_search_bounds_copy(OrdoSearch *search, NexusDataArena *arena, const OrdoSearchProblem *problem) {
  uint32 bound_at;

  NEXUS_PROGRAM_PRECONDITION(problem->bounds != NULL || problem->bound_count == 0U, "search_create: bounds is NULL");

  search->bound_count = problem->bound_count;
  search->bounds      = (OsBound *)nexus_data_arena_allocate(arena, (uint_large)search->bound_count * NEXUS_SIZEOF(OsBound));

  for (bound_at = 0U; bound_at < search->bound_count; bound_at++) {
    const OrdoSearchBound *given = &problem->bounds[bound_at];
    OsBound               *bound = &search->bounds[bound_at];

    NEXUS_PROGRAM_PRECONDITION(given->measure < search->measure_count, "search_create: a bound's measure is out of range");
    NEXUS_PROGRAM_PRECONDITION(given->kind == OSBK_AT_LEAST || given->kind == OSBK_AT_MOST, "search_create: unknown kind of bound");
    NEXUS_PROGRAM_PRECONDITION(nexus_real64_is_finite(given->value), "search_create: a bound is not finite");

    bound->measure = given->measure;
    bound->at_most = given->kind == OSBK_AT_MOST ? TRUE : FALSE;
    bound->value   = given->value;
  }
}

/*
Summary: whether the product over the roles of the ways to pick each role's items on its own is
  at most limit; out_ways is then that product.
*/
static boolean os_search_ways_within(const OrdoSearch *search, uint64 limit, uint64 *out_ways) {
  uint64 ways = 1U;
  uint32 i;
  uint32 role_at;

  *out_ways = 0U;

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

  *out_ways = ways;

  return ways <= limit ? TRUE : FALSE;
}

static void os_search_partial_create(const OrdoSearch *search, NexusDataArena *arena, OsPartial *partial) {
  partial->filled = (uint32 *)nexus_data_arena_allocate(arena, (uint_large)search->place_count * NEXUS_SIZEOF(uint32));
  partial->sums   = (int64 *)nexus_data_arena_allocate(arena, (uint_large)search->rule_count * NEXUS_SIZEOF(int64));
  partial->used   = (boolean *)nexus_data_arena_allocate(arena, (uint_large)search->item_count * NEXUS_SIZEOF(boolean));
}

/* Summary: room to remember the assemblies asked, no more than there are. */
static void os_search_seen_create(OrdoSearch *search, NexusDataArena *arena, uint64 ways) {
  uint32 capacity = OS_SEARCH_SEEN_PLACES / search->place_count;
  uint32 slots    = 2U;

  if (capacity > OS_SEARCH_SEEN_MAX) {
    capacity = OS_SEARCH_SEEN_MAX;
  }

  if (search->enumerate && ways < capacity) {
    capacity = (uint32)ways;
  }

  if (capacity == 0U) {
    capacity = 1U;
  }

  for (;;) {
    if (slots >= 2U * capacity) {
      break;
    }

    slots *= 2U;
  }

  search->seen_mask       = slots - 1U;
  search->seen_capacity   = capacity;
  search->seen_table      = (uint32 *)nexus_data_arena_allocate(arena, slots * NEXUS_SIZEOF(uint32));
  search->seen_assemblies = (uint32 *)nexus_data_arena_allocate(arena, (uint_large)capacity * search->place_count * NEXUS_SIZEOF(uint32));
}

OrdoSearch *ordo_search_create(NexusDataArena *arena, const OrdoSearchProblem *problem, const OrdoSearchSettings *settings) {
  OrdoSearchSettings chosen = {0};
  OrdoSearch        *search;
  uint64             ways = 0U;
  uint_large         slots;

  NEXUS_PROGRAM_PRECONDITION(arena != NULL, "search_create: arena is NULL");
  NEXUS_PROGRAM_PRECONDITION(problem != NULL, "search_create: problem is NULL");

  if (settings != NULL) {
    chosen = *settings;
  }

  /* Checked in every build: going on would answer a different question than the one asked. */
  NEXUS_PROGRAM_PRECONDITION_ALWAYS(chosen.spread >= 0.0 && nexus_real64_is_finite(chosen.spread), "search_create: spread is negative or not finite");
  NEXUS_PROGRAM_PRECONDITION_ALWAYS(problem->measure_count > 0U, "search_create: there is no measure");

  search                = (OrdoSearch *)nexus_data_arena_allocate(arena, NEXUS_SIZEOF(OrdoSearch));
  search->arena         = arena;
  search->item_count    = problem->item_count;
  search->measure_count = problem->measure_count;
  search->short_role    = ORDO_SEARCH_NONE;
  search->keep          = chosen.keep > 0U ? chosen.keep : 1U;
  search->difference    = chosen.difference > 0U ? chosen.difference : 1U;
  search->spread        = chosen.spread;
  search->random        = chosen.seed ^ OS_SEARCH_CLIMB_STREAM;
  search->marks         = (uint8 *)nexus_data_arena_allocate(arena, (uint_large)search->item_count * NEXUS_SIZEOF(uint8));

  os_search_roles_copy(search, arena, problem, chosen.seed);
  os_search_rules_copy(search, arena, problem);
  os_search_objectives_copy(search, arena, problem);
  os_search_bounds_copy(search, arena, problem);
  os_search_unmet_find(search, arena);
  search->blocked = (boolean *)nexus_data_arena_allocate(arena, (uint_large)search->rule_count * NEXUS_SIZEOF(boolean));

  search->enumerate = os_search_ways_within(search, chosen.exhaustive_limit > 0U ? chosen.exhaustive_limit : OS_SEARCH_EXHAUSTIVE_DEFAULT, &ways);
  search->exhausted = search->short_role != ORDO_SEARCH_NONE ? TRUE : FALSE;

  os_search_partial_create(search, arena, &search->walk);
  os_search_partial_create(search, arena, &search->fill);
  os_search_seen_create(search, arena, ways);

  search->cursors    = (uint32 *)nexus_data_arena_allocate(arena, (uint_large)search->place_count * NEXUS_SIZEOF(uint32));
  search->walk_ready = (uint32 *)nexus_data_arena_allocate(arena, (uint_large)search->place_count * NEXUS_SIZEOF(uint32));
  search->holes      = (uint32 *)nexus_data_arena_allocate(arena, (uint_large)search->place_count * NEXUS_SIZEOF(uint32));
  search->offsets    = (uint32 *)nexus_data_arena_allocate(arena, (uint_large)search->place_count * NEXUS_SIZEOF(uint32));
  search->tries      = (uint32 *)nexus_data_arena_allocate(arena, (uint_large)search->place_count * NEXUS_SIZEOF(uint32));
  search->built      = (uint32 *)nexus_data_arena_allocate(arena, (uint_large)search->place_count * NEXUS_SIZEOF(uint32));
  search->current    = (uint32 *)nexus_data_arena_allocate(arena, (uint_large)search->place_count * NEXUS_SIZEOF(uint32));
  search->batch      = (uint32 *)nexus_data_arena_allocate(arena, (uint_large)OS_SEARCH_BATCH_MAX * search->place_count * NEXUS_SIZEOF(uint32));

  search->current_measures = (real64 *)nexus_data_arena_allocate(arena, (uint_large)search->measure_count * NEXUS_SIZEOF(real64));

  search->kept_capacity = search->keep < OS_SEARCH_RESERVE_MIN / OS_SEARCH_RESERVE ? OS_SEARCH_RESERVE_MIN : search->keep * OS_SEARCH_RESERVE;
  search->kept_free     = search->kept_capacity;
  slots                 = (uint_large)search->kept_capacity + 1U;

  search->kept_order      = (uint32 *)nexus_data_arena_allocate(arena, slots * NEXUS_SIZEOF(uint32));
  search->kept_assemblies = (uint32 *)nexus_data_arena_allocate(arena, slots * search->place_count * NEXUS_SIZEOF(uint32));
  search->kept_measures   = (real64 *)nexus_data_arena_allocate(arena, slots * search->measure_count * NEXUS_SIZEOF(real64));
  search->kept_listed     = (boolean *)nexus_data_arena_allocate(arena, slots * NEXUS_SIZEOF(boolean));
  search->kept_updatable  = (boolean *)nexus_data_arena_allocate(arena, slots * NEXUS_SIZEOF(boolean));
  search->variances       = (real64 *)nexus_data_arena_allocate(arena, (uint_large)search->measure_count * NEXUS_SIZEOF(real64));
  search->listed          = (uint32 *)nexus_data_arena_allocate(arena, (uint_large)search->keep * NEXUS_SIZEOF(uint32));
  search->listed_before   = (uint32 *)nexus_data_arena_allocate(arena, (uint_large)search->keep * NEXUS_SIZEOF(uint32));

  return search;
}

/* -------------------------------------------------------------------------- */
/* FILLING PLACES                                                              */
/* -------------------------------------------------------------------------- */

static void os_search_partial_clear(const OrdoSearch *search, OsPartial *partial) {
  nexus_memory_bytes_clear(partial->sums, (uint_large)search->rule_count * NEXUS_SIZEOF(int64));
  nexus_memory_bytes_clear(partial->used, (uint_large)search->item_count * NEXUS_SIZEOF(boolean));
  partial->count = 0U;
}

/* Summary: counts item into partial, whatever the rules say. */
static void os_search_item_add(const OrdoSearch *search, OsPartial *partial, uint32 item) {
  uint32 rule_at;

  for (rule_at = 0U; rule_at < search->rule_count; rule_at++) {
    partial->sums[rule_at] += search->weights[((uint_large)item * search->rule_count) + rule_at];
  }

  partial->used[item] = TRUE;
  partial->count++;
}

static void os_search_item_drop(const OrdoSearch *search, OsPartial *partial, uint32 item) {
  uint32 rule_at;

  for (rule_at = 0U; rule_at < search->rule_count; rule_at++) {
    partial->sums[rule_at] -= search->weights[((uint_large)item * search->rule_count) + rule_at];
  }

  partial->used[item] = FALSE;
  partial->count--;
}

/* Summary: remembers that the rule stopped an attempt which had filled depth places. */
static void os_search_blocked_note(OrdoSearch *search, uint32 rule_at, uint32 depth) {
  if (depth > search->blocked_depth) {
    nexus_memory_bytes_clear(search->blocked, (uint_large)search->rule_count * NEXUS_SIZEOF(boolean));
    search->blocked_depth = depth;
  }

  if (depth == search->blocked_depth) {
    search->blocked[rule_at] = TRUE;
  }
}

/* Summary: counts item into one more place, unless some rule could then no longer be kept. */
static boolean os_search_item_take(OrdoSearch *search, OsPartial *partial, uint32 item) {
  const int32 *weights   = &search->weights[(uint_large)item * search->rule_count];
  int64        remaining = (int64)(search->place_count - partial->count - 1U);
  boolean      fits      = TRUE;
  uint32       rule_at;

  for (rule_at = 0U; rule_at < search->rule_count; rule_at++) {
    const OsRule *rule = &search->rules[rule_at];
    int64         sum  = partial->sums[rule_at] + weights[rule_at];

    if (sum + (remaining * rule->lowest_weight) > rule->maximum || sum + (remaining * rule->highest_weight) < rule->minimum) {
      fits = FALSE;

      if (!search->noting) {
        break;
      }

      os_search_blocked_note(search, rule_at, partial->count);
    }
  }

  if (fits) {
    os_search_item_add(search, partial, item);
  }

  return fits;
}

/* Summary: a number below bound. Its slight bias towards low numbers does not matter here. */
static uint32 os_search_random_below(OrdoSearch *search, uint32 bound) {
  return (uint32)(nexus_random_splitmix64_next(&search->random) % bound);
}

/*
Summary: fills the first hole_count places of holes in fill, whose other places are counted in.
Description: backtracks, trying each hole's items from a random one on. FALSE when no filling
  keeps the rules, or none was found within steps items.
*/
static boolean os_search_holes_fill(OrdoSearch *search, uint32 hole_count, uint32 steps) {
  OsPartial *fill = &search->fill;
  uint32     hole = 0U;
  uint32     rule_at;

  if (hole_count == 0U) {
    for (rule_at = 0U; rule_at < search->rule_count; rule_at++) {
      if (fill->sums[rule_at] < search->rules[rule_at].minimum || fill->sums[rule_at] > search->rules[rule_at].maximum) {
        return FALSE;
      }
    }

    return TRUE;
  }

  search->offsets[0] = 0U;
  search->tries[0]   = 0U;

  for (;;) {
    const OsRole *role = &search->roles[search->place_roles[search->holes[hole]]];
    uint32        item;

    if (search->tries[hole] == 0U) {
      search->offsets[hole] = os_search_random_below(search, role->item_count);
    }

    if (search->tries[hole] == role->item_count) {
      if (hole == 0U) {
        return FALSE;
      }

      hole--;
      os_search_item_drop(search, fill, fill->filled[search->holes[hole]]);
      continue;
    }

    if (steps == 0U) {
      return FALSE;
    }

    steps--;
    item = role->items[(search->offsets[hole] + search->tries[hole]++) % role->item_count];

    if (fill->used[item] || !os_search_item_take(search, fill, item)) {
      continue;
    }

    fill->filled[search->holes[hole]] = item;

    if (++hole == hole_count) {
      return TRUE;
    }

    search->tries[hole] = 0U;
  }
}

/* -------------------------------------------------------------------------- */
/* WALKING EVERY ASSEMBLY                                                      */
/* -------------------------------------------------------------------------- */

/* Summary: empties the last place the walk filled. */
static void os_search_place_empty(OrdoSearch *search) {
  os_search_item_drop(search, &search->walk, search->walk.filled[search->walk.count - 1U]);
}

/*
Summary: moves the walk to the next assembly that keeps every rule; FALSE when none is left.
Description: within a role the positions rise, so each set of items is met once per way of
  sharing it between the roles.
*/
static boolean os_search_walk_advance(OrdoSearch *search) {
  if (search->walk.count == search->place_count) {
    os_search_place_empty(search);
  }

  for (;;) {
    const OsRole *role     = &search->roles[search->place_roles[search->walk.count]];
    uint32        position = search->cursors[search->walk.count];
    uint32        left     = role->first + role->count - search->walk.count; /* places of the role still empty */
    uint32        item;

    if ((uint64)position + left > role->item_count) {
      if (search->walk.count == 0U) {
        return FALSE;
      }

      os_search_place_empty(search);
      continue;
    }

    item = role->items[position];
    search->cursors[search->walk.count]++;

    if (search->walk.used[item] || !os_search_item_take(search, &search->walk, item)) {
      continue;
    }

    search->walk.filled[search->walk.count - 1U] = item;

    if (search->walk.count == search->place_count) {
      return TRUE;
    }

    search->cursors[search->walk.count] = left > 1U ? position + 1U : 0U;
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

/* Summary: writes the places with the numbers of each role ascending. */
static void os_search_assembly_write(const OrdoSearch *search, const uint32 *places_filled, uint32 *out_assembly) {
  uint32 role_at;

  nexus_memory_bytes_copy(places_filled, out_assembly, (uint_large)search->place_count * NEXUS_SIZEOF(uint32));

  for (role_at = 0U; role_at < search->role_count; role_at++) {
    NexusDataArray places;

    places = nexus_data_array_view_create(&out_assembly[search->roles[role_at].first], NEXUS_SIZEOF(uint32), search->roles[role_at].count);
    nexus_data_array_sort(&places, os_search_item_compare, NULL);
  }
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

/* Summary: by how much value misses the bound: 0 or less when it meets it. */
static real64 os_search_bound_gap(const OsBound *bound, real64 value) {
  return bound->at_most ? value - bound->value : bound->value - value;
}

/*
Summary: how many bounds the measures miss; out_shortfall adds up by how much, each relative to
  the size of its bound's value, or absolute when that is 0.
*/
static uint32 os_search_missed_count(const OrdoSearch *search, const real64 *measures, real64 *out_shortfall) {
  uint32 missed = 0U;
  uint32 bound_at;

  *out_shortfall = 0.0;

  for (bound_at = 0U; bound_at < search->bound_count; bound_at++) {
    const OsBound *bound = &search->bounds[bound_at];
    real64         gap   = os_search_bound_gap(bound, measures[bound->measure]);
    real64         size  = bound->value < 0.0 ? -bound->value : bound->value;

    if (gap > 0.0) {
      *out_shortfall += size > 0.0 ? gap / size : gap;
      missed++;
    }
  }

  return missed;
}

/* Summary: whether the first assembly ranks above the second. */
static boolean os_search_ranks_above(const OrdoSearch *search, const uint32 *assembly, const real64 *measures, const uint32 *other,
                                     const real64 *other_measures) {
  real64 shortfall;
  real64 other_shortfall;
  uint32 missed;
  uint32 other_missed;
  uint32 objective_at;
  uint32 place;

  missed       = os_search_missed_count(search, measures, &shortfall);
  other_missed = os_search_missed_count(search, other_measures, &other_shortfall);

  if (missed != other_missed) {
    return missed < other_missed ? TRUE : FALSE;
  }

  if (shortfall < other_shortfall || shortfall > other_shortfall) {
    return shortfall < other_shortfall ? TRUE : FALSE;
  }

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

/* -------------------------------------------------------------------------- */
/* ASSEMBLIES ASKED                                                            */
/* -------------------------------------------------------------------------- */

/* Summary: the slot of the table that holds the assembly, else the empty one it would take. */
static uint32 os_search_seen_slot(const OrdoSearch *search, const uint32 *assembly) {
  uint_large size = (uint_large)search->place_count * NEXUS_SIZEOF(uint32);
  uint32     slot;

  slot = (uint32)nexus_hash_xxh3_64(assembly, size) & search->seen_mask;

  for (;;) {
    uint32 number = search->seen_table[slot];

    if (number == 0U || nexus_memory_bytes_equal(&search->seen_assemblies[(uint_large)(number - 1U) * search->place_count], assembly, size)) {
      break;
    }

    slot = (slot + 1U) & search->seen_mask;
  }

  return slot;
}

static boolean os_search_seen_holds(const OrdoSearch *search, const uint32 *assembly) {
  return search->seen_table[os_search_seen_slot(search, assembly)] != 0U ? TRUE : FALSE;
}

/*
Summary: remembers an assembly not remembered yet. When there is no room left, a search that
  never walks forgets the others; one that does has room for all the walk must skip.
*/
static void os_search_seen_add(OrdoSearch *search, const uint32 *assembly) {
  if (search->seen_count == search->seen_capacity) {
    if (search->enumerate) {
      return;
    }

    nexus_memory_bytes_clear(search->seen_table, ((uint_large)search->seen_mask + 1U) * NEXUS_SIZEOF(uint32));
    search->seen_count = 0U;
  }

  search->seen_table[os_search_seen_slot(search, assembly)] = search->seen_count + 1U;
  nexus_memory_bytes_copy(assembly, &search->seen_assemblies[(uint_large)search->seen_count * search->place_count],
                          (uint_large)search->place_count * NEXUS_SIZEOF(uint32));
  search->seen_count++;
}

/* Summary: advances the walk to an assembly not asked yet, and notes whether one is left. */
static void os_search_walk_find(OrdoSearch *search) {
  for (;;) {
    search->ready = os_search_walk_advance(search);

    if (!search->ready) {
      break;
    }

    os_search_assembly_write(search, search->walk.filled, search->walk_ready);

    if (!os_search_seen_holds(search, search->walk_ready)) {
      break;
    }
  }
}

/* -------------------------------------------------------------------------- */
/* CLIMBING                                                                    */
/* -------------------------------------------------------------------------- */

/*
Summary: writes a copy of base, which keeps every rule, with change_count places filled anew.
Description: with no base every place is filled. A single place takes another item than it held.
*/
static boolean os_search_neighbour(OrdoSearch *search, const uint32 *base, uint32 change_count, uint32 *out_assembly) {
  OsPartial *fill = &search->fill;
  uint32     place;
  uint32     hole;

  if (base == NULL || change_count > search->place_count) {
    change_count = search->place_count;
  }

  /* The holes are the start of a shuffle of the places. */
  for (place = 0U; place < search->place_count; place++) {
    search->holes[place] = place;
  }

  for (hole = 0U; hole < change_count; hole++) {
    uint32 other = hole + os_search_random_below(search, search->place_count - hole);

    place                = search->holes[other];
    search->holes[other] = search->holes[hole];
    search->holes[hole]  = place;
  }

  os_search_partial_clear(search, fill);

  for (hole = change_count; hole < search->place_count; hole++) {
    place               = search->holes[hole];
    fill->filled[place] = base[place];
    os_search_item_add(search, fill, base[place]);
  }

  if (base != NULL && change_count == 1U) {
    fill->used[base[search->holes[0]]] = TRUE;
  }

  if (!os_search_holes_fill(search, change_count, OS_SEARCH_FILL_STEPS)) {
    return FALSE;
  }

  os_search_assembly_write(search, fill->filled, out_assembly);

  return TRUE;
}

/*
Summary: writes a copy of base with the items of two places of different roles exchanged, which
  no rule sees; FALSE when the places picked may not exchange them.
*/
static boolean os_search_swap(OrdoSearch *search, const uint32 *base, uint32 *out_assembly) {
  uint32 *filled = search->fill.filled;
  uint32  first  = os_search_random_below(search, search->place_count);
  uint32  second = os_search_random_below(search, search->place_count);
  uint32  first_role;
  uint32  second_role;

  first_role  = search->place_roles[first];
  second_role = search->place_roles[second];

  if (first_role == second_role || !search->allowed[((uint_large)first_role * search->item_count) + base[second]] ||
      !search->allowed[((uint_large)second_role * search->item_count) + base[first]]) {
    return FALSE;
  }

  nexus_memory_bytes_copy(base, filled, (uint_large)search->place_count * NEXUS_SIZEOF(uint32));
  filled[first]  = base[second];
  filled[second] = base[first];
  os_search_assembly_write(search, filled, out_assembly);

  return TRUE;
}

/*
Summary: moves the climb to a disturbed copy of the best, not yet scored, so that the next
  scored assembly from batch_index on takes its place.
*/
static void os_search_climb_jump(OrdoSearch *search, const uint32 *best, uint32 batch_index) {
  if (os_search_neighbour(search, best, OS_SEARCH_DISTURB_PLACES, search->built)) {
    nexus_memory_bytes_copy(search->built, search->current, (uint_large)search->place_count * NEXUS_SIZEOF(uint32));
    search->current_scored = FALSE;
  }

  search->climb_from = batch_index;
  search->stale      = 0U;
}

/*
Summary: writes the next assembly of the climb, one not asked before; FALSE when it gives up.
Params: batch_index  the place in the batch it is for
*/
static boolean os_search_climb_next(OrdoSearch *search, uint32 *out_assembly, uint32 batch_index) {
  uint_large    size = (uint_large)search->place_count * NEXUS_SIZEOF(uint32);
  const uint32 *best = NULL;
  uint32        attempt;

  if (search->kept_count > 0U) {
    best = &search->kept_assemblies[(uint_large)search->kept_order[0] * search->place_count];
  }

  if (search->restart && best != NULL) {
    os_search_climb_jump(search, best, batch_index);
    search->restart = FALSE;
  }

  for (attempt = 0U; attempt < OS_SEARCH_TRIES; attempt++) {
    boolean built;

    /* Every change to the current one that turns up has been asked: move on. */
    if (attempt == OS_SEARCH_NEAR_TRIES && best != NULL && search->current_scored) {
      os_search_climb_jump(search, best, batch_index);
    }

    if (!search->has_current || attempt >= OS_SEARCH_DISTURBED_TRIES) {
      built = os_search_neighbour(search, NULL, search->place_count, out_assembly);
    } else if (attempt >= OS_SEARCH_NEAR_TRIES) {
      built = os_search_neighbour(search, best != NULL ? best : search->current, OS_SEARCH_DISTURB_PLACES, out_assembly);
    } else if (os_search_random_below(search, 20U) == 0U) {
      built = os_search_swap(search, search->current, out_assembly);
    } else {
      built = os_search_neighbour(search, search->current, os_search_random_below(search, 4U) == 0U ? 2U : 1U, out_assembly);
    }

    if (!built) {
      continue;
    }

    if (!search->has_current) {
      nexus_memory_bytes_copy(out_assembly, search->current, size);
      search->has_current = TRUE;
    }

    if (!os_search_seen_holds(search, out_assembly)) {
      return TRUE;
    }
  }

  return FALSE;
}

/* Summary: moves the climb to a scored assembly that ranks above its current one. */
static void os_search_climb_offer(OrdoSearch *search, const uint32 *assembly, const real64 *measures) {
  if (search->current_scored && !os_search_ranks_above(search, assembly, measures, search->current, search->current_measures)) {
    search->stale++;

    return;
  }

  nexus_memory_bytes_copy(assembly, search->current, (uint_large)search->place_count * NEXUS_SIZEOF(uint32));
  nexus_memory_bytes_copy(measures, search->current_measures, (uint_large)search->measure_count * NEXUS_SIZEOF(real64));
  search->has_current    = TRUE;
  search->current_scored = TRUE;
  search->stale          = 0U;
}

/* -------------------------------------------------------------------------- */
/* STARTS AND ASKING                                                           */
/* -------------------------------------------------------------------------- */

boolean ordo_search_start_add(OrdoSearch *search, const uint32 *assembly) {
  OsPartial *fill;
  OsStart   *start;
  uint32     hole_count = 0U;
  uint32     place;

  NEXUS_PROGRAM_PRECONDITION(search != NULL, "search_start_add: search is NULL");
  NEXUS_PROGRAM_PRECONDITION(assembly != NULL, "search_start_add: assembly is NULL");

  fill           = &search->fill;
  search->noting = FALSE; /* what stops a start may be its own items */
  os_search_partial_clear(search, fill);

  for (place = 0U; place < search->place_count; place++) {
    uint32 item = assembly[place];

    if (item == ORDO_SEARCH_NONE) {
      search->holes[hole_count++] = place;
      continue;
    }

    NEXUS_PROGRAM_PRECONDITION(item < search->item_count, "search_start_add: an item number is out of range");

    if (fill->used[item] || !search->allowed[((uint_large)search->place_roles[place] * search->item_count) + item]) {
      return FALSE;
    }

    fill->filled[place] = item;
    os_search_item_add(search, fill, item);
  }

  if (search->short_role != ORDO_SEARCH_NONE || !os_search_holes_fill(search, hole_count, OS_SEARCH_START_STEPS)) {
    return FALSE;
  }

  start           = (OsStart *)nexus_data_arena_allocate(search->arena, NEXUS_SIZEOF(OsStart));
  start->assembly = (uint32 *)nexus_data_arena_allocate(search->arena, (uint_large)search->place_count * NEXUS_SIZEOF(uint32));
  os_search_assembly_write(search, fill->filled, start->assembly);

  if (search->first_start == NULL) {
    search->first_start = start;
  } else {
    search->last_start->next = start;
  }

  search->last_start = start;

  return TRUE;
}

uint32 ordo_search_ask(OrdoSearch *search, uint32 *out_assemblies, uint32 capacity) {
  boolean started = FALSE;
  uint32  count   = 0U;

  NEXUS_PROGRAM_PRECONDITION(search != NULL, "search_ask: search is NULL");
  NEXUS_PROGRAM_PRECONDITION(out_assemblies != NULL, "search_ask: out_assemblies is NULL");
  NEXUS_PROGRAM_PRECONDITION(capacity > 0U, "search_ask: capacity is 0");
  NEXUS_PROGRAM_PRECONDITION(search->pending == 0U, "search_ask: the last batch was not told");

  search->noting = search->seen_count == 0U && search->scored == 0U ? TRUE : FALSE;

  /* The walk stays one ahead, so that the batch that ends it is known to be the last. */
  if (search->enumerate && !search->primed && !search->exhausted) {
    os_search_walk_find(search);
    search->primed    = TRUE;
    search->exhausted = search->ready ? FALSE : TRUE;
  }

  if (capacity > OS_SEARCH_BATCH_MAX) {
    capacity = OS_SEARCH_BATCH_MAX;
  }

  search->climb_from = 0U;

  for (;;) {
    uint32 *next;
    boolean full;

    if (count == capacity || search->exhausted) {
      break;
    }

    next = &search->batch[(uint_large)count * search->place_count];
    full = search->enumerate && search->seen_count == search->seen_capacity ? TRUE : FALSE;

    if (search->first_start != NULL && !search->walking && !full) {
      const uint32 *start = search->first_start->assembly;

      search->first_start = search->first_start->next;

      if (os_search_seen_holds(search, start)) {
        continue;
      }

      nexus_memory_bytes_copy(start, next, (uint_large)search->place_count * NEXUS_SIZEOF(uint32));
      started         = TRUE;
      search->stopped = FALSE; /* the climb may find more from here */
    } else if (search->stopped || (started && !search->current_scored)) {
      /* The climb sets out from the best start, so it waits for their scores. */
      break;
    } else if (search->walking) {
      nexus_memory_bytes_copy(search->walk_ready, next, (uint_large)search->place_count * NEXUS_SIZEOF(uint32));
      os_search_walk_find(search);
      search->exhausted = search->ready ? FALSE : TRUE;
      count++;
      continue;
    } else if (full || !os_search_climb_next(search, next, count)) {
      if (search->enumerate) {
        search->walking = TRUE;
      } else {
        search->stopped = TRUE;
      }

      continue;
    }

    count++;
    os_search_seen_add(search, next);

    /* The walk may have been about to ask the same one. */
    if (search->enumerate && os_search_seen_holds(search, search->walk_ready)) {
      os_search_walk_find(search);
      search->exhausted = search->ready ? FALSE : TRUE;
    }
  }

  nexus_memory_bytes_copy(search->batch, out_assemblies, (uint_large)count * search->place_count * NEXUS_SIZEOF(uint32));
  search->pending = count;

  return count;
}

/* -------------------------------------------------------------------------- */
/* RESULTS KEPT                                                                */
/* -------------------------------------------------------------------------- */

static uint32 *os_search_kept_assembly(const OrdoSearch *search, uint32 slot) {
  return &search->kept_assemblies[(uint_large)slot * search->place_count];
}

static real64 *os_search_kept_measures(const OrdoSearch *search, uint32 slot) {
  return &search->kept_measures[(uint_large)slot * search->measure_count];
}

/* Summary: whether the held assembly in slot ranks below this one. */
static boolean os_search_beats(const OrdoSearch *search, const uint32 *assembly, const real64 *measures, uint32 slot) {
  return os_search_ranks_above(search, assembly, measures, os_search_kept_assembly(search, slot), os_search_kept_measures(search, slot));
}

/*
Summary: whether the assembly may be listed under the first above_count listed ones: it holds at
  least difference items that each of them lacks, or some measure of it stands spread standard
  deviations from that of each.
*/
static boolean os_search_stands_apart(OrdoSearch *search, const uint32 *assembly, const real64 *measures, uint32 above_count) {
  boolean apart = TRUE;
  uint32  above;
  uint32  place;
  uint32  m;

  for (place = 0U; place < search->place_count; place++) {
    search->marks[assembly[place]] = 1U;
  }

  /* Both hold as many items, so what one above has and this lacks counts either way. */
  for (above = 0U; above < above_count && apart; above++) {
    const uint32 *other  = os_search_kept_assembly(search, search->listed[above]);
    uint32        others = 0U;

    for (place = 0U; place < search->place_count; place++) {
      others += search->marks[other[place]] == 0U ? 1U : 0U;
    }

    apart = others >= search->difference ? TRUE : FALSE;
  }

  for (place = 0U; place < search->place_count; place++) {
    search->marks[assembly[place]] = 0U;
  }

  /* Squares compared, so that no root is needed. */
  for (m = 0U; m < search->measure_count && !apart && search->spread > 0.0; m++) {
    real64 least = search->spread * search->spread * search->variances[m];

    if (search->variances[m] <= 0.0) {
      continue;
    }

    for (above = 0U; above < above_count; above++) {
      real64 gap = measures[m] - os_search_kept_measures(search, search->listed[above])[m];

      if (gap * gap < least) {
        break;
      }
    }

    apart = above == above_count ? TRUE : FALSE;
  }

  return apart;
}

static void os_search_variances_update(OrdoSearch *search) {
  uint32 rank;
  uint32 m;

  for (m = 0U; m < search->measure_count; m++) {
    real64 mean    = 0.0;
    real64 squares = 0.0;

    for (rank = 0U; rank < search->kept_count; rank++) {
      mean += os_search_kept_measures(search, search->kept_order[rank])[m] / (real64)search->kept_count;
    }

    for (rank = 0U; rank < search->kept_count; rank++) {
      real64 gap = os_search_kept_measures(search, search->kept_order[rank])[m] - mean;

      squares += gap * gap;
    }

    search->variances[m] = squares / (real64)search->kept_count;
  }
}

/* Summary: chooses the results among the assemblies held, from the best down. */
static void os_search_list(OrdoSearch *search) {
  real64  shortfall;
  boolean met_only = FALSE;
  uint32  rank;

  if (search->spread > 0.0) {
    os_search_variances_update(search);
  }

  for (rank = 0U; rank < search->kept_count; rank++) {
    search->kept_listed[search->kept_order[rank]] = FALSE;
  }

  search->listed_count = 0U;

  for (rank = 0U; rank < search->kept_count && search->listed_count < search->keep; rank++) {
    uint32        slot     = search->kept_order[rank];
    const real64 *measures = os_search_kept_measures(search, slot);

    /* Once the best meets every bound, only those that do are listed; they rank first. */
    if (met_only && os_search_missed_count(search, measures, &shortfall) > 0U) {
      break;
    }

    if (!os_search_stands_apart(search, os_search_kept_assembly(search, slot), measures, search->listed_count)) {
      continue;
    }

    if (search->listed_count == 0U) {
      met_only = os_search_missed_count(search, measures, &shortfall) == 0U ? TRUE : FALSE;
    }

    search->listed[search->listed_count++] = slot;
    search->kept_listed[slot]              = TRUE;
  }
}

/* Summary: puts slot, not in the order, at its rank among the others held. */
static void os_search_kept_place(OrdoSearch *search, uint32 slot) {
  uint32 rank;

  for (rank = search->kept_count; rank > 0U; rank--) {
    if (!os_search_beats(search, os_search_kept_assembly(search, slot), os_search_kept_measures(search, slot), search->kept_order[rank - 1U])) {
      break;
    }

    search->kept_order[rank] = search->kept_order[rank - 1U];
  }

  search->kept_order[rank] = slot;
  search->kept_count++;
}

static void os_search_kept_take(OrdoSearch *search, uint32 rank) {
  for (; rank + 1U < search->kept_count; rank++) {
    search->kept_order[rank] = search->kept_order[rank + 1U];
  }

  search->kept_count--;
}

/* Summary: the rank of the held assembly equal to this one, or kept_count. */
static uint32 os_search_kept_find(const OrdoSearch *search, const uint32 *assembly) {
  uint_large size = (uint_large)search->place_count * NEXUS_SIZEOF(uint32);
  uint32     rank;

  for (rank = 0U; rank < search->kept_count; rank++) {
    if (nexus_memory_bytes_equal(os_search_kept_assembly(search, search->kept_order[rank]), assembly, size)) {
      break;
    }
  }

  return rank;
}

/*
Summary: whether a new assembly could neither be listed nor stand by, which most cannot once as
  many as there is room for are held. Saves listing anew for each.
*/
static boolean os_search_is_passed_over(OrdoSearch *search, const uint32 *assembly, const real64 *measures) {
  real64 shortfall;
  uint32 above;
  uint32 rank;

  if (search->kept_count < search->kept_capacity) {
    return FALSE;
  }

  for (rank = search->kept_count; rank > 0U; rank--) {
    if (!search->kept_listed[search->kept_order[rank - 1U]]) {
      break;
    }
  }

  if (rank == 0U || os_search_beats(search, assembly, measures, search->kept_order[rank - 1U])) {
    return FALSE;
  }

  for (above = 0U; above < search->listed_count; above++) {
    if (os_search_beats(search, assembly, measures, search->listed[above])) {
      break;
    }
  }

  if (above == search->keep) {
    return TRUE;
  }

  if (above > 0U && os_search_missed_count(search, measures, &shortfall) > 0U &&
      os_search_missed_count(search, os_search_kept_measures(search, search->listed[0]), &shortfall) == 0U) {
    return TRUE;
  }

  return os_search_stands_apart(search, assembly, measures, above) ? FALSE : TRUE;
}

/* Summary: holds a scored assembly if there is a use for it; TRUE when the results changed. */
static boolean os_search_offer(OrdoSearch *search, const uint32 *assembly, const real64 *measures) {
  uint32  slot;
  uint32  rank;
  uint32  before_count;
  boolean changed;

  if (os_search_is_passed_over(search, assembly, measures) || os_search_kept_find(search, assembly) < search->kept_count) {
    return FALSE;
  }

  before_count = search->listed_count;
  nexus_memory_bytes_copy(search->listed, search->listed_before, (uint_large)before_count * NEXUS_SIZEOF(uint32));

  slot = search->kept_count < search->kept_capacity ? search->kept_count : search->kept_free;
  nexus_memory_bytes_copy(assembly, os_search_kept_assembly(search, slot), (uint_large)search->place_count * NEXUS_SIZEOF(uint32));
  nexus_memory_bytes_copy(measures, os_search_kept_measures(search, slot), (uint_large)search->measure_count * NEXUS_SIZEOF(real64));
  search->kept_updatable[slot] = FALSE;

  os_search_kept_place(search, slot);
  os_search_list(search);

  changed = search->listed_count != before_count ||
                    !nexus_memory_bytes_equal(search->listed, search->listed_before, (uint_large)before_count * NEXUS_SIZEOF(uint32))
                ? TRUE
                : FALSE;

  /* One too many: the worst that is not listed goes. */
  if (search->kept_count > search->kept_capacity) {
    for (rank = search->kept_count - 1U; rank > 0U; rank--) {
      if (!search->kept_listed[search->kept_order[rank]]) {
        break;
      }
    }

    search->kept_free = search->kept_order[rank];
    os_search_kept_take(search, rank);
  }

  return changed;
}

boolean ordo_search_measures_update(OrdoSearch *search, const uint32 *assembly, const real64 *measures) {
  uint32 rank;
  uint32 slot;
  uint32 m;

  NEXUS_PROGRAM_PRECONDITION(search != NULL, "search_measures_update: search is NULL");
  NEXUS_PROGRAM_PRECONDITION(assembly != NULL, "search_measures_update: assembly is NULL");
  NEXUS_PROGRAM_PRECONDITION(measures != NULL, "search_measures_update: measures is NULL");

  for (m = 0U; m < search->measure_count; m++) {
    NEXUS_PROGRAM_PRECONDITION(nexus_real64_is_finite(measures[m]), "search_measures_update: a measure is not finite");
  }

  os_search_assembly_write(search, assembly, search->built);
  rank = os_search_kept_find(search, search->built);

  if (rank == search->kept_count || !search->kept_updatable[search->kept_order[rank]]) {
    return FALSE;
  }

  slot = search->kept_order[rank];
  os_search_kept_take(search, rank);
  nexus_memory_bytes_copy(measures, os_search_kept_measures(search, slot), (uint_large)search->measure_count * NEXUS_SIZEOF(real64));
  os_search_kept_place(search, slot);
  os_search_list(search);

  for (rank = 0U; rank < search->listed_count; rank++) {
    search->kept_updatable[search->listed[rank]] = TRUE;
  }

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
      NEXUS_PROGRAM_PRECONDITION(nexus_real64_is_finite(mine[m]), "search_tell: a measure is not finite");
    }

    if (os_search_offer(search, &search->batch[(uint_large)i * search->place_count], mine)) {
      changed = TRUE;
    }

    if (i >= search->climb_from) {
      os_search_climb_offer(search, &search->batch[(uint_large)i * search->place_count], mine);
    }
  }

  if (search->stale >= OS_SEARCH_STALE_MAX) {
    search->restart = TRUE;
  }

  /* What can be updated from here on: the results as they are now. */
  for (i = 0U; i < search->kept_count; i++) {
    search->kept_updatable[search->kept_order[i]] = search->kept_listed[search->kept_order[i]];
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
  boolean          *missed;
  real64            shortfall;
  uint32           *broken;

  uint32 rank;
  uint32 bound_at;
  uint32 rule_at;

  NEXUS_PROGRAM_PRECONDITION(arena != NULL, "search_results_get: arena is NULL");
  NEXUS_PROGRAM_PRECONDITION(search != NULL, "search_results_get: search is NULL");

  nexus_memory_object_clear(results);
  assemblies = (uint32 *)nexus_data_arena_allocate(arena, (uint_large)search->listed_count * search->place_count * NEXUS_SIZEOF(uint32));
  measures   = (real64 *)nexus_data_arena_allocate(arena, (uint_large)search->listed_count * search->measure_count * NEXUS_SIZEOF(real64));
  missed     = (boolean *)nexus_data_arena_allocate(arena, (uint_large)search->listed_count * search->bound_count * NEXUS_SIZEOF(boolean));

  for (rank = 0U; rank < search->listed_count; rank++) {
    uint32        slot   = search->listed[rank];
    const real64 *scored = os_search_kept_measures(search, slot);

    nexus_memory_bytes_copy(os_search_kept_assembly(search, slot), &assemblies[(uint_large)rank * search->place_count],
                            (uint_large)search->place_count * NEXUS_SIZEOF(uint32));
    nexus_memory_bytes_copy(scored, &measures[(uint_large)rank * search->measure_count], (uint_large)search->measure_count * NEXUS_SIZEOF(real64));

    for (bound_at = 0U; bound_at < search->bound_count; bound_at++) {
      const OsBound *bound = &search->bounds[bound_at];

      missed[((uint_large)rank * search->bound_count) + bound_at] = os_search_bound_gap(bound, scored[bound->measure]) > 0.0 ? TRUE : FALSE;
    }
  }

  results.complete    = search->exhausted && search->pending == 0U ? TRUE : FALSE;
  results.count       = search->listed_count;
  results.place_count = search->place_count;
  results.assemblies  = assemblies;
  results.measures    = measures;
  results.missed      = missed;
  results.scored      = search->scored;
  results.short_role  = search->short_role;

  if (results.count == 0U) {
    results.status = results.complete ? OSST_IMPOSSIBLE : OSST_NONE_FOUND;
  } else {
    results.status = os_search_missed_count(search, measures, &shortfall) == 0U ? OSST_FOUND : OSST_CLOSEST;
  }

  broken               = (uint32 *)nexus_data_arena_allocate(arena, (uint_large)search->rule_count * NEXUS_SIZEOF(uint32));
  results.broken_rules = broken;

  if (results.status == OSST_IMPOSSIBLE && search->unmet_rule != ORDO_SEARCH_NONE) {
    broken[results.broken_rule_count++] = search->unmet_rule;
  }

  /* Nothing handed out, waiting or about to be, keeps the rules: say which stood in the way. */
  if (results.status == OSST_NONE_FOUND && search->seen_count == 0U && search->pending == 0U && !search->ready) {
    for (rule_at = 0U; rule_at < search->rule_count; rule_at++) {
      if (search->blocked[rule_at]) {
        broken[results.broken_rule_count++] = rule_at;
      }
    }
  }

  return results;
}
