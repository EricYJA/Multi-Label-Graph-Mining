#include <sys/types.h>
#include <sys/stat.h>
#include <unistd.h>

#include "Peregrine.hh"

int main() {
  std::vector<Peregrine::SmallGraph> patterns = Peregrine::PatternGenerator::all(3, false, false);

  for (const Peregrine::SmallGraph &p : patterns)
  {
    // PRINT Pattern
    printf("Pattern: %s\n", p.to_string().c_str());

    Peregrine::AnalyzedPattern ap(p);

    // Print all the params of Analyzed Pattern
    printf("query_graph: %s\n", ap.query_graph.to_string().c_str());

    // vgs
    printf("vgs: \n");
    for (const Peregrine::SmallGraph &vg : ap.vgs)
    {
      printf("%s\n", vg.to_string().c_str());
    }

    printf(" ---------------- \n");

    // qs
    printf("qs: \n");
    for (const std::vector<std::vector<uint32_t>> &q : ap.qs)
    {
      for (const std::vector<uint32_t> &v : q)
      {
        printf("%s\n", utils::vec_to_string(v).c_str());
      }
    }

    // cond_adj 
    printf("cond_adj: \n");
    for (const std::vector<std::vector<uint32_t>> &ca : ap.cond_adj)
    {
      for (const std::vector<uint32_t> &v : ca)
      {
        printf("%s\n", utils::vec_to_string(v).c_str());
      }
    }

    // conditions
    printf("conditions: \n");
    for (const std::pair<uint32_t, uint32_t> &c : ap.conditions)
    {
      printf("%d %d\n", c.first, c.second);
    }

    // aut_map
    printf("aut_map: \n");
    printf("%s\n", utils::vec_to_string(ap.aut_map).c_str());

    // nautsets
    printf("nautsets: %d\n", ap.nautsets);

    printf(" ---------------- \n");

    // aut_unlabeled_mappings
    printf("aut_unlabeled_mappings: \n");
    for (const std::vector<uint32_t> &aum : ap.aut_unlabeled_mappings)
    {
      printf("%s\n", utils::vec_to_string(aum).c_str());
    }

    // aut_sorted_v
    printf("aut_sorted_v: \n");
    printf("%s\n", utils::vec_to_string(ap.aut_sorted_v).c_str());

    printf(" ---------------- \n");

    // ncore_vertices
    printf("ncore_vertices: \n");
    printf("%s\n", utils::vec_to_string(ap.ncore_vertices).c_str());

    // anti_vertices
    printf("anti_vertices: \n");
    printf("%s\n", utils::vec_to_string(ap.anti_vertices).c_str());

    printf(" ---------------- \n");

    






  }