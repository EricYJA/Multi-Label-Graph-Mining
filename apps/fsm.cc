#include <sys/types.h>
#include <sys/stat.h>
#include <unistd.h>
#include <chrono>
#include "Peregrine.hh"

#include "Domain.hh"

void init_edge_discovery(bool extension_strategy,
                         uint64_t threshold,
                         uint32_t nthreads,
                         Peregrine::DataGraph &dg,
                         std::vector<Peregrine::SmallGraph> &infrequent_patterns,
                         std::vector<Peregrine::SmallGraph> &freq_patterns,
                         std::vector<uint64_t> &supports,
                         std::unordered_set<uint64_t> &frequent_edges_hash,
                         const auto &view) {
    /* ---------- Generate Unlabeled Patterns ---------- */
    std::vector<Peregrine::SmallGraph> patterns = Peregrine::PatternGenerator::all(1, extension_strategy, false);

    for (auto &p: patterns) {
        p.set_labelling(Peregrine::Graph::UNLABELLED);
        DEBUG_PRINT("Initial ALL pattern: %s\n", p.to_string().c_str());
    }

    /* ---------- Set User Process Function Handeling Complete Match ---------- */
    const auto process = [&](auto &&a, auto &&cm) {
        std::vector<uint32_t> labels;

        std::string original_mapping_str;
        for (auto v: cm.mapping) {
            original_mapping_str += std::to_string(dg.original_id(v)) + " ";
            labels.push_back(dg.label(v));
        }

        std::pair<std::vector<uint32_t>, std::vector<uint32_t>> canonical_labeling_vseq = Peregrine::Context::current_pattern->get_canonical_labeling_and_vseq(
                labels, cm.mapping);

        Peregrine::SmallGraph current(Peregrine::Context::current_pattern->query_graph, canonical_labeling_vseq.first);

        // TODO: no frequent candicates, check everything, though only one case for automorphism for one edge
        // e_i (u_i, u_j), there's automorphism if label(u_i) == label(u_j)
        // can do better than constructing the AnalyzedPattern
        Peregrine::AnalyzedPattern current_ap(current);

        DEBUG_PRINT(
                "Complete Match: %s | %s \n Labels: %s \n Current SmallGraph: %s - %lu \n Current aut mapping: %s | \n canonical labeling: %s \n vseq: %s\n\n",
                original_mapping_str.c_str(),
                cm.to_string().c_str(),
                utils::vec_to_string(labels).c_str(),
                current.to_string().c_str(),
                current.bliss_hash(),
                utils::vec_to_string(current_ap.aut_map).c_str(),
                utils::vec_to_string(canonical_labeling_vseq.first).c_str(),
                utils::vec_to_string(canonical_labeling_vseq.second).c_str());

        a.map_with_aut(canonical_labeling_vseq.first, canonical_labeling_vseq.second, current_ap.aut_map);
    };

    /* ---------- Matching and Filtering Result ---------- */
    freq_patterns.clear();
    supports.clear();
    auto psupps = Peregrine::match<Peregrine::Pattern, IndyDomain, Peregrine::AT_THE_END, Peregrine::UNSTOPPABLE>(dg,
                                                                                                                  patterns,
                                                                                                                  nthreads,
                                                                                                                  process,
                                                                                                                  view);

    INFO_PRINT("Step 1: %lu matched patterns\n", psupps.size());

    INFO_PRINT("Step 1 MNI size: %lu\n", psupps.size());

    for (const auto &[p, supp]: psupps) {
        if (supp >= threshold) {
            freq_patterns.push_back(p);
            supports.push_back(supp);

            // default edge induced, step 1 means one edge
            uint32_t head = std::min(p.get_labels()[0], p.get_labels()[1]);
            uint32_t tail = std::max(p.get_labels()[0], p.get_labels()[1]);
            uint64_t edge_hash = (static_cast<uint64_t>(head) << 32) | static_cast<uint64_t>(tail);
            frequent_edges_hash.insert(edge_hash);
        } else {
            infrequent_patterns.push_back(p);
        }
    }

    INFO_PRINT("Step 1: %lu frequent patterns\n", freq_patterns.size());

    DEBUG_PRINT("freq edge hash size: %lu\n", frequent_edges_hash.size());
}

int main(int argc, char *argv[]) {
    if (argc < 4) {
        std::cerr << "USAGE: " << argv[0] << " <data graph> <max size> <support threshold> [vertex-induced] [# threads]"
                  << std::endl;
        return -1;
    }

    const std::string data_graph_name(argv[1]);
    uint32_t k = std::stoi(argv[2]);

    uint64_t threshold = std::stoi(argv[3]);

    size_t nthreads = std::thread::hardware_concurrency();
    bool extension_strategy = Peregrine::PatternGenerator::EDGE_BASED;

    uint32_t step = 1;

    // decide whether user provided # threads or extension strategy
    if (argc == 5) {
        std::string arg(argv[4]);
        if (arg.starts_with("v")) // asking for vertex-induced
        {
            extension_strategy = Peregrine::PatternGenerator::VERTEX_BASED;
            step = 2;
        } else if (!arg.starts_with("e")) // not asking for edge-induced
        {
            nthreads = std::stoi(arg);
        }
    } else if (argc == 6) {
        for (std::string arg: {argv[4], argv[5]}) {
            if (arg.starts_with("v")) // asking for vertex-induced
            {
                extension_strategy = Peregrine::PatternGenerator::VERTEX_BASED;
                step = 2;
            } else if (!arg.starts_with("e")) // not asking for edge-induced
            {
                nthreads = std::stoi(arg);
            }
        }
    }

    const auto view = [](auto &&v) { return v.get_support(); };

    std::vector<uint64_t> supports;
    std::vector<Peregrine::SmallGraph> freq_patterns;
    std::vector<Peregrine::SmallGraph> infrequent_patterns;

    DEBUG_PRINT("Modified unlabeled based matching\n");

    std::cout << k << "-FSM with threshold " << threshold << std::endl;

    Peregrine::DataGraph dg(data_graph_name);

    /* // TESTING SumPA
    Peregrine::SmallGraph dg_s;
    dg_s.add_edge(1,2).add_edge(2, 3).add_edge(3, 4).add_edge(4, 7).add_edge(3, 7).add_edge(2, 7).add_edge(3, 6).add_edge(2,6).add_edge(6, 7).add_edge(6, 5).add_edge(7, 8);
    Peregrine::DataGraph dg(dg_s);
    */

    INFO_PRINT("Data graph: %s estimate size: %d B\n", data_graph_name.c_str(), dg.get_estimate_memory_usage());
    INFO_PRINT("#v: %u\n#e: %lu\n", dg.get_vertex_count(), dg.get_edge_count());

    /*----- Params for pruning ----- */
    std::unordered_set<uint64_t> frequent_edges_hash;
    std::unordered_set<uint64_t> frequent_patterns_hash;
    std::unordered_set<uint64_t> infrequent_patterns_hash;

    /* ----- For calculating automorphism ----- */
    std::unordered_map<uint64_t, Peregrine::AnalyzedPattern> candidate_patterns_map; // essentially the extended frequent patterns exclude the extended infrequent patterns

    init_edge_discovery(extension_strategy, threshold, nthreads, dg, infrequent_patterns, freq_patterns, supports,
                        frequent_edges_hash, view);

    step += 1;

    while (step <= k) {
        /* ---------- Get Candidate Patterns ---------- */
        if (!freq_patterns.empty()) {
            std::vector<Peregrine::SmallGraph> candidates = Peregrine::PatternGenerator::extend(freq_patterns,
                                                                                                extension_strategy,
                                                                                                false,
                                                                                                frequent_edges_hash);

            std::vector<Peregrine::SmallGraph> infreq_candidates = Peregrine::PatternGenerator::extend(
                    infrequent_patterns, extension_strategy, false, frequent_edges_hash);

            // TODO: use bliss hash for pruning for now, should fine a faster isomorphic checking for unlabeled marching
            // May use VF2++/VF3 for isomorphic checking ref https://www.sciencedirect.com/science/article/pii/S0166218X18300829
            // VF2++/VF3 can generate vertex mapping for label reordering
            // May use eigen valus and degree sequence for isomorphic checking https://deepblue.lib.umich.edu/bitstream/handle/2027.42/135469/blms0321.pdf]

            for (auto &c: infreq_candidates) {

                // check infrequent patterns
                DEBUG_PRINT("Initial infrequent pattern: %s - hash: %lu\n", c.to_string().c_str(), c.bliss_hash());

                c.set_labelling(Peregrine::Graph::UNLABELLED);
                infrequent_patterns_hash.insert(c.bliss_hash());
            }

            for (auto &c: candidates) {
                c.set_labelling(Peregrine::Graph::LABELLED);

                INFO_PRINT("Initial candidate pattern: %s - hash: %lu\n", c.to_string().c_str(), c.bliss_hash());

                if (infrequent_patterns_hash.find(c.bliss_hash()) != infrequent_patterns_hash.end()) {
                    // if the candidate is not frequent, skip it
                    DEBUG_PRINT("Skip infrequent pattern: %s\n", c.to_string().c_str());
                    continue;
                }

                candidate_patterns_map[c.bliss_hash()] = Peregrine::AnalyzedPattern(c);

                printf("Candidate pattern aut map: %s\n",
                       utils::vec_to_string(candidate_patterns_map[c.bliss_hash()].aut_map).c_str());

                frequent_patterns_hash.insert(c.bliss_hash());
            }
        }

        /* ---------- Generate Unlabeled Patterns ---------- */
        std::vector<Peregrine::SmallGraph> patterns = Peregrine::PatternGenerator::all(step, extension_strategy, false);

        /* // TESTING SumPA
        Peregrine::SmallGraph p1,p2,p3,p4;
        std::vector<Peregrine::SmallGraph> patterns;
        p1.add_edge(1, 2).add_edge(2, 3).add_edge(3, 4).add_edge(4,1).add_edge(1, 3).add_edge(3, 5);
        patterns.push_back(p1);

        p2.add_edge(2, 3).add_edge(3, 4).add_edge(4,1).add_edge(1, 3).add_edge(3, 5);
        patterns.push_back(p2);

        p3.add_edge(1, 2).add_edge(2, 3).add_edge(3, 4).add_edge(4,1).add_edge(4, 2).add_edge(3, 5);
        patterns.push_back(p3);

        p4.add_edge(1, 2).add_edge(2, 3).add_edge(3, 4).add_edge(4,1).add_edge(4, 2).add_edge(3, 5).add_edge(1, 3).add_edge(2, 5);
        patterns.push_back(p4);
         */

        // TODO: we don't need to do this since the default is unlabelled
        for (auto &p: patterns) {
            p.set_labelling(Peregrine::Graph::UNLABELLED);
            DEBUG_PRINT("Initial ALL pattern: %s\n", p.to_string().c_str());
        }

        Peregrine::PatternAnalyzer pa(patterns);
        pa.extract_scs();
        pa.calculate_cost();
        pa.group_scs_patterns();
        Peregrine::PatternsMatchingScheme ps_m_scheme = pa.create_patterns_matching_scheme();

        /* ---------- Set User Process Function Handeling Complete Match ---------- */
        const auto process = [&](auto &&a, auto &&cm) {

            std::unordered_map<uint32_t , std::unordered_set<std::vector<uint32_t>> > cms_mapping;

            // SumPA scheme driven matching TODO: better way to get hash? (by reusing?)
            uint64_t current_hash = Peregrine::Context::current_pattern->query_graph.bliss_hash();

            if (ps_m_scheme.schemes.find(current_hash) == ps_m_scheme.schemes.end() ) {
                DEBUG_PRINT("-----------------WARNING: hash not found in schemes: ------------------\n");
                return ;
            }

            // check if the pattern is a reduced pattern or not
            if (!ps_m_scheme.schemes[current_hash].patterns_properties.begin()->second.nscs_bitmap.empty()) {

                std::unordered_set<uint32_t> n_cs;
                std::unordered_map<uint32_t, uint32_t> cs;
                for (int i=0; i< cm.mapping.size(); i++) {
                    cs[cm.mapping[i]] = i;
                }
                for (int i=0; i< cm.mapping.size(); i++) {
                    auto adj = dg.get_adj(cm.mapping[i]);
                    for (uint32_t j = 0; j < adj.length; ++j) {
                        if (cs.find(adj.ptr[j]) == cs.end()) {
                            n_cs.insert(adj.ptr[j]);
                        }
                    }
                }
                std::string original_cs_str;
                for (auto v: cs) {
                    original_cs_str += std::to_string(dg.original_id(v.first))+ ":" +std::to_string(v.second) + " ";
                }

                std::string original_ncs_str;
                for (auto v: n_cs) {
                    original_ncs_str += std::to_string(dg.original_id(v)) + " ";
                }

                std::unordered_map<std::string, std::vector<uint32_t>> dg_nscs_bitmap;
                for (uint32_t n_cs_v:n_cs) {
                    std::string bits(cm.mapping.size(), '0');
                    auto adj = dg.get_adj(n_cs_v);
                    for (uint32_t j = 0; j < adj.length; ++j) {
                        if (cs.find(adj.ptr[j]) != cs.end()) {
                            bits[cs[adj.ptr[j]]] = '1';
                        }
                    }

                    // Function to generate all combinations where we flip '1' to '0' and exclude '000'
                    auto generateBitsCombinations = [&](const std::string &bs) {
                        std::vector<std::string> cbs;
                        cbs.push_back(bs);
                        int n = bs.size();

                        for (int mask = 0; mask < (1 << n); ++mask) {
                            std::string combination = bs;

                            for (int i = 0; i < n; ++i) {
                                if (mask & (1 << i)) {
                                    combination[i] = '0';
                                }
                            }

                            if (combination != std::string(n, '0') && combination != bs) {
                                cbs.push_back(combination);
                            }
                        }
                        return cbs;
                    };

                    std::vector<std::string> cbs = generateBitsCombinations(bits);
                    for (std::string bs:cbs) {
                        dg_nscs_bitmap[bs].push_back(n_cs_v);
                    }
                }
                for (auto &[pattern_id, pattern_properties] : ps_m_scheme.schemes[current_hash].patterns_properties) {
                    bool pattern_exists = true;
                    for (auto &[bits, count]: pattern_properties.nscs_bitmap) {
                        if (dg_nscs_bitmap.find(bits) != dg_nscs_bitmap.end()) {
                            if (count.size() > dg_nscs_bitmap[bits].size()) {
                                pattern_exists = false;
                                break;
                            }
                        } else {
                            pattern_exists = false;
                            break;
                        }
                    }
                    if (pattern_exists) {

                        std::function<void(const std::vector<uint32_t>&, uint32_t, uint32_t, std::vector<uint32_t>&, std::vector<std::vector<uint32_t>>&)> combine;
                        combine = [&](const std::vector<uint32_t>& vec, uint32_t r, uint32_t start, std::vector<uint32_t>& current, std::vector<std::vector<uint32_t>>& results) {

                            if (current.size() == r) {
                                results.push_back(current);
                                return;
                            }
                            for (uint32_t i = start; i <= vec.size() - (r - current.size()); ++i) {
                                current.push_back(vec[i]);
                                combine(vec, r, i + 1, current, results);
                                current.pop_back();
                            }
                        };

                        std::function<void(const std::vector<std::vector<uint32_t>>&, const std::vector<uint32_t>&, std::vector<std::vector<uint32_t>>&, std::vector<uint32_t>&, std::unordered_set<uint32_t>&, uint32_t)> generateCombinations;
                        generateCombinations = [&](const std::vector<std::vector<uint32_t>>& A, const std::vector<uint32_t>& R, std::vector<std::vector<uint32_t>>& result, std::vector<uint32_t>& current, std::unordered_set<uint32_t >& used, uint32_t index) {
                            if (index == A.size()) {
                                result.push_back(current);
                                return;
                            }

                            std::vector<std::vector<uint32_t>> combinations;
                            std::vector<uint32_t> temp;
                            combine(A[index], R[index], 0, temp, combinations);

                            for (const auto& comb : combinations) {
                                bool valid = true;
                                for (int num : comb) {
                                    if (used.find(num) != used.end()) {
                                        valid = false;
                                        break;
                                    }
                                }
                                if (valid) {
                                    for (int num : comb) {
                                        current.push_back(num);
                                        used.insert(num);
                                    }
                                    generateCombinations(A, R, result, current, used, index + 1);
                                    for (int num : comb) {
                                        current.pop_back();
                                        used.erase(num);
                                    }
                                }
                            }
                        };

                        std::vector<std::vector<uint32_t>> A;
                        std::vector<std::vector<uint32_t>> R;
                        std::vector<uint32_t> R_sizes;
                        for (auto &[bits, n_cs_vs]: pattern_properties.nscs_bitmap) {
                            A.push_back(dg_nscs_bitmap[bits]);
                            R.push_back(n_cs_vs);
                            R_sizes.push_back(n_cs_vs.size());
                        }

                        std::vector<std::vector<uint32_t>> combinations;
                        std::vector<uint32_t> current;
                        std::unordered_set<uint32_t> used;
                        generateCombinations(A, R_sizes, combinations, current, used, 0);

                        std::vector<uint32_t> cm_mapping(patterns[pattern_id].num_vertices());
                        for (auto &[canon_index, original_index]:pattern_properties.original_indexes) {
                            cm_mapping[original_index - 1] = cm.mapping[canon_index - 1];
                        }
                        for (auto &comb:combinations) {
                            std::vector<uint32_t> c_cm_mapping = cm_mapping;
                            for (uint32_t i =0; i <R.size(); i++) {
                                for (uint32_t j =0; j <R[i].size(); j++) {
                                    if ( i==0) {
                                        c_cm_mapping[R[i][j] - 1] = comb[j];
                                    } else {
                                        c_cm_mapping[R[i][j] - 1] = comb[R[i-1].size() + j];
                                    }
                                }
                            }
                            cms_mapping[pattern_id].insert(c_cm_mapping);
                        }
                    }
                }
            }
            else {
                cms_mapping[ps_m_scheme.schemes[current_hash].patterns_properties.begin()->first].insert(cm.mapping);
            }
            /*
             * <---------- Use cms_mapping to get the mappings for each pattern -------->
            */
/*
            for (auto &[pattern_id, cms]:cms_mapping) {

                for (auto &complete_match:cms) {
                    std::vector<uint32_t> labels;

                    std::string original_mapping_str;
                    for (auto v: complete_match) {
                        original_mapping_str += std::to_string(dg.original_id(v)) + " ";
                        labels.push_back(dg.label(v));
                    }

                    Peregrine::AnalyzedPattern azp = Peregrine::AnalyzedPattern(patterns[pattern_id]);

                    std::pair<std::vector<uint32_t>, std::vector<uint32_t>> canonical_labeling_vseq = azp.get_canonical_labeling_and_vseq(
                            labels, complete_match);

                    assert(complete_match.size() == canonical_labeling_vseq.first.size());

                    Peregrine::SmallGraph current(patterns[pattern_id],
                                                  canonical_labeling_vseq.first);

                    assert(frequent_patterns_hash.size() > 0);

                    if (frequent_patterns_hash.find(current.bliss_hash()) == frequent_patterns_hash.end()) {
                        // not a frequent pattern. skip this complete match, TODO: skipped too late? the complete match has been done?
                        DEBUG_PRINT("-----------------WARNING: Skip non-frequent pattern: %s ------------------\n",
                                    current.to_string().c_str());
                        return;
                    }

                    // TODO: first round have been done in the previous step, should be able to skip the first round
                    // Use the canonical labeling to get the automorphism mapping
                    // the extension and the all does not have the same canonical labeling
                    Peregrine::AnalyzedPattern current_ap(current);

                    DEBUG_PRINT(
                            "Complete Match: %s | %s \n Labels: %s \n Current SmallGraph: %s - %lu - %d\n Current aut mapping: %s | \n canonical labeling: %s \n vseq: %s\n\n",
                            original_mapping_str.c_str(),
                            cm.to_string().c_str(),
                            utils::vec_to_string(labels).c_str(),
                            current.to_string().c_str(),
                            current.bliss_hash(),
                            (frequent_patterns_hash.find(current.bliss_hash()) == frequent_patterns_hash.end()),
                            utils::vec_to_string(current_ap.aut_map).c_str(),
                            utils::vec_to_string(canonical_labeling_vseq.first).c_str(),
                            utils::vec_to_string(canonical_labeling_vseq.second).c_str());
                    //std::cout << utils::vec_to_string(canonical_labeling_vseq.first).c_str() << " " << utils::vec_to_string(canonical_labeling_vseq.second).c_str() << " " <<  utils::vec_to_string(current_ap.aut_map).c_str() << std::endl;
                    a.map_with_aut(canonical_labeling_vseq.first, canonical_labeling_vseq.second, current_ap.aut_map);
                }

            }*/


            std::vector<uint32_t> labels;

            std::string original_mapping_str;
            for (auto v: cm.mapping) {
                original_mapping_str += std::to_string(dg.original_id(v)) + " ";
                labels.push_back(dg.label(v));
            }

            std::pair<std::vector<uint32_t>, std::vector<uint32_t>> canonical_labeling_vseq = Peregrine::Context::current_pattern->get_canonical_labeling_and_vseq(
                    labels, cm.mapping);

            Peregrine::SmallGraph current(Peregrine::Context::current_pattern->query_graph,
                                          canonical_labeling_vseq.first);

            assert(frequent_patterns_hash.size() > 0);

            if (frequent_patterns_hash.find(current.bliss_hash()) == frequent_patterns_hash.end()) {
                // not a frequent pattern. skip this complete match, TODO: skipped too late? the complete match has been done?
                DEBUG_PRINT("-----------------WARNING: Skip non-frequent pattern: %s ------------------\n",
                            current.to_string().c_str());
                return;
            }

            // TODO: first round have been done in the previous step, should be able to skip the first round
            // Use the canonical labeling to get the automorphism mapping
            // the extension and the all does not have the same canonical labeling
            Peregrine::AnalyzedPattern current_ap(current);

            DEBUG_PRINT(
                    "Complete Match: %s | %s \n Labels: %s \n Current SmallGraph: %s - %lu - %d\n Current aut mapping: %s | \n canonical labeling: %s \n vseq: %s\n\n",
                    original_mapping_str.c_str(),
                    cm.to_string().c_str(),
                    utils::vec_to_string(labels).c_str(),
                    current.to_string().c_str(),
                    current.bliss_hash(),
                    (frequent_patterns_hash.find(current.bliss_hash()) == frequent_patterns_hash.end()),
                    utils::vec_to_string(current_ap.aut_map).c_str(),
                    utils::vec_to_string(canonical_labeling_vseq.first).c_str(),
                    utils::vec_to_string(canonical_labeling_vseq.second).c_str());

            a.map_with_aut(canonical_labeling_vseq.first, canonical_labeling_vseq.second, current_ap.aut_map);
        };

        /* ---------- Matching and Filtering Result ---------- */
        freq_patterns.clear();
        supports.clear();
        std::vector<Peregrine::SmallGraph> reduced_patterns = ps_m_scheme.get_reduced_patterns();
        auto start_time = std::chrono::high_resolution_clock::now();
        auto psupps = Peregrine::match<Peregrine::Pattern, IndyDomain, Peregrine::AT_THE_END, Peregrine::UNSTOPPABLE>(
                dg, patterns, nthreads, process, view);

        INFO_PRINT("Step %u: %lu matched patterns\n", step, psupps.size());

        INFO_PRINT("Step %u MNI size: %lu\n", step, psupps.size());

        for (const auto &[p, supp]: psupps) {
            if (supp >= threshold) {
                freq_patterns.push_back(p);
                supports.push_back(supp);
            } else {
                infrequent_patterns.push_back(p);
            }

            // print p
            INFO_PRINT("Step %u matched patterns: %s\n", step, p.to_string().c_str());
        }
        auto end_time = std::chrono::high_resolution_clock::now();
        std::chrono::duration<double> duration = end_time - start_time;

        std::cout << "Start Time: " << std::chrono::system_clock::to_time_t(start_time) << std::endl;
        std::cout << "End Time: " << std::chrono::system_clock::to_time_t(end_time) << std::endl;
        std::cout << "Total Time: " << duration.count() << " seconds" << std::endl;

        INFO_PRINT("Step %u: %lu frequent patterns\n", step, freq_patterns.size());

        DEBUG_PRINT("freq edge hash size: %lu\n", frequent_edges_hash.size());

        step++;
    }

    /* ---------- Print Out Result ---------- */
    std::cout << freq_patterns.size() << " frequent patterns: " << std::endl;
    for (uint32_t i = 0; i < freq_patterns.size(); ++i) {
        std::cout << freq_patterns[i].to_string() << ": " << supports[i] << std::endl;
    }

    return 0;
}
