#include <sys/types.h>
#include <sys/stat.h>
#include <unistd.h>
#include <chrono>

#include "Peregrine.hh"

#include "../apps/fsm-multi-utils.hh"

int main()
{
    std::vector<Peregrine::SmallGraph> s3_unlabeled_patterns = Peregrine::PatternGenerator::all(3, false, false);
    std::vector<Peregrine::AnalyzedPattern> s3_analyzed_patterns(s3_unlabeled_patterns.size());
    for (size_t i = 0; i < s3_unlabeled_patterns.size(); i++)
    {
        s3_unlabeled_patterns[i].set_unlabeled_pattern_idx(i);
        s3_analyzed_patterns[i] = Peregrine::AnalyzedPattern(s3_unlabeled_patterns[i]);
    }

    std::vector<Peregrine::SmallGraph> patterns_array(8);   

    Peregrine::SmallGraph p1;
    p1.add_edge(1, 2);
    p1.add_edge(1, 3);
    p1.add_edge(2, 3);

    p1.set_label(1, 1);
    p1.set_label(2, 2);
    p1.set_label(3, 3);

    patterns_array[0] = p1;

    Peregrine::SmallGraph p2;
    p2.add_edge(1, 2);
    p2.add_edge(1, 3);
    p2.add_edge(2, 4);

    p2.set_label(1, 1);
    p2.set_label(2, 2);
    p2.set_label(3, 3);
    p2.set_label(4, 3);

    patterns_array[1] = p2;

    Peregrine::SmallGraph p3;
    p3.add_edge(1, 2);
    p3.add_edge(1, 3);
    p3.add_edge(2, 4);

    p3.set_label(1, 4);
    p3.set_label(2, 5);
    p3.set_label(3, 6);
    p3.set_label(4, 7);

    patterns_array[2] = p3;

    Peregrine::SmallGraph p4;
    p4.add_edge(1, 2);
    p4.add_edge(1, 3);
    p4.add_edge(3, 4);

    p4.set_label(1, 8);
    p4.set_label(2, 9);
    p4.set_label(3, 10);
    p4.set_label(4, 11);

    patterns_array[3] = p4;

    Peregrine::SmallGraph p5;
    p5.add_edge(1, 2);
    p5.add_edge(2, 3);
    p5.add_edge(3, 4);

    p5.set_label(1, 12);
    p5.set_label(2, 13);
    p5.set_label(3, 14);
    p5.set_label(4, 15);

    patterns_array[4] = p5;

    Peregrine::SmallGraph p6;
    p6.add_edge(1, 2);
    p6.add_edge(1, 3);
    p6.add_edge(2, 4);

    p6.set_label(1, 16);
    p6.set_label(2, 17);
    p6.set_label(3, 18);
    p6.set_label(4, 19);

    patterns_array[5] = p6;

    Peregrine::SmallGraph p7;
    p7.add_edge(1, 2);
    p7.add_edge(2, 3);
    p7.add_edge(1, 4);

    p7.set_label(1, 20);
    p7.set_label(2, 21);
    p7.set_label(3, 22);
    p7.set_label(4, 23);

    patterns_array[6] = p7;

    Peregrine::SmallGraph p8;
    p8.add_edge(1, 2);
    p8.add_edge(2, 3);
    p8.add_edge(1, 3);

    p8.set_label(1, 24);
    p8.set_label(2, 25);
    p8.set_label(3, 26);

    patterns_array[7] = p8;

    printf("========== Original Patterns ==========\n");
    for (auto &p : patterns_array)
    {
        printf("%s\n", p.to_string().c_str());
    }
    
    std::ofstream out_file("test-patterns.txt");
    store_frequent_patterns(patterns_array, s3_unlabeled_patterns, s3_analyzed_patterns, out_file);
    out_file.close();

    std::vector<Peregrine::SmallGraph> patterns_array_io;
    std::ifstream in_file("test-patterns.txt");
    load_frequent_patterns(patterns_array_io, s3_unlabeled_patterns, s3_analyzed_patterns, in_file);
    in_file.close();

    printf("========== Loaded Patterns ==========\n");
    for (auto &p : patterns_array_io)
    {
        printf("%s\n", p.to_string().c_str());
    }

    return 0;
}