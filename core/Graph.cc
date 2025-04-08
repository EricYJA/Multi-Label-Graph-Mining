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
        // assert(unlabeled_pattern_idx == unlabeled_patterns[unlabeled_pattern_idx].get_unlabeled_pattern_idx());

        Peregrine::SmallGraph &template_pattern = unlabeled_patterns[unlabeled_pattern_idx];

        std::vector<uint32_t> isomorphic_labeling(template_pattern.num_vertices());
        template_pattern.generate_labeling_from_isomorphic_structure(input_pattern, isomorphic_labeling);

        AnalyzedPattern &ap_tp = unlabeled_analyzed_patterns[unlabeled_pattern_idx];
        auto result = ap_tp.get_canonical_labeling_and_vseq(isomorphic_labeling, std::vector<uint32_t>(input_pattern.num_vertices()));

        std::vector<uint32_t> labeling_key = result.first;

        labeling_key.push_back(unlabeled_pattern_idx);

        return labeling_key;
    }

    bool serialize_pattern(const SmallGraph &pattern, 
                           std::vector<Peregrine::SmallGraph> &unlabeled_patterns,
                           std::vector<Peregrine::AnalyzedPattern> &unlabeled_analyzed_patterns, 
                           std::ofstream &out_file)
    {
        // Obtain the unique labeling key for the given pattern.
        std::vector<uint32_t> labeling_key = gen_unique_labeling_key(pattern, unlabeled_patterns, unlabeled_analyzed_patterns);

        // Write the size of the vector.
        uint32_t key_size = static_cast<uint32_t>(labeling_key.size());
        out_file.write(reinterpret_cast<const char *>(&key_size), sizeof(uint32_t));

        // Write all elements of the vector.
        if (key_size > 0)
        {
            out_file.write(reinterpret_cast<const char *>(labeling_key.data()), key_size * sizeof(uint32_t));
        }

        return out_file.good();
    }

    bool deserialize_pattern(SmallGraph &pattern, 
                             std::vector<Peregrine::SmallGraph> &unlabeled_patterns,
                             std::vector<Peregrine::AnalyzedPattern> &unlabeled_analyzed_patterns, 
                             std::ifstream &in_file)
    {
        // dummy check
        assert(!unlabeled_patterns.empty() && "Unlabeled patterns vector is empty");

        // Read the size of the vector.
        uint32_t key_size = 0;
        in_file.read(reinterpret_cast<char *>(&key_size), sizeof(uint32_t));
        if (!in_file)
        {
            return false;
        }

        // Read the vector elements.
        std::vector<uint32_t> labeling_key(key_size);
        if (key_size > 0)
        {
            in_file.read(reinterpret_cast<char *>(labeling_key.data()), key_size * sizeof(uint32_t));
            if (!in_file)
            {
                return false;
            }
        }

        // Ensure that the labeling key is not empty. The last element is used as the index.
        if (labeling_key.empty())
        {
            return false;
        }

        // The last element is the index into the unlabeled_patterns vector.
        uint32_t unlabeled_pattern_idx = labeling_key.back();
        labeling_key.pop_back();

        // Reconstruct the pattern using the corresponding unlabeled pattern and the remaining labeling key.
        pattern = Peregrine::SmallGraph(unlabeled_patterns[unlabeled_pattern_idx], labeling_key);

        return true;
    }

} // namespace Peregrine
