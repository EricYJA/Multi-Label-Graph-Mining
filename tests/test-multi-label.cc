#include <sys/types.h>
#include <sys/stat.h>
#include <unistd.h>

#include "Peregrine.hh"

int main() {

  uint32_t check_v_id = 5;

  std::string data_graph_name = "/home/grads/e/ericycc/Projects/Graph-Mining-Survey/peregrine-mutilabel-24/data/fb-0";

  Peregrine::DataGraph dg_single(data_graph_name);

  uint32_t sg_id = dg_single.original_id(check_v_id);
  uint32_t sg_label = dg_single.label(check_v_id);

  std::vector<uint32_t> sg_all_labels = dg_single.all_labels(check_v_id);

  printf("Original ID: %d | Label: %d\n", sg_id, sg_label);
  printf("All Labels: ");
  utils::print_vector(sg_all_labels);

  printf("---------- \n");

  data_graph_name = "/home/grads/e/ericycc/Projects/Graph-Mining-Survey/peregrine-mutilabel-24/data/test-tiny-tiny-multi";
  Peregrine::DataGraph dg_multi(data_graph_name, true);

  uint32_t mg_id = dg_multi.original_id(check_v_id);
  uint32_t mg_label = dg_multi.label(check_v_id);

  std::vector<uint32_t> mg_all_labels = dg_multi.all_labels(check_v_id);

  printf("Original ID: %d | Label: %d\n", mg_id, mg_label);
  printf("All Labels: ");
  utils::print_vector(mg_all_labels);

  data_graph_name = "/home/grads/e/ericycc/Projects/Graph-Mining-Survey/peregrine-mutilabel-24/data/test-tiny-tiny-multi";
  Peregrine::DataGraph dg_multi1(data_graph_name, true);

  uint32_t mg1_id = dg_multi1.original_id(check_v_id);
  uint32_t mg1_label = dg_multi1.label(check_v_id);

  std::vector<uint32_t> mg1_all_labels = dg_multi1.all_labels(check_v_id);

  printf("Original ID: %d | Label: %d\n", mg1_id, mg1_label);
  printf("All Labels: ");
  utils::print_vector(mg1_all_labels);

  dg_multi1.generate_label_sets(200, 2);
  for (uint32_t i = 1; i <= dg_multi1.get_vertex_count(); ++i)
  {
    std::vector<uint32_t> labels = dg_multi1.all_label_sets(i);
    printf("Vertex %d: ", i);
    utils::print_vector(labels);
    printf("\n");
  }

  return 0;
}