#include <sys/types.h>
#include <sys/stat.h>
#include <unistd.h>

#include "Peregrine.hh"

#include "Domain.hh"

#include "fsm-multi-utils.hh"

int main(int argc, char *argv[])
{
  if (argc < 4)
  {
    std::cerr << "USAGE: " << argv[0] << " <data graph> <max size> <support threshold> [vertex-induced] [# threads]" << std::endl;
    return -1;
  }

  const bool is_multi_valued = true;

  const std::string data_graph_name(argv[1]);
  uint32_t k = std::stoi(argv[2]);

  uint64_t threshold = std::stoi(argv[3]);

  size_t nthreads = std::thread::hardware_concurrency();
  bool extension_strategy = Peregrine::PatternGenerator::EDGE_BASED;

  uint32_t step = 1;

  // decide whether user provided # threads or extension strategy
  if (argc == 5)
  {
    std::string arg(argv[4]);
    if (arg.starts_with("v")) // asking for vertex-induced
    {
      INFO_PRINT("Vertex-induced currently not supported\n");
    }
    else if (!arg.starts_with("e")) // not asking for edge-induced
    {
      nthreads = std::stoi(arg);
    }
  }
  else if (argc == 6)
  {
    for (std::string arg : {argv[4], argv[5]})
    {
      if (arg.starts_with("v")) // asking for vertex-induced
      {
        INFO_PRINT("Vertex-induced currently not supported\n");
      }
      else if (!arg.starts_with("e")) // not asking for edge-induced
      {
        nthreads = std::stoi(arg);
      }
    }
  }

  const auto view = [](auto &&v)
  { return v.get_support(); };

  std::vector<uint64_t> supports;
  std::vector<Peregrine::SmallGraph> freq_patterns;
  std::vector<Peregrine::SmallGraph> infrequent_patterns;
  std::vector<Peregrine::SmallGraph> ul_expanding_patterns;
  std::vector<Peregrine::SmallGraph> candidate_patterns;

  std::vector<uint32_t> ul_expanding_patterns_max_sup;

  DEBUG_PRINT("Modified unlabeled based matching\n");

  std::cout << k << "-FSM with threshold " << threshold << std::endl;

  Peregrine::DataGraph dg(data_graph_name, is_multi_valued);

  INFO_PRINT("Data graph: %s estimate size: %d B\n", data_graph_name.c_str(), dg.get_estimate_memory_usage());
  INFO_PRINT("#v: %u\n#e: %lu\n", dg.get_vertex_count(), dg.get_edge_count());
  INFO_PRINT("Label range: %u - %u\n", dg.get_label_range().first, dg.get_label_range().second);

  /*----- Params for pruning ----- */
  std::unordered_set<uint64_t> frequent_edges_hash;
  std::unordered_set<uint64_t> candidate_patterns_hash;

  /* ----- For calculating automorphism ----- */
  // the key is {first #v element are pattern labels, last #v + 1 element is the unlabeled graph index from input pattern vector
  std::unordered_map<std::vector<uint32_t>, Peregrine::AnalyzedPattern> candidate_pattern_labeling_map; // essentially the extended frequent patterns exclude the extended infrequent patterns

  // perm map for storing the automorphism permutation
  std::unordered_map<std::vector<uint32_t>, std::vector<uint32_t>> candidate_perm_map;

  auto print_params_mem_usage = [&]()
  {
    uint64_t mem_usage = 0;

    // supports
    mem_usage += sizeof(supports);
    mem_usage += supports.capacity() * sizeof(uint64_t);

    // freq_patterns
    mem_usage += sizeof(freq_patterns);
    mem_usage += freq_patterns.capacity() * sizeof(Peregrine::SmallGraph);
    for (auto &g : freq_patterns)
    {
      mem_usage += g.get_mem_usage();
    }

    // infrequent_patterns
    mem_usage += sizeof(infrequent_patterns);
    mem_usage += infrequent_patterns.capacity() * sizeof(Peregrine::SmallGraph);
    for (auto &g : infrequent_patterns)
    {
      mem_usage += g.get_mem_usage();
    }

    // ul_expanding_patterns
    mem_usage += sizeof(ul_expanding_patterns);
    mem_usage += ul_expanding_patterns.capacity() * sizeof(Peregrine::SmallGraph);
    for (auto &g : ul_expanding_patterns)
    {
      mem_usage += g.get_mem_usage();
    }

    // candidate_patterns
    mem_usage += sizeof(candidate_patterns);
    mem_usage += candidate_patterns.capacity() * sizeof(Peregrine::SmallGraph);
    for (auto &g : candidate_patterns)
    {
      mem_usage += g.get_mem_usage();
    }

    // ul_expanding_patterns_max_sup
    mem_usage += sizeof(ul_expanding_patterns_max_sup);
    mem_usage += ul_expanding_patterns_max_sup.capacity() * sizeof(uint32_t);

    // frequent_edges_hash
    {
      mem_usage += sizeof(frequent_edges_hash);
      mem_usage += frequent_edges_hash.bucket_count() * (sizeof(uint64_t) + sizeof(void *));
      mem_usage += frequent_edges_hash.size() * sizeof(uint64_t);
    }

    // candidate_patterns_hash
    {
      mem_usage += sizeof(candidate_patterns_hash);
      mem_usage += candidate_patterns_hash.bucket_count() * (sizeof(uint64_t) + sizeof(void *));
      mem_usage += candidate_patterns_hash.size() * sizeof(uint64_t);
    }

    // candidate_pattern_labeling_map
    {
      mem_usage += sizeof(candidate_pattern_labeling_map);
      mem_usage += candidate_pattern_labeling_map.bucket_count() * (sizeof(std::vector<uint32_t>) + sizeof(void *));
      for (auto &kv : candidate_pattern_labeling_map)
      {
        // key (std::vector<uint32_t>)
        mem_usage += sizeof(kv.first);
        mem_usage += kv.first.capacity() * sizeof(uint32_t);
        // value (Peregrine::AnalyzedPattern)
        mem_usage += kv.second.get_mem_usage();
      }
    }

    // candidate_perm_map
    {
      mem_usage += sizeof(candidate_perm_map);
      mem_usage += candidate_perm_map.bucket_count() * (sizeof(std::vector<uint32_t>) + sizeof(void *));
      for (auto &kv : candidate_perm_map)
      {
        // key (std::vector<uint32_t>)
        mem_usage += sizeof(kv.first);
        mem_usage += kv.first.capacity() * sizeof(uint32_t);
        // value (std::vector<uint32_t>)
        mem_usage += sizeof(kv.second);
        mem_usage += kv.second.capacity() * sizeof(uint32_t);
      }
    }

    INFO_PRINT("Approximate Params memory usage: %lu KB\n", mem_usage / 1024);
  };

  // step should be 1 at this point
  assert(step == 1);

  auto t_start = utils::get_timestamp();

  while (step <= k)
  {
    printf("========== Step %u Starts ==========\n", step);

    std::unordered_map<uint64_t, std::vector<uint32_t>> labeled_pattern_aut_arr_map;

    auto t_steps_start = utils::get_timestamp();

    /* ---------- Generate Unlabeled Patterns ---------- */
    std::vector<Peregrine::SmallGraph> unlabeled_patterns = Peregrine::PatternGenerator::all(step, extension_strategy, false);
    std::vector<Peregrine::AnalyzedPattern> unlabeled_analyzed_patterns(unlabeled_patterns.size());

    for (uint32_t i = 0; i < unlabeled_patterns.size(); ++i)
    {
      Peregrine::SmallGraph &p = unlabeled_patterns[i];
      p.set_labelling(Peregrine::Graph::UNLABELLED);
      p.set_unlabeled_pattern_idx(i);
      unlabeled_analyzed_patterns[i] = Peregrine::AnalyzedPattern(p);
    }

      Peregrine::PatternAnalyzer pa(unlabeled_patterns);
      pa.extract_scs();
      pa.calculate_cost();
      pa.group_scs_patterns();
      Peregrine::PatternsMatchingScheme ps_m_scheme = pa.create_patterns_matching_scheme();

    /* ---------- Get Candidate Patterns ---------- */
    // extend_candidate_patterns_labeling_key(candidate_patterns,
    //                                        freq_patterns,
    //                                        infrequent_patterns,
    //                                        unlabeled_patterns,
    //                                        unlabeled_analyzed_patterns,
    //                                        extension_strategy,
    //                                        frequent_edges_hash);

    extend_candidate_patterns_backtrack(candidate_patterns,
                                        step,
                                        freq_patterns,
                                        unlabeled_patterns,
                                        unlabeled_analyzed_patterns,
                                        extension_strategy,
                                        frequent_edges_hash,
                                        10000000); // set the batching size to a big number so that no batching would happen

    printf("Step %u: candidate_patterns size: %lu\n", step, candidate_patterns.size());

    print_params_mem_usage();
    print_proc_mem("proc_mem after extension - ");

    freq_patterns.clear();
    infrequent_patterns.clear();

    /* ---------- Gen all the labeling permutation Candidate Patterns ---------- */
    gen_all_candidate_labeling(candidate_perm_map, candidate_pattern_labeling_map, candidate_patterns, unlabeled_patterns);

    print_params_mem_usage();
    print_proc_mem("proc_mem after labeling generation - ");

    candidate_patterns.clear();
    supports.clear();
    ul_expanding_patterns.clear();
    ul_expanding_patterns_max_sup.clear();

    // for filtering the labeling permutation
    const auto multi_label_opt_mapping = [&](auto &&a, auto &&cm_mapping, uint32_t pattern_id, std::vector<uint32_t> &labels)
    {
      auto t_mapping_start = utils::get_timestamp();

      std::vector v_seq = std::move(cm_mapping);

      std::vector<uint32_t> aut_map_arr;

      std::vector<uint32_t> labels_copy = labels;
      std::vector<uint32_t> v_seq_copy = v_seq;

      if (unlabeled_analyzed_patterns[pattern_id].is_clique() || step == 1)
      {
        // handle one edge case and clique(#v > 2) case

        std::vector<std::pair<uint32_t, uint32_t>> paired(labels.size());
        for (size_t i = 0; i < labels.size(); ++i)
        {
          paired[i] = {labels[i], v_seq_copy[i]};
        }
        std::sort(paired.begin(), paired.end());
        for (size_t i = 0; i < paired.size(); ++i)
        {
          labels[i] = paired[i].first;
          v_seq[i] = paired[i].second;
        }

        std::vector<uint32_t> candidate_pattern_key = labels;
        candidate_pattern_key.push_back(pattern_id);

        if (step != 1 && candidate_pattern_labeling_map.find(candidate_pattern_key) == candidate_pattern_labeling_map.end())
        {
          auto t_mapping_end = utils::get_timestamp();
          a.pf_update_match_param(1, 0, (t_mapping_end - t_mapping_start));
          return false;
        }

        if (step == 1)
        {
          // handle oen edge case with no candidate checking
          assert(labels[0] <= labels[1]);
          if (labels[0] == labels[1])
          {
            aut_map_arr = {0, 0};
          }
          else
          {
            aut_map_arr = {0, 1};
          }

          assert(aut_map_arr.size() == 2);
        }
        else
        {
          aut_map_arr = candidate_pattern_labeling_map[candidate_pattern_key].aut_map;
        }
      }
      else
      {

        assert(step != 1);

        std::vector<uint32_t> raw_candidate_pattern_key = labels;
        raw_candidate_pattern_key.push_back(pattern_id);

        // INFO_PRINT("raw_candidate_pattern_key: %s\n", utils::vec_to_string(raw_candidate_pattern_key).c_str());

        if (candidate_perm_map.find(raw_candidate_pattern_key) == candidate_perm_map.end())
        {
          auto t_mapping_end = utils::get_timestamp();
          a.pf_update_match_param(1, 0, (t_mapping_end - t_mapping_start));
          return false;
        }

        std::vector<uint32_t> &canonical_perm_arr = candidate_perm_map[raw_candidate_pattern_key];

        for (size_t i = 0; i < labels.size(); i++)
        {
          labels[i] = labels_copy[canonical_perm_arr[i]];
          v_seq[i] = v_seq_copy[canonical_perm_arr[i]];
        }

        std::vector<uint32_t> candidate_pattern_key = labels;
        candidate_pattern_key.push_back(pattern_id);

        // INFO_PRINT("candidate_pattern_key: %s\n", utils::vec_to_string(candidate_pattern_key).c_str());

        if (candidate_pattern_labeling_map.find(candidate_pattern_key) == candidate_pattern_labeling_map.end())
        {
          // not a frequent pattern. skip this complete match, TODO: skipped too late? the complete match has been done?
          return false;
        }

        assert(candidate_pattern_labeling_map.find(candidate_pattern_key) != candidate_pattern_labeling_map.end());

        aut_map_arr = candidate_pattern_labeling_map[candidate_pattern_key].aut_map;
      }


      assert(aut_map_arr.size() == cm_mapping.size());

      auto t_mapping_end = utils::get_timestamp();
      a.pf_update_match_param(1, 1, (t_mapping_end - t_mapping_start));
      labels.pop_back();
      labels.push_back(pattern_id);
      a.map_with_aut(labels, v_seq, aut_map_arr);

      return true;
    };

    // extend reduced pattern match to original pattern match
    const auto sumpa_complete_match_extension = [&](auto &&cm) {
        std::unordered_map<uint32_t , std::unordered_set<std::vector<uint32_t>> > cms_mapping;

        // SumPA scheme driven matching TODO: better way to get hash? (by reusing?)
        uint64_t current_hash = Peregrine::Context::current_pattern->query_graph.bliss_hash();

        if (ps_m_scheme.schemes.find(current_hash) == ps_m_scheme.schemes.end() ) {
            DEBUG_PRINT("-----------------WARNING: hash not found in schemes: ------------------\n");
            return cms_mapping;
        }

        // check if the pattern is a reduced pattern or not
        if (!ps_m_scheme.schemes[current_hash].patterns_properties.begin()->second.nscs_bitmap.empty()) {

            std::unordered_set<uint32_t> n_cs;
            std::unordered_map<uint32_t, uint32_t> cs;
            for (uint32_t i=0; i< cm.mapping.size(); i++) {
                cs[cm.mapping[i]] = i;
            }
            for (uint32_t i=0; i< cm.mapping.size(); i++) {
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

                    std::vector<uint32_t> cm_mapping(unlabeled_patterns[pattern_id].num_vertices());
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
        return cms_mapping;
    };

    // generation the permutaions for the multi-labels
    const auto multi_label_process = [&](auto &&a, auto &&cm)
    {
      auto t_process_start = utils::get_timestamp();

      std::unordered_map<uint32_t , std::unordered_set<std::vector<uint32_t>>> cms_mapping = sumpa_complete_match_extension(cm);

      for (auto &[pattern_id, cms]:cms_mapping) {

          for (auto &complete_match:cms) {

              const uint32_t n = static_cast<uint32_t>(complete_match.size());

              uint32_t num_perm = 1;
              for (uint32_t i = 0; i < n; ++i) {
                  num_perm *= dg.all_labels_span(complete_match[i]).size();
              }

              std::string mapping_str = "";
              for (uint32_t i = 0; i < n; ++i) {
                  mapping_str += std::to_string(complete_match[i]) + " ";
              }

              // printf("===== Unlabeled Match: %s =====\n", mapping_str.c_str());
              // printf("num_perm: %u\n", num_perm);

              std::vector<uint32_t> perm_idxs(n, 0);
              std::vector<uint32_t> current_labels(n, 0);

              uint32_t num_perm_count = 0;

              while (num_perm_count < num_perm) {

                  // 3a. Build the current label assignment


                  for (uint32_t i = 0; i < n; ++i) {
                      current_labels[i] = dg.all_labels_span(complete_match[i])[perm_idxs[i]];
                  }
                  multi_label_opt_mapping(a, complete_match, pattern_id, current_labels);

                  for (int32_t i = static_cast<int32_t>(n) - 1; i >= 0; --i) {
                      ++perm_idxs[i];

                      if (perm_idxs[i] >= dg.all_labels_span(complete_match[i]).size()) {
//                        perm_idxs[i] = 0;
                      } else {
                          break;
                      }
                  }

                  ++num_perm_count;
              }
          }
      }

      auto t_process_end = utils::get_timestamp();
      a.pf_update_unlabeled_match_param(1, (t_process_end - t_process_start));
    };

    /* ---------- Matching and Filtering Result ---------- */
    std::vector<Peregrine::SmallGraph> reduced_patterns = ps_m_scheme.get_reduced_patterns();
    auto t_match_start = utils::get_timestamp();
    auto psupps = Peregrine::match_abstract_sumpa<Peregrine::Pattern, IndyDomain, Peregrine::AT_THE_END, Peregrine::UNSTOPPABLE>(dg, reduced_patterns, unlabeled_patterns, nthreads, multi_label_process, ul_expanding_patterns, ul_expanding_patterns_max_sup, view);
    auto t_match_end = utils::get_timestamp();
    INFO_PRINT("Time for Step %u matching: %f s\n", step, (t_match_end - t_match_start) / 1e6);

    INFO_PRINT("Step %u global_MNI_count: %lu\n", step, psupps.size());

    for (const auto &[p, supp] : psupps)
    {
      if (supp >= threshold)
      {
        // INFO_PRINT("Step %u frequent pattern: %s, sup: %lu\n", step, p.to_string().c_str(), supp);

        freq_patterns.push_back(p);
        supports.push_back(supp);

        if (step == 1)
        {
          // default edge induced, step 1 means one edge
          // use our own hash for edge but not bliss hash
          uint32_t head = std::min(p.get_labels()[0], p.get_labels()[1]);
          uint32_t tail = std::max(p.get_labels()[0], p.get_labels()[1]);
          uint64_t edge_hash = (static_cast<uint64_t>(head) << 32) | static_cast<uint64_t>(tail);
          frequent_edges_hash.insert(edge_hash);
        }
      }
      else
      {
        infrequent_patterns.push_back(p);
      }

      // print p
      // INFO_PRINT("Step %u matched patterns: %s, sup: %lu\n", step, p.to_string().c_str(), supp);
    }

    print_params_mem_usage();
    print_proc_mem("proc_mem after all matching - ");

    INFO_PRINT("Step %u: frequent_patterns size: %lu\n", step, freq_patterns.size());

    DEBUG_PRINT("freq edge hash size: %lu\n", frequent_edges_hash.size());

    auto t_steps_end = utils::get_timestamp();
    INFO_PRINT("Time for Step %u: %f s\n", step, (t_steps_end - t_steps_start) / 1e6);

    if (freq_patterns.empty())
    {
      INFO_PRINT("No frequent patterns to extend at size: %u \n", step);
      break;
    }

    if (step == k)
    {
      print_params_mem_usage();
      break;
    }

    step++;
  }

  printf("========== Matching Done ==========\n");

  auto t_end = utils::get_timestamp();
  INFO_PRINT("Total time: %f s\n", (t_end - t_start) / 1e6);

  /* ---------- Print Out Result ---------- */
  std::cout << freq_patterns.size() << " frequent patterns: " << std::endl;
  for (uint32_t i = 0; i < freq_patterns.size(); ++i)
  {
    std::cout << freq_patterns[i].to_string() << ": " << supports[i] << std::endl;
  }
  printf("\n");

  return 0;
}
