#include <nexus.h>

#include "./o_internal.h"

/*
The literals follow the struct. The first two are watched, and next[w] continues the watch list
of literal w.
*/
typedef struct OClause {
  struct OClause *next[2];
  uint32          size;
  uint32          resume;  /* where the last search for a new watch ended */
  struct OClause *earlier; /* learned clauses only: the one learned before */
  boolean         learned;
} OClause;

/* Conflicts before the first restart, multiplied along the Luby sequence 1 1 2 1 1 2 4. */
#define O_SEARCH_RESTART_UNIT 64U
/*
Learned clauses are thinned at a restart once there are this many; the number then grows by the
step below.
*/
#define O_SEARCH_LEARNED_CAPACITY 4000U
#define O_SEARCH_LEARNED_STEP     1000U
/* A learned clause this short is never dropped. */
#define O_SEARCH_SHORT_CLAUSE 8U
/*
A run with a longer order gives up once it has assigned this many values per variable: its dead
ends cost too much.
*/
#define O_SEARCH_ORDER_PASSES 16U

struct OSearch {
  NexusDataArena *arena;
  NexusDataArena  learned_arena; /* apart, so that thinning can give the memory back */
  OClause        *latest;        /* the learned clauses, newest first */
  uint32          learned_count;
  uint32          learned_capacity;

  OClause   **watches;      /* one per literal: the clauses watching it */
  OClause   **reasons;      /* one per variable: the clause that implied it, NULL for decisions and units */
  int32      *values;       /* one per variable: 1, -1 or 0 */
  uint32     *levels;       /* one per variable with a value: how many decisions it depends on */
  uint32     *trail;        /* the true literals, oldest first */
  uint32     *level_starts; /* one per level: where its decision is in the trail */
  uint_large *order_starts; /* one per level: how far the run's order had got at its decision */

  uint32  *older;  /* one per variable: the next in the decision queue, towards its end */
  uint32  *newer;  /* one per variable: the next in the decision queue, towards its front */
  uint64  *stamps; /* one per variable: when it was last put at the front */
  boolean *phases; /* one per variable: the value it last had */

  uint32  *buffer; /* the clause being built */
  boolean *seen;   /* one per variable, clear between uses */

  uint_large ordered; /* every variable of the run's order before this one has a value */

  uint64 steps;
  uint64 assignments; /* values given, over all runs */

  uint32 variable_count;
  uint32 trail_count;
  uint32 propagated; /* trail literals whose consequences have been followed */
  uint32 level;

  uint32  front;  /* the queue's front */
  uint32  cursor; /* every variable in front of it has a value */
  uint64  clock;
  uint64  conflicts_left; /* before the next restart */
  uint64  luby_u;         /* the state of Knuth's generator of the Luby sequence */
  uint64  luby_v;
  boolean impossible;
};

OSearch *o_search_create(NexusDataArena *arena, uint32 variable_count) {
  const uint_large count = (uint_large)variable_count + 1U;
  OSearch         *search;
  uint32           i;

  search = (OSearch *)nexus_data_arena_allocate(arena, NEXUS_SIZEOF(*search));

  search->arena            = arena;
  search->learned_capacity = O_SEARCH_LEARNED_CAPACITY;
  nexus_data_arena_initialize(&search->learned_arena);
  search->variable_count = variable_count;
  search->watches        = (OClause **)nexus_data_arena_allocate(arena, 2U * count * NEXUS_SIZEOF(OClause *));
  search->reasons        = (OClause **)nexus_data_arena_allocate(arena, count * NEXUS_SIZEOF(OClause *));
  search->values         = (int32 *)nexus_data_arena_allocate(arena, count * NEXUS_SIZEOF(int32));
  search->levels         = (uint32 *)nexus_data_arena_allocate(arena, count * NEXUS_SIZEOF(uint32));
  search->trail          = (uint32 *)nexus_data_arena_allocate(arena, count * NEXUS_SIZEOF(uint32));
  search->level_starts   = (uint32 *)nexus_data_arena_allocate(arena, count * NEXUS_SIZEOF(uint32));
  search->order_starts   = (uint_large *)nexus_data_arena_allocate(arena, count * NEXUS_SIZEOF(uint_large));
  search->older          = (uint32 *)nexus_data_arena_allocate(arena, count * NEXUS_SIZEOF(uint32));
  search->newer          = (uint32 *)nexus_data_arena_allocate(arena, count * NEXUS_SIZEOF(uint32));
  search->stamps         = (uint64 *)nexus_data_arena_allocate(arena, count * NEXUS_SIZEOF(uint64));
  search->phases         = (boolean *)nexus_data_arena_allocate(arena, count * NEXUS_SIZEOF(boolean));
  search->buffer         = (uint32 *)nexus_data_arena_allocate(arena, count * NEXUS_SIZEOF(uint32));
  search->seen           = (boolean *)nexus_data_arena_allocate(arena, count * NEXUS_SIZEOF(boolean));
  search->front          = O_VARIABLE_NONE;

  /* Each goes in front of the one before: the highest number is decided first. */
  for (i = 0U; i < variable_count; i++) {
    search->newer[i]  = O_VARIABLE_NONE;
    search->older[i]  = search->front;
    search->stamps[i] = ++search->clock;

    if (search->front != O_VARIABLE_NONE) {
      search->newer[search->front] = i;
    }

    search->front = i;
  }

  search->cursor         = search->front;
  search->conflicts_left = O_SEARCH_RESTART_UNIT;
  search->luby_u         = 1U;
  search->luby_v         = 1U;

  return search;
}

int32 o_search_value_get(const OSearch *search, uint32 literal) {
  const int32 value = search->values[literal >> 1U];

  return (literal & 1U) != 0U ? -value : value;
}

int32 o_search_root_value_get(const OSearch *search, uint32 literal) {
  if (search->levels[literal >> 1U] != 0U) {
    return 0;
  }

  return o_search_value_get(search, literal);
}

uint64 o_search_steps_get(const OSearch *search) {
  return search->steps;
}

static void o_search_assign(OSearch *search, uint32 literal, OClause *reason) {
  const uint32 variable = literal >> 1U;

  search->values[variable]             = (literal & 1U) != 0U ? -1 : 1;
  search->levels[variable]             = search->level;
  search->reasons[variable]            = reason;
  search->trail[search->trail_count++] = literal;
  search->assignments++;
}

/* Summary: stores a clause of two or more literals and watches the first two. */
static OClause *o_search_clause_store(OSearch *search, NexusDataArena *arena, const uint32 *literals, uint32 count) {
  OClause *clause;
  uint32  *stored;
  uint32   watch;
  uint32   i;

  clause         = (OClause *)nexus_data_arena_allocate(arena, NEXUS_SIZEOF(*clause) + ((uint_large)count * NEXUS_SIZEOF(uint32)));
  clause->size   = count;
  clause->resume = 2U;
  stored         = (uint32 *)(clause + 1);

  for (i = 0U; i < count; i++) {
    stored[i] = literals[i];
  }

  for (watch = 0U; watch < 2U; watch++) {
    clause->next[watch]            = search->watches[stored[watch]];
    search->watches[stored[watch]] = clause;
  }

  return clause;
}

static OClause *o_search_learned_store(OSearch *search, NexusDataArena *arena, const uint32 *literals, uint32 count) {
  OClause *clause = o_search_clause_store(search, arena, literals, count);

  clause->learned = TRUE;
  clause->earlier = search->latest;
  search->latest  = clause;
  search->learned_count++;

  return clause;
}

/* Summary: at level 0, drops the older half of the learned clauses that are long. */
static void o_search_learned_thin(OSearch *search) {
  /*
  Every learned clause follows from the others, so dropping one changes no answer. No reason is
  read again for a value at level 0, so none has to be kept for one.
  */

  NexusDataArena next;
  OClause      **kept;
  OClause       *clause;
  uint32         kept_count = 0U;
  uint32         seen_count = 0U;
  uint32         i;

  nexus_data_arena_initialize(&next);
  kept = (OClause **)nexus_data_arena_allocate(&next, (uint_large)search->learned_count * NEXUS_SIZEOF(OClause *));

  for (i = 0U; i < 2U * search->variable_count; i++) {
    OClause **link = &search->watches[i];

    for (;;) {
      uint32 watch;

      if (*link == NULL) {
        break;
      }

      watch = ((const uint32 *)(*link + 1))[0] == i ? 0U : 1U;

      if ((*link)->learned) {
        *link = (*link)->next[watch];
      } else {
        link = &(*link)->next[watch];
      }
    }
  }

  for (clause = search->latest; clause != NULL; clause = clause->earlier, seen_count++) {
    if (clause->size <= O_SEARCH_SHORT_CLAUSE || seen_count < search->learned_count / 2U) {
      kept[kept_count++] = clause;
    }
  }

  search->latest        = NULL;
  search->learned_count = 0U;

  for (i = kept_count; i > 0U; i--) {
    (void)o_search_learned_store(search, &next, (const uint32 *)(kept[i - 1U] + 1), kept[i - 1U]->size);
  }

  for (i = 0U; i < search->trail_count; i++) {
    search->reasons[search->trail[i] >> 1U] = NULL;
  }

  nexus_data_arena_release(&search->learned_arena);
  search->learned_arena = next;
  search->learned_capacity += O_SEARCH_LEARNED_STEP;
}

void o_search_destroy(OSearch *search) {
  nexus_data_arena_release(&search->learned_arena);
}

void o_search_clause_add(OSearch *search, const uint32 *literals, uint32 count) {
  boolean tautology = FALSE;
  uint32  kept      = 0U;
  uint32  i;
  uint32  j;

  for (i = 0U; i < count && !tautology; i++) {
    const uint32 variable = literals[i] >> 1U;

    if (!search->seen[variable]) {
      search->seen[variable] = TRUE;
      search->buffer[kept++] = literals[i];
      continue;
    }

    for (j = 0U; j < kept; j++) {
      tautology = tautology || search->buffer[j] == (literals[i] ^ 1U) ? TRUE : FALSE;
    }
  }

  for (i = 0U; i < kept; i++) {
    search->seen[search->buffer[i] >> 1U] = FALSE;
  }

  if (tautology) {
    return;
  }

  if (kept > 1U) {
    (void)o_search_clause_store(search, search->arena, search->buffer, kept);

    return;
  }

  /* Units are only queued here: they are propagated once every clause is watched. */
  if (kept == 0U || o_search_value_get(search, search->buffer[0]) < 0) {
    search->impossible = TRUE;
  } else if (o_search_value_get(search, search->buffer[0]) == 0) {
    o_search_assign(search, search->buffer[0], NULL);
  }
}

/* Summary: follows the queued literals. Returns a clause with every literal false, or NULL. */
static OClause *o_search_propagate(OSearch *search) {
  for (;;) {
    uint32    falsified;
    OClause **link;

    if (search->propagated >= search->trail_count) {
      break;
    }

    falsified = search->trail[search->propagated++] ^ 1U;
    link      = &search->watches[falsified];

    for (;;) {
      OClause *clause;
      uint32  *literals;
      uint32   watch;
      uint32   other;
      uint32   step;
      uint32   k;

      if (*link == NULL) {
        break;
      }

      clause   = *link;
      literals = (uint32 *)(clause + 1);
      watch    = literals[0] == falsified ? 0U : 1U;
      other    = literals[1U - watch];

      if (o_search_value_get(search, other) > 0) {
        link = &clause->next[watch];
        continue;
      }

      k = clause->resume;

      for (step = 2U; step < clause->size && o_search_value_get(search, literals[k]) < 0; step++) {
        k = k + 1U == clause->size ? 2U : k + 1U;
      }

      if (step < clause->size) {
        /* Watch another literal instead: move the clause to that literal's list. */
        clause->resume  = k;
        literals[watch] = literals[k];
        literals[k]     = falsified;

        *link                            = clause->next[watch];
        clause->next[watch]              = search->watches[literals[watch]];
        search->watches[literals[watch]] = clause;
        continue;
      }

      if (o_search_value_get(search, other) < 0) {
        return clause;
      }

      o_search_assign(search, other, clause);
      link = &clause->next[watch];
    }
  }

  return NULL;
}

/* Summary: takes back every decision above level, with all that followed from it. */
static void o_search_backtrack(OSearch *search, uint32 level) {
  if (search->level <= level) {
    return;
  }

  search->ordered = search->order_starts[level + 1U];

  for (;;) {
    uint32 variable;

    if (search->trail_count <= search->level_starts[level + 1U]) {
      break;
    }

    variable = search->trail[--search->trail_count] >> 1U;

    search->phases[variable] = search->values[variable] > 0 ? TRUE : FALSE;
    search->values[variable] = 0;
    search->levels[variable] = 0U;

    if (search->cursor == O_VARIABLE_NONE || search->stamps[variable] > search->stamps[search->cursor]) {
      search->cursor = variable;
    }
  }

  search->propagated = search->trail_count;
  search->level      = level;
}

/* Summary: puts a variable at the front of the decision queue. */
static void o_search_bump(OSearch *search, uint32 variable) {
  if (variable != search->front) {
    const uint32 older = search->older[variable];
    const uint32 newer = search->newer[variable];

    search->older[newer] = older;

    if (older != O_VARIABLE_NONE) {
      search->newer[older] = newer;
    }

    if (search->cursor == variable) {
      search->cursor = older != O_VARIABLE_NONE ? older : newer;
    }

    search->older[variable]      = search->front;
    search->newer[variable]      = O_VARIABLE_NONE;
    search->newer[search->front] = variable;
    search->front                = variable;
  }

  search->stamps[variable] = ++search->clock;

  if (search->values[variable] == 0) {
    search->cursor = variable;
  }
}

/* Summary: learns a clause from a conflict above level 0, goes back and asserts it. */
static void o_search_learn(OSearch *search, OClause *conflict) {
  /*
  Resolves the conflict against the reasons of the current level until one literal of that level
  is left (the first unique implication point). The learned clause follows from the added ones,
  so it holds in every model.
  */

  OClause *clause   = conflict;
  uint32   resolved = O_VARIABLE_NONE;
  uint32   position;
  uint32   open    = 0U;
  uint32   count   = 1U; /* buffer[0] is kept for the literal of the conflict's level */
  uint32   highest = 0U;

  uint32 literal;
  uint32 kept;
  uint32 i;

  position = search->trail_count;

  for (;;) {
    const uint32 *literals;

    NEXUS_PROGRAM_INVARIANT(clause != NULL, "search: a decision was resolved on");
    literals = (const uint32 *)(clause + 1);

    for (i = 0U; i < clause->size; i++) {
      const uint32  variable = literals[i] >> 1U;
      const boolean counted  = variable == resolved || search->seen[variable] ? TRUE : FALSE;

      if (counted || search->levels[variable] == 0U) {
        continue;
      }

      search->seen[variable] = TRUE;
      o_search_bump(search, variable);

      if (search->levels[variable] == search->level) {
        open++;
      } else {
        search->buffer[count++] = literals[i];
      }
    }

    for (;;) {
      literal = search->trail[--position];

      if (search->seen[literal >> 1U]) {
        break;
      }
    }

    resolved               = literal >> 1U;
    clause                 = search->reasons[resolved];
    search->seen[resolved] = FALSE;
    open--;

    if (open == 0U) {
      break;
    }
  }

  search->buffer[0] = literal ^ 1U;

  /*
  A literal implied by others of the clause says nothing: drop it when its whole reason is in
  the clause already.
  */
  for (i = 1U, kept = 1U; i < count; i++) {
    const uint32   variable = search->buffer[i] >> 1U;
    const OClause *reason   = search->reasons[variable];
    uint32         k        = 0U;

    if (reason != NULL) {
      const uint32 *literals = (const uint32 *)(reason + 1);

      for (; k < reason->size; k++) {
        const uint32 other = literals[k] >> 1U;

        const boolean in_clause = other == variable || search->seen[other] ? TRUE : FALSE;

        if (!in_clause && search->levels[other] != 0U) {
          break;
        }
      }
    }

    if (reason == NULL || k < reason->size) {
      const uint32 current = search->buffer[i];

      search->buffer[i]      = search->buffer[kept];
      search->buffer[kept++] = current;
    }
  }

  for (i = kept; i < count; i++) {
    search->seen[search->buffer[i] >> 1U] = FALSE;
  }

  count = kept;

  /* The second watch is the deepest of the others: the first to lose its value again. */
  for (i = 1U; i < count; i++) {
    const uint32 current = search->buffer[i];

    search->seen[current >> 1U] = FALSE;

    if (search->levels[current >> 1U] > highest) {
      highest           = search->levels[current >> 1U];
      search->buffer[i] = search->buffer[1];
      search->buffer[1] = current;
    }
  }

  o_search_backtrack(search, highest);
  o_search_assign(search, search->buffer[0], count > 1U ? o_search_learned_store(search, &search->learned_arena, search->buffer, count) : NULL);
}

void o_search_unit_add(OSearch *search, uint32 literal) {
  OClause *conflict;

  o_search_backtrack(search, 0U);

  if (o_search_value_get(search, literal) == 0) {
    o_search_assign(search, literal, NULL);
  }

  conflict = o_search_propagate(search);

  NEXUS_PROGRAM_INVARIANT(conflict == NULL && o_search_value_get(search, literal) > 0, "search: the unit has no model");
  (void)conflict;
}

OSearchResult o_search_run(OSearch *search, const uint32 *order, uint_large order_count, uint64 step_limit) {
  uint64 last_assignment;

  o_search_backtrack(search, 0U);
  search->ordered = 0U;
  last_assignment = order_count > 1U ? search->assignments + ((uint64)O_SEARCH_ORDER_PASSES * search->variable_count) : ~(uint64)0U;

  if (search->impossible) {
    return OSR_REFUSED;
  }

  for (;;) {
    OClause *conflict = o_search_propagate(search);
    uint32   literal;

    if (conflict != NULL) {
      if (search->level == 0U) {
        search->impossible = TRUE;

        return OSR_REFUSED;
      }

      if (search->steps >= step_limit || search->assignments > last_assignment) {
        return OSR_LIMIT;
      }

      search->steps++;
      o_search_learn(search, conflict);

      /*
      A restart keeps what was learned and the values variables had, and lets recent dead ends
      decide first.
      */
      if (--search->conflicts_left == 0U) {
        if ((search->luby_u & (0U - search->luby_u)) == search->luby_v) {
          search->luby_u++;
          search->luby_v = 1U;
        } else {
          search->luby_v *= 2U;
        }

        search->conflicts_left = O_SEARCH_RESTART_UNIT * search->luby_v;
        o_search_backtrack(search, 0U);

        if (search->learned_count >= search->learned_capacity) {
          o_search_learned_thin(search);
        }
      }

      continue;
    }

    /*
    Nothing is decided before order[0], so it can only be false when that holds in every model.
    */
    if (order_count > 0U && o_search_value_get(search, order[0]) < 0) {
      return OSR_REFUSED;
    }

    for (; search->ordered < order_count; search->ordered++) {
      if (search->values[order[search->ordered] >> 1U] == 0) {
        break;
      }
    }

    if (search->ordered < order_count) {
      literal = order[search->ordered];
    } else {
      for (; search->cursor != O_VARIABLE_NONE; search->cursor = search->older[search->cursor]) {
        if (search->values[search->cursor] == 0) {
          break;
        }
      }

      if (search->cursor == O_VARIABLE_NONE) {
        return OSR_FOUND;
      }

      literal = (2U * search->cursor) + (search->phases[search->cursor] ? 0U : 1U);
    }

    search->level++;
    search->level_starts[search->level] = search->trail_count;
    search->order_starts[search->level] = search->ordered;
    o_search_assign(search, literal, NULL);
  }
}
