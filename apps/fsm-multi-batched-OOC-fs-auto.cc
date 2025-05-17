#include <sys/types.h>
#include <sys/stat.h>
#include <unistd.h>

#include "Peregrine.hh"

#include "Domain.hh"

#include "fsm-multi-utils.hh"

int main(int argc, char *argv[])
{
  if (argc != 6)
  {
    std::cerr << "USAGE: " << argv[0] << " <data graph> <max size> <support threshold> <#threads> <mem_limit GB>" << std::endl;
    return -1;
  }

  const bool is_multi_valued = true;

  const std::string data_graph_name(argv[1]);
  uint32_t k = std::stoi(argv[2]);                     // max size
  uint32_t step = 1;                                   // current step
  uint64_t threshold = std::stoull(argv[3]);           // support threshold
  size_t nthreads = std::stoul(argv[4]);               // number of threads
  uint32_t mem_limit_B = std::stoul(argv[5]) * 1024 * 1024 * 1024; // memory limit in bytes
  uint32_t extension_batch_size = 1; // initial extension batch size
  uint32_t matching_batch_size = 1;  // initial matching batch size
  bool extension_strategy = Peregrine::PatternGenerator::EDGE_BASED;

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
    extension_batch_size = compute_extension_batch_size_from_mem(mem_limit_B, step, dg);
    printf("========== Extension batch size: %u\n", extension_batch_size);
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
    
    matching_batch_size = compute_matching_batch_size_from_mem(mem_limit_B, step, dg);
    printf("========== Matching batch size: %u\n", matching_batch_size);
    uint32_t candidate_pattern_process_batch_size = matching_batch_size;

    uint64_t matching_mem_bytes = estimate_matching_mem_consumption(step, matching_batch_size, 1, nthreads, dg);
    printf("========== Estimated matching memory consumption: %lu KB\n", matching_mem_bytes / 1024);

    uint32_t batch_counter = 0;

    do
    {
      supports.clear();
      candidate_pattern_labeling_map.clear();
      candidate_perm_map.clear();
      candidate_patterns_labeling_keys.clear();
      read_labeling_keys_folder(candidate_patterns_labeling_keys,
                                unlabeled_patterns,
                                dir_iter,
                                end_iter,
                                candidate_pattern_process_batch_size);
      candidate_pattern_process_counter += candidate_pattern_process_batch_size;

      INFO_PRINT("-------- batch %u starts with candidate_pattern_process_counter: %u, total size: %u\n", batch_counter, candidate_pattern_process_counter, candidate_pattern_size);
      batch_counter++;

      /* ---------- populate the canonical labeling for candidate patterns ---------- */
      gen_all_candidate_labeling_from_keys(candidate_perm_map, candidate_pattern_labeling_map, candidate_patterns_labeling_keys, unlabeled_patterns);

      print_proc_mem("proc_mem after labeling generation - ");

      INFO_PRINT("Step %u: candidate_pattern_labeling_map size: %lu\n", step, candidate_pattern_labeling_map.size());

      // for filtering the labeling permutation
      const auto multi_label_opt_mapping = [&](auto &&a, auto &&cm, std::vector<uint32_t> &labels)
      {
        auto t_mapping_start = utils::get_timestamp();

        std::vector v_seq = std::move(cm.mapping);

        std::vector<uint32_t> aut_map_arr;

        std::vector<uint32_t> labels_copy = labels;
        std::vector<uint32_t> v_seq_copy = v_seq;

        if (step == 1)
        {
          uint32_t max_edge_labels = std::max(labels[0], labels[1]);
          uint32_t min_edge_labels = std::min(labels[0], labels[1]);
          uint32_t min_label_v = INVALID32;
          uint32_t max_label_v = INVALID32;

          if (min_edge_labels != labels[0] || max_edge_labels != labels[1])
          {
            // min label is not index 0 meanning a swap is needed
            min_label_v = v_seq[1];
            max_label_v = v_seq[0];
          }
          else
          {
            // min label is index 0
            min_label_v = v_seq[0];
            max_label_v = v_seq[1];
          }

          v_seq[0] = min_label_v;
          v_seq[1] = max_label_v;

          labels[0] = min_edge_labels;
          labels[1] = max_edge_labels;

          if (labels[0] == labels[1])
          {
            aut_map_arr = {0, 0};
          }
          else
          {
            aut_map_arr = {0, 1};
          }

          assert(aut_map_arr.size() == 2);

          std::vector<uint32_t> candidate_pattern_key = labels;
          candidate_pattern_key.push_back(0);
          a.map_with_aut(candidate_pattern_key, v_seq, aut_map_arr);
        }
        else
        {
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

          a.mtx_global_map_with_aut(candidate_pattern_key, v_seq, aut_map_arr);
        }

        assert(aut_map_arr.size() == cm.mapping.size());

        auto t_mapping_end = utils::get_timestamp();
        a.pf_update_match_param(1, 1, (t_mapping_end - t_mapping_start));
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

      /* ---------- Matching and Filtering Result ---------- */
      auto t_match_start = utils::get_timestamp();

      // print candidate_patterns_labeling_keys
      printf("---- candidate_patterns_labeling_keys size: %lu\n", candidate_patterns_labeling_keys.size());
      // for (auto &k : candidate_patterns_labeling_keys)
      // {
      //   printf("candidate_patterns_labeling_keys: %s\n", utils::vec_to_string(k).c_str());
      // }

      uint64_t dummy = 0;
      auto psupps = Peregrine::match_cand_mtx<Peregrine::Pattern, IndyDomain, Peregrine::AT_THE_END, Peregrine::UNSTOPPABLE>(dg, unlabeled_patterns, nthreads, multi_label_process, candidate_patterns_labeling_keys, dummy, view);

      print_proc_mem("proc_mem after matching - ");
      printf("VMRSS without base: %lu\n", get_proc_vmrss_kb() - dg.get_estimate_memory_usage() / 1024);

      // Eric: dummy psupps code for memory consumption estimation testing
      // if (step == 1)
      // {
      //   for (uint32_t i = 0; i < 30; i++)
      //   {
      //     for (uint32_t j = i; j < 30; j++)
      //     {
      //       std::vector<uint32_t> edge_labeling_key = {i, j, 0};
      //       candidate_patterns_labeling_keys.push_back(edge_labeling_key);
      //     }
      //   }

      //   // printf("Step 1 candidate_patterns_labeling_keys size: %lu\n", candidate_patterns_labeling_keys.size());
      // }
      // std::unordered_map<std::vector<uint32_t>, uint64_t> psupps;
      // for (auto &k : candidate_patterns_labeling_keys)
      // {
      //   uint64_t supp = 99; // dummy support
      //   psupps[k] = supp;

      //   // printf("Step %u candidate_patterns_labeling_keys: %s, supp: %lu\n", step, utils::vec_to_string(k).c_str(), supp);
      // }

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

      store_labeling_keys_folder(freq_pattern_folder_name, batched_next_freq_patterns_labeling_key);

    } while (dir_iter != end_iter); // end of the batched while loop

    print_proc_mem("proc_mem after all matching - ");

    uint32_t next_freq_patterns_size = count_pattern_folder(freq_pattern_folder_name);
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
  uint32_t freq_patterns_size = count_pattern_folder(freq_pattern_folder_name);
  std::cout << freq_patterns_size << " frequent patterns: " << std::endl;
  // for (uint32_t i = 0; i < freq_patterns.size(); ++i)
  // {
  //   std::cout << freq_patterns[i].to_string() << ": " << supports[i] << std::endl;
  // }
  // printf("\n");

  return 0;
}
