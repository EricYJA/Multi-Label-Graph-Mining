#include <sys/types.h>
#include <sys/stat.h>
#include <unistd.h>

#include "Peregrine.hh"

#include "Domain.hh"

// bliss hash does not guarantee unique hash for different graph, 
// it only guarantees the same hash for isomorphic graphs
// This implementation would cause hash collision and lead to incorrect results
void extend_candidate_patterns_bliss_hash(std::vector<Peregrine::SmallGraph> &candidate_patterns,
                                          const std::vector<Peregrine::SmallGraph> &freq_patterns,
                                          const std::vector<Peregrine::SmallGraph> &infrequent_patterns,
                                          const bool extension_strategy,
                                          const std::unordered_set<uint64_t> &frequent_edges_hash,
                                          uint32_t batched_size = 10000)
{
    candidate_patterns.clear();

    uint32_t freq_process_counter = 0;
    uint32_t infreq_process_counter = 0;

    std::vector<Peregrine::SmallGraph> batched_freq_patterns;
    std::vector<Peregrine::SmallGraph> batched_infreq_patterns;

    std::vector<Peregrine::SmallGraph> freq_candidates;
    std::vector<Peregrine::SmallGraph> infreq_candidates;

    // extend the frequent patterns
    while (freq_process_counter < freq_patterns.size())
    {
        batched_freq_patterns.clear();
        for (uint32_t i = 0; i < batched_size && freq_process_counter < freq_patterns.size(); ++i)
        {
            batched_freq_patterns.push_back(freq_patterns[freq_process_counter]);
            freq_process_counter++;
        }

        std::vector<Peregrine::SmallGraph> temp = Peregrine::PatternGenerator::extend(batched_freq_patterns, extension_strategy, false, frequent_edges_hash);

        freq_candidates.insert(freq_candidates.end(), temp.begin(), temp.end());

        std::unordered_set<uint64_t> hashes;
        std::erase_if(freq_candidates, [&hashes](const Peregrine::SmallGraph &p)
                      {
            // erase if hash exists, else insert hash
            uint64_t h = p.bliss_hash();

            if (!hashes.contains(h))
            {
                hashes.insert(h);
                return false;
            }
            else
            {
                return true;
        } });
    }

    std::unordered_map<uint64_t, uint32_t> freq_candidates_hash_map;
    for (uint32_t i = 0; i < freq_candidates.size(); ++i)
    {
        freq_candidates_hash_map[freq_candidates[i].bliss_hash()] = i;
    }

    while (infreq_process_counter < infrequent_patterns.size())
    {
        batched_infreq_patterns.clear();
        for (uint32_t i = 0; i < batched_size && infreq_process_counter < infrequent_patterns.size(); ++i)
        {
            batched_infreq_patterns.push_back(infrequent_patterns[infreq_process_counter]);
            infreq_process_counter++;
        }

        std::vector<Peregrine::SmallGraph> infreq_candidates = Peregrine::PatternGenerator::extend(batched_infreq_patterns, extension_strategy, false, frequent_edges_hash);

        for (auto &ic : infreq_candidates)
        {
            ic.set_labelling(Peregrine::Graph::LABELLED);
            uint64_t hash = ic.bliss_hash();
            // set to invalid if found in freq_candidates_hash_map
            if (freq_candidates_hash_map.find(hash) != freq_candidates_hash_map.end())
            {
                freq_candidates_hash_map[hash] = INVALID32;
            }
        }
    }

    for (const auto &[hash, idx] : freq_candidates_hash_map)
    {
        if (idx != INVALID32)
        {
            candidate_patterns.push_back(freq_candidates[idx]);
        }
    }
}

//TODO: use labeling key but not pattern for less memory consumption
void extend_candidate_patterns_labeling_key(std::vector<Peregrine::SmallGraph> &candidate_patterns,
                                            const std::vector<Peregrine::SmallGraph> &freq_patterns,
                                            const std::vector<Peregrine::SmallGraph> &infrequent_patterns,
                                            std::vector<Peregrine::SmallGraph> &unlabeled_patterns,
                                            std::vector<Peregrine::AnalyzedPattern> &unlabeled_analyzed_patterns,
                                            const bool extension_strategy,
                                            const std::unordered_set<uint64_t> &frequent_edges_hash,
                                            const uint32_t batched_size = 10000)
{
    candidate_patterns.clear();

    uint32_t freq_process_counter = 0;
    uint32_t infreq_process_counter = 0;

    std::vector<Peregrine::SmallGraph> batched_freq_patterns;
    std::vector<Peregrine::SmallGraph> batched_infreq_patterns;

    std::unordered_set<std::vector<uint32_t>> freq_candidate_labeling_key;
    std::unordered_set<std::vector<uint32_t>> infreq_candidates_labeling_key;

    // extend the frequent patterns
    while (freq_process_counter < freq_patterns.size())
    {
        batched_freq_patterns.clear();
        for (uint32_t i = 0; i < batched_size && freq_process_counter < freq_patterns.size(); ++i)
        {
            batched_freq_patterns.push_back(freq_patterns[freq_process_counter]);
            freq_process_counter++;
        }

        std::vector<Peregrine::SmallGraph> temp_freq = Peregrine::PatternGenerator::extend(batched_freq_patterns, extension_strategy, false, frequent_edges_hash);

        for (auto &fp : temp_freq)
        {
            fp.set_labelling(Peregrine::Graph::LABELLED);
            std::vector<uint32_t> fp_labeling_key = Peregrine::gen_unique_labeling_key(fp, unlabeled_patterns, unlabeled_analyzed_patterns);
            freq_candidate_labeling_key.insert(fp_labeling_key);
        }
    }

    while (infreq_process_counter < infrequent_patterns.size())
    {
        batched_infreq_patterns.clear();
        for (uint32_t i = 0; i < batched_size && infreq_process_counter < infrequent_patterns.size(); ++i)
        {
            batched_infreq_patterns.push_back(infrequent_patterns[infreq_process_counter]);
            infreq_process_counter++;
        }

        std::vector<Peregrine::SmallGraph> temp_infreq = Peregrine::PatternGenerator::extend(batched_infreq_patterns, extension_strategy, false, frequent_edges_hash);

        for (auto &ip : temp_infreq)
        {
            ip.set_labelling(Peregrine::Graph::LABELLED);
            std::vector<uint32_t> ip_labeling_key = Peregrine::gen_unique_labeling_key(ip, unlabeled_patterns, unlabeled_analyzed_patterns);
            infreq_candidates_labeling_key.insert(ip_labeling_key);
        }
    }

    for (const auto &fp_labeling_key : freq_candidate_labeling_key)
    {
        if (infreq_candidates_labeling_key.find(fp_labeling_key) == infreq_candidates_labeling_key.end())
        {
            uint32_t unlabeled_pattern_idx = fp_labeling_key.back();
            std::vector<uint32_t> labels_arr = fp_labeling_key;
            labels_arr.pop_back();
            candidate_patterns.push_back(Peregrine::SmallGraph(unlabeled_patterns[unlabeled_pattern_idx], labels_arr));
        }
    }

    printf("candidate_patterns size: %lu\n", candidate_patterns.size());
}

void gen_all_candidate_labeling(std::unordered_map<std::vector<uint32_t>, std::vector<uint32_t>> &candidate_perm_map, std::unordered_map<std::vector<uint32_t>, Peregrine::AnalyzedPattern> &candidate_pattern_labeling_map, std::vector<Peregrine::SmallGraph> &candidate_patterns, std::vector<Peregrine::SmallGraph> &unlabeled_patterns)
{
    candidate_perm_map.clear();
    candidate_pattern_labeling_map.clear();

    // populate the canonical labeling for candidate patterns
    for (auto &cp : candidate_patterns)
    {
        uint32_t unlabeled_pattern_idx = INVALID32;
        for (uint32_t i = 0; i < unlabeled_patterns.size(); ++i)
        {
            // INFO_PRINT("cp: %s, hash: %lu\n", cp.to_string().c_str(), cp.unlabeled_bliss_hash());
            // INFO_PRINT("patterns[%u]: %s, hash: %lu\n", i, patterns[i].to_string().c_str(), patterns[i].unlabeled_bliss_hash());
            if (cp.unlabeled_bliss_hash() == unlabeled_patterns[i].unlabeled_bliss_hash())
            {
                unlabeled_pattern_idx = i;
                break;
            }
        }

        assert(unlabeled_pattern_idx != INVALID32 && "Candidate pattern not found in the unlabeled patterns");
        assert(unlabeled_pattern_idx == unlabeled_patterns[unlabeled_pattern_idx].get_unlabeled_pattern_idx());

        Peregrine::SmallGraph &template_pattern = unlabeled_patterns[unlabeled_pattern_idx];

        std::vector<uint32_t> isomorphic_labeling(template_pattern.num_vertices());
        template_pattern.generate_labeling_from_isomorphic_structure(cp, isomorphic_labeling);

        Peregrine::AnalyzedPattern ap_tp(template_pattern);
        auto result = ap_tp.get_canonical_labeling_and_vseq(isomorphic_labeling, std::vector<uint32_t>(cp.num_vertices()));

        Peregrine::SmallGraph current(template_pattern, result.first);
        // INFO_PRINT("Current graph: %s\n", current.to_string().c_str());

        // get all the automorphism mappings
        std::vector<std::vector<uint32_t>> ap_tp_aut_unlabeled_mappings = ap_tp.get_aut_unlabeled_mappings();
        std::vector<uint32_t> ap_tp_aut_sorted_v = ap_tp.get_aut_sorted_v();

        // INFO_PRINT("ap_tp_aut_sorted_v %s\n", utils::vec_to_string(ap_tp_aut_sorted_v).c_str());

        // print each one of them
        for (std::vector<uint32_t> mapping : ap_tp_aut_unlabeled_mappings)
        {
            // INFO_PRINT("mapping: %s\n", utils::vec_to_string(mapping).c_str());
            std::vector<uint32_t> tmp_mapped_labels(template_pattern.num_vertices());
            std::vector<uint32_t> perm(template_pattern.num_vertices());
            for (size_t i = 0; i < template_pattern.num_vertices(); i++)
            {
                perm[i] = ap_tp_aut_sorted_v[mapping[i]];
                tmp_mapped_labels[i] = result.first[perm[i]];
            }

            tmp_mapped_labels.push_back(unlabeled_pattern_idx);

            candidate_perm_map[tmp_mapped_labels] = current.get_inverse_permutation(perm);

            // INFO_PRINT("result.first: %s\n", utils::vec_to_string(result.first).c_str());
            // INFO_PRINT("perm: %s\n", utils::vec_to_string(perm).c_str());
            // INFO_PRINT("tmp_mapped_labels: %s\n", utils::vec_to_string(tmp_mapped_labels).c_str());
        }

        // INFO_PRINT("result.first: %s\n", utils::vec_to_string(result.first).c_str());

        std::vector<uint32_t> labeling_key = result.first;

        // print labels
        // INFO_PRINT("labeling key: %s\n", utils::vec_to_string(labeling_key).c_str());

        labeling_key.push_back(unlabeled_pattern_idx);

        // generate the analyzed pattern from canonical labeling
        candidate_pattern_labeling_map[labeling_key] = Peregrine::AnalyzedPattern(Peregrine::SmallGraph(template_pattern, result.first));
    }
}
