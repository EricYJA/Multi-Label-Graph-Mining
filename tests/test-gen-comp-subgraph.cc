#include <sys/types.h>
#include <sys/stat.h>
#include <unistd.h>
#include <chrono>

#include "Peregrine.hh"

// TODO: Add tests for the following functions:

int main() {

    std::vector<Peregrine::SmallGraph> s2_unlabeled_patterns = Peregrine::PatternGenerator::all(2, false, false);
    std::vector<Peregrine::AnalyzedPattern> s2_analyzed_patterns(s2_unlabeled_patterns.size());
    for (size_t i = 0; i < s2_unlabeled_patterns.size(); i++)
    {
        s2_unlabeled_patterns[i].set_unlabeled_pattern_idx(i);
        s2_analyzed_patterns[i] = Peregrine::AnalyzedPattern(s2_unlabeled_patterns[i]);
    }

    std::vector<Peregrine::SmallGraph> s3_unlabeled_patterns = Peregrine::PatternGenerator::all(3, false, false);
    std::vector<Peregrine::AnalyzedPattern> s3_analyzed_patterns(s3_unlabeled_patterns.size());
    for (size_t i = 0; i < s3_unlabeled_patterns.size(); i++)
    {
        s3_unlabeled_patterns[i].set_unlabeled_pattern_idx(i);
        s3_analyzed_patterns[i] = Peregrine::AnalyzedPattern(s3_unlabeled_patterns[i]);
    }

    std::vector<Peregrine::SmallGraph> s4_unlabeled_patterns = Peregrine::PatternGenerator::all(4, false, false);
    std::vector<Peregrine::AnalyzedPattern> s4_analyzed_patterns(s4_unlabeled_patterns.size());
    for (size_t i = 0; i < s4_unlabeled_patterns.size(); i++)
    {
        s4_unlabeled_patterns[i].set_unlabeled_pattern_idx(i);
        s4_analyzed_patterns[i] = Peregrine::AnalyzedPattern(s4_unlabeled_patterns[i]);
    }

    /* size 3 pattern */

    Peregrine::SmallGraph p1;
    p1.add_edge(1, 2);
    p1.add_edge(1, 3);
    p1.add_edge(2, 3);

    p1.set_label(1, 1);
    p1.set_label(2, 2);
    p1.set_label(3, 3);

    // print p1 
    std::cout << "p1: " << p1.to_string() << std::endl;
    p1.gen_componment_subgraph_labeling_keys(s2_unlabeled_patterns, s2_analyzed_patterns);

    Peregrine::SmallGraph p2;
    p2.add_edge(1, 2);
    p2.add_edge(1, 3);
    p2.add_edge(2, 4);

    p2.set_label(1, 1);
    p2.set_label(2, 2);
    p2.set_label(3, 3);
    p2.set_label(4, 4);

    // print p2
    std::cout << "p2: " << p2.to_string() << std::endl;
    p2.gen_componment_subgraph_labeling_keys(s2_unlabeled_patterns, s2_analyzed_patterns);

    Peregrine::SmallGraph p3;
    p3.add_edge(1, 2);  
    p3.add_edge(1, 3);
    p3.add_edge(1, 4);

    p3.set_label(1, 1);
    p3.set_label(2, 2);
    p3.set_label(3, 3);
    p3.set_label(4, 4);

    // print p3
    std::cout << "p3: " << p3.to_string() << std::endl;
    p3.gen_componment_subgraph_labeling_keys(s2_unlabeled_patterns, s2_analyzed_patterns);

    /* size 4 pattern */

    Peregrine::SmallGraph p4;
    p4.add_edge(1, 2);
    p4.add_edge(1, 3);
    p4.add_edge(1, 4);
    p4.add_edge(2, 3);

    p4.set_label(1, 1);
    p4.set_label(2, 2);
    p4.set_label(3, 3);
    p4.set_label(4, 4);

    // print p4
    std::cout << "p4: " << p4.to_string() << std::endl;
    p4.gen_componment_subgraph_labeling_keys(s3_unlabeled_patterns, s3_analyzed_patterns);

}