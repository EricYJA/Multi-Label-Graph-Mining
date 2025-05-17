#include <vector>
#include <iostream>
#include <random>
#include <thread>
#include <mutex>
#include <algorithm> // for std::shuffle
#include <numeric>   // for std::iota
#include "roaring/roaring.hh"

#include "Peregrine.hh"

const size_t num_bitmaps = 100000;
const size_t num_elements = 200;
const size_t num_threads = 16;
const uint32_t max_range = 350; // new: upper bound for random values

std::vector<Roaring> bitmaps(num_bitmaps);
std::vector<std::mutex> bitmap_mutexes(num_bitmaps);

void populate_bitmaps(size_t thread_id)
{
    // each thread gets its own rng
    std::mt19937_64 rng(thread_id + 1);
    std::uniform_int_distribution<uint32_t> dist(0, max_range - 1);

    // 1) make and shuffle the bitmap index order
    std::vector<size_t> bitmap_order(num_bitmaps);
    std::iota(bitmap_order.begin(), bitmap_order.end(), 0);
    std::shuffle(bitmap_order.begin(), bitmap_order.end(), rng);

    // 2) for each bitmap, keep inserting random values until it's full
    bool not_done = true;

    while (not_done)
    {
        not_done = false;
        for (size_t idx : bitmap_order)
        {

            uint32_t val = dist(rng);
            std::lock_guard<std::mutex> lock(bitmap_mutexes[idx]);

            // stop once we've reached num_elements distinct entries
            if (bitmaps[idx].cardinality() < num_elements)
            {
                not_done = not_done || true;
                if (!bitmaps[idx].contains(val))
                {
                    bitmaps[idx].add(val);
                }
            } else{
                not_done = not_done || false;
            }
        }
    }
}

int main()
{
    print_proc_mem("proc_mem [multi thread] before bitmap population: ");

    // launch threads
    std::vector<std::thread> threads;
    threads.reserve(num_threads);
    for (size_t i = 0; i < num_threads; ++i)
    {
        threads.emplace_back(populate_bitmaps, i);
    }
    for (auto &t : threads)
        t.join();

    print_proc_mem("proc_mem [multi thread] after bitmap population: ");

    // report total memory and first few cardinalities
    uint64_t bitmap_bytes = 0;
    for (auto const &bm : bitmaps)
    {
        bitmap_bytes += bm.getSizeInBytes();
    }
    std::cout << "Total bitmap memory usage: "
              << (bitmap_bytes / 1024) << " KB\n";

    for (size_t i = 0; i < 5; ++i)
    {
        std::cout << "Bitmap " << i
                  << " cardinality: "
                  << bitmaps[i].cardinality()
                  << "\n";
    }

    return 0;
}