#include <sys/types.h>
#include <sys/stat.h>
#include <unistd.h>
#include <chrono>

#include "Peregrine.hh"

int main() {
    Peregrine::SmallGraph p1;
    p1.add_edge(1, 2);
    p1.add_edge(1, 3);
    p1.add_edge(1, 8);
    p1.add_edge(2, 3);
    p1.add_edge(2, 4);
    p1.add_edge(2, 9);
    p1.add_edge(3, 4);
    p1.add_edge(4, 5);
    p1.add_edge(5, 6);
    p1.add_edge(6, 7);
    p1.add_edge(8, 9); 

    // failing cases
    p1.reduce_edge_induced_size(2, 5);
    p1.reduce_edge_induced_size(4, 6);
    p1.reduce_edge_induced_size(4, 5);

    // passing cases
    p1.reduce_edge_induced_size(1, 8);
    printf("p1: %s\n", p1.to_string().c_str());
    p1.normalize_vertex_ids();
    printf("p1: %s\n", p1.to_string().c_str());

    p1.reduce_edge_induced_size(6, 7);
    p1.normalize_vertex_ids();
    printf("p1: %s\n", p1.to_string().c_str());
}