#include <vector>
#include <iostream>
#include <random>
#include <mutex>
#include <cstdlib> // for std::stoul
#include "roaring/roaring.hh"
#include "Peregrine.hh"
#include "../apps/fsm-multi-utils.hh" // for print_proc_mem()

int main(int argc, char *argv[])
{
    if (argc != 5)
    {
        std::cerr << "Usage: " << argv[0]
                  << " <num_bitmaps> <num_elements> <max_range> <num_threads>\n";
        return 1;
    }

    // parse parameters
    size_t num_bitmaps = std::stoul(argv[1]);
    size_t num_elements = std::stoul(argv[2]);
    uint32_t max_range = std::stoul(argv[3]);
    // size_t num_threads = std::stoul(argv[4]);  // unused in single-threaded code

    // create dummy mutexes
    std::vector<Roaring> bitmaps(num_bitmaps);
    std::vector<std::mutex> bitmap_mutexes(num_bitmaps);

    print_proc_mem("proc_mem [single thread] before bitmap population: ");

    // prepare the values to insert (wrapping by max_range if desired)
    std::vector<uint32_t> bitmap_values(num_elements);
    for (size_t i = 0; i < num_elements; ++i)
    {
        bitmap_values[i] = static_cast<uint32_t>(i % max_range);
    }

    // allocate and populate all bitmaps
    for (auto &bm : bitmaps)
    {
        for (uint32_t v : bitmap_values)
        {
            bm.add(v);
        }
    }

    print_proc_mem("proc_mem [single thread] after bitmap population: ");

    // report total memory use
    uint64_t total_bytes = 0;
    for (auto const &bm : bitmaps)
    {
        total_bytes += bm.getSizeInBytes();
    }
    std::cout << "Total bitmap memory usage: "
              << (total_bytes / 1024) << " KB\n";

    // show the first few cardinalities
    for (size_t i = 0; i < std::min<size_t>(5, bitmaps.size()); ++i)
    {
        std::cout << "Bitmap " << i
                  << " cardinality: "
                  << bitmaps[i].cardinality()
                  << "\n";
    }

    return 0;
}