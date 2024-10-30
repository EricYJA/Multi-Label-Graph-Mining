#include "TestCommon.hh"
#include "Graph.hh"

std::vector<unsigned int> canonical_perm(const Peregrine::SmallGraph &q)
{
  bliss::Graph bliss_qg;
  if (q.get_labelling() != Peregrine::Graph::UNLABELLED && q.get_labelling() != Peregrine::Graph::DISCOVER_LABELS)
  {
    for (size_t i = 1; i <= q.num_vertices(); i++)
    {
        bliss_qg.add_vertex(q.label(i));
    }
  }

  for (auto u : q.v_list())
  {
    const auto &nbrs = q.get_neighbours(u);
    for (uint32_t v : nbrs)
    {
      if (u < v)
      {
        bliss_qg.add_edge(u - 1, v - 1);
      }
    }
  }

  std::vector<unsigned int> result;

  bliss::Stats s;
  const unsigned int *perm = bliss_qg.canonical_form(s, NULL, NULL);
  for (uint32_t i = 0; i < q.num_vertices(); ++i)
  {
    result.push_back(perm[i]);
  }
  return result;
}

void print_info(auto &string_labelled_graph, unsigned int num_vertices) {
  auto q = from_string_labelled(string_labelled_graph);
  auto vlist= q.v_list();
  auto c = canonical_perm(q);
  
  std::cout << q << ": ";
  for (uint32_t i = 0; i < num_vertices; ++i)
  {
    std::cout << c[i] << " ";
  }
  std::cout << std::endl;
  for (uint32_t i = 0; i < num_vertices; ++i)
  {
    std::cout << q.label(c[i]+1) << " ";
  }
  std::cout << std::endl;
  for (uint32_t i = 0; i < num_vertices; ++i)
  {
    std::cout << vlist[c[i]] << " ";
  }
  std::cout << std::endl;

  std::cout << "hash_using_label = " <<q.bliss_hash() << std::endl; // use labels
  std::cout << "hash_using_no_label = " <<q.bliss_graph(false)->get_hash() << std::endl; // don't use labels
}

int main()
{
  print_info("[1,1-2,1][1,1-3,1][2,1-4,5][3,1-5,1]",5);
  
  print_info("[1,1-2,1][1,1-3,1][2,1-4,1][3,1-5,5]",5);
  
  return 0;
}
