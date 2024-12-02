#include <sys/types.h>
#include <sys/stat.h>
#include <unistd.h>

#include "Peregrine.hh"

int main()
{
  std::vector<Peregrine::SmallGraph> patterns = Peregrine::PatternGenerator::all(5, false, false);

  for (const Peregrine::SmallGraph &p : patterns)
  {
    // PRINT Pattern
    printf(" =========================== \n");

    printf("Pattern: %s\n", p.to_string().c_str());

    Peregrine::AnalyzedPattern ap(p);

    // Print all the params of Analyzed Pattern
    printf("query_graph: %s\n", ap.query_graph.to_string().c_str());

    // vgs
    printf("vgs: \n");
    for (const Peregrine::SmallGraph &vg : ap.vgs)
    {
      printf("Size: %d - vlist: %s\n", vg.num_vertices(), utils::vec_to_string(vg.v_list()).c_str());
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
    for (const std::vector<uint32_t> &ca : ap.cond_adj)
    {
      printf("%s\n", utils::vec_to_string(ca).c_str());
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

    // v_map std::vector<std::vector<std::vector<uint32_t>>> vmap
    printf("v_map: \n");
    for (const std::vector<std::vector<uint32_t>> &v : ap.vmap)
    {
      for (const std::vector<uint32_t> &v1 : v)
      {
        printf("%s\n", utils::vec_to_string(v1).c_str());
      }
    }

    // global_order
    printf("global_order: \n");
    printf("%s\n", utils::vec_to_string(ap.global_order).c_str());

    // qo_book
    printf("qo_book: \n");
    for (const std::vector<uint32_t> &qo : ap.qo_book)
    {
      printf("%s\n", utils::vec_to_string(qo).c_str());
    }

    printf(" ---------------- \n");

    // std::vector<std::vector<uint32_t>> indsets;
    printf("indsets: \n");
    for (const std::vector<uint32_t> &i : ap.indsets)
    {
      printf("%s\n", utils::vec_to_string(i).c_str());
    }

    // rbi_v
    printf("rbi_v: \n");
    printf("Size: %d - vlist: %s\n", ap.rbi_v.num_vertices(), utils::vec_to_string(ap.rbi_v.v_list()).c_str());
    printf("%s\n", ap.rbi_v.to_string().c_str());
  }

  return 0;
}
