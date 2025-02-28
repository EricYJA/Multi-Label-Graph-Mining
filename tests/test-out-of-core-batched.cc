#include <sys/types.h>
#include <sys/stat.h>
#include <unistd.h>
#include <chrono>

#include "Peregrine.hh"

#include "../apps/fsm-multi-utils.hh"

int main()
{
    std::vector<Peregrine::SmallGraph> s3_unlabeled_patterns = Peregrine::PatternGenerator::all(3, false, false);
    std::vector<Peregrine::AnalyzedPattern> s3_analyzed_patterns(s3_unlabeled_patterns.size());
    for (size_t i = 0; i < s3_unlabeled_patterns.size(); i++)
    {
        s3_unlabeled_patterns[i].set_unlabeled_pattern_idx(i);
        s3_analyzed_patterns[i] = Peregrine::AnalyzedPattern(s3_unlabeled_patterns[i]);
    }

    std::vector<Peregrine::SmallGraph> patterns_array(8);

    Peregrine::SmallGraph p1;
    p1.add_edge(1, 2);
    p1.add_edge(1, 3);
    p1.add_edge(2, 3);

    p1.set_label(1, 1);
    p1.set_label(2, 2);
    p1.set_label(3, 3);

    patterns_array[0] = p1;

    Peregrine::SmallGraph p2;
    p2.add_edge(1, 2);
    p2.add_edge(2, 3);
    p2.add_edge(1, 4);

    p2.set_label(1, 1);
    p2.set_label(2, 2);
    p2.set_label(3, 3);
    p2.set_label(4, 4);

    patterns_array[1] = p2;

    Peregrine::SmallGraph p3;
    p3.add_edge(1, 3);
    p3.add_edge(2, 3);
    p3.add_edge(1, 4);

    p3.set_label(1, 1);
    p3.set_label(2, 2);
    p3.set_label(3, 3);
    p3.set_label(4, 4);

    patterns_array[2] = p3;

    Peregrine::SmallGraph p4;
    p4.add_edge(1, 2);
    p4.add_edge(1, 3);
    p4.add_edge(1, 4);

    p4.set_label(1, 1);
    p4.set_label(2, 2);
    p4.set_label(3, 3);
    p4.set_label(4, 4);

    patterns_array[3] = p4;

    Peregrine::SmallGraph p5;
    p5.add_edge(1, 2);
    p5.add_edge(2, 3);
    p5.add_edge(3, 4);

    p5.set_label(1, 12);
    p5.set_label(2, 13);
    p5.set_label(3, 14);
    p5.set_label(4, 15);

    patterns_array[4] = p5;

    Peregrine::SmallGraph p6;
    p6.add_edge(1, 2);
    p6.add_edge(1, 3);
    p6.add_edge(2, 4);

    p6.set_label(1, 16);
    p6.set_label(2, 17);
    p6.set_label(3, 18);
    p6.set_label(4, 19);

    patterns_array[5] = p6;

    Peregrine::SmallGraph p7;
    p7.add_edge(1, 2);
    p7.add_edge(2, 3);
    p7.add_edge(1, 4);

    p7.set_label(1, 20);
    p7.set_label(2, 21);
    p7.set_label(3, 22);
    p7.set_label(4, 23);

    patterns_array[6] = p7;

    Peregrine::SmallGraph p8;
    p8.add_edge(1, 2);
    p8.add_edge(2, 3);
    p8.add_edge(1, 3);

    p8.set_label(1, 24);
    p8.set_label(2, 25);
    p8.set_label(3, 26);

    patterns_array[7] = p8;

    printf("========== Original Patterns ==========\n");
    for (auto &p : patterns_array)
    {
        printf("%s\n", p.to_string().c_str());
    }

    std::string freq_pattern_file_path = "bin/test-patterns.bin";

    std::ofstream out_file(freq_pattern_file_path);
    init_store_frequent_patterns_batched(out_file);

    /* ---------- Store Patterns ---------- */
    uint32_t batched_size = 3;
    uint32_t process_counter = 0;
    uint32_t pattern_size = 0;
    while (process_counter < patterns_array.size())
    {
        std::vector<Peregrine::SmallGraph> batched_patterns;
        for (uint32_t i = 0; i < batched_size && process_counter < patterns_array.size(); ++i)
        {
            batched_patterns.push_back(patterns_array[process_counter]);
            process_counter++;
        }

        pattern_size += batched_patterns.size();

        store_frequent_patterns_batched(batched_patterns, s3_unlabeled_patterns, s3_analyzed_patterns, out_file);
    }
    done_store_frequent_patterns_batched(pattern_size, out_file);
    out_file.close();

    /* ---------- Load Patterns ---------- */
    std::vector<Peregrine::SmallGraph> patterns_array_io;
    std::vector<Peregrine::SmallGraph> tmp_batched_patterns;
    std::ifstream in_file(freq_pattern_file_path);
    uint32_t patterns_remaining = 0;
    init_load_frequent_patterns_batched(in_file, patterns_remaining);
    while (patterns_remaining > 0)
    {
        load_frequent_patterns_batched(in_file, patterns_remaining, tmp_batched_patterns, s3_unlabeled_patterns, s3_analyzed_patterns, batched_size);
        patterns_array_io.insert(patterns_array_io.end(), tmp_batched_patterns.begin(), tmp_batched_patterns.end());
    }
    in_file.close();

    printf("========== Loaded Patterns ==========\n");
    for (auto &p : patterns_array_io)
    {
        printf("%s\n", p.to_string().c_str());
    }

    printf("========== Test Generating Candidate Patterns ==========\n");
    std::vector<uint64_t> frequent_edges_hash;
    uint64_t edge_hash = (static_cast<uint64_t>(1) << 32) | static_cast<uint64_t>(2);
    frequent_edges_hash.push_back(edge_hash);
    edge_hash = (static_cast<uint64_t>(1) << 32) | static_cast<uint64_t>(3);
    frequent_edges_hash.push_back(edge_hash);
    edge_hash = (static_cast<uint64_t>(1) << 32) | static_cast<uint64_t>(4);
    frequent_edges_hash.push_back(edge_hash);
    edge_hash = (static_cast<uint64_t>(2) << 32) | static_cast<uint64_t>(3);
    frequent_edges_hash.push_back(edge_hash);

    std::string cand_pattern_file_path = "bin/cand-patterns.bin";

    std::vector<Peregrine::SmallGraph> s4_unlabeled_patterns = Peregrine::PatternGenerator::all(4, false, false);
    std::vector<Peregrine::AnalyzedPattern> s4_analyzed_patterns(s4_unlabeled_patterns.size());
    for (size_t i = 0; i < s4_unlabeled_patterns.size(); i++)
    {
        s4_unlabeled_patterns[i].set_unlabeled_pattern_idx(i);
        s4_analyzed_patterns[i] = Peregrine::AnalyzedPattern(s4_unlabeled_patterns[i]);
    }

    extend_candidate_patterns_backtrack_ooc(cand_pattern_file_path, freq_pattern_file_path, 4, s4_unlabeled_patterns, s4_analyzed_patterns, false, std::unordered_set<uint64_t>(frequent_edges_hash.begin(), frequent_edges_hash.end()));

    std::vector<Peregrine::SmallGraph> candidate_patterns;
    std::ifstream in_file_cand(cand_pattern_file_path);
    load_frequent_patterns(candidate_patterns, s4_unlabeled_patterns, s4_analyzed_patterns, in_file_cand);

    for (auto &p : candidate_patterns)
    {
        printf("%s\n", p.to_string().c_str());
    }


    return 0;
}