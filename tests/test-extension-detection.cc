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

    std::vector<std::pair<uint32_t, uint32_t>> cycleEdgeSet = p1.get_loop_edges();
    std::cout << "Loop edges: " << std::endl;
    for (const auto& edge : cycleEdgeSet) {
        std::cout << edge.first << " " << edge.second << std::endl;
    }

    std::vector<std::pair<uint32_t, uint32_t>> all_CC_edges = p1.get_CC_preserved_edges();
    std::cout << "CC preserved edges: " << std::endl;
    for (const auto& edge : all_CC_edges) {
        std::cout << edge.first << " " << edge.second << std::endl;
    }

    std::vector<std::pair<uint32_t, uint32_t>> extending_loop_edges = p1.get_loop_edges_extending(2, 6);
    std::cout << "Extending loop edges: " << std::endl;
    for (const auto& edge : extending_loop_edges) {
        std::cout << edge.first << " " << edge.second << std::endl;
    }

    extending_loop_edges = p1.get_loop_edges_extending(3, 9);
    std::cout << "Extending loop edges: " << std::endl;
    for (const auto& edge : extending_loop_edges) {
        std::cout << edge.first << " " << edge.second << std::endl;
    }
    
}