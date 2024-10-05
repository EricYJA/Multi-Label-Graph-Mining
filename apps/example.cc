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

int main()
{
  auto q1 = from_string_labelled("[1,1-2,1][1,1-3,1][2,1-4,5][3,1-5,1]");
  auto c1 = canonical_perm(q1);

  std::cout << q1 << ": ";
  for (uint32_t i = 0; i < 5; ++i)
  {
    std::cout << c1[i] << " ";
  }
  std::cout << std::endl;

  auto q2 = from_string_labelled("[1,1-2,1][1,1-3,1][2,1-4,1][3,1-5,5]");
  auto c2 = canonical_perm(q2);

  std::cout << q2 << ": ";
  for (uint32_t i = 0; i < 5; ++i)
  {
    std::cout << c2[i] << " ";
  }
  std::cout << std::endl;

  return 0;
}
