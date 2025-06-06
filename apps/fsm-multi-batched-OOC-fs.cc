#include <sys/types.h>
#include <sys/stat.h>
#include <unistd.h>
#include <malloc.h>

#include "Peregrine.hh"

#include "Domain.hh"

#include "fsm-multi-utils.hh"

uint64_t total_memory_bytes(
    std::unordered_map<std::vector<uint32_t>, Peregrine::AnalyzedPattern> const &candidate_pattern_labeling_map,
    std::unordered_map<std::vector<uint32_t>, std::vector<uint32_t>> const &candidate_perm_map,
    std::vector<std::vector<uint32_t>> const &candidate_patterns_labeling_keys)
{
  uint64_t mem = 0;

  // --- candidate_pattern_labeling_map ---
  // bucket overhead
  mem += candidate_pattern_labeling_map.bucket_count() * sizeof(void *);
  for (auto const &kv : candidate_pattern_labeling_map)
  {
    // the pair object overhead
    mem += sizeof(kv);
    // key vector internal buffer
    mem += kv.first.capacity() * sizeof(uint32_t);
    // mapped value footprint
    mem += const_cast<Peregrine::AnalyzedPattern &>(kv.second).get_mem_usage();
  }

  // --- candidate_perm_map ---
  mem += candidate_perm_map.bucket_count() * sizeof(void *);
  for (auto const &kv : candidate_perm_map)
  {
    mem += sizeof(kv);
    mem += kv.first.capacity() * sizeof(uint32_t);
    mem += kv.second.capacity() * sizeof(uint32_t);
  }

  // --- candidate_patterns_labeling_keys ---
  // overhead for the outer vector’s buffer of pointers
  mem += candidate_patterns_labeling_keys.capacity() * sizeof(std::vector<uint32_t>);
  for (auto const &inner : candidate_patterns_labeling_keys)
  {
    mem += inner.capacity() * sizeof(uint32_t);
  }

  return mem;
}

uint64_t global_memory_bytes(
    std::vector<uint64_t> const &supports,
    std::vector<std::vector<uint32_t>> const &candidate_patterns_labeling_keys,
    std::unordered_set<uint64_t> const &frequent_edges_hash,
    std::unordered_map<std::vector<uint32_t>, Peregrine::AnalyzedPattern> const &candidate_pattern_labeling_map,
    std::unordered_map<std::vector<uint32_t>, std::vector<uint32_t>> const &candidate_perm_map)
{
  uint64_t mem = 0;

  // --- supports vector ---
  // buffer capacity for uint64_t elements
  mem += supports.capacity() * sizeof(uint64_t);

  // --- candidate_patterns_labeling_keys ---
  // outer vector buffer (array of inner-vector objects)
  mem += candidate_patterns_labeling_keys.capacity() * sizeof(std::vector<uint32_t>);
  // each inner vector’s element buffer
  for (auto const &inner : candidate_patterns_labeling_keys)
  {
    mem += inner.capacity() * sizeof(uint32_t);
  }

  // --- frequent_edges_hash ---
  // bucket overhead (pointer per bucket)
  mem += frequent_edges_hash.bucket_count() * sizeof(void *);
  // each element’s stored key
  mem += frequent_edges_hash.size() * sizeof(uint64_t);

  // --- candidate_pattern_labeling_map ---
  mem += candidate_pattern_labeling_map.bucket_count() * sizeof(void *);
  for (auto const &kv : candidate_pattern_labeling_map)
  {
    // pair/node overhead
    mem += sizeof(kv);
    // key vector’s buffer
    mem += kv.first.capacity() * sizeof(uint32_t);
    // mapped value (AnalyzedPattern) footprint
    mem += const_cast<Peregrine::AnalyzedPattern &>(kv.second).get_mem_usage();
  }

  // --- candidate_perm_map ---
  mem += candidate_perm_map.bucket_count() * sizeof(void *);
  for (auto const &kv : candidate_perm_map)
  {
    mem += sizeof(kv);
    mem += kv.first.capacity() * sizeof(uint32_t);
    mem += kv.second.capacity() * sizeof(uint32_t);
  }

  return mem;
}

int main(int argc, char *argv[])
{
  if (argc != 7)
  {
    std::cerr << "USAGE: " << argv[0] << " <data graph> <max size> <support threshold> <#threads> <#extension batch size> <matching batch size>" << std::endl;
    return -1;
  }

  const bool is_multi_valued = true;

  const std::string data_graph_name(argv[1]);
  uint32_t k = std::stoi(argv[2]);                     // max size
  uint32_t step = 1;                                   // current step
  uint64_t threshold = std::stoull(argv[3]);           // support threshold
  size_t nthreads = std::stoul(argv[4]);               // number of threads
  uint32_t extension_batch_size = std::stoul(argv[5]); // extension batch size
  uint32_t matching_batch_size = std::stoul(argv[6]);  // matching batch size
  bool extension_strategy = Peregrine::PatternGenerator::EDGE_BASED;

  uint64_t max_step_support = 1;
  uint64_t max_batch_support = 1;
  uint64_t max_support = 1;
  uint64_t match_upper_bound = 0;

  std::string freq_pattern_folder_name = "bin/freq_patterns";
  std::string cand_pattern_folder_name = "bin/cand_patterns";

  init_pattern_folder(freq_pattern_folder_name);
  init_pattern_folder(cand_pattern_folder_name);

  print_proc_mem("proc_mem BASE - ");

  Peregrine::DataGraph dg(data_graph_name, is_multi_valued);

  INFO_PRINT("Data graph: %s estimate size: %d KB\n", data_graph_name.c_str(), dg.get_estimate_memory_usage() / 1024);
  INFO_PRINT("#v: %u\n#e: %lu\n", dg.get_vertex_count(), dg.get_edge_count());
  INFO_PRINT("Label range: %u - %u\n", dg.get_label_range().first, dg.get_label_range().second);

  const auto view = [](auto &&v)
  { return v.get_support(); };

  std::vector<uint64_t> supports;
  std::vector<std::vector<uint32_t>> candidate_patterns_labeling_keys;

  std::cout << k << "-FSM with threshold " << threshold << std::endl;

  /*----- Params for pruning ----- */
  std::unordered_set<uint64_t> frequent_edges_hash;

  /* ----- For calculating automorphism ----- */
  // the key is {first #v element are pattern labels, last #v + 1 element is the unlabeled graph index from input pattern vector
  std::unordered_map<std::vector<uint32_t>, Peregrine::AnalyzedPattern> candidate_pattern_labeling_map; // essentially the extended frequent patterns exclude the extended infrequent patterns

  // perm map for storing the automorphism permutation
  std::unordered_map<std::vector<uint32_t>, std::vector<uint32_t>> candidate_perm_map;

  // step should be 1 at this point
  assert(step == 1);

  auto t_start = utils::get_timestamp();

  print_proc_mem("proc_mem before main loop - ");

  uint64_t base_memory_byte = get_proc_vmrss_kb() * 1024;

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
    uint64_t extension_estimate_mem_bytes = estimate_extension_mem_consumption(step, extension_batch_size, dg);
    printf("========== Estimated extension memory consumption: %lu KB\n", extension_estimate_mem_bytes / 1024);

    extend_candidate_patterns_backtrack_ooc_folder(cand_pattern_folder_name,
                                                   freq_pattern_folder_name,
                                                   step,
                                                   unlabeled_patterns,
                                                   unlabeled_analyzed_patterns,
                                                   extension_strategy,
                                                   frequent_edges_hash,
                                                   dg,
                                                   extension_batch_size);

    clear_pattern_folder(freq_pattern_folder_name);

    print_proc_mem("proc_mem after extension - ");

    /* ---------- Load Cand Patterns ---------- */
    std::filesystem::directory_iterator dir_iter(cand_pattern_folder_name);
    std::filesystem::directory_iterator end_iter;

    uint32_t candidate_pattern_size = count_pattern_folder(cand_pattern_folder_name);
    uint32_t candidate_pattern_process_counter = 0;
    uint32_t batch_counter = 0;
    match_upper_bound = max_step_support;
    max_step_support = 1;

    do
    {
      match_upper_bound = match_upper_bound - (match_upper_bound - max_batch_support) / (batch_counter + 1);

      printf("---- > ---- Batch %u: match_upper_bound: %u, max_step_support: %u, max_batch_support: %u\n", batch_counter, match_upper_bound, max_step_support, max_batch_support);

      uint64_t matching_mem_bytes = estimate_matching_mem_consumption(step, matching_batch_size, max_batch_support, nthreads, dg);

      malloc_trim(0);

      print_proc_mem("proc_mem begin batch loop - ");

      matching_mem_bytes += base_memory_byte;
      printf("base_memory_byte: %lu KB\n", base_memory_byte / 1024);
      printf("========== Estimated matching memory consumption with base: %lu KB\n", matching_mem_bytes / 1024);

      uint32_t global_params_size_bytes = global_memory_bytes(supports,
                                                              candidate_patterns_labeling_keys,
                                                              frequent_edges_hash,
                                                              candidate_pattern_labeling_map,
                                                              candidate_perm_map);
      printf("-----> global_params_size_bytes: %u KB\n", global_params_size_bytes / 1024);

      supports.clear();
      candidate_pattern_labeling_map.clear();
      candidate_perm_map.clear();
      candidate_patterns_labeling_keys.clear();

      supports.shrink_to_fit();
      candidate_pattern_labeling_map.rehash(candidate_pattern_labeling_map.size());
      candidate_perm_map.rehash(candidate_perm_map.size());
      candidate_patterns_labeling_keys.shrink_to_fit();

      print_proc_mem("proc_mem before loading candidate patterns after clear data structures - ");

      read_labeling_keys_folder(candidate_patterns_labeling_keys,
                                unlabeled_patterns,
                                dir_iter,
                                end_iter,
                                matching_batch_size);
      candidate_pattern_process_counter += matching_batch_size;

      uint32_t actual_labeling_key_size = candidate_patterns_labeling_keys.size();

      if (step == 1)
      {
        uint32_t label_rannge = 200;
        for (uint32_t i = 1; i <= label_rannge; i++)
        {
          for (uint32_t j = i; j <= label_rannge; j++)
          {
            candidate_patterns_labeling_keys.push_back({i, j, 0});
          }
        }
      }

      global_params_size_bytes = global_memory_bytes(supports,
                                                     candidate_patterns_labeling_keys,
                                                     frequent_edges_hash,
                                                     candidate_pattern_labeling_map,
                                                     candidate_perm_map);
      printf("-----> global_params_size_bytes: %u KB\n", global_params_size_bytes / 1024);

      INFO_PRINT("-------- batch %u starts with candidate_pattern_process_counter: %u, total size: %u\n", batch_counter, candidate_pattern_process_counter, candidate_pattern_size);
      batch_counter++;

      print_proc_mem("proc_mem after loading candidate patterns - ");

      /* ---------- populate the canonical labeling for candidate patterns ---------- */
      gen_all_candidate_labeling_from_keys(candidate_perm_map, candidate_pattern_labeling_map, candidate_patterns_labeling_keys, unlabeled_patterns);

      uint32_t candidate_labeling_mem_bytes = total_memory_bytes(candidate_pattern_labeling_map, candidate_perm_map, candidate_patterns_labeling_keys);
      printf("---> candidate_labeling_mem_bytes: %u KB\n", candidate_labeling_mem_bytes / 1024);

      print_proc_mem("proc_mem after labeling generation - ");

      INFO_PRINT("Step %u: candidate_pattern_labeling_map size: %lu\n", step, candidate_pattern_labeling_map.size());

      // for filtering the labeling permutation
      const auto multi_label_opt_mapping = [&](auto &&a, auto &&cm, std::vector<uint32_t> &labels)
      {
        auto t_mapping_start = utils::get_timestamp();

        std::vector<uint32_t> aut_map_arr;

        std::vector<uint32_t> final_v_seq = std::vector<uint32_t>(cm.mapping.size(), 0);
        std::vector<uint32_t> final_labels = std::vector<uint32_t>(labels.size(), 0);

        if (step == 1)
        {
          uint32_t max_edge_labels = std::max(labels[0], labels[1]);
          uint32_t min_edge_labels = std::min(labels[0], labels[1]);
          uint32_t min_label_v = INVALID32;
          uint32_t max_label_v = INVALID32;

          if (min_edge_labels != labels[0] || max_edge_labels != labels[1])
          {
            // min label is not index 0 meanning a swap is needed
            min_label_v = cm.mapping[1];
            max_label_v = cm.mapping[0];
          }
          else
          {
            // min label is index 0
            min_label_v = cm.mapping[0];
            max_label_v = cm.mapping[1];
          }

          final_v_seq[0] = min_label_v;
          final_v_seq[1] = max_label_v;

          final_labels[0] = min_edge_labels;
          final_labels[1] = max_edge_labels;

          if (final_labels[0] == final_labels[1])
          {
            aut_map_arr = {0, 0};
          }
          else
          {
            aut_map_arr = {0, 1};
          }

          assert(aut_map_arr.size() == 2);

          std::vector<uint32_t> candidate_pattern_key = final_labels;
          candidate_pattern_key.push_back(0);
          a.mtx_global_map_with_aut(candidate_pattern_key, final_v_seq, aut_map_arr);
        }
        else
        {
          std::vector<uint32_t> raw_candidate_pattern_key = labels;
          raw_candidate_pattern_key.push_back(Peregrine::Context::current_pattern->query_graph.get_unlabeled_pattern_idx());

          if (candidate_perm_map.find(raw_candidate_pattern_key) == candidate_perm_map.end())
          {
            return false;
          }

          std::vector<uint32_t> &canonical_perm_arr = candidate_perm_map[raw_candidate_pattern_key];

          for (size_t i = 0; i < labels.size(); i++)
          {
            final_labels[i] = labels[canonical_perm_arr[i]];
            final_v_seq[i] = cm.mapping[canonical_perm_arr[i]];
          }

          std::vector<uint32_t> candidate_pattern_key = final_labels;
          candidate_pattern_key.push_back(Peregrine::Context::current_pattern->query_graph.get_unlabeled_pattern_idx());

          if (candidate_pattern_labeling_map.find(candidate_pattern_key) == candidate_pattern_labeling_map.end())
          {
            return false;
          }

          assert(candidate_pattern_labeling_map.find(candidate_pattern_key) != candidate_pattern_labeling_map.end());

          aut_map_arr = candidate_pattern_labeling_map[candidate_pattern_key].aut_map;

          a.mtx_global_map_with_aut(candidate_pattern_key, final_v_seq, aut_map_arr);
        }

        assert(aut_map_arr.size() == cm.mapping.size());

        auto t_mapping_end = utils::get_timestamp();
        return true;
      };

      const auto multi_label_process = [&](auto &&a, auto &&cm)
      {
        const uint32_t n = static_cast<uint32_t>(cm.mapping.size());

        uint32_t num_perm = 1;
        for (uint32_t i = 0; i < n; ++i)
        {
          num_perm *= dg.all_labels_span(cm.mapping[i]).size();
        }

        std::vector<uint32_t> perm_idxs(n, 0);
        std::vector<uint32_t> current_labels(n, 0);

        uint32_t num_perm_count = 0;

        // num_perm = 625;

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
      };

      const auto dummy_process = [&](auto &&a, auto &&cm)
      {
        // do nothing
      };

      /* ---------- Matching and Filtering Result ---------- */
      auto t_match_start = utils::get_timestamp();

      // print candidate_patterns_labeling_keys
      printf("---- candidate_patterns_labeling_keys size: %lu\n", candidate_patterns_labeling_keys.size());
      // for (auto &k : candidate_patterns_labeling_keys)
      // {
      //   printf("candidate_patterns_labeling_keys: %s\n", utils::vec_to_string(k).c_str());
      // }

      std::vector<std::pair<Peregrine::Pattern, uint32_t>> psupps;

      //dummy matching function substitute
      // for (uint32_t i = 0; i < candidate_patterns_labeling_keys.size(); ++i)
      // {
      //   psupps.push_back({candidate_patterns_labeling_keys[i], 0});
      // }

      // psupps = Peregrine::match_cand_mtx<Peregrine::Pattern, IndyDomain, Peregrine::AT_THE_END, Peregrine::UNSTOPPABLE>(dg, unlabeled_patterns, nthreads, dummy_process, candidate_patterns_labeling_keys, max_batch_support, view);

      psupps = Peregrine::match_cand_mtx<Peregrine::Pattern, IndyDomain, Peregrine::AT_THE_END, Peregrine::UNSTOPPABLE>(dg, unlabeled_patterns, nthreads, multi_label_process, candidate_patterns_labeling_keys, max_batch_support, view);

      print_proc_mem("proc_mem after matching - ");
      printf("VMRSS without base: %lu\n", get_proc_vmrss_kb() - dg.get_estimate_memory_usage() / 1024);

      auto t_match_end = utils::get_timestamp();

      INFO_PRINT("Time for Step %u matching: %f s\n", step, (t_match_end - t_match_start) / 1e6);
      INFO_PRINT("Step %u global_MNI_count: %lu\n", step, psupps.size());

      std::vector<std::vector<uint32_t>> batched_next_freq_patterns_labeling_key;
      for (const auto &[k, supp] : psupps)
      {
        if (supp >= threshold)
        {
          batched_next_freq_patterns_labeling_key.push_back(k);

          if (step == 1)
          {
            // default edge induced, step 1 means one edge
            // use our own hash for edge but not bliss hash
            uint32_t head = std::min(k[0], k[1]);
            uint32_t tail = std::max(k[0], k[1]);
            uint64_t edge_hash = (static_cast<uint64_t>(head) << 32) | static_cast<uint64_t>(tail);
            frequent_edges_hash.insert(edge_hash);
          }
        }
      }

      printf("----- > ----- max_step_support: %u, max_batch_support: %u\n", max_step_support, max_batch_support);

      store_labeling_keys_folder(freq_pattern_folder_name, batched_next_freq_patterns_labeling_key);
    } while (dir_iter != end_iter); // end of the batched while loop

    print_proc_mem("proc_mem after all matching - ");

    // uint32_t next_freq_patterns_size = count_pattern_folder(freq_pattern_folder_name);
    // printf("Step %u: frequent_patterns size: %u\n", step, next_freq_patterns_size);

    // if (next_freq_patterns_size == 0)
    // {
    //   INFO_PRINT("No frequent patterns to extend at size: %u \n", step);
    //   break;
    // }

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
  uint32_t freq_patterns_size = count_pattern_folder(freq_pattern_folder_name);
  std::cout << freq_patterns_size << " frequent patterns: " << std::endl;
  // for (uint32_t i = 0; i < freq_patterns.size(); ++i)
  // {
  //   std::cout << freq_patterns[i].to_string() << ": " << supports[i] << std::endl;
  // }
  // printf("\n");

  return 0;
}
