/*
Fills a team of seven cards: a leader, five subs and a friend's card, one card per name and one
locked in. Teams must survive; then the margin, the attack and the damage taken rank them. Five
teams that differ are kept, and the listed ones are then scored again more thoroughly.
*/
#include <nexus.h>

#include <ordo_search.h>

/* Cards 0 .. OS_TEAM_OWNED - 1 are owned, the others are the friend's copies. */
#define OS_TEAM_OWNED    40
#define OS_TEAM_ITEMS    70
#define OS_TEAM_NAMES    (OS_TEAM_OWNED / 2)
#define OS_TEAM_PLACES   7
#define OS_TEAM_MEASURES 3 /* attack, survival margin, damage taken */
#define OS_TEAM_BATCH    256
#define OS_TEAM_ASKS     200
#define OS_TEAM_KEEP     5

static void os_team_require(NexusError *error) {
  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    NEXUS_PROGRAM_PANIC_ERROR(error);
  }
}

static void os_team_score(const uint32 *team, real64 *out_measures) {
  uint32 place;

  out_measures[0] = 0.0;
  out_measures[1] = 0.0;
  out_measures[2] = 0.0;

  for (place = 0U; place < OS_TEAM_PLACES; place++) {
    out_measures[0] += team[place] % 37U;
    out_measures[1] += (real64)(team[place] % 11U) - 4.0;
    out_measures[2] += team[place] % 5U;
  }
}

int main(void) {
  static const OrdoSearchObjective objectives[3] = {
      {1U, OSD_HIGHER, 0.03, TRUE, 0.0}, {0U, OSD_HIGHER, 0.03, FALSE, 0.0}, {2U, OSD_LOWER, 0.03, FALSE, 0.0}};
  static const OrdoSearchBound survive                    = {1U, OSBK_AT_LEAST, 0.0};
  static const uint32          locked                     = 4U;
  static const uint32          saved_team[OS_TEAM_PLACES] = {4U, 6U, 8U, 10U, 12U, 14U, 41U};

  static uint32 owned[OS_TEAM_OWNED];
  static uint32 friends[OS_TEAM_ITEMS - OS_TEAM_OWNED];
  static uint32 same_name[OS_TEAM_NAMES][2];
  static uint32 batch[OS_TEAM_BATCH * OS_TEAM_PLACES];
  static real64 measures[OS_TEAM_BATCH * OS_TEAM_MEASURES];

  OrdoSearchRole     roles[3];
  OrdoSearchRule     rules[OS_TEAM_NAMES + 1];
  OrdoSearchSettings settings = {0};
  OrdoSearchProblem  problem  = {0};

  NexusDataArena    arena;
  OrdoSearch       *search;
  OrdoSearchResults results;
  uint32            count;
  uint32            asks;
  uint32            i;

  for (i = 0U; i < OS_TEAM_OWNED; i++) {
    owned[i] = i;
  }

  for (i = 0U; i < OS_TEAM_ITEMS - OS_TEAM_OWNED; i++) {
    friends[i] = OS_TEAM_OWNED + i;
  }

  roles[0].allowed.items = owned;
  roles[0].allowed.count = OS_TEAM_OWNED;
  roles[0].count         = 1U; /* leader */
  roles[1]               = roles[0];
  roles[1].count         = 5U; /* subs */
  roles[2].allowed.items = friends;
  roles[2].allowed.count = OS_TEAM_ITEMS - OS_TEAM_OWNED;
  roles[2].count         = 1U;

  /* One card per character name: cards 2n and 2n + 1 share one. */
  for (i = 0U; i < OS_TEAM_NAMES; i++) {
    same_name[i][0]      = 2U * i;
    same_name[i][1]      = (2U * i) + 1U;
    rules[i].items.items = same_name[i];
    rules[i].items.count = 2U;
    rules[i].weights     = NULL;
    rules[i].minimum     = ORDO_SEARCH_NO_MINIMUM;
    rules[i].maximum     = 1;
  }

  /* One card locked into the team for this run. */
  rules[OS_TEAM_NAMES].items.items = &locked;
  rules[OS_TEAM_NAMES].items.count = 1U;
  rules[OS_TEAM_NAMES].weights     = NULL;
  rules[OS_TEAM_NAMES].minimum     = 1;
  rules[OS_TEAM_NAMES].maximum     = ORDO_SEARCH_NO_MAXIMUM;

  problem.item_count      = OS_TEAM_ITEMS;
  problem.roles           = roles;
  problem.role_count      = 3U;
  problem.rules           = rules;
  problem.rule_count      = OS_TEAM_NAMES + 1;
  problem.measure_count   = OS_TEAM_MEASURES;
  problem.objectives      = objectives;
  problem.objective_count = 3U;
  problem.bounds          = &survive;
  problem.bound_count     = 1U;

  settings.seed       = 7U;
  settings.keep       = OS_TEAM_KEEP;
  settings.difference = 2U;

  nexus_data_arena_initialize(&arena);
  search = ordo_search_create(&arena, &problem, &settings);

  /* A team from an earlier run; one the cards no longer allow is dropped. */
  (void)ordo_search_start_add(search, saved_team);

  /* A real caller stops at a time limit or on cancel. */
  for (asks = 0U; asks < OS_TEAM_ASKS; asks++) {
    count = ordo_search_ask(search, batch, OS_TEAM_BATCH);

    if (count == 0U) {
      break;
    }

    for (i = 0U; i < count; i++) {
      os_team_score(&batch[(size_t)i * OS_TEAM_PLACES], &measures[(size_t)i * OS_TEAM_MEASURES]);
    }

    (void)ordo_search_tell(search, measures);
  }

  results = ordo_search_results_get(&arena, search);

  /* Every listed team can be given better measures; the order follows. */
  for (i = 0U; i < results.count; i++) {
    real64 thorough[OS_TEAM_MEASURES];

    os_team_score(&results.assemblies[(size_t)i * OS_TEAM_PLACES], thorough);
    thorough[0] += results.assemblies[(size_t)i * OS_TEAM_PLACES] % 7U; /* what the leader adds */
    (void)ordo_search_measures_update(search, &results.assemblies[(size_t)i * OS_TEAM_PLACES], thorough);
  }

  results = ordo_search_results_get(&arena, search);
  os_team_require(
      nexus_stdio_stdout_write_formatted("%u teams, %s\n", results.count, results.status == OSST_FOUND ? "each one survives" : "none survives"));

  nexus_data_arena_release(&arena);

  return results.status == OSST_FOUND && results.count == OS_TEAM_KEEP ? 0 : 1;
}
