#include <sys/types.h>
#include <sys/stat.h>
#include <unistd.h>

#include "Peregrine.hh"

#include "Domain.hh"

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
  dg.generate_label_sets(threshold, 32);
  dg.update_label_partition_info();
  dg.print_current_label_sets();

  INFO_PRINT("Data graph: %s estimate size: %d B\n", data_graph_name.c_str(), dg.get_estimate_memory_usage());
  INFO_PRINT("#v: %u\n#e: %lu\n", dg.get_vertex_count(), dg.get_edge_count());
  INFO_PRINT("Label range: %u - %u\n", dg.get_label_range().first, dg.get_label_range().second);

  /*----- Params for pruning ----- */
  std::unordered_set<uint64_t> frequent_edges_hash;
  std::unordered_set<uint64_t> candidate_patterns_hash;

  /* ----- For calculating automorphism ----- */
  auto t_auto_start = utils::get_timestamp();
  // the key is {first #v element are pattern labels, last #v + 1 element is the unlabeled graph index from input pattern vector
  std::unordered_map<std::vector<uint32_t>, Peregrine::AnalyzedPattern> candidate_pattern_labeling_map; // essentially the extended frequent patterns exclude the extended infrequent patterns

  // perm map for storing the automorphism permutation
  std::unordered_map<std::vector<uint32_t>, std::vector<uint32_t>> candidate_perm_map;

  /* ----- For filtering labels*/
  std::unordered_set<uint32_t> freq_label_set_ids;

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

    // freq_label_set_ids
    {
      mem_usage += freq_label_set_ids.bucket_count() * (sizeof(uint32_t) + sizeof(void *));
      mem_usage += freq_label_set_ids.size() * sizeof(uint32_t);
    }

    INFO_PRINT("Approximate Params memory usage: %llu B\n", static_cast<unsigned long long>(mem_usage));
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
    std::vector<Peregrine::SmallGraph> patterns = Peregrine::PatternGenerator::all(step, extension_strategy, false);

    for (uint32_t i = 0; i < patterns.size(); ++i)
    {
      Peregrine::SmallGraph &p = patterns[i];
      p.set_labelling(Peregrine::Graph::UNLABELLED);
      p.set_unlabeled_pattern_idx(i);
      DEBUG_PRINT("Initial ALL pattern: %s\n", p.to_string().c_str());
    }

    // populate the canonical labeling for candidate patterns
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
    INFO_PRINT("Automorphism calculation took %f s\n", (t_auto_end - t_auto_start) / 1e6);

    INFO_PRINT("Step %u: candidate_patterns size: %lu\n", step, candidate_patterns.size());
    INFO_PRINT("Step %u: candidate_pattern_labeling_map size: %lu\n", step, candidate_pattern_labeling_map.size());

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

        // if (candidate_pattern_labeling_map.find(candidate_pattern_key) == candidate_pattern_labeling_map.end())
        // {
        //   // not a frequent pattern. skip this complete match, TODO: skipped too late? the complete match has been done?
        //   return false;
        // }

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
      candidate_pattern_key.push_back(Peregrine::Context::current_pattern->query_graph.get_unlabeled_pattern_idx());

      // Use the canonical labeling to get the candidate pattern
      if (step != 1 && candidate_pattern_labeling_map.find(candidate_pattern_key) == candidate_pattern_labeling_map.end())
      {
        // not a frequent pattern. skip this complete match, TODO: skipped too late? the complete match has been done?
        return false;
      }

      // Use the canonical labeling to get the automorphism mapping
      // the extension and the all does not have the same canonical labeling
      assert(step == 1 || candidate_pattern_labeling_map.find(candidate_pattern_key) != candidate_pattern_labeling_map.end());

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
        aut_map_arr = candidate_pattern_labeling_map[candidate_pattern_key].aut_map;
      }

      assert(aut_map_arr.size() == cm.mapping.size());

      a.map_with_aut(labels, v_seq, aut_map_arr);

      return true;
    };

    const auto multi_label_process = [&](auto &&a, auto &&cm)
    {
      auto t_process_start = utils::get_timestamp();

      // 0. Precompute how many vertices we’re dealing with
      const uint32_t n = static_cast<uint32_t>(cm.mapping.size());

      // 1. Figure out how many permutations (num_perm) we need
      uint32_t num_perm = 1;
      for (uint32_t i = 0; i < n; ++i)
      {
        // match label sets id instead of labels
        num_perm *= dg.all_label_sets_span(cm.mapping[i]).size();
      }

      // 2. Pre-allocate our index array and label array
      std::vector<uint32_t> perm_idxs(n, 0);
      std::vector<uint32_t> current_labels(n, 0);

      uint32_t num_perm_count = 0;

      // 3. Enumerate over all permutations
      while (num_perm_count < num_perm)
      {
        bool is_freq = true;

        // 3a. Build the current label assignment
        for (uint32_t i = 0; i < n; ++i)
        {
          const uint32_t label_set_id = dg.all_label_sets_span(cm.mapping[i])[perm_idxs[i]];
          const uint32_t label_status = dg.all_label_sets_valid_status_span(cm.mapping[i])[perm_idxs[i]];

          // Make sure it's not marked invalid
          assert(label_status != INVALID32);

          // If we’re beyond step 1, check that the label is still frequent/valid
          if (step != 1 && label_status < step)
          {
            is_freq = false;
            break;
          }

          // Store directly into our pre-allocated vector
          current_labels[i] = label_set_id;
        }

        DEBUG_PRINT("Current Multi-labeling: %s\n",
                    utils::vec_to_string(current_labels).c_str());

        // 3b. If it’s frequent or we’re in step 1, we attempt the mapping
        if (is_freq || step == 1)
        {
          bool success = multi_label_opt_mapping(a, cm, current_labels);
          if (success)
          {
            // If successful, update each label status
            for (uint32_t i = 0; i < n; ++i)
            {
              dg.set_label_set_valid(cm.mapping[i], perm_idxs[i], step + 1);
            }
          }
        }

        // 3c. “Increment” perm_idxs in a multi-digit manner (like base-N counting),
        //     starting from the rightmost index
        for (int32_t i = static_cast<int32_t>(n) - 1; i >= 0; --i)
        {
          ++perm_idxs[i];

          if (perm_idxs[i] >= dg.all_label_sets_span(cm.mapping[i]).size())
          {
            // Roll over and continue “carry”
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

    /* ---------- Matching and Filtering Result ---------- */
    auto t_match_start = utils::get_timestamp();
    auto psupps = Peregrine::match_abstract<Peregrine::Pattern, IndyDomain, Peregrine::AT_THE_END, Peregrine::UNSTOPPABLE>(dg, patterns, nthreads, multi_label_process, ul_expanding_patterns, ul_expanding_patterns_max_sup, view);
    auto t_match_end = utils::get_timestamp();
    INFO_PRINT("Time for Step %u matching: %f s\n", step, (t_match_end - t_match_start) / 1e6);

    INFO_PRINT("Step %u: %lu matched patterns\n", step, psupps.size());

    INFO_PRINT("Step %u MNI size: %lu\n", step, psupps.size());

    for (const auto &[p, supp] : psupps)
    {
      if (supp >= threshold)
      {
        freq_patterns.push_back(p);
        supports.push_back(supp);

        // store the frequent label set ids
        for (auto &l : p.get_labels())
        {
          // loop over the unordered set
          freq_label_set_ids.insert(l);
        }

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

    INFO_PRINT("Step %u: %lu frequent patterns\n", step, freq_patterns.size());

    DEBUG_PRINT("freq edge hash size: %lu\n", frequent_edges_hash.size());

    if (freq_patterns.empty())
    {
      INFO_PRINT("No frequent patterns to extend at size: %u \n", step);
      break;
    }

    auto t_steps_end = utils::get_timestamp();
    INFO_PRINT("Time for Step %u: %f s\n", step, (t_steps_end - t_steps_start) / 1e6);

    // DUMMY check
    // for (uint32_t i = 0; i < dg.get_vertex_count(); ++i)
    // {
    //   std::vector<uint32_t> label_sets = dg.all_label_sets(i);
    //   INFO_PRINT("Vertex %u: %s\n", i, utils::vec_to_string(label_sets).c_str());
    //   std::vector<uint32_t> label_sets_valid_status = dg.all_label_sets_valid_status(i);
    //   INFO_PRINT("Vertex %u valid status: %s\n", i, utils::vec_to_string(label_sets_valid_status).c_str());
    // }

    // dis-connect the vertices that don't have valid label sets
    auto t_disconnect_start = utils::get_timestamp();
    for (uint32_t i = 1; i < dg.get_vertex_count(); ++i)
    {
      std::span<uint32_t> label_sets = dg.all_label_sets_span(i);
      std::span<uint32_t> label_sets_valid_status = dg.all_label_sets_valid_status_span(i);

      assert(label_sets.size() == label_sets_valid_status.size());

      if (label_sets.size() == 0)
      {
        dg.disconnect_vertex(i);
        continue;
      }

      bool is_infreq = true;
      for (uint32_t j = 0; j < label_sets.size(); ++j)
      {
        if (label_sets_valid_status[j] >= step)
        {
          is_infreq = false;
          break;
        }
      }

      if (is_infreq)
      {
        dg.disconnect_vertex(i);
      }
    }

    auto t_disconnect_end = utils::get_timestamp();
    INFO_PRINT("Time for Step %u disconnect: %f s\n", step, (t_disconnect_end - t_disconnect_start) / 1e6);

    if (step == k)
    {
      INFO_PRINT("Reach the maximum size: %u \n", step);
      break;
    }

    /* ---------- Get Candidate Patterns ---------- */
    auto t_candidate_start = utils::get_timestamp();
    {
      INFO_PRINT("Step %u: Start Candidate Patterns\n", step);
      candidate_patterns_hash.clear();
      candidate_patterns.clear();
      candidate_pattern_labeling_map.clear();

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

        candidate_patterns.push_back(c);

        candidate_patterns_hash.insert(c.bliss_hash());
      }
    }
    auto t_candidate_end = utils::get_timestamp();
    INFO_PRINT("Time for Step %u candidate: %f s\n", step, (t_candidate_end - t_candidate_start) / 1e6);

    INFO_PRINT("Step %u: %lu candidate patterns\n", step, candidate_pattern_labeling_map.size());

    freq_patterns.clear();
    infrequent_patterns.clear();
    supports.clear();
    ul_expanding_patterns.clear();
    ul_expanding_patterns_max_sup.clear();

    step++;
  }

  printf("========== Abstract Matching Done ==========\n");

  /* ---------- Print Out Result ---------- */
  std::cout << freq_patterns.size() << " frequent patterns: " << std::endl;
  for (uint32_t i = 0; i < freq_patterns.size(); ++i)
  {
    std::cout << freq_patterns[i].to_string() << ": " << supports[i] << std::endl;
  }
  printf("\n");

  auto t_abs_end = utils::get_timestamp();
  INFO_PRINT("Time for abstract matching: %f s\n", (t_abs_end - t_start) / 1e6);

  INFO_PRINT("Trying naive extension\n");

  bool need_extension = false;
  for (uint32_t i = 0; i < freq_patterns.size(); ++i)
  {
    Peregrine::SmallGraph &p = freq_patterns[i];

    for (uint32_t i = 1; i < p.num_vertices(); ++i)
    {
      uint32_t label_set_id = p.get_labels()[i];
      if (dg.get_label_set(label_set_id).size() > 1)
      {
        need_extension = true;
      }

      assert(dg.get_label_set(label_set_id).size() > 0);

      p.set_label(i, *dg.get_label_set(label_set_id).begin());
    }

    std::cout << freq_patterns[i].to_string() << ": " << supports[i] << std::endl;
  }

  if (!need_extension)
  {
    INFO_PRINT("No need to extend the frequent patterns\n");
    return 0;
  }
  else
  {
    INFO_PRINT("Error: Incorrect extension. Matching is needed\n");
  }

  auto t_act_start = utils::get_timestamp();

  /* from abstract labels to actual labels */
  // step++;
  // INFO_PRINT("Step %u: Start Actual Matching\n", step);
  // INFO_PRINT("Determinine the unlabeled patterns to expand\n");
  // // check the extending unlabeled patterns
  // for (uint32_t i = 0; i < ul_expanding_patterns.size(); ++i)
  // {
  //   std::cout << ul_expanding_patterns[i].to_string() << ": " << ul_expanding_patterns_max_sup[i] << std::endl;
  // }

  // // remove the unlabeled patterns that are not frequent
  // for (size_t i = 0; i < ul_expanding_patterns_max_sup.size();)
  // {
  //   if (ul_expanding_patterns_max_sup[i] < threshold)
  //   {
  //     ul_expanding_patterns.erase(ul_expanding_patterns.begin() + i);
  //     ul_expanding_patterns_max_sup.erase(ul_expanding_patterns_max_sup.begin() + i);
  //   }
  //   else
  //   {
  //     i++;
  //   }
  // }

  // INFO_PRINT("Expanding patterns\n");

  // for (uint32_t i = 0; i < ul_expanding_patterns.size(); ++i)
  // {
  //   ul_expanding_patterns[i].set_labelling(Peregrine::Graph::UNLABELLED);
  //   ul_expanding_patterns[i].set_unlabeled_pattern_idx(i);
  //   std::cout << ul_expanding_patterns[i].to_string() << ": " << ul_expanding_patterns_max_sup[i] << std::endl;
  // }

  // INFO_PRINT("Expanding the abstract patterns to actual patterns and update the candidate patterns hash\n");

  // candidate_patterns_hash.clear();
  // candidate_pattern_labeling_map.clear();

  // assert(candidate_patterns_hash.size() == 0);

  // // update the candidate patterns
  // for (auto &p : freq_patterns)
  // {
  //   uint32_t unlabeled_pattern_idx = INVALID32;
  //   for (uint32_t i = 0; i < ul_expanding_patterns.size(); ++i)
  //   {

  //     if (p.unlabeled_bliss_hash() == ul_expanding_patterns[i].unlabeled_bliss_hash())
  //     {
  //       unlabeled_pattern_idx = i;
  //       break;
  //     }
  //   }

  //   assert(unlabeled_pattern_idx != INVALID32 && "Candidate pattern not found in the unlabeled patterns");
  //   assert(unlabeled_pattern_idx == ul_expanding_patterns[unlabeled_pattern_idx].get_unlabeled_pattern_idx());

  //   Peregrine::SmallGraph &template_pattern = ul_expanding_patterns[unlabeled_pattern_idx];

  //   dg.extend_label_sets_to_candidate_labeling_map(p, template_pattern, candidate_pattern_labeling_map);
  // }

  // // update the ferequent abels
  // dg.update_valid_actual_labels_from_valid_label_sets(step);

  // freq_patterns.clear();
  // supports.clear();

  // auto it = candidate_pattern_labeling_map.begin();
  // while (it != candidate_pattern_labeling_map.end())
  // {
  //   std::unordered_map<std::vector<uint32_t>, Peregrine::AnalyzedPattern> current_candidate_labeling_map;

  //   for (size_t count = 0; count < max_MNI_count_in_memory && it != candidate_pattern_labeling_map.end(); ++count, ++it)
  //   {
  //     current_candidate_labeling_map.insert(*it);
  //   }

  //   // last round mining on the actual labels

  //   // for propogate multiple labels
  //   const auto multi_label_mapping = [&](auto &&a, auto &&cm, std::vector<uint32_t> &labels)
  //   {
  //     std::pair<std::vector<uint32_t>, std::vector<uint32_t>> canonical_labeling_vseq = Peregrine::Context::current_pattern->get_canonical_labeling_and_vseq(labels, cm.mapping);

  //     std::vector<uint32_t> candidate_pattern_key = canonical_labeling_vseq.first;
  //     candidate_pattern_key.push_back(Peregrine::Context::current_pattern->query_graph.get_unlabeled_pattern_idx());

  //     if (step != 1 && current_candidate_labeling_map.find(candidate_pattern_key) == current_candidate_labeling_map.end())
  //     {
  //       // not a frequent pattern. skip this complete match, TODO: skipped too late? the complete match has been done?
  //       return false;
  //     }

  //     // Use the canonical labeling to get the automorphism mapping
  //     // the extension and the all does not have the same canonical labeling
  //     assert((step == 1 || current_candidate_labeling_map.find(candidate_pattern_key) != current_candidate_labeling_map.end()));

  //     std::vector<uint32_t> aut_map_arr(1);

  //     if (step == 1)
  //     {
  //       // handle oen edge case with no candidate checking
  //       assert(canonical_labeling_vseq.first[0] <= canonical_labeling_vseq.first[1]);
  //       if (canonical_labeling_vseq.first[0] == canonical_labeling_vseq.first[1])
  //       {
  //         aut_map_arr = {0, 0};
  //       }
  //       else
  //       {
  //         aut_map_arr = {0, 1};
  //       }

  //       assert(aut_map_arr.size() == 2);
  //     }
  //     else
  //     {
  //       aut_map_arr = candidate_pattern_labeling_map[candidate_pattern_key].aut_map;
  //     }

  //     assert(aut_map_arr.size() == cm.mapping.size());

  //     a.map_with_aut(canonical_labeling_vseq.first, canonical_labeling_vseq.second, aut_map_arr);

  //     return true;
  //   };

  //   const auto multi_label_process = [&](auto &&a, auto &&cm)
  //   {
  //     std::vector<std::vector<uint32_t>> labels_arr;

  //     uint32_t num_perm = 1;
  //     for (uint32_t i = 0; i < cm.mapping.size(); ++i)
  //     {
  //       // match label sets id instead of labels
  //       num_perm *= dg.all_labels_span(cm.mapping[i]).size();
  //     }

  //     uint32_t num_perm_count = 0;
  //     std::vector<uint32_t> perm_idxs(cm.mapping.size(), 0);
  //     while (num_perm_count < num_perm)
  //     {
  //       bool is_frequent = true;
  //       std::vector<uint32_t> current_labels;
  //       for (uint32_t i = 0; i < cm.mapping.size(); ++i)
  //       {
  //         // match label sets id instead of labels
  //         uint32_t label = dg.all_labels_span(cm.mapping[i])[perm_idxs[i]];

  //         if (step != 1 && dg.all_labels_valid_status_span(cm.mapping[i])[perm_idxs[i]] < step)
  //         {
  //           is_frequent = false;
  //           break;
  //         }

  //         current_labels.push_back(label);
  //       }

  //       if (is_frequent)
  //       {
  //         multi_label_mapping(a, cm, current_labels);
  //       }

  //       for (uint32_t i = cm.mapping.size() - 1; i < INVALID32 - 1; --i)
  //       {
  //         perm_idxs[i] += 1;
  //         // match label sets id instead of labels
  //         if (perm_idxs[i] >= dg.all_labels_span(cm.mapping[i]).size())
  //         {
  //           perm_idxs[i] = 0;
  //         }
  //         else
  //         {
  //           break;
  //         }

  //         num_perm_count += 1;
  //       }
  //     }
  //   };

  //   /* ---------- Matching and Filtering Result ---------- */
  //   auto psupps = Peregrine::match_abstract<Peregrine::Pattern, IndyDomain, Peregrine::AT_THE_END, Peregrine::UNSTOPPABLE>(dg, ul_expanding_patterns, nthreads, multi_label_process, ul_expanding_patterns, ul_expanding_patterns_max_sup, view);

  //   INFO_PRINT("Extended: %lu matched patterns\n", psupps.size());

  //   INFO_PRINT("Extended MNI size: %lu\n", psupps.size());

  //   for (const auto &[p, supp] : psupps)
  //   {
  //     if (supp >= threshold)
  //     {
  //       freq_patterns.push_back(p);
  //       supports.push_back(supp);
  //     }
  //   }
  // }

  auto t_end = utils::get_timestamp();
  INFO_PRINT("Time for actual matching: %f s\n", (t_end - t_act_start) / 1e6);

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
