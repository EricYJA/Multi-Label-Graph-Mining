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
      extension_strategy = Peregrine::PatternGenerator::VERTEX_BASED;
      step = 2;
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
        extension_strategy = Peregrine::PatternGenerator::VERTEX_BASED;
        step = 2;
      }
      else if (!arg.starts_with("e")) // not asking for edge-induced
      {
        nthreads = std::stoi(arg);
      }
    }
  }


  const auto view = [](auto &&v) { return v.get_support(); };

  std::vector<uint64_t> supports;
  std::vector<Peregrine::SmallGraph> freq_patterns;

  printf("Modified unlabeled based matching\n");

  std::cout << k << "-FSM with threshold " << threshold << std::endl;

  Peregrine::DataGraph dg(data_graph_name);

  printf("Data graph: %s\n", data_graph_name.c_str());
  printf("#v: %ld\n#e: %ld\n", dg.get_vertex_count(), dg.get_edge_count());


  std::vector<Peregrine::SmallGraph> patterns = Peregrine::PatternGenerator::all(k, extension_strategy, false);

  for (auto &p : patterns)
  {
    p.set_labelling(Peregrine::Graph::UNLABELLED);
    printf("Initial ALL pattern: %s\n", p.to_string().c_str());
  }

  const auto process = [&](auto &&a, auto &&cm) {
    std::string original_mapping_str;
    std::vector<uint32_t> labels;

    for (auto v : cm.mapping)
    {
      original_mapping_str += std::to_string(dg.original_id(v)) + " ";
      labels.push_back(dg.label(v));
    }

    original_mapping_str += " | ";

    for (auto l : labels)
    {
      original_mapping_str += std::to_string(l) + " ";
    }

    // copy constructor
    Peregrine::SmallGraph current(Peregrine::Context::current_pattern->query_graph, labels);
    current.set_labelling(Peregrine::Graph::LABELLED);

    Peregrine::AnalyzedPattern current_ap(current);
    current_ap.build_rbi_graph();


    std::string current_aut_map_str = Peregrine::vec_to_string(current_ap.aut_map);

    std::string pattern_str;
    for (auto v : cm.pattern)
    {
      pattern_str += std::to_string(v) + " ";
    }

    std::string rbi_v_pattern_str;
    for (auto v : current_ap.rbi_v.get_labels())
    {
      rbi_v_pattern_str += std::to_string(v) + " ";
    }

    // printf("Complete Match: %s | %s \n Current SmallGraph: %s | %s\n Current pattern: %s", original_mapping_str.c_str(), cm.to_string().c_str(), current.to_string().c_str(), current_aut_map_str.c_str(), pattern_str.c_str());


    
    /* ------------------------------ */

    // eliminate the automorphism mapping from the labels
    std::vector<uint32_t> aut_labels(labels.size(), 0);
    for (uint32_t i = 0; i < labels.size(); ++i)
    {
      aut_labels[i] = labels[current_ap.aut_map[i]];
    }

    Peregrine::vec_to_string(aut_labels);

    std::vector<unsigned int> canonical_labeling_mapping = current.bliss_canonical_labeling();

    std::string canonical_labeling_mapping_str;
    for (uint32_t i = 0; i < canonical_labeling_mapping.size(); ++i)
    {
      canonical_labeling_mapping_str += std::to_string(canonical_labeling_mapping[i]) + " ";
    }

    std::vector<uint32_t> canonical_labels(labels.size(), 0);
    for (uint32_t i = 0; i < labels.size(); ++i)
    {
      canonical_labels[canonical_labeling_mapping[i]] = labels[i];
    }

    Peregrine::AnalyzedPattern usg_ap(Peregrine::Context::current_pattern->query_graph);
    printf("Complete Match: %s | %s \n Current SmallGraph: %s | %s\n unlabeled aut pattern: %s | %s\n canonical labeling string: %s | %s\n \n", 
            original_mapping_str.c_str(), 
            cm.to_string().c_str(), 
            current.to_string().c_str(), 
            current_aut_map_str.c_str(), 
            Peregrine::Context::current_pattern->query_graph.to_string().c_str(), 
            Peregrine::vec_to_string(usg_ap.aut_map).c_str(), 
            canonical_labeling_mapping_str.c_str(),
            Peregrine::vec_to_string(canonical_labels).c_str());

    // TODO cnonical labeling with a check on the graph structure and label pattern

    a.map_with_aut(labels, cm.mapping, current_ap.aut_map);    
  };

  // while (step < k && !patterns.empty())
  // {
    freq_patterns.clear();
    supports.clear();
    auto psupps = Peregrine::match<Peregrine::Pattern, IndyDomain, Peregrine::AT_THE_END, Peregrine::UNSTOPPABLE>(dg, patterns, nthreads, process, view);

    for (const auto &[p, supp] : psupps)
    {
      if (supp >= threshold)
      {
        freq_patterns.push_back(p);
        supports.push_back(supp);
      }
    }
  // }
  // auto t2 = utils::get_timestamp();

  std::cout << freq_patterns.size() << " frequent patterns: " << std::endl;
  for (uint32_t i = 0; i < freq_patterns.size(); ++i)
  {
    std::cout << freq_patterns[i].to_string() << ": " << supports[i] << std::endl;
  }

  // std::cout << "finished in " << (t2-t1)/1e6 << "s" << std::endl;
  return 0;
}
