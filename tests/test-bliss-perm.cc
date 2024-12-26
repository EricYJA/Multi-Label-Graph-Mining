#include <sys/types.h>
#include <sys/stat.h>
#include <unistd.h>

#include "Peregrine.hh"

int main() {

  Peregrine::SmallGraph p;
  p.add_edge(1, 2);
  p.add_edge(2, 3);
  p.add_edge(3, 4);

  p.set_label(1, 1);
  p.set_label(2, 2);
  p.set_label(3, 3);
  p.set_label(4, 4);

  Peregrine::SmallGraph p1;
  p1.add_edge(1, 2);
  p1.add_edge(1, 4);
  p1.add_edge(2, 3);

  p1.set_label(1, 2);
  p1.set_label(2, 3);
  p1.set_label(3, 4);
  p1.set_label(4, 1);

  // print bliss_hash
  printf("Bliss hash of p: %lu\n", p.bliss_hash());
  printf("Bliss hash of p1: %lu\n", p1.bliss_hash());

  // label array: 2 3 4 1
  // perm array: 3 2 0 1 
  // permed label array: 4 1 3 2
  Peregrine::SmallGraph p2;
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

  // generate_labeling_from_isomorphic_labeling
  std::vector<uint32_t> isomorphic_labeling(p1.num_vertices());
  p1.generate_labeling_from_isomorphic_labeling(p, isomorphic_labeling);

  return 0;
}
