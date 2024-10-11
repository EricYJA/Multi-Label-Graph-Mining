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
  printf("#v: %d\n#e: %d\n", dg.get_vertex_count(), dg.get_edge_count());

  std::unordered_map<Peregrine::SmallGraph, TestDomain> mni_tables;

  // initial discovery
  // auto t1 = utils::get_timestamp();
  // {
  //   const auto process = [](auto &&a, auto &&cm) {
  //     uint32_t merge = cm.pattern[0] == cm.pattern[1] ? 0 : 1;
  //     a.map(cm.pattern, std::make_pair(cm.mapping, merge));
  //   };

  //   std::vector<Peregrine::SmallGraph> patterns = {Peregrine::PatternGenerator::star(2)};
  //   patterns.front().set_labelling(Peregrine::Graph::DISCOVER_LABELS);
  //   auto psupps = Peregrine::match<Peregrine::Pattern, DiscoveryDomain<1>, Peregrine::AT_THE_END, Peregrine::UNSTOPPABLE>(dg, patterns, nthreads, process, view);
  //   for (const auto &[p, supp] : psupps)
  //   {
  //     if (supp >= threshold)
  //     {
  //       freq_patterns.push_back(p);
  //       supports.push_back(supp);
  //     }
  //   }
  // }

  // std::vector<Peregrine::SmallGraph> patterns = Peregrine::PatternGenerator::extend(freq_patterns, extension_strategy);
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

// print analyzed pattern rbi_v
    std::vector<uint32_t> aut_labels(labels.size());
    for (int i = 0; i < aut_labels.size(); i++)
    {
      aut_labels[i] = labels[current_ap.aut_map[i]];
    }

    std::string aut_labels_str;
    for (auto l : aut_labels)
    {
      aut_labels_str += std::to_string(l) + " ";
    }



    printf("Complete Match: %s | %s \n Current SmallGraph: %s | %s\n Current pattern: %s\n aut labels: %d | %s\n", 
            original_mapping_str.c_str(), 
            cm.to_string().c_str(), 
            current.to_string().c_str(), 
            current_aut_map_str.c_str(), 
            pattern_str.c_str(),
            aut_labels.size(),
            aut_labels_str.c_str());

    
  
    a.map(aut_labels, cm.mapping);    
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

    patterns = Peregrine::PatternGenerator::extend(freq_patterns, extension_strategy);
    step += 1;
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
