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
    p2.add_edge(2, 3);
    p2.add_edge(1, 4);

    p2.set_label(1, 1);
    p2.set_label(2, 2);
    p2.set_label(3, 3);
    p2.set_label(4, 4);

    patterns_array[1] = p2;

    Peregrine::SmallGraph p3;
    p3.add_edge(1, 3);
    p3.add_edge(2, 3);
    p3.add_edge(1, 4);

    p3.set_label(1, 1);
    p3.set_label(2, 2);
    p3.set_label(3, 3);
    p3.set_label(4, 4);

    patterns_array[2] = p3;

    Peregrine::SmallGraph p4;
    p4.add_edge(1, 2);
    p4.add_edge(1, 3);
    p4.add_edge(1, 4);

    p4.set_label(1, 1);
    p4.set_label(2, 2);
    p4.set_label(3, 3);
    p4.set_label(4, 4);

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


    uint32_t loop_iter = 100000;
    uint32_t compare_counter = 0;
    uint32_t dummy_counter = 1;

    while(loop_iter--)
    {
        
        for (uint32_t i = 0; i < patterns_array.size(); ++i)
        {
            for (uint32_t j = 0; j < s3_unlabeled_patterns.size(); ++j)
            {
                // if (patterns_array[i].bliss_hash() == s3_unlabeled_patterns[j].bliss_hash())
                // {
                //     dummy_counter++;
                // }

                auto bliss_graph = patterns_array[i].bliss_graph();
                auto bliss_graph2 = s3_unlabeled_patterns[j].bliss_graph();

                bliss_graph.reset();
                bliss_graph2.reset();

                compare_counter++;
            }
        }

        assert(dummy_counter > 0);

        if (compare_counter % 1000 == 0)
        {
            print_proc_mem("proc_mem for every 1000 hash check - ");
        }
    }

    return 0;
}