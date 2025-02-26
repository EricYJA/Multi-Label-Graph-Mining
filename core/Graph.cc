#include "Graph.hh"

namespace Peregrine
{

    std::vector<uint32_t> gen_unique_labeling_key(Peregrine::SmallGraph input_pattern, 
                                                  std::vector<Peregrine::SmallGraph> &unlabeled_patterns, 
                                                  std::vector<Peregrine::AnalyzedPattern> &unlabeled_analyzed_patterns)
    {
        uint32_t unlabeled_pattern_idx = INVALID32;
        for (uint32_t i = 0; i < unlabeled_patterns.size(); ++i)
        {
            if (input_pattern.unlabeled_bliss_hash() == unlabeled_patterns[i].unlabeled_bliss_hash())
            {
                unlabeled_pattern_idx = i;
                break;
            }
        }

        assert(unlabeled_pattern_idx != INVALID32 && "Candidate pattern not found in the unlabeled patterns");
        assert(unlabeled_pattern_idx == unlabeled_patterns[unlabeled_pattern_idx].get_unlabeled_pattern_idx());

        Peregrine::SmallGraph &template_pattern = unlabeled_patterns[unlabeled_pattern_idx];

        std::vector<uint32_t> isomorphic_labeling(template_pattern.num_vertices());
        template_pattern.generate_labeling_from_isomorphic_structure(input_pattern, isomorphic_labeling);

        AnalyzedPattern &ap_tp = unlabeled_analyzed_patterns[unlabeled_pattern_idx];
        auto result = ap_tp.get_canonical_labeling_and_vseq(isomorphic_labeling, std::vector<uint32_t>(input_pattern.num_vertices()));

        std::vector<uint32_t> labeling_key = result.first;

        labeling_key.push_back(unlabeled_pattern_idx);

        return labeling_key;
    }

} // namespace Peregrine
