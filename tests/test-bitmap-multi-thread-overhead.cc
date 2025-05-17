#include <vector>
#include <iostream>
#include <random>
#include <thread>
#include <mutex>
#include <algorithm> // for std::shuffle
#include <numeric>   // for std::iota
#include <cstdlib>   // for std::stoul
#include "roaring/roaring.hh"
#include "Peregrine.hh"
#include "../apps/fsm-multi-utils.hh"

// Populate each bitmap by inserting every value in a random order.
// The bitmaps and their mutexes are passed in by reference.
void populate_bitmaps(size_t thread_id,
                      const std::vector<uint32_t> &bitmap_values,
                      std::vector<Roaring> &bitmaps,
                      std::vector<std::mutex> &bitmap_mutexes)
{
    // each thread gets its own random number generator
    std::mt19937_64 rng(thread_id + 1);

    // 1) make and shuffle the bitmap index order
    std::vector<size_t> bitmap_order(bitmaps.size());
    std::iota(bitmap_order.begin(), bitmap_order.end(), 0);
    std::shuffle(bitmap_order.begin(), bitmap_order.end(), rng);

    // 2) make and shuffle the values order
    std::vector<uint32_t> elems = bitmap_values;
    std::shuffle(elems.begin(), elems.end(), rng);

    // 3) insert every value into each bitmap (if not already present)

    for (uint32_t val : elems)
    {
        for (size_t idx : bitmap_order)
        {
            if (!bitmaps[idx].contains(val))
            {
                std::lock_guard<std::mutex> lock(bitmap_mutexes[idx]);
                if (!bitmaps[idx].contains(val))
                {
                    bitmaps[idx].add(val);
                }
            }
        }
    }
}

int main(int argc, char *argv[])
{
    if (argc != 5)
    {
        std::cerr << "Usage: " << argv[0]
                  << " <num_bitmaps> <num_elements> <max_range> <num_threads>\n";
        return 1;
    }

    // parse parameters from terminal input
    size_t num_bitmaps = std::stoul(argv[1]);
    size_t num_elements = std::stoul(argv[2]);
    uint32_t max_range = std::stoul(argv[3]);
    size_t num_threads = std::stoul(argv[4]);

    // Now we can size our vectors dynamically
    std::vector<Roaring> bitmaps(num_bitmaps);
    std::vector<std::mutex> bitmap_mutexes(num_bitmaps);

    print_proc_mem("proc_mem [multi thread] before bitmap population: ");

    // Prepare the list of values to insert
    std::vector<uint32_t> bitmap_values(num_elements);
    for (uint32_t i = 0; i < num_elements; ++i)
    {
        bitmap_values[i] = i % max_range;
    }

    // launch threads
    std::vector<std::thread> threads;
    threads.reserve(num_threads);
    for (size_t i = 0; i < num_threads; ++i)
    {
        threads.emplace_back(populate_bitmaps,
                             i,
                             std::cref(bitmap_values),
                             std::ref(bitmaps),
                             std::ref(bitmap_mutexes));
    }
    for (auto &t : threads)
    {
        t.join();
    }

    print_proc_mem("proc_mem [multi thread] after bitmap population: ");

    // report total memory and first few cardinalities
    uint64_t bitmap_bytes = 0;
    for (auto const &bm : bitmaps)
    {
        bitmap_bytes += bm.getSizeInBytes();
    }
    std::cout << "Total bitmap memory usage: "
              << (bitmap_bytes / 1024) << " KB\n";

    std::cout << "Estimate bitmap with overhead: "
              << estimate_bitmap_overhead(
                     num_bitmaps,
                     num_elements,
                     max_range,
                     num_threads)
                << " bytes\n";

    for (size_t i = 0; i < std::min<size_t>(5, bitmaps.size()); ++i)
    {
        std::cout << "Bitmap " << i
                  << " cardinality: "
                  << bitmaps[i].cardinality()
                  << "\n";
    }

    return 0;
}