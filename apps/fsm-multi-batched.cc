#include <sys/types.h>
#include <sys/stat.h>
#include <unistd.h>

#include "Peregrine.hh"

#include "Domain.hh"

int main(int argc, char *argv[])
{
  pid_t pid = getpid();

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

  std::vector<Peregrine::SmallGraph> total_cand_patterns;

  std::vector<Peregrine::SmallGraph> next_freq_patterns;
  std::vector<Peregrine::SmallGraph> next_infrequent_patterns;

  std::vector<uint32_t> ul_expanding_patterns_max_sup;

  DEBUG_PRINT("Modified unlabeled based matching\n");

  std::cout << k << "-FSM with threshold " << threshold << std::endl;

  Peregrine::DataGraph dg(data_graph_name, is_multi_valued);

  INFO_PRINT("Data graph: %s estimate size: %d B\n", data_graph_name.c_str(), dg.get_estimate_memory_usage());
  INFO_PRINT("#v: %u\n#e: %lu\n", dg.get_vertex_count(), dg.get_edge_count());
  INFO_PRINT("Label range: %u - %u\n", dg.get_label_range().first, dg.get_label_range().second);

  /*----- Params for pruning ----- */
  std::unordered_set<uint64_t> frequent_edges_hash;

  /* ----- For calculating automorphism ----- */
  auto t_auto_start = utils::get_timestamp();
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

    INFO_PRINT("Approximate Params memory usage: %llu KB\n", mem_usage / 1024);
  };

  // step should be 1 at this point
  assert(step == 1);

  auto t_start = utils::get_timestamp();

  while (step <= k)
  {
    printf("========== Step %u Starts ==========\n", step);

    // only do batching when step > 1

    /* ---------- Get Candidate Patterns ---------- */
    // Fill the candidate patterns
    total_cand_patterns.clear();
    auto t_candidate_start = utils::get_timestamp();
    {
      INFO_PRINT("Step %u: Start Candidate Patterns\n", step);
      candidate_patterns.clear();

      std::vector<Peregrine::SmallGraph> candidates = Peregrine::PatternGenerator::extend(freq_patterns, extension_strategy, false, frequent_edges_hash);

      std::vector<Peregrine::SmallGraph> infreq_candidates = Peregrine::PatternGenerator::extend(infrequent_patterns, extension_strategy, false, frequent_edges_hash);

      std::unordered_set<uint64_t> infrequent_patterns_hash;

      INFO_PRINT("Step %u: Calc infrequent patterns\n", step);

      for (auto &c : infreq_candidates)
      {
        // check infrequent patterns
        DEBUG_PRINT("Initial infrequent pattern: %s - hash: %lu\n", c.to_string().c_str(), c.bliss_hash());

        c.set_labelling(Peregrine::Graph::LABELLED);
        infrequent_patterns_hash.insert(c.bliss_hash());
      }

      INFO_PRINT("Step %u: Calc candidate patterns\n", step);

      for (auto &c : candidates)
      {
        c.set_labelling(Peregrine::Graph::LABELLED);

        DEBUG_PRINT("Initial candidate pattern: %s - hash: %lu\n", c.to_string().c_str(), c.bliss_hash());

        if (infrequent_patterns_hash.find(c.bliss_hash()) != infrequent_patterns_hash.end())
        {
          // if the candidate is not frequent, skip it
          DEBUG_PRINT("Skip infrequent pattern: %s\n", c.to_string().c_str());
          continue;
        }

        total_cand_patterns.push_back(c);
      }
    }
    auto t_candidate_end = utils::get_timestamp();
    // INFO_PRINT("Time for Step %u candidate: %f s\n", step, (t_candidate_end - t_candidate_start) / 1e6);

    uint32_t candidate_pattern_process_counter = 0;
    uint32_t candidate_pattern_process_batch_size = 500;

    do
    { 
      candidate_patterns.clear();
      for (uint32_t i = 0; i < candidate_pattern_process_batch_size; ++i)
      {
        if (candidate_pattern_process_counter >= total_cand_patterns.size())
        {
          break;
        }

        candidate_patterns.push_back(total_cand_patterns[candidate_pattern_process_counter]);
        candidate_pattern_process_counter++;
      }

      INFO_PRINT("-------- Step %u: candidate_patterns size: %lu\n", step, candidate_patterns.size());
      INFO_PRINT("-------- Step %u: candidate_pattern_process_counter: %u\n", step, candidate_pattern_process_counter);
      INFO_PRINT("-------- Step %u: total_cand_patterns size: %lu\n", step, total_cand_patterns.size());

      std::unordered_map<uint64_t, std::vector<uint32_t>> labeled_pattern_aut_arr_map;

      auto t_steps_start = utils::get_timestamp();

      /* ---------- Generate Unlabeled Patterns ---------- */
      std::vector<Peregrine::SmallGraph> patterns = Peregrine::PatternGenerator::all(step, extension_strategy, false);

      for (uint32_t i = 0; i < patterns.size(); ++i)
      {
        Peregrine::SmallGraph &p = patterns[i];
        p.set_labelling(Peregrine::Graph::UNLABELLED);
        p.set_unlabeled_pattern_idx(i);
        DEBUG_PRINT("Initial ALL pattern: %s\n", p.to_string().c_str());
      }

      /* ---------- populate the canonical labeling for candidate patterns ---------- */
      // Fill candidate_perm_map and candidate_pattern_labeling_map
      candidate_pattern_labeling_map.clear();
      candidate_perm_map.clear();
      for (auto &cp : candidate_patterns)
      {
        uint32_t unlabeled_pattern_idx = INVALID32;
        for (uint32_t i = 0; i < patterns.size(); ++i)
        {
          // INFO_PRINT("cp: %s, hash: %lu\n", cp.to_string().c_str(), cp.unlabeled_bliss_hash());
          // INFO_PRINT("patterns[%u]: %s, hash: %lu\n", i, patterns[i].to_string().c_str(), patterns[i].unlabeled_bliss_hash());
          if (cp.unlabeled_bliss_hash() == patterns[i].unlabeled_bliss_hash())
          {
            unlabeled_pattern_idx = i;
            break;
          }
        }

        assert(unlabeled_pattern_idx != INVALID32 && "Candidate pattern not found in the unlabeled patterns");
        assert(unlabeled_pattern_idx == patterns[unlabeled_pattern_idx].get_unlabeled_pattern_idx());

        Peregrine::SmallGraph &template_pattern = patterns[unlabeled_pattern_idx];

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

      auto t_auto_end = utils::get_timestamp();
      // INFO_PRINT("Automorphism calculation took %f s\n", (t_auto_end - t_auto_start) / 1e6);

      // INFO_PRINT("Step %u: candidate_patterns size: %lu\n", step, candidate_patterns.size());
      // INFO_PRINT("Step %u: candidate_pattern_labeling_map size: %lu\n", step, candidate_pattern_labeling_map.size());

      // auto total_mapping_time = 0;
      // auto total_process_time = 0;

      // for filtering the labeling permutation
      const auto multi_label_opt_mapping = [&](auto &&a, auto &&cm, std::vector<uint32_t> &labels)
      {
        auto t_mapping_start = utils::get_timestamp();

        std::vector v_seq = std::move(cm.mapping);

        std::vector<uint32_t> aut_map_arr;

        std::vector<uint32_t> labels_copy = labels;
        std::vector<uint32_t> v_seq_copy = v_seq;

        if (Peregrine::Context::current_pattern->is_clique() || step == 1)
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
          candidate_pattern_key.push_back(Peregrine::Context::current_pattern->query_graph.get_unlabeled_pattern_idx());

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
          raw_candidate_pattern_key.push_back(Peregrine::Context::current_pattern->query_graph.get_unlabeled_pattern_idx());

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
          candidate_pattern_key.push_back(Peregrine::Context::current_pattern->query_graph.get_unlabeled_pattern_idx());

          // INFO_PRINT("candidate_pattern_key: %s\n", utils::vec_to_string(candidate_pattern_key).c_str());

          if (candidate_pattern_labeling_map.find(candidate_pattern_key) == candidate_pattern_labeling_map.end())
          {
            // not a frequent pattern. skip this complete match, TODO: skipped too late? the complete match has been done?
            return false;
          }

          assert(candidate_pattern_labeling_map.find(candidate_pattern_key) != candidate_pattern_labeling_map.end());

          aut_map_arr = candidate_pattern_labeling_map[candidate_pattern_key].aut_map;
        }

        assert(aut_map_arr.size() == cm.mapping.size());

        auto t_mapping_end = utils::get_timestamp();
        a.pf_update_match_param(1, 1, (t_mapping_end - t_mapping_start));

        a.map_with_aut(labels, v_seq, aut_map_arr);

        return true;
      };

      // for propogate multiple labels
      const auto multi_label_mapping = [&](auto &&a, auto &&cm, std::vector<uint32_t> &labels)
      {
        std::vector v_seq = std::move(cm.mapping);

        // TODO: relace this with a more efficient method, be O(1)
        // TODO: use a lambda function, if it's clique, quick sort, otherwise, use a global map for look up
        // pass by reference and return t or false to indicate find or not
        Peregrine::Context::current_pattern->update_canonical_labeling_and_vseq(labels, v_seq);

        std::vector<uint32_t> candidate_pattern_key = labels;
        // candidate_pattern_key.push_back(Peregrine::Context::current_pattern->query_graph.get_unlabeled_pattern_idx());

        // Use the canonical labeling to get the candidate pattern
        // if (step != 1 && candidate_pattern_labeling_map.find(candidate_pattern_key) == candidate_pattern_labeling_map.end())
        // {
        //   // not a frequent pattern. skip this complete match, TODO: skipped too late? the complete match has been done?
        //   return false;
        // }

        // Use the canonical labeling to get the automorphism mapping
        // the extension and the all does not have the same canonical labeling
        // assert(step == 1 || candidate_pattern_labeling_map.find(candidate_pattern_key) != candidate_pattern_labeling_map.end());

        std::vector<uint32_t> aut_map_arr(1);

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
          // aut_map_arr = candidate_pattern_labeling_map[candidate_pattern_key].aut_map;

          aut_map_arr = Peregrine::AnalyzedPattern(Peregrine::SmallGraph(Peregrine::Context::current_pattern->query_graph, labels)).aut_map;
        }

        assert(aut_map_arr.size() == cm.mapping.size());

        a.map_with_aut(labels, v_seq, aut_map_arr);

        return true;
      };

      const auto multi_label_process = [&](auto &&a, auto &&cm)
      {
        auto t_process_start = utils::get_timestamp();

        const uint32_t n = static_cast<uint32_t>(cm.mapping.size());

        uint32_t num_perm = 1;
        for (uint32_t i = 0; i < n; ++i)
        {
          num_perm *= dg.all_labels_span(cm.mapping[i]).size();
        }

        std::vector<uint32_t> perm_idxs(n, 0);
        std::vector<uint32_t> current_labels(n, 0);

        uint32_t num_perm_count = 0;

        while (num_perm_count < num_perm)
        {

          // 3a. Build the current label assignment
          for (uint32_t i = 0; i < n; ++i)
          {
            current_labels[i] = dg.all_labels_span(cm.mapping[i])[perm_idxs[i]];
          }

          multi_label_opt_mapping(a, cm, current_labels);

          for (int32_t i = static_cast<int32_t>(n) - 1; i >= 0; --i)
          {
            ++perm_idxs[i];

            if (perm_idxs[i] >= dg.all_labels_span(cm.mapping[i]).size())
            {
              perm_idxs[i] = 0;
            }
            else
            {
              break;
            }
          }

          ++num_perm_count;
        }

        auto t_process_end = utils::get_timestamp();
        a.pf_update_unlabeled_match_param(1, (t_process_end - t_process_start));
      };

      print_params_mem_usage();
      print_proc_mem(pid, "global_params - ");

      freq_patterns.clear();

      supports.clear();
      ul_expanding_patterns.clear();
      ul_expanding_patterns_max_sup.clear();

      /* ---------- Matching and Filtering Result ---------- */
      auto t_match_start = utils::get_timestamp();
      auto psupps = Peregrine::match_abstract<Peregrine::Pattern, IndyDomain, Peregrine::AT_THE_END, Peregrine::UNSTOPPABLE>(dg, patterns, nthreads, multi_label_process, ul_expanding_patterns, ul_expanding_patterns_max_sup, view);
      auto t_match_end = utils::get_timestamp();
      INFO_PRINT("Time for Step %u matching: %f s\n", step, (t_match_end - t_match_start) / 1e6);

      INFO_PRINT("Step %u global_MNI_count: %lu\n", step, psupps.size());

      for (const auto &[p, supp] : psupps)
      {
        if (supp >= threshold)
        {
          // INFO_PRINT("Step %u frequent pattern: %s, sup: %lu\n", step, p.to_string().c_str(), supp);

          next_freq_patterns.push_back(p);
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
          next_infrequent_patterns.push_back(p);
        }
      }

      INFO_PRINT("Step %u frequent_MNI_count: %lu\n", step, next_freq_patterns.size());
      // INFO_PRINT("Step %u matched patterns: %s, sup: %lu\n", step, p.to_string().c_str(), supp);
    }  while (candidate_pattern_process_counter < total_cand_patterns.size()); // end of the batched while loop

    infrequent_patterns = next_infrequent_patterns;
    freq_patterns = next_freq_patterns;

    next_infrequent_patterns.clear();
    next_freq_patterns.clear();

    DEBUG_PRINT("freq edge hash size: %lu\n", frequent_edges_hash.size());

    INFO_PRINT("Step %u frequent_MNI_count: %lu\n", step, freq_patterns.size());

    if (freq_patterns.empty())
    {
      INFO_PRINT("No frequent patterns to extend at size: %u \n", step);
      break;
    }

    // auto t_steps_end = utils::get_timestamp();
    // INFO_PRINT("Time for Step %u: %f s\n", step, (t_steps_end - t_steps_start) / 1e6);

    if (step == k)
    {
      print_params_mem_usage();
      print_proc_mem(pid, "global_params - ");
      INFO_PRINT("Reach the maximum size: %u \n", step);
      break;
    }

    step++;
  }

  printf("========== Matching Done ==========\n");

  auto t_end = utils::get_timestamp();
  INFO_PRINT("Total time: %f s\n", (t_end - t_start) / 1e6);

  /* ---------- Print Out Result ---------- */
  std::cout << freq_patterns.size() << " frequent patterns: " << std::endl;
  // for (uint32_t i = 0; i < freq_patterns.size(); ++i)
  // {
  //   std::cout << freq_patterns[i].to_string() << ": " << supports[i] << std::endl;
  // }
  // printf("\n");

  return 0;
}
