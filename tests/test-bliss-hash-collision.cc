#include <sys/types.h>
#include <sys/stat.h>
#include <unistd.h>
#include <chrono>

#include "Peregrine.hh"

int main() {
    Peregrine::SmallGraph p1;
    p1.add_edge(1, 2);
    p1.add_edge(2, 3);

    p1.set_label(1, 1);
    p1.set_label(2, 63);
    p1.set_label(3, 72);

    p1.set_labelling(Peregrine::Graph::LABELLED);

    Peregrine::SmallGraph p2;
    p2.add_edge(1, 2);
    p2.add_edge(1, 3);

    p2.set_label(1, 32);
    p2.set_label(2, 68);
    p2.set_label(3, 5);

    p2.set_labelling(Peregrine::Graph::LABELLED);


    printf("Bliss hash of p1: %lu\n", p1.bliss_hash());
    printf("Bliss hash of p2: %lu\n", p2.bliss_hash());
}