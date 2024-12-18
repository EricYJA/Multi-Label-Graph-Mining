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

  std::vector<uint32_t> ul_expanding_patterns_max_sup;

  DEBUG_PRINT("Modified unlabeled based matching\n");

  std::cout << k << "-FSM with threshold " << threshold << std::endl;

  Peregrine::DataGraph dg(data_graph_name, is_multi_valued);
  dg.generate_label_sets(threshold, 32);
  dg.print_current_label_sets();
  uint64_t max_MNI_count_in_memory = dg.update_label_partition_info(k);

  INFO_PRINT("Data graph: %s estimate size: %d B\n", data_graph_name.c_str(), dg.get_estimate_memory_usage());
  INFO_PRINT("#v: %u\n#e: %lu\n", dg.get_vertex_count(), dg.get_edge_count());
  INFO_PRINT("Label range: %u - %u\n", dg.get_label_range().first, dg.get_label_range().second);

  /*----- Params for pruning ----- */
  std::unordered_set<uint64_t> frequent_edges_hash;
  std::unordered_set<uint64_t> candidate_patterns_hash;

  /* ----- For calculating automorphism ----- */
  std::unordered_map<uint64_t, Peregrine::AnalyzedPattern> candidate_patterns_map; // essentially the extended frequent patterns exclude the extended infrequent patterns

  /* ----- For filtering labels*/
  std::unordered_set<uint32_t> freq_label_set_ids;

  // step should be 1 at this point
  assert(step == 1);

  auto t_start = utils::get_timestamp();

  while (step <= k)
  {

    std::unordered_map<uint64_t, std::vector<uint32_t>> labeled_pattern_aut_arr_map;

    auto t_steps_start = utils::get_timestamp();

    /* ---------- Generate Unlabeled Patterns ---------- */
    std::vector<Peregrine::SmallGraph> patterns = Peregrine::PatternGenerator::all(step, extension_strategy, false);

    for (auto &p : patterns)
    {
      p.set_labelling(Peregrine::Graph::UNLABELLED);
      DEBUG_PRINT("Initial ALL pattern: %s\n", p.to_string().c_str());
    }

    // for propogate multiple labels
    const auto multi_label_mapping = [&](auto &&a, auto &&cm, std::vector<uint32_t> &labels)
    {
      std::string original_mapping_str;
      for (auto v : cm.mapping)
      {
        original_mapping_str += std::to_string(dg.original_id(v)) + " ";
      }

      std::pair<std::vector<uint32_t>, std::vector<uint32_t>> canonical_labeling_vseq = Peregrine::Context::current_pattern->get_canonical_labeling_and_vseq(labels, cm.mapping);

      Peregrine::SmallGraph current(Peregrine::Context::current_pattern->query_graph, canonical_labeling_vseq.first);

      if ((step == 1 || candidate_patterns_hash.size() > 0) == false)
      {
        printf("WARNING!!! Step %u: %lu frequent patterns\n", step, freq_patterns.size());
        exit(1);
      }

      // assert((step == 1 || candidate_patterns_hash.size() > 0));

      uint64_t current_bliss_hash = current.bliss_hash();
      if (step != 1 && candidate_patterns_hash.find(current_bliss_hash) == candidate_patterns_hash.end())
      {
        // not a frequent pattern. skip this complete match, TODO: skipped too late? the complete match has been done?
        DEBUG_PRINT("-----------------WARNING: Skip non-frequent pattern: %s ------------------\n", current.to_string().c_str());
        return;
      }

      // Use the canonical labeling to get the automorphism mapping
      // the extension and the all does not have the same canonical labeling

      std::vector<uint32_t> aut_map_arr;
      if (labeled_pattern_aut_arr_map.find(current_bliss_hash) == labeled_pattern_aut_arr_map.end())
      {
        // new entry
        Peregrine::AnalyzedPattern current_ap(current);
        labeled_pattern_aut_arr_map[current_bliss_hash] = current_ap.aut_map;
        aut_map_arr = current_ap.aut_map;

        // INFO_PRINT("unique pattern size: %lu\n", labeled_pattern_aut_arr_map.size());
      }
      else
      {
        aut_map_arr = labeled_pattern_aut_arr_map[current_bliss_hash];
      }

      assert(aut_map_arr.size() == current.num_vertices());

      // DEBUG_PRINT("Complete Match: %s | %s \n Labels: %s \n Current SmallGraph: %s - %lu - %d\n Current aut mapping: %s | \n canonical labeling: %s \n vseq: %s\n\n",
      //             original_mapping_str.c_str(),
      //             cm.to_string().c_str(),
      //             utils::vec_to_string(labels).c_str(),
      //             current.to_string().c_str(),
      //             current.bliss_hash(),
      //             (candidate_patterns_hash.find(current.bliss_hash()) == candidate_patterns_hash.end()),
      //             utils::vec_to_string(current_ap.aut_map).c_str(),
      //             utils::vec_to_string(canonical_labeling_vseq.first).c_str(),
      //             utils::vec_to_string(canonical_labeling_vseq.second).c_str());

      a.map_with_aut(canonical_labeling_vseq.first, canonical_labeling_vseq.second, aut_map_arr);
    };

    const auto multi_label_process = [&](auto &&a, auto &&cm)
    {
      std::vector<std::vector<uint32_t>> labels_arr;

      uint32_t num_perm = 1;
      for (uint32_t i = 0; i < cm.mapping.size(); ++i)
      {
        // match label sets id instead of labels
        num_perm *= dg.valid_label_sets(cm.mapping[i]).size();
      }

      uint32_t num_perm_count = 0;
      std::vector<uint32_t> perm_idxs(cm.mapping.size(), 0);
      while (num_perm_count < num_perm)
      {
        bool is_freq = true;

        std::vector<uint32_t> current_labels;

        for (uint32_t i = 0; i < cm.mapping.size(); ++i)
        {
          // match label sets id instead of labels
          uint32_t label_set_id = dg.valid_label_sets(cm.mapping[i])[perm_idxs[i]];

          if (freq_label_set_ids.find(label_set_id) == freq_label_set_ids.end() && step > 1)
          {
            is_freq = false;
            break;
          }

          current_labels.push_back(label_set_id);
        }

        DEBUG_PRINT("Current Multi-labeling: %s\n", utils::vec_to_string(current_labels).c_str());

        if (is_freq || step == 1)
        {
          multi_label_mapping(a, cm, current_labels);
        }

        for (uint32_t i = cm.mapping.size() - 1; i < INVALID32 - 1; --i)
        {
          perm_idxs[i] += 1;
          // match label sets id instead of labels
          if (perm_idxs[i] >= dg.valid_label_sets(cm.mapping[i]).size())
          {
            perm_idxs[i] = 0;
          }
          else
          {
            break;
          }

          num_perm_count += 1;
        }
      }
    };

    /* ---------- Matching and Filtering Result ---------- */
    auto psupps = Peregrine::match_abstract<Peregrine::Pattern, IndyDomain, Peregrine::AT_THE_END, Peregrine::UNSTOPPABLE>(dg, patterns, nthreads, multi_label_process, ul_expanding_patterns, ul_expanding_patterns_max_sup, view);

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
      INFO_PRINT("Step %u matched patterns: %s, sup: %lu\n", step, p.to_string().c_str(), supp);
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

    if (step == k)
    {
      INFO_PRINT("Reach the maximum size: %u \n", step);
      break;
    }

    /* ---------- Get Candidate Patterns ---------- */
    {
      INFO_PRINT("Step %u: Start Candidate Patterns\n", step);
      candidate_patterns_hash.clear();

      std::vector<Peregrine::SmallGraph> candidates = Peregrine::PatternGenerator::extend(freq_patterns, extension_strategy, false, frequent_edges_hash);

      std::vector<Peregrine::SmallGraph> infreq_candidates = Peregrine::PatternGenerator::extend(infrequent_patterns, extension_strategy, false, frequent_edges_hash);

      std::unordered_set<uint64_t> infrequent_patterns_hash;

      // TODO: use bliss hash for pruning for now, should fine a faster isomorphic checking for unlabeled marching
      // May use VF2++/VF3 for isomorphic checking ref https://www.sciencedirect.com/science/article/pii/S0166218X18300829
      // VF2++/VF3 can generate vertex mapping for label reordering
      // May use eigen valus and degree sequence for isomorphic checking https://deepblue.lib.umich.edu/bitstream/handle/2027.42/135469/blms0321.pdf]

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

        candidate_patterns_map[c.bliss_hash()] = Peregrine::AnalyzedPattern(c);

        candidate_patterns_hash.insert(c.bliss_hash());
      }
    }

    INFO_PRINT("Step %u: %lu candidate patterns\n", step, candidate_patterns_map.size());

    freq_patterns.clear();
    infrequent_patterns.clear();
    supports.clear();
    ul_expanding_patterns.clear();
    ul_expanding_patterns_max_sup.clear();

    step++;
  }

  /* ---------- Print Out Result ---------- */
  std::cout << freq_patterns.size() << " frequent patterns: " << std::endl;
  for (uint32_t i = 0; i < freq_patterns.size(); ++i)
  {
    std::cout << freq_patterns[i].to_string() << ": " << supports[i] << std::endl;
  }
  printf("\n");

  std::unordered_set<uint32_t> frequent_actual_labels;

  for (auto &p : freq_patterns)
  {
    for (auto &l : p.get_labels())
    {
      // loop over the unordered set
      std::unordered_set<uint32_t> curr_label_set = dg.get_label_set(l);
      frequent_actual_labels.insert(curr_label_set.begin(), curr_label_set.end());
    }
  }

  auto t_abs_end = utils::get_timestamp();
  INFO_PRINT("Time for abstract matching: %f s\n", (t_abs_end - t_start) / 1e6);

  auto t_act_start = utils::get_timestamp();

  /* from abstract labels to actual labels */
  INFO_PRINT("Determinine the unlabeled patterns to expand\n");
  // check the extending unlabeled patterns
  for (uint32_t i = 0; i < ul_expanding_patterns.size(); ++i)
  {
    std::cout << ul_expanding_patterns[i].to_string() << ": " << ul_expanding_patterns_max_sup[i] << std::endl;
  }

  for (size_t i = 0; i < ul_expanding_patterns_max_sup.size();)
  {
    if (ul_expanding_patterns_max_sup[i] < threshold)
    {
      ul_expanding_patterns.erase(ul_expanding_patterns.begin() + i);
      ul_expanding_patterns_max_sup.erase(ul_expanding_patterns_max_sup.begin() + i);
    }
    else
    {
      i++;
    }
  }

  INFO_PRINT("Expanding patterns\n");

  for (uint32_t i = 0; i < ul_expanding_patterns.size(); ++i)
  {
    std::cout << ul_expanding_patterns[i].to_string() << ": " << ul_expanding_patterns_max_sup[i] << std::endl;
  }

  INFO_PRINT("Expanding the abstract patterns to actual patterns and update the candidate patterns hash\n");

  candidate_patterns_hash.clear();

  assert(candidate_patterns_hash.size() == 0);

  for (auto &p : freq_patterns)
  {
    dg.extend_label_sets_to_hash(p, candidate_patterns_hash);
    // break;
  }

  freq_patterns.clear();
  supports.clear();

  auto it = candidate_patterns_hash.begin();
  while (it != candidate_patterns_hash.end())
  {
    std::unordered_set<uint64_t> current_candidate_patterns_hash;

    for (size_t count = 0; count < max_MNI_count_in_memory && it != candidate_patterns_hash.end(); ++count, ++it)
    {
      current_candidate_patterns_hash.insert(*it);
    }

    // last round mining on the actual labels

    // for propogate multiple labels
    const auto multi_label_mapping = [&](auto &&a, auto &&cm, std::vector<uint32_t> &labels)
    {
      std::string original_mapping_str;
      for (auto v : cm.mapping)
      {
        original_mapping_str += std::to_string(dg.original_id(v)) + " ";
      }

      std::pair<std::vector<uint32_t>, std::vector<uint32_t>> canonical_labeling_vseq = Peregrine::Context::current_pattern->get_canonical_labeling_and_vseq(labels, cm.mapping);

      Peregrine::SmallGraph current(Peregrine::Context::current_pattern->query_graph, canonical_labeling_vseq.first);

      if ((step == 1 || current_candidate_patterns_hash.size() > 0) == false)
      {
        printf("WARNING!!! Step %u: %lu frequent patterns\n", step, freq_patterns.size());
        exit(1);
      }

      if (step != 1 && current_candidate_patterns_hash.find(current.bliss_hash()) == current_candidate_patterns_hash.end())
      {
        // not a frequent pattern. skip this complete match, TODO: skipped too late? the complete match has been done?
        DEBUG_PRINT("-----------------WARNING: Skip non-frequent pattern: %s ------------------\n", current.to_string().c_str());
        return;
      }

      // Use the canonical labeling to get the automorphism mapping
      // the extension and the all does not have the same canonical labeling
      Peregrine::AnalyzedPattern current_ap(current);

      DEBUG_PRINT("Complete Match: %s | %s \n Labels: %s \n Current SmallGraph: %s - %lu - %d\n Current aut mapping: %s | \n canonical labeling: %s \n vseq: %s\n\n",
                  original_mapping_str.c_str(),
                  cm.to_string().c_str(),
                  utils::vec_to_string(labels).c_str(),
                  current.to_string().c_str(),
                  current.bliss_hash(),
                  (current_candidate_patterns_hash.find(current.bliss_hash()) == current_candidate_patterns_hash.end()),
                  utils::vec_to_string(current_ap.aut_map).c_str(),
                  utils::vec_to_string(canonical_labeling_vseq.first).c_str(),
                  utils::vec_to_string(canonical_labeling_vseq.second).c_str());

      a.map_with_aut(canonical_labeling_vseq.first, canonical_labeling_vseq.second, current_ap.aut_map);
    };

    const auto multi_label_process = [&](auto &&a, auto &&cm)
    {
      std::vector<std::vector<uint32_t>> labels_arr;

      uint32_t num_perm = 1;
      for (uint32_t i = 0; i < cm.mapping.size(); ++i)
      {
        // match label sets id instead of labels
        num_perm *= dg.all_labels(cm.mapping[i]).size();
      }

      uint32_t num_perm_count = 0;
      std::vector<uint32_t> perm_idxs(cm.mapping.size(), 0);
      while (num_perm_count < num_perm)
      {
        bool is_frequent = true;
        std::vector<uint32_t> current_labels;
        for (uint32_t i = 0; i < cm.mapping.size(); ++i)
        {
          // match label sets id instead of labels
          uint32_t label = dg.all_labels(cm.mapping[i])[perm_idxs[i]];

          if (frequent_actual_labels.find(label) == frequent_actual_labels.end())
          {
            // not a frequent label
            is_frequent = false;
            DEBUG_PRINT("Skip non-frequent label: %u\n", label);
            break;
          }

          current_labels.push_back(label);
        }

        if (is_frequent)
        {
          // labels_arr.push_back(current_labels);
          multi_label_mapping(a, cm, current_labels);
        }

        for (uint32_t i = cm.mapping.size() - 1; i < INVALID32 - 1; --i)
        {
          perm_idxs[i] += 1;
          // match label sets id instead of labels
          if (perm_idxs[i] >= dg.all_labels(cm.mapping[i]).size())
          {
            perm_idxs[i] = 0;
          }
          else
          {
            break;
          }

          num_perm_count += 1;
        }
      }
    };

    /* ---------- Matching and Filtering Result ---------- */
    auto psupps = Peregrine::match_abstract<Peregrine::Pattern, IndyDomain, Peregrine::AT_THE_END, Peregrine::UNSTOPPABLE>(dg, ul_expanding_patterns, nthreads, multi_label_process, ul_expanding_patterns, ul_expanding_patterns_max_sup, view);

    INFO_PRINT("Extended: %lu matched patterns\n", psupps.size());

    INFO_PRINT("Extended MNI size: %lu\n", psupps.size());

    for (const auto &[p, supp] : psupps)
    {
      if (supp >= threshold)
      {
        freq_patterns.push_back(p);
        supports.push_back(supp);
      }
    }
  }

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
