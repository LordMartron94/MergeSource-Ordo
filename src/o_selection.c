#include <nexus.h>

#include "../ordo.h"

static OrdoAssessment o_selection_assess(const OrdoCandidate *candidate, const OrdoRequirements *requirements) {
  OrdoAssessment assessment;
  uint32         lacking = 0U;
  uint32         metric;
  uint32         w;

  for (w = 0U; w < NEXUS_ARRAY_SIZE_ELEMENTS(candidate->traits.words); w++) {
    assessment.missing.words[w]       = requirements->required.words[w] & ~candidate->traits.words[w];
    assessment.preferred_met.words[w] = requirements->preferred.words[w] & candidate->traits.words[w];
    lacking |= assessment.missing.words[w];
  }

  assessment.short_metrics = 0U;

  for (metric = 0U; metric < ORDO_METRIC_CAPACITY; metric++) {
    if (candidate->metrics[metric] < requirements->metric_minimums[metric]) {
      assessment.short_metrics |= 1U << metric;
    }
  }

  assessment.admissible = lacking == 0U && assessment.short_metrics == 0U ? TRUE : FALSE;

  return assessment;
}

OrdoSelection ordo_selection_compute(NexusDataArena *arena, const OrdoCandidate *candidates, uint32 candidate_count,
                                     const OrdoRequirements *requirements) {
  NexusDataArena  scratch;
  OrdoSelection   selection;
  OrdoAssessment *assessments;
  uint32         *ranked;
  uint64         *keys;
  uint64         *scratch_keys;
  uint32         *scratch_values;
  uint32          i;

  NEXUS_PROGRAM_PRECONDITION(arena != NULL, "selection_compute: arena is NULL");
  NEXUS_PROGRAM_PRECONDITION(candidates != NULL || candidate_count == 0U, "selection_compute: candidates is NULL");
  NEXUS_PROGRAM_PRECONDITION(requirements != NULL, "selection_compute: requirements is NULL");

  assessments     = (OrdoAssessment *)nexus_data_arena_allocate(arena, (uint_large)candidate_count * NEXUS_SIZEOF(OrdoAssessment));
  ranked          = (uint32 *)nexus_data_arena_allocate(arena, (uint_large)candidate_count * NEXUS_SIZEOF(uint32));
  selection.count = 0U;

  for (i = 0U; i < candidate_count; i++) {
    assessments[i] = o_selection_assess(&candidates[i], requirements);

    if (assessments[i].admissible) {
      ranked[selection.count++] = i;
    }
  }

  nexus_data_arena_initialize(&scratch);
  keys           = (uint64 *)nexus_data_arena_allocate(&scratch, (uint_large)selection.count * NEXUS_SIZEOF(uint64));
  scratch_keys   = (uint64 *)nexus_data_arena_allocate(&scratch, (uint_large)selection.count * NEXUS_SIZEOF(uint64));
  scratch_values = (uint32 *)nexus_data_arena_allocate(&scratch, (uint_large)selection.count * NEXUS_SIZEOF(uint32));

  /*
  The radix sort is stable and ascending: sorting by the last rule first, on complemented keys,
  puts higher values first and leaves full ties in number order.
  */
  for (i = 0U; i < selection.count; i++) {
    keys[i] = ~candidates[ranked[i]].secondary;
  }

  nexus_data_keys_radix_sort(keys, ranked, selection.count, scratch_keys, scratch_values);

  for (i = 0U; i < selection.count; i++) {
    const OrdoTraitSet *met   = &assessments[ranked[i]].preferred_met;
    uint32              count = 0U;
    uint32              w;

    for (w = 0U; w < NEXUS_ARRAY_SIZE_ELEMENTS(met->words); w++) {
      count += nexus_bits_uint32_popcount(met->words[w]);
    }

    keys[i] = ~(uint64)count;
  }

  nexus_data_keys_radix_sort(keys, ranked, selection.count, scratch_keys, scratch_values);

  for (i = 0U; i < selection.count; i++) {
    keys[i] = ~candidates[ranked[i]].primary;
  }

  nexus_data_keys_radix_sort(keys, ranked, selection.count, scratch_keys, scratch_values);
  nexus_data_arena_release(&scratch);

  selection.ranked      = ranked;
  selection.assessments = assessments;

  return selection;
}
