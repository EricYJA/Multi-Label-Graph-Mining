#include <sys/types.h>
#include <sys/stat.h>
#include <unistd.h>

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
                         const auto &view)
{
  /* ---------- Generate Unlabeled Patterns ---------- */
  std::vector<Peregrine::SmallGraph> patterns = Peregrine::PatternGenerator::all(1, extension_strategy, false);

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

    // TODO: first round have been done in the previous step, should be able to skip the first round
    // Use the canonical labeling to get the automorphism mapping
    // the extension and the all does not have the same canonical labeling
    Peregrine::AnalyzedPattern current_ap(current);

    DEBUG_PRINT("Complete Match: %s | %s \n Labels: %s \n Current SmallGraph: %s - %lu \n Current aut mapping: %s | \n canonical labeling: %s \n vseq: %s\n\n",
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

  const auto multi_label_process = [&](auto &&a, auto &&cm)
  {
    std::vector<std::vector<uint32_t>> labels_arr;

    uint32_t num_perm = 1;
    for (uint32_t i = 0; i < cm.mapping.size(); ++i)
    {
      num_perm *= dg.all_labels(cm.mapping[i]).size();
    }

    uint32_t num_perm_count = 0;
    std::vector<uint32_t> perm_idxs(cm.mapping.size(), 0);
    while (num_perm_count < num_perm)
    {
      std::vector<uint32_t> current_labels;

      for (uint32_t i = 0; i < cm.mapping.size(); ++i)
      {
        current_labels.push_back(dg.all_labels(cm.mapping[i])[perm_idxs[i]]);
      }

      DEBUG_PRINT("Current Multi-labeling: %s\n", utils::vec_to_string(current_labels).c_str());

      labels_arr.push_back(current_labels);

      for (uint32_t i = cm.mapping.size() - 1; i < INVALID32 - 1; --i)
      {
        perm_idxs[i] += 1;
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

      DEBUG_PRINT("Current perm_idxs: %s\n", utils::vec_to_string(perm_idxs).c_str());
    }

    for (auto &labels : labels_arr)
    {
      // print labels
      DEBUG_PRINT("Multi-labeling: %s\n", utils::vec_to_string(labels).c_str());

      // TODO check the MIN table increase
      multi_label_mapping(a, cm, labels);
    }
  };

  /* ---------- Set User Process Function Handeling Complete Match ---------- */
  const auto process = [&](auto &&a, auto &&cm)
  {
    std::vector<uint32_t> labels;

    std::string original_mapping_str;
    for (auto v : cm.mapping)
    {
      original_mapping_str += std::to_string(dg.original_id(v)) + " ";
      labels.push_back(dg.label(v));
    }

    std::pair<std::vector<uint32_t>, std::vector<uint32_t>> canonical_labeling_vseq = Peregrine::Context::current_pattern->get_canonical_labeling_and_vseq(labels, cm.mapping);

    Peregrine::SmallGraph current(Peregrine::Context::current_pattern->query_graph, canonical_labeling_vseq.first);

    // TODO: no frequent candicates, check everything, though only one case for automorphism for one edge
    // e_i (u_i, u_j), there's automorphism if label(u_i) == label(u_j)
    // can do better than constructing the AnalyzedPattern
    Peregrine::AnalyzedPattern current_ap(current);

    DEBUG_PRINT("Complete Match: %s | %s \n Labels: %s \n Current SmallGraph: %s - %lu \n Current aut mapping: %s | \n canonical labeling: %s \n vseq: %s\n\n",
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
  auto psupps = Peregrine::match<Peregrine::Pattern, IndyDomain, Peregrine::AT_THE_END, Peregrine::UNSTOPPABLE>(dg, patterns, nthreads, multi_label_process, view);

  INFO_PRINT("Step 1: %lu matched patterns\n", psupps.size());

  INFO_PRINT("Step 1 MNI size: %lu\n", psupps.size());

  for (const auto &[p, supp] : psupps)
  {
    if (supp >= threshold)
    {
      freq_patterns.push_back(p);
      supports.push_back(supp);

      // default edge induced, step 1 means one edge
      uint32_t head = std::min(p.get_labels()[0], p.get_labels()[1]);
      uint32_t tail = std::max(p.get_labels()[0], p.get_labels()[1]);
      uint64_t edge_hash = (static_cast<uint64_t>(head) << 32) | static_cast<uint64_t>(tail);
      frequent_edges_hash.insert(edge_hash);
    }
    else
    {
      infrequent_patterns.push_back(p);
    }
  }

  INFO_PRINT("Step 1: %lu frequent patterns\n", freq_patterns.size());

  DEBUG_PRINT("freq edge hash size: %lu\n", frequent_edges_hash.size());
}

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

  DEBUG_PRINT("Modified unlabeled based matching\n");

  std::cout << k << "-FSM with threshold " << threshold << std::endl;

  Peregrine::DataGraph dg(data_graph_name, is_multi_valued);

  INFO_PRINT("Data graph: %s estimate size: %d B\n", data_graph_name.c_str(), dg.get_estimate_memory_usage());
  INFO_PRINT("#v: %u\n#e: %lu\n", dg.get_vertex_count(), dg.get_edge_count());
  INFO_PRINT("Label range: %u - %u\n", dg.get_label_range().first, dg.get_label_range().second);
  INFO_PRINT("Label partition size: %u\n", dg.getLabelPartitionSize(3));

  /*----- Params for pruning ----- */
  std::unordered_set<uint64_t> frequent_edges_hash;
  std::unordered_set<uint64_t> frequent_patterns_hash;
  std::unordered_set<uint64_t> infrequent_patterns_hash;

  /* ----- For calculating automorphism ----- */
  std::unordered_map<uint64_t, Peregrine::AnalyzedPattern> candidate_patterns_map; // essentially the extended frequent patterns exclude the extended infrequent patterns

  init_edge_discovery(extension_strategy, threshold, nthreads, dg, infrequent_patterns, freq_patterns, supports, frequent_edges_hash, view);

  step += 1;

  while (step <= k)
  {
    /* ---------- Get Candidate Patterns ---------- */
    if (!freq_patterns.empty())
    {
      std::vector<Peregrine::SmallGraph> candidates = Peregrine::PatternGenerator::extend(freq_patterns, extension_strategy, false, frequent_edges_hash);

      std::vector<Peregrine::SmallGraph> infreq_candidates = Peregrine::PatternGenerator::extend(infrequent_patterns, extension_strategy, false, frequent_edges_hash);

      // TODO: use bliss hash for pruning for now, should fine a faster isomorphic checking for unlabeled marching
      // May use VF2++/VF3 for isomorphic checking ref https://www.sciencedirect.com/science/article/pii/S0166218X18300829
      // VF2++/VF3 can generate vertex mapping for label reordering
      // May use eigen valus and degree sequence for isomorphic checking https://deepblue.lib.umich.edu/bitstream/handle/2027.42/135469/blms0321.pdf]

      for (auto &c : infreq_candidates)
      {

        // check infrequent patterns
        DEBUG_PRINT("Initial infrequent pattern: %s - hash: %lu\n", c.to_string().c_str(), c.bliss_hash());

        c.set_labelling(Peregrine::Graph::LABELLED);
        infrequent_patterns_hash.insert(c.bliss_hash());
      }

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

        frequent_patterns_hash.insert(c.bliss_hash());
      }
    } else {
      INFO_PRINT("No frequent patterns to extend\n");
      break;
    }

    INFO_PRINT("Step %u: %lu candidate patterns\n", step, candidate_patterns_map.size());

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

      assert(frequent_patterns_hash.size() > 0);

      if (frequent_patterns_hash.find(current.bliss_hash()) == frequent_patterns_hash.end())
      {
        // not a frequent pattern. skip this complete match, TODO: skipped too late? the complete match has been done?
        DEBUG_PRINT("-----------------WARNING: Skip non-frequent pattern: %s ------------------\n", current.to_string().c_str());
        return;
      }

      // TODO: first round have been done in the previous step, should be able to skip the first round
      // Use the canonical labeling to get the automorphism mapping
      // the extension and the all does not have the same canonical labeling
      Peregrine::AnalyzedPattern current_ap(current);

      DEBUG_PRINT("Complete Match: %s | %s \n Labels: %s \n Current SmallGraph: %s - %lu - %d\n Current aut mapping: %s | \n canonical labeling: %s \n vseq: %s\n\n",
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

    const auto multi_label_process = [&](auto &&a, auto &&cm)
    {
      std::vector<std::vector<uint32_t>> labels_arr;

      uint32_t num_perm = 1;
      for (uint32_t i = 0; i < cm.mapping.size(); ++i)
      {
        num_perm *= dg.all_labels(cm.mapping[i]).size();
      }

      uint32_t num_perm_count = 0;
      std::vector<uint32_t> perm_idxs(cm.mapping.size(), 0);
      while (num_perm_count < num_perm)
      {
        std::vector<uint32_t> current_labels;

        for (uint32_t i = 0; i < cm.mapping.size(); ++i)
        {
          current_labels.push_back(dg.all_labels(cm.mapping[i])[perm_idxs[i]]);
        }

        DEBUG_PRINT("Current Multi-labeling: %s\n", utils::vec_to_string(current_labels).c_str());

        labels_arr.push_back(current_labels);

        for (uint32_t i = cm.mapping.size() - 1; i < INVALID32 - 1; --i)
        {
          perm_idxs[i] += 1;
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

        DEBUG_PRINT("Current perm_idxs: %s\n", utils::vec_to_string(perm_idxs).c_str());
      }

      for (auto &labels : labels_arr)
      {
        // print labels
        DEBUG_PRINT("Multi-labeling: %s\n", utils::vec_to_string(labels).c_str());

        // TODO check the MIN table increase
        multi_label_mapping(a, cm, labels);
      }
    };

    /* ---------- Set User Process Function Handeling Complete Match ---------- */
    const auto process = [&](auto &&a, auto &&cm)
    {
      std::vector<uint32_t> labels;

      std::string original_mapping_str;
      for (auto v : cm.mapping)
      {
        original_mapping_str += std::to_string(dg.original_id(v)) + " ";
        labels.push_back(dg.label(v));
      }

      std::pair<std::vector<uint32_t>, std::vector<uint32_t>> canonical_labeling_vseq = Peregrine::Context::current_pattern->get_canonical_labeling_and_vseq(labels, cm.mapping);

      Peregrine::SmallGraph current(Peregrine::Context::current_pattern->query_graph, canonical_labeling_vseq.first);

      assert(frequent_patterns_hash.size() > 0);

      if (frequent_patterns_hash.find(current.bliss_hash()) == frequent_patterns_hash.end())
      {
        // not a frequent pattern. skip this complete match, TODO: skipped too late? the complete match has been done?
        DEBUG_PRINT("-----------------WARNING: Skip non-frequent pattern: %s ------------------\n", current.to_string().c_str());
        return;
      }

      // TODO: first round have been done in the previous step, should be able to skip the first round
      // Use the canonical labeling to get the automorphism mapping
      // the extension and the all does not have the same canonical labeling
      Peregrine::AnalyzedPattern current_ap(current);

      DEBUG_PRINT("Complete Match: %s | %s \n Labels: %s \n Current SmallGraph: %s - %lu - %d\n Current aut mapping: %s | \n canonical labeling: %s \n vseq: %s\n\n",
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
    auto psupps = Peregrine::match<Peregrine::Pattern, IndyDomain, Peregrine::AT_THE_END, Peregrine::UNSTOPPABLE>(dg, patterns, nthreads, multi_label_process, view);

    INFO_PRINT("Step %u: %lu matched patterns\n", step, psupps.size());

    INFO_PRINT("Step %u MNI size: %lu\n", step, psupps.size());

    for (const auto &[p, supp] : psupps)
    {
      if (supp >= threshold)
      {
        freq_patterns.push_back(p);
        supports.push_back(supp);
      }
      else
      {
        infrequent_patterns.push_back(p);
      }

      // print p
      INFO_PRINT("Step %u matched patterns: %s\n", step, p.to_string().c_str());
    }

    INFO_PRINT("Step %u: %lu frequent patterns\n", step, freq_patterns.size());

    DEBUG_PRINT("freq edge hash size: %lu\n", frequent_edges_hash.size());

    step++;
  }

  /* ---------- Print Out Result ---------- */
  std::cout << freq_patterns.size() << " frequent patterns: " << std::endl;
  for (uint32_t i = 0; i < freq_patterns.size(); ++i)
  {
    std::cout << freq_patterns[i].to_string() << ": " << supports[i] << std::endl;
  }

  return 0;
}
