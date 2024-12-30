#include <sys/types.h>
#include <sys/stat.h>
#include <unistd.h>
#include <chrono>

#include "Peregrine.hh"

int main() {

  Peregrine::SmallGraph p; // 2 - 1 - 3 - 4
  p.add_edge(1, 2);
  p.add_edge(1, 3);
  p.add_edge(3, 4);

  p.set_label(1, 3);
  p.set_label(2, 4);
  p.set_label(3, 2);
  p.set_label(4, 1);

  Peregrine::SmallGraph p1; // 4 - 1 - 2 - 3
  p1.add_edge(1, 2);
  p1.add_edge(1, 4);
  p1.add_edge(2, 3);

  p1.set_label(1, 3); // 4 - 3 - 2 - 1
  p1.set_label(2, 2); // 1 - 2 - 3 - 4
  p1.set_label(3, 1);
  p1.set_label(4, 4);

  Peregrine::SmallGraph p11;
  p11.add_edge(1, 2);
  p11.add_edge(1, 4);
  p11.add_edge(2, 3);

  p11.set_label(1, 1);
  p11.set_label(2, 2);
  p11.set_label(3, 3);
  p11.set_label(4, 4);

  // print bliss_hash
  printf("Bliss hash of p: %lu\n", p.bliss_hash());
  printf("Bliss hash of p1: %lu\n", p1.bliss_hash());
  printf("Bliss hash of p11: %lu\n", p11.bliss_hash());

  // label array: 2 3 4 1
  // perm array: 3 2 0 1 
  // permed label array: 4 1 3 2
  Peregrine::SmallGraph p2; // 4 - 1 - 2 - 3
  p2.add_edge(1, 2);
  p2.add_edge(1, 4);
  p2.add_edge(2, 3);

  // label array 1 2 3 4
  // perm array 1 3 2 0
  // permed label array: 4 1 3 2
  Peregrine::SmallGraph p3;
  p3.add_edge(1, 2);
  p3.add_edge(2, 3);
  p3.add_edge(3, 4); 

  // print bliss_hash
  printf("Bliss hash of p2: %lu\n", p2.bliss_hash());
  printf("Bliss hash of p3: %lu\n", p3.bliss_hash());

  // generate_labeling_from_isomorphic_structure
  std::vector<uint32_t> isomorphic_labeling(p2.num_vertices());
  p2.generate_labeling_from_isomorphic_structure(p1, isomorphic_labeling);

  printf("Isomorphic labeling: ");
  for (size_t i = 0; i < p2.num_vertices(); i++)
  {
    printf("%d ", isomorphic_labeling[i]);
  }
  printf("\n");

  Peregrine::AnalyzedPattern ap2(p2);
  auto result = ap2.get_canonical_labeling_and_vseq(isomorphic_labeling, std::vector<uint32_t>(p2.num_vertices()));

  // print result.first
  printf("Canonical labeling: ");
  for (size_t i = 0; i < p2.num_vertices(); i++)
  {
    printf("%d ", result.first[i]);
  }
  printf("\n");

  // test time

  auto start = std::chrono::high_resolution_clock::now();

  for (int i = 0; i < 10000; ++i) {
    bool same = p.get_labels() == p1.get_labels();
    assert(same == same);
  }

  auto end = std::chrono::high_resolution_clock::now();

  std::chrono::duration<double> elapsed = end - start;
  printf("Elapsed time labeling: %f\n", elapsed.count());

  start = std::chrono::high_resolution_clock::now();

   for (int i = 0; i < 10000; ++i) {
    bool same = p.bliss_hash() == p1.bliss_hash();
    assert(same == same);
  }

  end = std::chrono::high_resolution_clock::now();

  elapsed = end - start;
  printf("Elapsed time hash: %f\n", elapsed.count());

  

  

  return 0;
}
