#include <sys/types.h>
#include <sys/stat.h>
#include <unistd.h>
#include <fstream>
#include <iostream>

#include "Peregrine.hh"

#include "Domain.hh"

/* ----- ostream storing patterns ----- */
/* The first line is the total number of patterns
 * The following lines are the serialized patterns
 */

// Function to store frequent patterns in a batched manner
bool store_frequent_patterns(const std::vector<Peregrine::SmallGraph> &freq_patterns,
                             std::vector<Peregrine::SmallGraph> &unlabeled_patterns,
                             std::vector<Peregrine::AnalyzedPattern> &unlabeled_analyzed_patterns,
                             std::ofstream &out_file)
{
    if (!out_file)
    {
        return false;
    }

    uint32_t total_patterns = freq_patterns.size();
    out_file.write(reinterpret_cast<const char *>(&total_patterns), sizeof(uint32_t));

    for (const auto &pattern : freq_patterns)
    {
        Peregrine::serialize_pattern(pattern, unlabeled_patterns, unlabeled_analyzed_patterns, out_file);
    }

    out_file.flush();
    return true;
}

// Call this function once before writing any batches to initialize the file.
void init_store_frequent_patterns_batched(std::ofstream &out_file)
{
    // Write a placeholder (zero) for the total number of patterns.
    uint32_t placeholder = 0;
    out_file.write(reinterpret_cast<const char *>(&placeholder), sizeof(uint32_t));
}

// Function to store a batch of frequent patterns.
void store_frequent_patterns_batched(const std::vector<Peregrine::SmallGraph> &batched_freq_patterns,
                                     std::vector<Peregrine::SmallGraph> &unlabeled_patterns,
                                     std::vector<Peregrine::AnalyzedPattern> &unlabeled_analyzed_patterns,
                                     std::ofstream &out_file)
{
    for (const auto &pattern : batched_freq_patterns)
    {
        Peregrine::serialize_pattern(pattern, unlabeled_patterns, unlabeled_analyzed_patterns, out_file);
    }

    out_file.flush();
}

void store_frequent_patterns_labeling_key_batched(const std::vector<std::vector<uint32_t>> &batched_freq_pattern_labeling_keys,
                                                  std::ofstream &out_file)
{
    for (const auto &labeling_key : batched_freq_pattern_labeling_keys)
    {
        uint32_t key_size = static_cast<uint32_t>(labeling_key.size());
        out_file.write(reinterpret_cast<const char *>(&key_size), sizeof(uint32_t));
        out_file.write(reinterpret_cast<const char *>(labeling_key.data()), key_size * sizeof(uint32_t));
    }

    out_file.flush();
}

// Call this function after all batches are written to update the total count.
void done_store_frequent_patterns_batched(const uint32_t total_size,
                                          std::ofstream &out_file)
{
    // Save the current file position.
    std::streampos current_pos = out_file.tellp();
    // Go back to the beginning of the file.
    out_file.seekp(0, std::ios::beg);
    // Write the correct total number of patterns.
    out_file.write(reinterpret_cast<const char *>(&total_size), sizeof(uint32_t));
    // Optionally, return to the original position.
    out_file.seekp(current_pos);
}

/* ----- ifstream load patterns ----- */
/* The first line is the total number of patterns
 * The following lines are the serialized patterns
 */

bool load_frequent_pattern_labeling_keys(std::vector<std::vector<uint32_t>> &frequent_pattern_labeling_keys,
                                         std::ifstream &in_file)
{
    frequent_pattern_labeling_keys.clear();
    if (!in_file)
    {
        return false;
    }

    // printf("Loading frequent pattern labeling keys\n");

    // Read the total number of patterns stored at the beginning of the file.
    uint32_t total_patterns = 0;
    in_file.read(reinterpret_cast<char *>(&total_patterns), sizeof(uint32_t));
    if (!in_file)
    {
        return false;
    }

    // printf("Total patterns: %u\n", total_patterns);

    // Read and store the raw labeling keys for each pattern.
    for (uint32_t i = 0; i < total_patterns; ++i)
    {
        uint32_t key_size = 0;
        in_file.read(reinterpret_cast<char *>(&key_size), sizeof(uint32_t));
        if (!in_file || key_size == 0)
        {
            return false;
        }

        // printf("Key size: %u\n", key_size);

        std::vector<uint32_t> labeling_key(key_size);
        in_file.read(reinterpret_cast<char *>(labeling_key.data()), key_size * sizeof(uint32_t));
        if (!in_file)
        {
            return false;
        }

        // printf("Labeling key: ");
        // for (const auto &key : labeling_key)
        // {
        //     printf("%u ", key);
        // }
        // printf("\n");

        frequent_pattern_labeling_keys.push_back(labeling_key);
    }

    return true;
}

// Function to load frequent patterns from a file
bool load_frequent_patterns(std::vector<Peregrine::SmallGraph> &patterns,
                            std::vector<Peregrine::SmallGraph> &unlabeled_patterns,
                            std::vector<Peregrine::AnalyzedPattern> &unlabeled_analyzed_patterns,
                            std::ifstream &in_file)
{
    patterns.clear();
    if (!in_file)
    {
        return false;
    }

    // Read the total number of patterns stored at the beginning of the file.
    uint32_t total_patterns = 0;
    in_file.read(reinterpret_cast<char *>(&total_patterns), sizeof(uint32_t));
    if (!in_file)
    {
        return false;
    }

    // Read and deserialize each pattern.
    for (uint32_t i = 0; i < total_patterns; ++i)
    {
        Peregrine::SmallGraph graph;
        if (Peregrine::deserialize_pattern(graph, unlabeled_patterns, unlabeled_analyzed_patterns, in_file))
        {
            patterns.push_back(graph);
        }
        else
        {
            return false; // Stop if deserialization fails.
        }
    }
    return true;
}

// Function to initialize loading by reading the total number of patterns.
bool init_load_frequent_patterns_batched(std::ifstream &in_file, uint32_t &total_patterns)
{
    if (!in_file)
    {
        return false;
    }
    in_file.read(reinterpret_cast<char *>(&total_patterns), sizeof(uint32_t));
    if (!in_file)
    {
        return false;
    }
    return true;
}

// Function to load a batch of frequent patterns.
// 'patterns_remaining' is passed by reference so that it can be updated as patterns are loaded.
// 'batch_size' is the maximum number of patterns to load in one call.
bool load_frequent_patterns_batched(std::ifstream &in_file,
                                    uint32_t &patterns_remaining, // should be total_patterns from init function
                                    std::vector<Peregrine::SmallGraph> &batched_patterns,
                                    std::vector<Peregrine::SmallGraph> &unlabeled_patterns,
                                    std::vector<Peregrine::AnalyzedPattern> &unlabeled_analyzed_patterns,
                                    const uint32_t batch_size)
{
    batched_patterns.clear();
    if (!in_file)
    {
        return false;
    }

    uint32_t counter = 0;
    while (counter < batch_size && patterns_remaining > 0)
    {
        Peregrine::SmallGraph graph;
        if (Peregrine::deserialize_pattern(graph, unlabeled_patterns, unlabeled_analyzed_patterns, in_file))
        {
            batched_patterns.push_back(graph);
            counter++;
            patterns_remaining--;
        }
        else
        {
            return false;
        }
    }
    return true;
}

bool load_frequent_patterns_labeling_key_batched(std::ifstream &in_file,
                                                 uint32_t &patterns_remaining,
                                                 std::vector<std::vector<uint32_t>> &batched_labeling_keys,
                                                 const uint32_t batch_size)
{
    batched_labeling_keys.clear();
    if (!in_file)
    {
        return false;
    }

    uint32_t counter = 0;
    while (counter < batch_size && patterns_remaining > 0)
    {
        uint32_t key_size = 0;
        in_file.read(reinterpret_cast<char *>(&key_size), sizeof(uint32_t));
        if (!in_file || key_size == 0)
        {
            return false;
        }

        std::vector<uint32_t> labeling_key(key_size);
        in_file.read(reinterpret_cast<char *>(labeling_key.data()), key_size * sizeof(uint32_t));
        if (!in_file)
        {
            return false;
        }

        batched_labeling_keys.push_back(labeling_key);
        counter++;
        patterns_remaining--;
    }
    return true;
}

void erase_file(std::string file_path) {
    std::ofstream ofs(file_path, std::ofstream::out | std::ofstream::trunc);
    if (!ofs) {
        std::cerr << "Error opening file: " << file_path << std::endl;
    }
}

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

// TODO: use labeling key but not pattern for less memory consumption
void extend_candidate_patterns_labeling_key(std::vector<Peregrine::SmallGraph> &candidate_patterns,
                                            const std::vector<Peregrine::SmallGraph> &freq_patterns,
                                            const std::vector<Peregrine::SmallGraph> &infrequent_patterns,
                                            std::vector<Peregrine::SmallGraph> &unlabeled_patterns,
                                            std::vector<Peregrine::AnalyzedPattern> &unlabeled_analyzed_patterns,
                                            const bool extension_strategy,
                                            const std::unordered_set<uint64_t> &frequent_edges_hash,
                                            const uint32_t batched_size = 100000)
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

// TODO: use labeling key but not pattern for less memory consumption
void extend_candidate_patterns_backtrack(std::vector<Peregrine::SmallGraph> &candidate_patterns,
                                         const uint32_t step,
                                         const std::vector<Peregrine::SmallGraph> &freq_patterns,
                                         std::vector<Peregrine::SmallGraph> &unlabeled_patterns,
                                         std::vector<Peregrine::AnalyzedPattern> &unlabeled_analyzed_patterns,
                                         const bool extension_strategy,
                                         const std::unordered_set<uint64_t> &frequent_edges_hash,
                                         const uint32_t batched_size = 10000)
{
    candidate_patterns.clear();

    if (freq_patterns.size() == 0)
    {
        return;
    }

    assert(step > 1 && "Backtrack only works for step > 1");

    /* generate size - 1 unlabeled patterns*/
    uint32_t prev_step = step - 1;
    std::vector<Peregrine::SmallGraph> reduced_unlabeled_patterns = Peregrine::PatternGenerator::all(prev_step, false, false);
    std::vector<Peregrine::AnalyzedPattern> reduced_analyzed_patterns(reduced_unlabeled_patterns.size());
    for (size_t i = 0; i < reduced_unlabeled_patterns.size(); i++)
    {
        reduced_unlabeled_patterns[i].set_unlabeled_pattern_idx(i);
        reduced_analyzed_patterns[i] = Peregrine::AnalyzedPattern(reduced_unlabeled_patterns[i]);
    }

    /* generate size - 1 frequent pattern labeling key */
    std::unordered_set<std::vector<uint32_t>> freq_labeling_key;
    uint32_t freq_process_counter = 0;
    std::vector<Peregrine::SmallGraph> batched_freq_patterns;
    while (freq_process_counter < freq_patterns.size())
    {
        batched_freq_patterns.clear();
        for (uint32_t i = 0; i < batched_size && freq_process_counter < freq_patterns.size(); ++i)
        {
            batched_freq_patterns.push_back(freq_patterns[freq_process_counter]);
            freq_process_counter++;
        }

        for (auto &fp : batched_freq_patterns)
        {
            fp.set_labelling(Peregrine::Graph::LABELLED);
            std::vector<uint32_t> fp_labeling_key = Peregrine::gen_unique_labeling_key(fp, reduced_unlabeled_patterns, reduced_analyzed_patterns);
            freq_labeling_key.insert(fp_labeling_key);
        }
    }

    // extend the frequent patterns
    std::unordered_set<std::vector<uint32_t>> extended_freq_labeling_key;
    batched_freq_patterns.clear();
    freq_process_counter = 0;
    while (freq_process_counter < freq_patterns.size())
    {
        batched_freq_patterns.clear();
        for (uint32_t i = 0; i < batched_size && freq_process_counter < freq_patterns.size(); ++i)
        {
            batched_freq_patterns.push_back(freq_patterns[freq_process_counter]);
            freq_process_counter++;
        }
        
        printf("batched input freq_patterns size: %lu\n", batched_freq_patterns.size());

        std::vector<Peregrine::SmallGraph> extended_freq_patterns = Peregrine::PatternGenerator::extend(batched_freq_patterns, extension_strategy, false, frequent_edges_hash);

        // different number of patterns in extended_freq_patterns and batched_freq_patterns due to the label range extraction in extend function
        // printf("extended_freq_patterns size: %lu\n", extended_freq_patterns.size());
        uint32_t prof_batch_cand_size = 0;

        for (auto &fp : extended_freq_patterns)
        {
            fp.set_labelling(Peregrine::Graph::LABELLED);
            std::vector<uint32_t> fp_labeling_key = Peregrine::gen_unique_labeling_key(fp, unlabeled_patterns, unlabeled_analyzed_patterns);

            if (extended_freq_labeling_key.find(fp_labeling_key) == extended_freq_labeling_key.end())
            {
                // new unique pattern not in the extended_freq_labeling_key
                bool is_frequent = true;

                std::vector<std::vector<uint32_t>> reduced_labeling_key = fp.gen_componment_subgraph_labeling_keys(reduced_unlabeled_patterns, reduced_analyzed_patterns);
                for (auto &rlk : reduced_labeling_key)
                {
                    if (freq_labeling_key.find(rlk) == freq_labeling_key.end())
                    {
                        is_frequent = false;
                        break;
                    }
                }

                if (is_frequent)
                {
                    extended_freq_labeling_key.insert(fp_labeling_key);
                    uint32_t unlabeled_pattern_idx = fp_labeling_key.back();
                    std::vector<uint32_t> labels_arr = fp_labeling_key;
                    labels_arr.pop_back();
                    candidate_patterns.push_back(Peregrine::SmallGraph(unlabeled_patterns[unlabeled_pattern_idx], labels_arr));
                    prof_batch_cand_size++;
                }
            }
        }

        print_proc_mem("proc_mem after batch extension - ");
        printf("batched output candidate_patterns size: %u\n", prof_batch_cand_size);
    }

    printf("candidate_patterns size: %lu\n", candidate_patterns.size());
}

// TODO: use a global context for the unlabeled_patterns and unlabeled_analyzed_patterns
// Updated function to process frequent patterns from a file
void extend_candidate_patterns_backtrack_ooc(const std::string &candidate_patterns_filename,
                                             const std::string &freq_patterns_filename,
                                             const uint32_t step,
                                             std::vector<Peregrine::SmallGraph> &unlabeled_patterns,
                                             std::vector<Peregrine::AnalyzedPattern> &unlabeled_analyzed_patterns,
                                             const bool extension_strategy,
                                             const std::unordered_set<uint64_t> &frequent_edges_hash,
                                             uint32_t batched_size = 10000)
{
    if (step == 1)
    {
        return;
    }

    assert(step > 1 && "Backtrack only works for step > 1");\

    /* generate size - 1 unlabeled patterns*/
    uint32_t prev_step = step - 1;
    std::vector<Peregrine::SmallGraph> reduced_unlabeled_patterns = Peregrine::PatternGenerator::all(prev_step, false, false);
    std::vector<Peregrine::AnalyzedPattern> reduced_analyzed_patterns(reduced_unlabeled_patterns.size());
    for (size_t i = 0; i < reduced_unlabeled_patterns.size(); i++)
    {
        reduced_unlabeled_patterns[i].set_unlabeled_pattern_idx(i);
        reduced_analyzed_patterns[i] = Peregrine::AnalyzedPattern(reduced_unlabeled_patterns[i]);
    }

    /* generate size - 1 frequent pattern labeling key */
    std::ifstream in_file(freq_patterns_filename);
    if (!in_file)
    {
        throw std::runtime_error("Error: Cannot open file for reading: " + freq_patterns_filename);
    }

    // printf("in_file opened\n");

    std::vector<std::vector<uint32_t>> freq_labeling_key;
    if (!load_frequent_pattern_labeling_keys(freq_labeling_key, in_file))
    {
        throw std::runtime_error("Error: Cannot read frequent pattern labeling keys from file: " + freq_patterns_filename);
    }
    std::unordered_set<std::vector<uint32_t>> freq_labeling_key_set(freq_labeling_key.begin(), freq_labeling_key.end());
    in_file.close();

    printf("freq_labeling_key size: %lu\n", freq_labeling_key.size());

    /* generate size frequent pattern labeling key */
    uint32_t cand_pattern_size = 0;
    std::ofstream out_file(candidate_patterns_filename);
    if (!out_file)
    {
        throw std::runtime_error("Error: Cannot open file for writing: " + candidate_patterns_filename);
    }
    init_store_frequent_patterns_batched(out_file);

    uint32_t freq_process_counter = 0;
    std::unordered_set<std::vector<uint32_t>> extended_freq_labeling_key_set;
    while (freq_process_counter < freq_labeling_key.size())
    {
        std::vector<Peregrine::SmallGraph> batched_freq_patterns;
        for (uint32_t i = 0; i < batched_size && freq_process_counter < freq_labeling_key.size(); ++i)
        {
            std::vector<uint32_t> labels = freq_labeling_key[freq_process_counter];
            uint32_t unlabeled_pattern_idx = labels.back();
            labels.pop_back();
            // TODO: a check is missing here for the unlabeled pattern size and the labeling key pattern size
            batched_freq_patterns.push_back(Peregrine::SmallGraph(reduced_unlabeled_patterns[unlabeled_pattern_idx], labels));
            freq_process_counter++;
        }

        printf("batched input freq_patterns size: %lu\n", batched_freq_patterns.size());

        std::vector<Peregrine::SmallGraph> extended_freq_patterns = Peregrine::PatternGenerator::extend(batched_freq_patterns, extension_strategy, false, frequent_edges_hash);


        uint32_t prof_batch_cand_size = 0;
        std::vector<std::vector<uint32_t>> extended_freq_labeling_key;
        for (auto &fp : extended_freq_patterns)
        {
            fp.set_labelling(Peregrine::Graph::LABELLED);
            std::vector<uint32_t> fp_labeling_key = Peregrine::gen_unique_labeling_key(fp, unlabeled_patterns, unlabeled_analyzed_patterns);

            if (extended_freq_labeling_key_set.find(fp_labeling_key) == extended_freq_labeling_key_set.end())
            {
                // new unique pattern not in the extended_freq_labeling_key
                bool is_frequent = true;

                std::vector<std::vector<uint32_t>> reduced_labeling_key = fp.gen_componment_subgraph_labeling_keys(reduced_unlabeled_patterns, reduced_analyzed_patterns);
                for (auto &rlk : reduced_labeling_key)
                {
                    if (freq_labeling_key_set.find(rlk) == freq_labeling_key_set.end())
                    {
                        is_frequent = false;
                        break;
                    }
                }

                if (is_frequent)
                {

                    // printf("extended_freq_labeling_key: %s\n", utils::vec_to_string(fp_labeling_key).c_str());
                    extended_freq_labeling_key_set.insert(fp_labeling_key);
                    extended_freq_labeling_key.push_back(fp_labeling_key);
                    prof_batch_cand_size++;
                }
            }
        }

        print_proc_mem("proc_mem after batch extension - ");
        printf("batched output candidate_patterns size: %u\n", prof_batch_cand_size);

        cand_pattern_size += extended_freq_labeling_key.size();
        store_frequent_patterns_labeling_key_batched(extended_freq_labeling_key, out_file);
    }
    done_store_frequent_patterns_batched(cand_pattern_size, out_file);
    out_file.close();

    printf("Candidate patterns size: %u\n", cand_pattern_size);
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
