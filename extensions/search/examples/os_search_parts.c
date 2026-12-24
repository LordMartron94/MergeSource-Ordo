/* Picks a processor, a board and two drives under a budget: the most speed, with matching sockets. */
#include <nexus.h>

#include <ordo_search.h>

#define OS_PARTS_COUNT  9
#define OS_PARTS_PLACES 4
#define OS_PARTS_BATCH  16

/* Items: 0-2 processors (0, 1 AM5; 2 LGA), 3-4 boards (3 AM5; 4 LGA), 5-8 drives. */
static const char *const os_parts_names[OS_PARTS_COUNT]  = {"AM5 six-core", "AM5 eight-core", "LGA eight-core", "AM5 board", "LGA board",
                                                            "drive A",      "drive B",        "drive C",        "drive D"};
static const int32       os_parts_prices[OS_PARTS_COUNT] = {300, 450, 320, 180, 210, 90, 90, 150, 220};
static const int32       os_parts_speeds[OS_PARTS_COUNT] = {60, 90, 70, 5, 8, 10, 10, 20, 30};

static void os_parts_require(NexusError *error) {
  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    NEXUS_PROGRAM_PANIC_ERROR(error);
  }
}

int main(void) {
  static const uint32 processors[3] = {0U, 1U, 2U};
  static const uint32 boards[2]     = {3U, 4U};
  static const uint32 drives[4]     = {5U, 6U, 7U, 8U};
  static const uint32 am5_parts[3]  = {0U, 1U, 3U};
  static const uint32 lga_parts[2]  = {2U, 4U};
  static const int32  am5_signs[3]  = {1, 1, -1}; /* a processor counts +1, its board -1: they match at 0 */
  static const int32  lga_signs[2]  = {1, -1};

  static const OrdoSearchRole      roles[3]  = {{{processors, 3U}, 1U}, {{boards, 2U}, 1U}, {{drives, 4U}, 2U}};
  static const OrdoSearchRule      rules[3]  = {{{NULL, OS_PARTS_COUNT}, os_parts_prices, ORDO_SEARCH_NO_MINIMUM, 1000},
                                                {{am5_parts, 3U}, am5_signs, 0, 0},
                                                {{lga_parts, 2U}, lga_signs, 0, 0}};
  static const OrdoSearchObjective objective = {0U, OSD_HIGHER, 0.0, FALSE, 0.0};
  static const OrdoSearchProblem   problem   = {OS_PARTS_COUNT, roles, 3U, rules, 3U, 1U, &objective, 1U, NULL, 0U};

  uint32            batch[OS_PARTS_BATCH * OS_PARTS_PLACES];
  real64            measures[OS_PARTS_BATCH];
  NexusDataArena    arena;
  OrdoSearch       *search;
  OrdoSearchResults results;
  uint32            count;
  uint32            i;
  uint32            place;

  nexus_data_arena_initialize(&arena);
  search = ordo_search_create(&arena, &problem, NULL);

  for (;;) {
    count = ordo_search_ask(search, batch, OS_PARTS_BATCH);

    if (count == 0U) {
      break;
    }

    for (i = 0U; i < count; i++) {
      measures[i] = 0.0;

      for (place = 0U; place < OS_PARTS_PLACES; place++) {
        measures[i] += os_parts_speeds[batch[(i * OS_PARTS_PLACES) + place]];
      }
    }

    (void)ordo_search_tell(search, measures);
  }

  results = ordo_search_results_get(&arena, search);

  if (results.status == OSST_FOUND) {
    os_parts_require(
        nexus_stdio_stdout_write_formatted("speed %d%s\n", (int)results.measures[0], results.complete ? ", proven best: every build was tried" : ""));

    for (place = 0U; place < results.place_count; place++) {
      os_parts_require(nexus_stdio_stdout_write_formatted("%s\n", os_parts_names[results.assemblies[place]]));
    }
  }

  nexus_data_arena_release(&arena);

  return results.status == OSST_FOUND ? 0 : 1;
}
