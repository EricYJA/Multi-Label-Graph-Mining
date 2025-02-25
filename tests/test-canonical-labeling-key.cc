#include <sys/types.h>
#include <sys/stat.h>
#include <unistd.h>
#include <chrono>
#include <iostream> // Include iostream for printing

#include "Peregrine.hh"

// TODO: Add tests for the following functions:

int main() {

    std::vector<Peregrine::SmallGraph> s3_unlabeled_patterns = Peregrine::PatternGenerator::all(3, false, false);
    std::vector<Peregrine::AnalyzedPattern> s3_analyzed_patterns(s3_unlabeled_patterns.size());
    for (size_t i = 0; i < s3_unlabeled_patterns.size(); i++)
    {
        s3_unlabeled_patterns[i].set_unlabeled_pattern_idx(i);
        s3_analyzed_patterns[i] = Peregrine::AnalyzedPattern(s3_unlabeled_patterns[i]);
    }

    /* pattern 1 */

    Peregrine::SmallGraph p1;
    p1.add_edge(1, 2);
    p1.add_edge(1, 3);
    p1.add_edge(2, 3);

    p1.set_label(1, 1);
    p1.set_label(2, 2);
    p1.set_label(3, 3);

    std::vector<uint32_t> p1_key = Peregrine::gen_unique_labeling_key(p1, s3_unlabeled_patterns, s3_analyzed_patterns);

    // Print p1_key
    std::cout << "p1_key: ";
    for (const auto& key : p1_key) {
        std::cout << key << " ";
    }
    std::cout << std::endl;

    Peregrine::SmallGraph p11;
    p11.add_edge(1, 2);
    p11.add_edge(1, 3);
    p11.add_edge(2, 3);

    p11.set_label(1, 3);
    p11.set_label(2, 1);
    p11.set_label(3, 2);

    std::vector<uint32_t> p11_key = Peregrine::gen_unique_labeling_key(p11, s3_unlabeled_patterns, s3_analyzed_patterns);

    // Print p11_key
    std::cout << "p11_key: ";
    for (const auto& key : p11_key) {
        std::cout << key << " ";
    }
    std::cout << std::endl;

    Peregrine::SmallGraph p12;
    p12.add_edge(1, 2);
    p12.add_edge(1, 3);
    p12.add_edge(2, 3);

    p12.set_label(1, 1);
    p12.set_label(2, 3);
    p12.set_label(3, 2);

    std::vector<uint32_t> p12_key = Peregrine::gen_unique_labeling_key(p12, s3_unlabeled_patterns, s3_analyzed_patterns);

    // Print p12_key
    std::cout << "p12_key: ";
    for (const auto& key : p12_key) {
        std::cout << key << " ";
    }
    std::cout << std::endl;

    Peregrine::SmallGraph p13;
    p13.add_edge(1, 2);
    p13.add_edge(1, 3);
    p13.add_edge(2, 3);

    p13.set_label(1, 2);
    p13.set_label(2, 1);
    p13.set_label(3, 2);

    std::vector<uint32_t> p13_key = Peregrine::gen_unique_labeling_key(p13, s3_unlabeled_patterns, s3_analyzed_patterns);

    // Print p13_key
    std::cout << "p13_key: ";
    for (const auto& key : p13_key) {
        std::cout << key << " ";
    }
    std::cout << std::endl;

    /* pattern 2 */

    Peregrine::SmallGraph p2;
    p2.add_edge(1, 2);
    p2.add_edge(1, 3);
    p2.add_edge(2, 4);

    p2.set_label(1, 1);
    p2.set_label(2, 2);
    p2.set_label(3, 3);
    p2.set_label(4, 4);

    std::vector<uint32_t> p2_key = Peregrine::gen_unique_labeling_key(p2, s3_unlabeled_patterns, s3_analyzed_patterns);

    // Print p2_key
    std::cout << "p2_key: ";
    for (const auto& key : p2_key) {
        std::cout << key << " ";
    }
    std::cout << std::endl;

    Peregrine::SmallGraph p21;
    p21.add_edge(1, 2);
    p21.add_edge(2, 3);
    p21.add_edge(3, 4);

    p21.set_label(1, 1);
    p21.set_label(2, 2);
    p21.set_label(3, 3);
    p21.set_label(4, 4);

    std::vector<uint32_t> p21_key = Peregrine::gen_unique_labeling_key(p21, s3_unlabeled_patterns, s3_analyzed_patterns);

    // Print p21_key
    std::cout << "p21_key: ";
    for (const auto& key : p21_key) {
        std::cout << key << " ";
    }
    std::cout << std::endl;

    Peregrine::SmallGraph p22;
    p22.add_edge(1, 2);
    p22.add_edge(1, 4);
    p22.add_edge(2, 3);

    p22.set_label(1, 1);
    p22.set_label(2, 2);
    p22.set_label(3, 4);
    p22.set_label(4, 3);

    std::vector<uint32_t> p22_key = Peregrine::gen_unique_labeling_key(p22, s3_unlabeled_patterns, s3_analyzed_patterns);

    // Print p22_key

    std::cout << "p22_key: ";
    for (const auto& key : p22_key) {
        std::cout << key << " ";
    }
    std::cout << std::endl;

    /* pattern 3 */

    Peregrine::SmallGraph p3;
    p3.add_edge(1, 2);  
    p3.add_edge(1, 3);
    p3.add_edge(1, 4);

    p3.set_label(1, 1);
    p3.set_label(2, 2);
    p3.set_label(3, 3);
    p3.set_label(4, 4);

    std::vector<uint32_t> p3_key = Peregrine::gen_unique_labeling_key(p3, s3_unlabeled_patterns, s3_analyzed_patterns);

    // Print p3_key
    std::cout << "p3_key: ";
    for (const auto& key : p3_key) {
        std::cout << key << " ";
    }
    std::cout << std::endl;
}