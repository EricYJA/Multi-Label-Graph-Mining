#include <sys/types.h>
#include <sys/stat.h>
#include <unistd.h>

#include "Peregrine.hh"

int main() {

  uint32_t check_v_id = 10;

  std::string data_graph_name = "/home/grads/e/ericycc/Projects/Graph-Mining-Survey/peregrine-mutilabel-24/data/fb-0";

  Peregrine::DataGraph dg_single(data_graph_name);

  uint32_t sg_id = dg_single.original_id(check_v_id);
  uint32_t sg_label = dg_single.label(check_v_id);

  std::vector<uint32_t> sg_all_labels = dg_single.all_labels(check_v_id);

  printf("Original ID: %d | Label: %d\n", sg_id, sg_label);
  printf("All Labels: ");
  utils::print_vector(sg_all_labels);

  printf("---------- \n");

  data_graph_name = "/home/grads/e/ericycc/Projects/Graph-Mining-Survey/peregrine-mutilabel-24/data/fb-0-multi";
  Peregrine::DataGraph dg_multi(data_graph_name, true);

  uint32_t mg_id = dg_multi.original_id(check_v_id);
  uint32_t mg_label = dg_multi.label(check_v_id);

  std::vector<uint32_t> mg_all_labels = dg_multi.all_labels(check_v_id);

  printf("Original ID: %d | Label: %d\n", mg_id, mg_label);
  printf("All Labels: ");
  utils::print_vector(mg_all_labels);

  return 0;
}