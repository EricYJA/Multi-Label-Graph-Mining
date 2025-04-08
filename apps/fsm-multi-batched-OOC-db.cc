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

    INFO_PRINT("Approximate Params memory usage: %lu KB\n", mem_usage / 1024);
  };

  // step should be 1 at this point
  assert(step == 1);

  auto t_start = utils::get_timestamp();

  sqlite3 *db = init_sqlite_db("bin/patterns.db");
  std::string freq_pattern_table_name = "freq_patterns";
  std::string cand_pattern_table_name = "cand_patterns";

  create_table_db(db, freq_pattern_table_name);
  create_table_db(db, cand_pattern_table_name);

  while (step <= k)
  {
    printf("========== Step %u Starts ==========\n", step);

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

    /* ---------- Get Candidate Patterns ---------- */
    extend_candidate_patterns_backtrack_ooc_sql(db,
                                                cand_pattern_table_name,
                                                freq_pattern_table_name,
                                                step,
                                                unlabeled_patterns,
                                                unlabeled_analyzed_patterns,
                                                extension_strategy,
                                                frequent_edges_hash,
                                                100);

    print_params_mem_usage();
    print_proc_mem("proc_mem after extension - ");

    /* ---------- Load Cand Patterns ---------- */
    uint32_t candidate_pattern_size = read_table_length_db(db, cand_pattern_table_name);
    printf("Step %u: candidate_patterns size: %u\n", step, candidate_pattern_size);

    uint32_t candidate_pattern_process_counter = 0;
    uint32_t candidate_pattern_process_batch_size = 1000;

    clear_table_db(db, freq_pattern_table_name);

    uint32_t batch_counter = 0;

    do
    {
      candidate_patterns.clear();
      read_labeling_keys_to_patterns_db(candidate_patterns,
                                        unlabeled_patterns,
                                        db,
                                        cand_pattern_table_name,
                                        candidate_pattern_process_counter,
                                        candidate_pattern_process_batch_size);
      candidate_pattern_process_counter += candidate_pattern_process_batch_size;

      INFO_PRINT("-------- batch %u starts with candidate_pattern_process_counter: %u, total size: %u\n", batch_counter, candidate_pattern_process_counter, candidate_pattern_size);
      batch_counter++;

      /* ---------- populate the canonical labeling for candidate patterns ---------- */
      gen_all_candidate_labeling(candidate_perm_map, candidate_pattern_labeling_map, candidate_patterns, unlabeled_patterns);

      print_params_mem_usage();
      print_proc_mem("proc_mem after labeling generation - ");

      INFO_PRINT("batched input candidate_patterns size: %lu\n", candidate_patterns.size());
      INFO_PRINT("Step %u: candidate_pattern_labeling_map size: %lu\n", step, candidate_pattern_labeling_map.size());

      candidate_patterns.clear();
      supports.clear();
      ul_expanding_patterns.clear();
      ul_expanding_patterns_max_sup.clear();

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

        /*BM-MEM: problem is from this line*/ 
        // if (step == 1)
        //   a.map_with_all(labels, v_seq, aut_map_arr, dg.get_vertex_count());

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

        /*BM-MEM: test code*/
        // map all the candidate patterns
        // uint32_t unlabeled_pattern_idx = INVALID32;

        // for (auto &p : unlabeled_patterns)
        // {
        //   if (p.bliss_hash() == Peregrine::Context::current_pattern->query_graph.bliss_hash())
        //   {
        //     unlabeled_pattern_idx = p.get_unlabeled_pattern_idx();
        //     break;
        //   }
        // }
        // assert(unlabeled_pattern_idx != INVALID32);

        // for (auto &[k, v] : candidate_pattern_labeling_map) {
        //   std::vector<uint32_t> tmp_mapped_labels(k);
        //   tmp_mapped_labels.pop_back();

        //   if (k.back() != unlabeled_pattern_idx)
        //   {
        //     continue;
        //   }

        //   a.map_with_all(tmp_mapped_labels, cm.mapping, cm.mapping, dg.get_vertex_count());
        // }


        auto t_process_end = utils::get_timestamp();
        a.pf_update_unlabeled_match_param(1, (t_process_end - t_process_start));
      };

      /* ---------- Matching and Filtering Result ---------- */
      auto t_match_start = utils::get_timestamp();
      auto psupps = Peregrine::match_abstract<Peregrine::Pattern, IndyDomain, Peregrine::AT_THE_END, Peregrine::UNSTOPPABLE>(dg, unlabeled_patterns, nthreads, multi_label_process, ul_expanding_patterns, ul_expanding_patterns_max_sup, view);
      auto t_match_end = utils::get_timestamp();

      candidate_pattern_labeling_map.clear();
      candidate_perm_map.clear();

      INFO_PRINT("Time for Step %u matching: %f s\n", step, (t_match_end - t_match_start) / 1e6);
      INFO_PRINT("Step %u global_MNI_count: %lu\n", step, psupps.size());

      std::vector<std::vector<uint32_t>> batched_next_freq_patterns_labeling_key;
      for (const auto &[p, supp] : psupps)
      {
        if (supp >= threshold)
        {
          // INFO_PRINT("Step %u frequent pattern: %s, sup: %lu\n", step, p.to_string().c_str(), supp);

          // next_freq_patterns.push_back(p);
          // supports.push_back(supp);

          std::vector<uint32_t> fp_labeling_key = Peregrine::gen_unique_labeling_key(p, unlabeled_patterns, unlabeled_analyzed_patterns);

          /*BM-MEM: test code*/
          // check whether batched_next_freq_patterns_labeling_key has duplicates
          // std::vector<uint32_t> tgt_vec = {6, 16, 24, 0};

          // if (fp_labeling_key == tgt_vec)
          // {
          //   printf("tgt pattern: %s\n", utils::vec_to_string(p.get_labels()).c_str());
          // }

          // if (std::find(batched_next_freq_patterns_labeling_key.begin(), batched_next_freq_patterns_labeling_key.end(), fp_labeling_key) != batched_next_freq_patterns_labeling_key.end())
          // {
          //   printf("Duplicate labeling key: %s\n", utils::vec_to_string(fp_labeling_key).c_str());
          //   exit(1);
          // }

          batched_next_freq_patterns_labeling_key.push_back(fp_labeling_key);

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
      }

      insert_labeling_keys_db(db, freq_pattern_table_name, batched_next_freq_patterns_labeling_key);

      // INFO_PRINT("Step %u frequent_MNI_count: %lu\n", step, next_freq_patterns.size());
      // INFO_PRINT("Step %u matched patterns: %s, sup: %lu\n", step, p.to_string().c_str(), supp);
    } while (candidate_pattern_process_counter < candidate_pattern_size); // end of the batched while loop

    print_params_mem_usage();
    print_proc_mem("proc_mem after all matching - ");

    uint32_t next_freq_patterns_size = read_table_length_db(db, freq_pattern_table_name);
    printf("Step %u: frequent_patterns size: %u\n", step, next_freq_patterns_size);

    if (next_freq_patterns_size == 0)
    {
      INFO_PRINT("No frequent patterns to extend at size: %u \n", step);
      break;
    }

    if (step == k)
    {
      INFO_PRINT("Reach the maximum size: %u \n", step);
      break;
    }

    step++;
  }

  printf("========== Matching Done ==========\n");

  auto t_end = utils::get_timestamp();
  INFO_PRINT("Total time: %f s\n", (t_end - t_start) / 1e6);

  /* ---------- Print Out Result ---------- */
  uint32_t freq_patterns_size = read_table_length_db(db, freq_pattern_table_name);
  std::cout << freq_patterns_size << " frequent patterns: " << std::endl;
  // for (uint32_t i = 0; i < freq_patterns.size(); ++i)
  // {
  //   std::cout << freq_patterns[i].to_string() << ": " << supports[i] << std::endl;
  // }
  // printf("\n");

  return 0;
}
