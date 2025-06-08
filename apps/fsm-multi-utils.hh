#include <sys/types.h>
#include <sys/stat.h>
#include <unistd.h>
#include <fstream>
#include <iostream>
#include <sqlite3.h>
#include <filesystem>

#include "Peregrine.hh"

#include "Domain.hh"

/* util function*/
std::vector<uint32_t> get_inverse_permutation(std::vector<uint32_t> &perm)
{
    std::vector<uint32_t> inverse_perm(perm.size());

    // printf("perm size: %lu\n", perm.size());
    for (uint32_t i = 0; i < perm.size(); i++)
    {
        assert(perm[i] < perm.size());

        // printf("perm[%d]: %d\n", i, perm[i]);
        inverse_perm[perm[i]] = i;
    }
    return inverse_perm;
}

uint32_t estimate_vector_memory(uint32_t num_elements,
                                uint32_t byte_element)
{
    // Overhead of vector object: three pointers (begin, end, end_of_storage)
    uint32_t pointer_size = static_cast<uint32_t>(sizeof(void *));
    uint32_t object_overhead = pointer_size * 3;

    // Approximate allocator overhead (metadata + alignment)
    uint32_t allocator_overhead = 32;

    // Compute capacity under a doubling policy
    uint32_t capacity = 0;
    if (num_elements > 0)
    {
        capacity = 1;
        while (capacity < num_elements)
        {
            capacity *= 2;
        }
    }

    // Total bytes for element buffer
    uint32_t buffer_bytes = capacity * byte_element;

    return object_overhead + allocator_overhead + buffer_bytes;
}

uint64_t estimate_unordered_map_memory(uint64_t num_elements,
                                       uint64_t byte_key,
                                       uint64_t byte_value)
{
    // size of a pointer on this platform
    uint64_t pointer_size = sizeof(void *);

    // get the container's default max load factor
    float max_load = std::unordered_map<uint64_t, uint64_t>().max_load_factor();

    // approximate per-node size: key + value + internal pointers (e.g. 4 ptrs overhead)
    uint64_t node_size = byte_key + byte_value + pointer_size * 4;

    // find bucket count = smallest power of two >= num_elements / max_load
    uint64_t bucket_count = 1;
    if (num_elements > 0)
    {
        uint64_t needed = (uint64_t)std::ceil(num_elements / max_load);
        while (bucket_count < needed)
        {
            bucket_count <<= 1;
        }
    }

    // memory for the bucket array
    uint64_t buckets_bytes = bucket_count * pointer_size;

    // total estimate: buckets + all nodes
    return buckets_bytes + num_elements * node_size;
}

// Estimate CRoaring memory (in bytes) for n inserted values in [0, m)
std::size_t estimateRoaringMemory(std::size_t n, std::size_t m)
{
    auto nextPowerOfTwo = [](std::size_t x)
    {
        std::size_t p = 1;
        while (p < x)
        {
            p <<= 1;
        }
        return p;
    };

    // Constants for a 64-bit build
    const std::size_t CHUNK_SIZE = 1 << 16;          // values per 16-bit chunk
    const std::size_t ARRAY_THRESHOLD = 4096;        // max entries in ArrayContainer
    const std::size_t BITMAP_BYTES = CHUNK_SIZE / 8; // 8192 bytes
    const std::size_t CONTAINER_HEADER = 16;         // ArrayContainer or BitmapContainer struct
    const std::size_t ROARING_HEADER = 40;           // roaring_bitmap_t itself
    const std::size_t PTR_SIZE = 8;                  // bytes per pointer
    const std::size_t KEY_SIZE = 2;                  // bytes per 16-bit key
    const std::size_t TYPECODE_SIZE = 1;             // one byte per container

    // Number of possible chunks in [0,m)
    std::size_t numChunks = (m + CHUNK_SIZE - 1) / CHUNK_SIZE;
    // The bitmap will only allocate containers for chunks that actually get data
    std::size_t usedChunks = std::min(n, numChunks);
    if (usedChunks == 0)
    {
        // empty bitmap: only the header
        return ROARING_HEADER;
    }

    // Top-level arrays grow by doubling
    std::size_t allocSlots = nextPowerOfTwo(usedChunks);
    // start with the base header
    std::size_t total = ROARING_HEADER + allocSlots * (PTR_SIZE + KEY_SIZE + TYPECODE_SIZE);

    // Distribute n values as evenly as possible over usedChunks
    std::size_t baseCount = n / usedChunks;
    std::size_t remainder = n % usedChunks;

    for (std::size_t i = 0; i < usedChunks; ++i)
    {
        // some containers get one extra element to account for the remainder
        std::size_t cnt = (i < remainder ? baseCount + 1 : baseCount);
        if (cnt > ARRAY_THRESHOLD)
        {
            // switch to BitmapContainer
            total += CONTAINER_HEADER + BITMAP_BYTES;
        }
        else
        {
            // stay in ArrayContainer with capacity = next power of two
            std::size_t cap = nextPowerOfTwo(cnt);
            total += CONTAINER_HEADER + cap * sizeof(uint16_t);
        }
    }

    return total;
}

uint64_t estimate_bitmap_overhead(
    uint64_t num_bitmap,    // number of entries
    uint32_t num_element,   // number of roaring bitmap per entry
    uint32_t element_range, // range of elements
    uint32_t num_threads)   // metadata overhead per container
{
    uint64_t mem_size = 0;

    uint64_t bitmap_size = 0;
    Roaring bm;
    for (uint32_t i = 0; i < num_element; i++)
    {
        bm.add(i);
    }
    // bitmap_size = bm.getSizeInBytes();
    bitmap_size = estimateRoaringMemory(num_element, element_range) + sizeof(Roaring);

    printf("bitmap size: %lu\n", bm.getSizeInBytes());

    printf("bitmap array size: %lu\n", estimate_vector_memory(num_element, sizeof(uint16_t)));

    printf("bitmap estimate size: %lu\n", estimateRoaringMemory(num_element, element_range));

    printf("bitmap struct size: %lu\n", sizeof(Roaring));

    mem_size += estimate_vector_memory(num_bitmap, bitmap_size);

    return mem_size;
}

uint64_t estimate_extension_mem_consumption(uint32_t step, uint32_t batch_size, Peregrine::DataGraph &dg)
{
    if (step <= 1)
        return 0;

    uint32_t prev_step = step - 1;
    // all size-(step-1) patterns and size-step patterns
    auto prev_patterns = Peregrine::PatternGenerator::all(prev_step, false, false);
    auto cur_patterns = Peregrine::PatternGenerator::all(step, false, false);

    // find the worst-case memory per pattern
    uint64_t max_prev_size = 0, max_prev_ap = 0;
    for (auto &p : prev_patterns)
    {
        uint64_t sz = p.get_mem_usage();
        if (sz > max_prev_size)
            max_prev_size = sz;
        uint64_t asz = Peregrine::AnalyzedPattern(p).get_mem_usage();
        if (asz > max_prev_ap)
            max_prev_ap = asz;
    }

    uint64_t max_cur_size = 0, max_cur_ap = 0;
    for (auto &p : cur_patterns)
    {
        uint64_t sz = p.get_mem_usage();
        if (sz > max_cur_size)
            max_cur_size = sz;
        uint64_t asz = Peregrine::AnalyzedPattern(p).get_mem_usage();
        if (asz > max_cur_ap)
            max_cur_ap = asz;
    }

    // compute how many extensions per input pattern
    auto lr = dg.get_label_range();
    uint32_t label_range_size = lr.second - lr.first + 1;
    uint64_t extensions_per = uint64_t(step - 1) * label_range_size + step * (step + 1) * 0.5;

    // size of one labeling key (step+1 entries)
    uint64_t one_key_bytes = estimate_vector_memory(step + 2, sizeof(uint32_t));

    uint64_t mem = 0;

    // — static storage for the reduced-pattern buffers
    mem += estimate_vector_memory(prev_patterns.size(), max_prev_size + one_key_bytes);
    mem += estimate_vector_memory(prev_patterns.size(), max_prev_ap);

    mem += estimate_vector_memory(cur_patterns.size(), max_cur_size + one_key_bytes);
    mem += estimate_vector_memory(cur_patterns.size(), max_cur_ap);

    // — the batch you load in each iteration
    mem += estimate_vector_memory(batch_size, max_prev_size);
    mem += estimate_vector_memory(batch_size, max_prev_ap);
    // include the memory for the input labeling-key vectors
    mem += estimate_vector_memory(batch_size, one_key_bytes);

    // — the batch of all possible extensions
    mem += estimate_vector_memory(batch_size * extensions_per, max_cur_size + one_key_bytes);
    // — the memory for each output candidate-labeling-key vector
    mem += estimate_vector_memory(batch_size * extensions_per, one_key_bytes);

    return mem;
}

uint32_t compute_extension_batch_size_from_mem(uint64_t mem_constraint, uint32_t step, Peregrine::DataGraph &dg)
{
    if (step <= 1)
        return 0;

    uint32_t prev_step = step - 1;
    auto prev_patterns = Peregrine::PatternGenerator::all(prev_step, false, false);
    auto cur_patterns = Peregrine::PatternGenerator::all(step, false, false);

    uint64_t max_prev_size = 0, max_prev_ap = 0;
    for (auto &p : prev_patterns)
    {
        max_prev_size = std::max(max_prev_size, p.get_mem_usage());
        max_prev_ap = std::max(max_prev_ap, Peregrine::AnalyzedPattern(p).get_mem_usage());
    }

    uint64_t max_cur_size = 0, max_cur_ap = 0;
    for (auto &p : cur_patterns)
    {
        max_cur_size = std::max(max_cur_size, p.get_mem_usage());
        max_cur_ap = std::max(max_cur_ap, Peregrine::AnalyzedPattern(p).get_mem_usage());
    }

    auto lr = dg.get_label_range();
    uint32_t label_range_size = lr.second - lr.first + 1;
    uint64_t extensions_per = uint64_t(step - 1) * label_range_size + step * (step + 1) / 2;

    uint64_t one_key_bytes = estimate_vector_memory(step + 2, sizeof(uint32_t));

    // static memory, independent from batch size
    uint64_t static_mem = 0;
    static_mem += estimate_vector_memory(prev_patterns.size(), max_prev_size + one_key_bytes);
    static_mem += estimate_vector_memory(prev_patterns.size(), max_prev_ap);
    static_mem += estimate_vector_memory(cur_patterns.size(), max_cur_size + one_key_bytes);
    static_mem += estimate_vector_memory(cur_patterns.size(), max_cur_ap);

    // now solve for batch_size, subtracting static memory from constraint first
    if (mem_constraint <= static_mem)
        return 0;

    uint64_t available_mem = mem_constraint - static_mem;

    // Memory per batch element
    uint64_t mem_per_batch = 0;
    mem_per_batch += max_prev_size;
    mem_per_batch += max_prev_ap;
    mem_per_batch += one_key_bytes;

    mem_per_batch += extensions_per * (max_cur_size + one_key_bytes);
    mem_per_batch += extensions_per * one_key_bytes;

    uint32_t batch_size = available_mem / mem_per_batch;

    if (batch_size < 1)
    {
        printf("Warning: batch size is less than 1, setting to 1\n");
        return 0;
    }

    return batch_size;
}

uint64_t estimate_matching_mem_consumption(uint32_t step, uint32_t batch_size, uint32_t max_support, uint32_t num_threads, Peregrine::DataGraph &dg)
{
    std::vector<Peregrine::SmallGraph> unlabeled_patterns = Peregrine::PatternGenerator::all(step, false, false);

    // get max unlabeled patterns size in bytes
    uint64_t max_patterns_size = 0;
    uint64_t max_ap_size = 0;
    uint64_t max_num_aut = 0;
    for (const auto &pattern : unlabeled_patterns)
    {
        std::vector<uint32_t> pattern_labels = pattern.get_labels();
        pattern_labels = std::vector<uint32_t>(pattern.num_vertices(), 1);
        uint64_t pattern_size = pattern.get_mem_usage();

        max_patterns_size = std::max(pattern_size, max_patterns_size);

        Peregrine::AnalyzedPattern ap(pattern);
        uint64_t ap_size = ap.get_mem_usage();

        max_ap_size = std::max(ap_size, max_ap_size);
        max_num_aut = std::max(ap.get_aut_unlabeled_mappings().size(), max_num_aut);
    }

    uint64_t labeling_key_size = estimate_vector_memory(step + 2, sizeof(uint32_t));

    uint64_t candidate_pattern_mem_bytes = 0;

    candidate_pattern_mem_bytes += estimate_vector_memory(unlabeled_patterns.size(), max_patterns_size + labeling_key_size + sizeof(Peregrine::SmallGraph));
    candidate_pattern_mem_bytes += estimate_vector_memory(unlabeled_patterns.size(), max_ap_size + labeling_key_size + sizeof(Peregrine::AnalyzedPattern));

    candidate_pattern_mem_bytes += estimate_unordered_map_memory(batch_size, labeling_key_size, max_ap_size + sizeof(Peregrine::AnalyzedPattern) + labeling_key_size * 2);
    candidate_pattern_mem_bytes += estimate_unordered_map_memory(batch_size * max_num_aut, labeling_key_size, labeling_key_size);
    candidate_pattern_mem_bytes += estimate_vector_memory(batch_size, labeling_key_size * 2);
    candidate_pattern_mem_bytes += estimate_vector_memory(batch_size, labeling_key_size * 2);

    printf("candidate_pattern_mem_bytes: %lu\n", candidate_pattern_mem_bytes);

    uint64_t matching_mem_bytes = 0;

    /*MapAggregator*/
    auto dummy_fn = [](IndyDomain x)
    { return 0; };
    using FnType = decltype(dummy_fn);

    matching_mem_bytes += sizeof(Peregrine::MapAggregator<Peregrine::Pattern, IndyDomain, Peregrine::AT_THE_END, Peregrine::UNSTOPPABLE, FnType, Peregrine::NONE>(num_threads, dummy_fn));

    uint64_t max_roaring_bitmap_size = 0;
    uint32_t max_match_count = dg.get_max_degree();
    uint32_t max_label_per_vertex = dg.get_max_label_per_vertex();

    printf("estimation value of max_support: %u\n", max_support);

    max_roaring_bitmap_size = estimateRoaringMemory(max_support, dg.get_vertex_count()) + sizeof(Roaring);

    // adding the thread arena overhead
    max_roaring_bitmap_size = max_roaring_bitmap_size * 15 / 10;

    uint64_t max_mni_size = estimate_vector_memory(step + 1, max_roaring_bitmap_size) + sizeof(IndyDomain);
    printf("col_num: %u\n", step + 1);
    printf("max_mni_size: %lu\n", max_mni_size);
    printf("==========> MNI_map size: %lu\n", estimate_unordered_map_memory(batch_size, labeling_key_size, max_mni_size));

    // global map
    matching_mem_bytes += estimate_unordered_map_memory(batch_size, labeling_key_size, max_mni_size);
    matching_mem_bytes += estimate_unordered_map_memory(batch_size, labeling_key_size, sizeof(uint32_t));

    // global mutex for global_map
    uint64_t mutex_size = sizeof(std::mutex) + sizeof(std::unique_lock<std::mutex>);
    matching_mem_bytes += estimate_unordered_map_memory(batch_size, labeling_key_size, mutex_size);

    // item vector
    matching_mem_bytes += estimate_vector_memory(num_threads, sizeof(Peregrine::MapAggItem<Peregrine::Pattern, IndyDomain>));

    // AggHandle pointer vector
    matching_mem_bytes += estimate_vector_memory(num_threads, sizeof(Peregrine::MapAggHandle<Peregrine::Pattern, IndyDomain, Peregrine::AT_THE_END, Peregrine::UNSTOPPABLE, FnType, Peregrine::NONE> *));

    /* MapAggHandle */
    matching_mem_bytes += num_threads * sizeof(Peregrine::MapAggHandle<Peregrine::Pattern, IndyDomain, Peregrine::AT_THE_END, Peregrine::UNSTOPPABLE, FnType, Peregrine::NONE>);

    /* Matcher */
    matching_mem_bytes += sizeof(Peregrine::Matcher<false, Peregrine::UNSTOPPABLE, FnType>) * num_threads;

    uint64_t cand_vector_size = estimate_vector_memory(dg.get_vertex_count(), sizeof(uint32_t));
    matching_mem_bytes += estimate_vector_memory(step + 3, cand_vector_size) * num_threads;

    return candidate_pattern_mem_bytes + matching_mem_bytes;
}

uint32_t compute_matching_batch_size_from_mem(uint64_t mem_constraint, uint32_t step, Peregrine::DataGraph &dg)
{
    std::vector<Peregrine::SmallGraph> unlabeled_patterns = Peregrine::PatternGenerator::all(step, false, false);

    uint64_t max_patterns_size = 0, max_ap_size = 0, max_num_aut = 0;
    for (const auto &pattern : unlabeled_patterns)
    {
        uint64_t pattern_size = pattern.get_mem_usage();
        max_patterns_size = std::max(pattern_size, max_patterns_size);

        Peregrine::AnalyzedPattern ap(pattern);
        uint64_t ap_size = ap.get_mem_usage();
        max_ap_size = std::max(ap_size, max_ap_size);
        max_num_aut = std::max(ap.get_aut_unlabeled_mappings().size(), max_num_aut);
    }

    uint64_t labeling_key_size = estimate_vector_memory(step + 2, sizeof(uint32_t));

    uint64_t static_mem = 0;
    static_mem += estimate_vector_memory(unlabeled_patterns.size(), max_patterns_size + labeling_key_size);
    static_mem += estimate_vector_memory(unlabeled_patterns.size(), max_ap_size);

    uint32_t max_match_count = dg.get_max_degree();

    Roaring rbm;
    for (uint32_t i = 0; i < max_match_count; i++)
        rbm.add(i);
    uint64_t max_roaring_bitmap_size = rbm.getSizeInBytes();
    uint64_t max_mni_size = estimate_vector_memory(step + 1, max_roaring_bitmap_size);

    uint64_t cand_vector_size = estimate_vector_memory(max_match_count, sizeof(uint32_t));

    uint64_t matching_mem_overhead = 0;
    matching_mem_overhead += estimate_vector_memory(step, cand_vector_size);

    uint64_t per_batch_mem = 0;
    per_batch_mem += estimate_unordered_map_memory(1, labeling_key_size, max_ap_size + labeling_key_size * 2);
    per_batch_mem += estimate_unordered_map_memory(max_num_aut, labeling_key_size, labeling_key_size);
    per_batch_mem += estimate_vector_memory(1, labeling_key_size * 2) * 2;
    per_batch_mem += estimate_unordered_map_memory(1, labeling_key_size, max_mni_size);
    per_batch_mem += estimate_unordered_map_memory(1, labeling_key_size, sizeof(uint32_t));
    per_batch_mem += estimate_unordered_map_memory(1, labeling_key_size, 64);

    if (mem_constraint <= static_mem + matching_mem_overhead)
    {
        printf("Warning: Memory constraint is too low for matching batch size calculation.\n");
        return 0;
    }

    uint64_t available_mem = mem_constraint - static_mem - matching_mem_overhead;

    uint32_t batch_size = available_mem / per_batch_mem;

    return batch_size;
}

/* ----- Use file name and folder for labeling key storage*/
void init_pattern_folder(const std::string pattern_folder)
{
    // Get the directory from the given path.
    std::filesystem::path path_obj(pattern_folder);
    std::filesystem::path dir = path_obj.parent_path();

    // Create parent directory if it doesn't exist
    if (!dir.empty() && !std::filesystem::exists(dir))
    {
        std::filesystem::create_directories(dir);
    }

    // Check if the pattern_folder already exists
    if (std::filesystem::exists(pattern_folder))
    {
        // Remove all contents of the directory
        for (const auto &entry : std::filesystem::directory_iterator(pattern_folder))
        {
            std::filesystem::remove_all(entry.path());
        }
    }
    else
    {
        // Create the directory if it doesn't exist
        std::filesystem::create_directories(pattern_folder);
    }

    printf("Pattern folder initialized at: %s\n", dir.string().c_str());
}

void clear_pattern_folder(const std::string pattern_folder)
{
    // Check if the pattern_folder already exists
    if (std::filesystem::exists(pattern_folder))
    {
        // Remove all contents of the directory
        for (const auto &entry : std::filesystem::directory_iterator(pattern_folder))
        {
            std::filesystem::remove_all(entry.path());
        }
    }
    else
    {
        throw std::runtime_error("Pattern folder does not exist: " + pattern_folder);
    }
}

int count_pattern_folder(const std::string &pattern_folder)
{
    namespace fs = std::filesystem;
    int count = 0;

    fs::path folder_path(pattern_folder);
    if (!fs::exists(folder_path) || !fs::is_directory(folder_path))
    {
        return 0; // Folder does not exist or is not a directory
    }

    for (const auto &entry : fs::directory_iterator(folder_path))
    {
        if (fs::is_regular_file(entry.path()))
        {
            count++;
        }
    }

    return count;
}

// use this function to read the labeling keys from the folder
// the labeling keys are stored in the folder with the file name as the key
void read_labeling_keys_to_patterns_folder(std::vector<Peregrine::SmallGraph> &patterns,
                                           const std::vector<Peregrine::SmallGraph> &unlabeled_patterns,
                                           std::filesystem::directory_iterator &dir_iter, // Pass iterator as a parameter
                                           const std::filesystem::directory_iterator &end_iter,
                                           int length)
{
    patterns.clear();

    // Process only up to 'length' files
    int count = 0;
    while (dir_iter != end_iter && count < length)
    {
        if (std::filesystem::is_regular_file(dir_iter->path()))
        {
            // Get the file name as the labeling key
            std::string filename = dir_iter->path().filename().string();

            // Parse the filename to extract the labeling key
            std::vector<uint32_t> key;
            std::istringstream iss(filename);
            std::string token;

            while (std::getline(iss, token, '_'))
            {
                if (!token.empty())
                {
                    try
                    {
                        key.push_back(std::stoul(token));
                    }
                    catch (const std::exception &e)
                    {
                        // Skip invalid tokens
                        continue;
                    }
                }
            }

            // Check if we have a valid key (at least one element for the unlabeled pattern index)
            if (!key.empty())
            {
                // The last element is the index into the unlabeled_patterns vector
                uint32_t unlabeled_pattern_idx = key.back();
                assert(unlabeled_pattern_idx < unlabeled_patterns.size());

                // Reconstruct the pattern using the corresponding unlabeled pattern and the labeling key
                key.pop_back();
                patterns.push_back(Peregrine::SmallGraph(unlabeled_patterns[unlabeled_pattern_idx], key));
                count++;
            }
        }
        ++dir_iter; // Increment the iterator
    }
}

void read_labeling_keys_folder(std::vector<std::vector<uint32_t>> &pattern_labeling_keys,
                               const std::vector<Peregrine::SmallGraph> &unlabeled_patterns,
                               std::filesystem::directory_iterator &dir_iter, // Pass iterator as a parameter
                               const std::filesystem::directory_iterator &end_iter,
                               int length)
{
    pattern_labeling_keys.clear();
    // Process only up to 'length' files
    int count = 0;
    while (dir_iter != end_iter && count < length)
    {
        if (std::filesystem::is_regular_file(dir_iter->path()))
        {
            // Get the file name as the labeling key
            std::string filename = dir_iter->path().filename().string();

            // Parse the filename to extract the labeling key
            std::vector<uint32_t> key;
            std::istringstream iss(filename);
            std::string token;

            while (std::getline(iss, token, '_'))
            {
                if (!token.empty())
                {
                    try
                    {
                        key.push_back(std::stoul(token));
                    }
                    catch (const std::exception &e)
                    {
                        // Skip invalid tokens
                        continue;
                    }
                }
            }

            // Check if we have a valid key (at least one element for the unlabeled pattern index)
            if (!key.empty())
            {
                // The last element is the index into the unlabeled_patterns vector
                uint32_t unlabeled_pattern_idx = key.back();
                assert(unlabeled_pattern_idx < unlabeled_patterns.size());

                pattern_labeling_keys.push_back(key);
                count++;
            }
        }
        ++dir_iter; // Increment the iterator
    }
}

// create empty file like using touch, and use the file name as the labeling key
// make it align with read_labeling_keys_to_patterns_folder
void store_labeling_keys_folder(const std::string &pattern_folder, const std::vector<std::vector<uint32_t>> keys)
{
    // Ensure the pattern folder exists
    std::filesystem::path folder_path(pattern_folder);
    if (!std::filesystem::exists(folder_path))
    {
        std::filesystem::create_directories(folder_path);
    }

    // Iterate over the keys and create empty files with the key as the file name
    for (const auto &key : keys)
    {
        // Convert the key to a string with elements separated by underscores
        std::string filename;
        for (size_t i = 0; i < key.size(); ++i)
        {
            filename += std::to_string(key[i]);
            if (i < key.size() - 1)
            {
                filename += "_";
            }
        }

        // Create the full file path
        std::filesystem::path file_path = folder_path / filename;

        // Create an empty file (like "touch" command)
        std::ofstream file(file_path);
        if (!file)
        {
            throw std::runtime_error("Failed to create file: " + file_path.string());
        }
    }
}

bool is_labeling_key_exists_folder(const std::string &pattern_folder, const std::vector<uint32_t> &key)
{
    // Convert the key to a string with elements separated by underscores
    std::string filename;
    for (size_t i = 0; i < key.size(); ++i)
    {
        filename += std::to_string(key[i]);
        if (i < key.size() - 1)
        {
            filename += "_";
        }
    }

    // Create the full file path
    std::filesystem::path file_path = pattern_folder + "/" + filename;

    // Check if the file exists
    return std::filesystem::exists(file_path);
}

/* ----- Use SQLite as DB for labeling set access ----- */
// Function to initialize SQLite database
sqlite3 *init_sqlite_db(const std::string &db_path)
{
    // Get the directory from the given path.
    std::filesystem::path path_obj(db_path);
    std::filesystem::path dir = path_obj.parent_path();

    // If the directory is not empty and does not exist, create it.
    if (!dir.empty() && !std::filesystem::exists(dir))
    {
        std::filesystem::create_directories(dir);
    }

    // If the database file exists, remove it to start with a new database.
    if (std::filesystem::exists(db_path))
    {
        std::filesystem::remove(db_path);
    }

    sqlite3 *db;
    if (sqlite3_open(db_path.c_str(), &db) != SQLITE_OK)
    {
        throw std::runtime_error("Cannot open SQLite database: " + db_path);
    }

    // Create table for storing unique labeling keys.
    const char *create_table_sql = "CREATE TABLE candidate_patterns (label BLOB PRIMARY KEY);";
    char *error_message = nullptr;
    if (sqlite3_exec(db, create_table_sql, nullptr, nullptr, &error_message) != SQLITE_OK)
    {
        std::string err_str = "Error creating candidate_patterns table: " + std::string(error_message ? error_message : "unknown error");
        sqlite3_free(error_message);
        throw std::runtime_error(err_str);
    }

    return db;
}

// Function to create a table in the database
void create_table_db(sqlite3 *db, const std::string &table)
{
    std::string create_table_sql = "CREATE TABLE IF NOT EXISTS " + table + " (label BLOB PRIMARY KEY);";
    char *error_message = nullptr;
    if (sqlite3_exec(db, create_table_sql.c_str(), nullptr, nullptr, &error_message) != SQLITE_OK)
    {
        std::string err_str = "Error creating table " + table + ": " + (error_message ? error_message : "unknown error");
        sqlite3_free(error_message);
        throw std::runtime_error(err_str);
    }
}

// Function to clear the table in the database
void clear_table_db(sqlite3 *db, const std::string &table)
{
    std::string clear_table_sql = "DELETE FROM " + table + ";";
    char *error_message = nullptr;
    if (sqlite3_exec(db, clear_table_sql.c_str(), nullptr, nullptr, &error_message) != SQLITE_OK)
    {
        std::string err_str = "Error clearing table " + table + ": " + (error_message ? error_message : "unknown error");
        sqlite3_free(error_message);
        throw std::runtime_error(err_str);
    }
}

// Function to read the number of rows in a given table
int read_table_length_db(sqlite3 *db, const std::string &table)
{
    std::string query_sql = "SELECT COUNT(*) FROM " + table + ";";
    sqlite3_stmt *stmt;
    if (sqlite3_prepare_v2(db, query_sql.c_str(), -1, &stmt, nullptr) != SQLITE_OK)
    {
        throw std::runtime_error("Error preparing statement: " + std::string(sqlite3_errmsg(db)));
    }

    int table_length = 0;
    if (sqlite3_step(stmt) == SQLITE_ROW)
    {
        table_length = sqlite3_column_int(stmt, 0);
    }
    sqlite3_finalize(stmt);
    return table_length;
}

// Function to read labeling keys from a given table starting at a given index and with a given length
void read_labeling_keys_db(std::vector<std::vector<uint32_t>> &keys, sqlite3 *db, const std::string &table, int start_index, int length)
{
    std::string query_sql = "SELECT label FROM " + table + " LIMIT ? OFFSET ?;";
    sqlite3_stmt *stmt;
    if (sqlite3_prepare_v2(db, query_sql.c_str(), -1, &stmt, nullptr) != SQLITE_OK)
    {
        throw std::runtime_error("Error preparing statement: " + std::string(sqlite3_errmsg(db)));
    }

    sqlite3_bind_int(stmt, 1, length);
    sqlite3_bind_int(stmt, 2, start_index);

    while (sqlite3_step(stmt) == SQLITE_ROW)
    {
        const void *blob = sqlite3_column_blob(stmt, 0);
        int bytes = sqlite3_column_bytes(stmt, 0);
        if (bytes % sizeof(uint32_t) != 0)
        {
            sqlite3_finalize(stmt);
            throw std::runtime_error("Blob size is not a multiple of uint32_t size");
        }
        int num_elements = bytes / sizeof(uint32_t);
        std::vector<uint32_t> key(num_elements);
        memcpy(key.data(), blob, bytes);
        keys.push_back(std::move(key));
    }
    sqlite3_finalize(stmt);
}

void read_labeling_keys_to_patterns_db(std::vector<Peregrine::SmallGraph> &patterns, const std::vector<Peregrine::SmallGraph> &unlabeled_patterns, sqlite3 *db, const std::string &table, int start_index, int length)
{
    std::string query_sql = "SELECT label FROM " + table + " LIMIT ? OFFSET ?;";
    sqlite3_stmt *stmt;
    if (sqlite3_prepare_v2(db, query_sql.c_str(), -1, &stmt, nullptr) != SQLITE_OK)
    {
        throw std::runtime_error("Error preparing statement: " + std::string(sqlite3_errmsg(db)));
    }

    sqlite3_bind_int(stmt, 1, length);
    sqlite3_bind_int(stmt, 2, start_index);

    while (sqlite3_step(stmt) == SQLITE_ROW)
    {
        const void *blob = sqlite3_column_blob(stmt, 0);
        int bytes = sqlite3_column_bytes(stmt, 0);
        if (bytes % sizeof(uint32_t) != 0)
        {
            sqlite3_finalize(stmt);
            throw std::runtime_error("Blob size is not a multiple of uint32_t size");
        }
        int num_elements = bytes / sizeof(uint32_t);
        std::vector<uint32_t> key(num_elements);
        memcpy(key.data(), blob, bytes);

        // The last element is the index into the unlabeled_patterns vector.
        uint32_t unlabeled_pattern_idx = key.back();
        key.pop_back();

        // Reconstruct the pattern using the corresponding unlabeled pattern and the remaining labeling key.
        patterns.push_back(Peregrine::SmallGraph(unlabeled_patterns[unlabeled_pattern_idx], key));
    }
    sqlite3_finalize(stmt);
}

void read_labeling_keys_to_patterns_rid_db(std::vector<Peregrine::SmallGraph> &patterns,
                                           const std::vector<Peregrine::SmallGraph> &unlabeled_patterns,
                                           sqlite3 *db,
                                           const std::string &table,
                                           int64_t &last_rowid, // set to 0 for first page
                                           int length)
{
    std::string query_sql = "SELECT rowid, label FROM " + table +
                            " WHERE rowid > ? ORDER BY rowid ASC LIMIT ?;";
    sqlite3_stmt *stmt;
    if (sqlite3_prepare_v2(db, query_sql.c_str(), -1, &stmt, nullptr) != SQLITE_OK)
    {
        throw std::runtime_error("Error preparing statement: " + std::string(sqlite3_errmsg(db)));
    }

    sqlite3_bind_int64(stmt, 1, last_rowid);
    sqlite3_bind_int(stmt, 2, length);

    int64_t new_last_rowid = last_rowid;
    while (sqlite3_step(stmt) == SQLITE_ROW)
    {
        new_last_rowid = sqlite3_column_int64(stmt, 0);
        const void *blob = sqlite3_column_blob(stmt, 1);
        int bytes = sqlite3_column_bytes(stmt, 1);
        if (bytes % sizeof(uint32_t) != 0)
        {
            sqlite3_finalize(stmt);
            throw std::runtime_error("Blob size is not a multiple of uint32_t size");
        }
        int num_elements = bytes / sizeof(uint32_t);
        std::vector<uint32_t> key(num_elements);
        memcpy(key.data(), blob, bytes);

        // The last element is the index into the unlabeled_patterns vector.
        uint32_t unlabeled_pattern_idx = key.back();
        key.pop_back();

        patterns.push_back(Peregrine::SmallGraph(unlabeled_patterns[unlabeled_pattern_idx], key));
    }
    sqlite3_finalize(stmt);

    last_rowid = new_last_rowid;
}

// Function to insert multiple labeling keys into the database in a batch
void insert_labeling_keys_db(sqlite3 *db, const std::string &table, const std::vector<std::vector<uint32_t>> &keys)
{
    std::string insert_sql = "INSERT INTO " + table + " (label) VALUES (?);";
    sqlite3_stmt *stmt;
    if (sqlite3_prepare_v2(db, insert_sql.c_str(), -1, &stmt, nullptr) != SQLITE_OK)
    {
        throw std::runtime_error("Error preparing statement: " + std::string(sqlite3_errmsg(db)));
    }

    // Begin a transaction for batch insertion
    if (sqlite3_exec(db, "BEGIN TRANSACTION;", nullptr, nullptr, nullptr) != SQLITE_OK)
    {
        sqlite3_finalize(stmt);
        throw std::runtime_error("Error beginning transaction: " + std::string(sqlite3_errmsg(db)));
    }

    // printf("Inserting %zu labeling keys into the database\n", keys.size());

    for (const auto &key : keys)
    {
        sqlite3_bind_blob(stmt, 1, key.data(), key.size() * sizeof(uint32_t), SQLITE_STATIC);
        if (sqlite3_step(stmt) != SQLITE_DONE)
        {
            // print key
            printf("Error inserting key: ");
            for (const auto &k : key)
            {
                printf("%u ", k);
            }
            printf("\n");

            sqlite3_finalize(stmt);
            sqlite3_exec(db, "ROLLBACK;", nullptr, nullptr, nullptr);
            exit(1);
            // throw std::runtime_error("Error executing statement: " + std::string(sqlite3_errmsg(db)));
        }
        sqlite3_reset(stmt);
    }

    // printf("Commit Inserted %zu labeling keys into the database\n", keys.size());

    if (sqlite3_exec(db, "COMMIT;", nullptr, nullptr, nullptr) != SQLITE_OK)
    {
        sqlite3_finalize(stmt);
        throw std::runtime_error("Error committing transaction: " + std::string(sqlite3_errmsg(db)));
    }

    sqlite3_finalize(stmt);
}

bool is_labeling_key_present_db(sqlite3 *db, const std::string &table, const std::vector<uint32_t> &key)
{
    std::string query_sql = "SELECT 1 FROM " + table + " WHERE label = ?;";
    sqlite3_stmt *stmt;
    if (sqlite3_prepare_v2(db, query_sql.c_str(), -1, &stmt, nullptr) != SQLITE_OK)
    {
        throw std::runtime_error("Error preparing statement: " + std::string(sqlite3_errmsg(db)));
    }
    sqlite3_bind_blob(stmt, 1, key.data(), key.size() * sizeof(uint32_t), SQLITE_STATIC);

    bool exists = (sqlite3_step(stmt) == SQLITE_ROW);
    sqlite3_finalize(stmt);
    return exists;
}

/* ----- ostream storing patterns ----- */
/* The first line is the total number of patterns
 * The following lines are the serialized patterns
 */

// Function to store frequent patterns in a batched manner
bool store_frequent_patterns(const std::vector<Peregrine::SmallGraph> &freq_patterns,
                             std::vector<Peregrine::SmallGraph> &unlabeled_patterns,
                             std::vector<Peregrine::AnalyzedPattern> &unlabeled_analyzed_patterns,
                             std::ofstream &out_file)
{
    if (!out_file)
    {
        return false;
    }

    uint32_t total_patterns = freq_patterns.size();
    out_file.write(reinterpret_cast<const char *>(&total_patterns), sizeof(uint32_t));

    for (const auto &pattern : freq_patterns)
    {
        Peregrine::serialize_pattern(pattern, unlabeled_patterns, unlabeled_analyzed_patterns, out_file);
    }

    out_file.flush();
    return true;
}

// Call this function once before writing any batches to initialize the file.
void init_store_frequent_patterns_batched(std::ofstream &out_file)
{
    // Write a placeholder (zero) for the total number of patterns.
    uint32_t placeholder = 0;
    out_file.write(reinterpret_cast<const char *>(&placeholder), sizeof(uint32_t));
}

// Function to store a batch of frequent patterns.
void store_frequent_patterns_batched(const std::vector<Peregrine::SmallGraph> &batched_freq_patterns,
                                     std::vector<Peregrine::SmallGraph> &unlabeled_patterns,
                                     std::vector<Peregrine::AnalyzedPattern> &unlabeled_analyzed_patterns,
                                     std::ofstream &out_file)
{
    for (const auto &pattern : batched_freq_patterns)
    {
        Peregrine::serialize_pattern(pattern, unlabeled_patterns, unlabeled_analyzed_patterns, out_file);
    }

    out_file.flush();
}

void store_frequent_patterns_labeling_key_batched(const std::vector<std::vector<uint32_t>> &batched_freq_pattern_labeling_keys,
                                                  std::ofstream &out_file)
{
    for (const auto &labeling_key : batched_freq_pattern_labeling_keys)
    {
        uint32_t key_size = static_cast<uint32_t>(labeling_key.size());
        out_file.write(reinterpret_cast<const char *>(&key_size), sizeof(uint32_t));
        out_file.write(reinterpret_cast<const char *>(labeling_key.data()), key_size * sizeof(uint32_t));
    }

    out_file.flush();
}

// Call this function after all batches are written to update the total count.
void done_store_frequent_patterns_batched(const uint32_t total_size,
                                          std::ofstream &out_file)
{
    // Save the current file position.
    std::streampos current_pos = out_file.tellp();
    // Go back to the beginning of the file.
    out_file.seekp(0, std::ios::beg);
    // Write the correct total number of patterns.
    out_file.write(reinterpret_cast<const char *>(&total_size), sizeof(uint32_t));
    // Optionally, return to the original position.
    out_file.seekp(current_pos);
}

/* ----- ifstream load patterns ----- */
/* The first line is the total number of patterns
 * The following lines are the serialized patterns
 */

bool load_frequent_pattern_labeling_keys(std::vector<std::vector<uint32_t>> &frequent_pattern_labeling_keys,
                                         std::ifstream &in_file)
{
    frequent_pattern_labeling_keys.clear();
    if (!in_file)
    {
        return false;
    }

    // printf("Loading frequent pattern labeling keys\n");

    // Read the total number of patterns stored at the beginning of the file.
    uint32_t total_patterns = 0;
    in_file.read(reinterpret_cast<char *>(&total_patterns), sizeof(uint32_t));
    if (!in_file)
    {
        return false;
    }

    // printf("Total patterns: %u\n", total_patterns);

    // Read and store the raw labeling keys for each pattern.
    for (uint32_t i = 0; i < total_patterns; ++i)
    {
        uint32_t key_size = 0;
        in_file.read(reinterpret_cast<char *>(&key_size), sizeof(uint32_t));
        if (!in_file || key_size == 0)
        {
            return false;
        }

        // printf("Key size: %u\n", key_size);

        std::vector<uint32_t> labeling_key(key_size);
        in_file.read(reinterpret_cast<char *>(labeling_key.data()), key_size * sizeof(uint32_t));
        if (!in_file)
        {
            return false;
        }

        // printf("Labeling key: ");
        // for (const auto &key : labeling_key)
        // {
        //     printf("%u ", key);
        // }
        // printf("\n");

        frequent_pattern_labeling_keys.push_back(labeling_key);
    }

    return true;
}

// Function to load frequent patterns from a file
bool load_frequent_patterns(std::vector<Peregrine::SmallGraph> &patterns,
                            std::vector<Peregrine::SmallGraph> &unlabeled_patterns,
                            std::vector<Peregrine::AnalyzedPattern> &unlabeled_analyzed_patterns,
                            std::ifstream &in_file)
{
    patterns.clear();
    if (!in_file)
    {
        return false;
    }

    // Read the total number of patterns stored at the beginning of the file.
    uint32_t total_patterns = 0;
    in_file.read(reinterpret_cast<char *>(&total_patterns), sizeof(uint32_t));
    if (!in_file)
    {
        return false;
    }

    // Read and deserialize each pattern.
    for (uint32_t i = 0; i < total_patterns; ++i)
    {
        Peregrine::SmallGraph graph;
        if (Peregrine::deserialize_pattern(graph, unlabeled_patterns, unlabeled_analyzed_patterns, in_file))
        {
            patterns.push_back(graph);
        }
        else
        {
            return false; // Stop if deserialization fails.
        }
    }
    return true;
}

// Function to initialize loading by reading the total number of patterns.
bool init_load_frequent_patterns_batched(std::ifstream &in_file, uint32_t &total_patterns)
{
    if (!in_file)
    {
        return false;
    }
    in_file.read(reinterpret_cast<char *>(&total_patterns), sizeof(uint32_t));
    if (!in_file)
    {
        return false;
    }
    return true;
}

// Function to load a batch of frequent patterns.
// 'patterns_remaining' is passed by reference so that it can be updated as patterns are loaded.
// 'batch_size' is the maximum number of patterns to load in one call.
bool load_frequent_patterns_batched(std::ifstream &in_file,
                                    uint32_t &patterns_remaining, // should be total_patterns from init function
                                    std::vector<Peregrine::SmallGraph> &batched_patterns,
                                    std::vector<Peregrine::SmallGraph> &unlabeled_patterns,
                                    std::vector<Peregrine::AnalyzedPattern> &unlabeled_analyzed_patterns,
                                    const uint32_t batch_size)
{
    batched_patterns.clear();
    if (!in_file)
    {
        return false;
    }

    uint32_t counter = 0;
    while (counter < batch_size && patterns_remaining > 0)
    {
        Peregrine::SmallGraph graph;
        if (Peregrine::deserialize_pattern(graph, unlabeled_patterns, unlabeled_analyzed_patterns, in_file))
        {
            batched_patterns.push_back(graph);
            counter++;
            patterns_remaining--;
        }
        else
        {
            return false;
        }
    }
    return true;
}

bool load_frequent_patterns_labeling_key_batched(std::ifstream &in_file,
                                                 uint32_t &patterns_remaining,
                                                 std::vector<std::vector<uint32_t>> &batched_labeling_keys,
                                                 const uint32_t batch_size)
{
    batched_labeling_keys.clear();
    if (!in_file)
    {
        return false;
    }

    uint32_t counter = 0;
    while (counter < batch_size && patterns_remaining > 0)
    {
        uint32_t key_size = 0;
        in_file.read(reinterpret_cast<char *>(&key_size), sizeof(uint32_t));
        if (!in_file || key_size == 0)
        {
            return false;
        }

        std::vector<uint32_t> labeling_key(key_size);
        in_file.read(reinterpret_cast<char *>(labeling_key.data()), key_size * sizeof(uint32_t));
        if (!in_file)
        {
            return false;
        }

        batched_labeling_keys.push_back(labeling_key);
        counter++;
        patterns_remaining--;
    }
    return true;
}

void erase_file(std::string file_path)
{
    std::ofstream ofs(file_path, std::ofstream::out | std::ofstream::trunc);
    if (!ofs)
    {
        std::cerr << "Error opening file: " << file_path << std::endl;
    }
}

// // bliss hash does not guarantee unique hash for different graph,
// // it only guarantees the same hash for isomorphic graphs
// // This implementation would cause hash collision and lead to incorrect results
// void extend_candidate_patterns_bliss_hash(std::vector<Peregrine::SmallGraph> &candidate_patterns,
//                                           const std::vector<Peregrine::SmallGraph> &freq_patterns,
//                                           const std::vector<Peregrine::SmallGraph> &infrequent_patterns,
//                                           const bool extension_strategy,
//                                           const std::unordered_set<uint64_t> &frequent_edges_hash,
//                                           uint32_t batched_size = 10000)
// {
//     candidate_patterns.clear();

//     uint32_t freq_process_counter = 0;
//     uint32_t infreq_process_counter = 0;

//     std::vector<Peregrine::SmallGraph> batched_freq_patterns;
//     std::vector<Peregrine::SmallGraph> batched_infreq_patterns;

//     std::vector<Peregrine::SmallGraph> freq_candidates;
//     std::vector<Peregrine::SmallGraph> infreq_candidates;

//     // extend the frequent patterns
//     while (freq_process_counter < freq_patterns.size())
//     {
//         batched_freq_patterns.clear();
//         for (uint32_t i = 0; i < batched_size && freq_process_counter < freq_patterns.size(); ++i)
//         {
//             batched_freq_patterns.push_back(freq_patterns[freq_process_counter]);
//             freq_process_counter++;
//         }

//         std::vector<Peregrine::SmallGraph> temp = Peregrine::PatternGenerator::extend(batched_freq_patterns, extension_strategy, false, frequent_edges_hash);

//         freq_candidates.insert(freq_candidates.end(), temp.begin(), temp.end());

//         std::unordered_set<uint64_t> hashes;
//         std::erase_if(freq_candidates, [&hashes](const Peregrine::SmallGraph &p)
//                       {
//             // erase if hash exists, else insert hash
//             uint64_t h = p.bliss_hash();

//             if (!hashes.contains(h))
//             {
//                 hashes.insert(h);
//                 return false;
//             }
//             else
//             {
//                 return true;
//         } });
//     }

//     std::unordered_map<uint64_t, uint32_t> freq_candidates_hash_map;
//     for (uint32_t i = 0; i < freq_candidates.size(); ++i)
//     {
//         freq_candidates_hash_map[freq_candidates[i].bliss_hash()] = i;
//     }

//     while (infreq_process_counter < infrequent_patterns.size())
//     {
//         batched_infreq_patterns.clear();
//         for (uint32_t i = 0; i < batched_size && infreq_process_counter < infrequent_patterns.size(); ++i)
//         {
//             batched_infreq_patterns.push_back(infrequent_patterns[infreq_process_counter]);
//             infreq_process_counter++;
//         }

//         std::vector<Peregrine::SmallGraph> infreq_candidates = Peregrine::PatternGenerator::extend(batched_infreq_patterns, extension_strategy, false, frequent_edges_hash);

//         for (auto &ic : infreq_candidates)
//         {
//             ic.set_labelling(Peregrine::Graph::LABELLED);
//             uint64_t hash = ic.bliss_hash();
//             // set to invalid if found in freq_candidates_hash_map
//             if (freq_candidates_hash_map.find(hash) != freq_candidates_hash_map.end())
//             {
//                 freq_candidates_hash_map[hash] = INVALID32;
//             }
//         }
//     }

//     for (const auto &[hash, idx] : freq_candidates_hash_map)
//     {
//         if (idx != INVALID32)
//         {
//             candidate_patterns.push_back(freq_candidates[idx]);
//         }
//     }
// }

// TODO: use labeling key but not pattern for less memory consumption
void extend_candidate_patterns_labeling_key(std::vector<Peregrine::SmallGraph> &candidate_patterns,
                                            const std::vector<Peregrine::SmallGraph> &freq_patterns,
                                            const std::vector<Peregrine::SmallGraph> &infrequent_patterns,
                                            std::vector<Peregrine::SmallGraph> &unlabeled_patterns,
                                            std::vector<Peregrine::AnalyzedPattern> &unlabeled_analyzed_patterns,
                                            const bool extension_strategy,
                                            const std::unordered_set<uint64_t> &frequent_edges_hash,
                                            const uint32_t batched_size = 100000)
{
    candidate_patterns.clear();

    uint32_t freq_process_counter = 0;
    uint32_t infreq_process_counter = 0;

    std::vector<Peregrine::SmallGraph> batched_freq_patterns;
    std::vector<Peregrine::SmallGraph> batched_infreq_patterns;

    std::unordered_set<std::vector<uint32_t>> freq_candidate_labeling_key;
    std::unordered_set<std::vector<uint32_t>> infreq_candidates_labeling_key;

    // extend the frequent patterns
    while (freq_process_counter < freq_patterns.size())
    {
        batched_freq_patterns.clear();
        for (uint32_t i = 0; i < batched_size && freq_process_counter < freq_patterns.size(); ++i)
        {
            batched_freq_patterns.push_back(freq_patterns[freq_process_counter]);
            freq_process_counter++;
        }

        std::vector<Peregrine::SmallGraph> temp_freq = Peregrine::PatternGenerator::extend(batched_freq_patterns, extension_strategy, false, frequent_edges_hash);

        for (auto &fp : temp_freq)
        {
            fp.set_labelling(Peregrine::Graph::LABELLED);
            std::vector<uint32_t> fp_labeling_key = Peregrine::gen_unique_labeling_key(fp, unlabeled_patterns, unlabeled_analyzed_patterns);
            freq_candidate_labeling_key.insert(fp_labeling_key);
        }
    }

    while (infreq_process_counter < infrequent_patterns.size())
    {
        batched_infreq_patterns.clear();
        for (uint32_t i = 0; i < batched_size && infreq_process_counter < infrequent_patterns.size(); ++i)
        {
            batched_infreq_patterns.push_back(infrequent_patterns[infreq_process_counter]);
            infreq_process_counter++;
        }

        std::vector<Peregrine::SmallGraph> temp_infreq = Peregrine::PatternGenerator::extend(batched_infreq_patterns, extension_strategy, false, frequent_edges_hash);

        for (auto &ip : temp_infreq)
        {
            ip.set_labelling(Peregrine::Graph::LABELLED);
            std::vector<uint32_t> ip_labeling_key = Peregrine::gen_unique_labeling_key(ip, unlabeled_patterns, unlabeled_analyzed_patterns);
            infreq_candidates_labeling_key.insert(ip_labeling_key);
        }
    }

    for (const auto &fp_labeling_key : freq_candidate_labeling_key)
    {
        if (infreq_candidates_labeling_key.find(fp_labeling_key) == infreq_candidates_labeling_key.end())
        {
            uint32_t unlabeled_pattern_idx = fp_labeling_key.back();
            std::vector<uint32_t> labels_arr = fp_labeling_key;
            labels_arr.pop_back();
            candidate_patterns.push_back(Peregrine::SmallGraph(unlabeled_patterns[unlabeled_pattern_idx], labels_arr));
        }
    }

    printf("candidate_patterns size: %lu\n", candidate_patterns.size());
}

// TODO: use labeling key but not pattern for less memory consumption
void extend_candidate_patterns_backtrack(std::vector<Peregrine::SmallGraph> &candidate_patterns,
                                         const uint32_t step,
                                         const std::vector<Peregrine::SmallGraph> &freq_patterns,
                                         std::vector<Peregrine::SmallGraph> &unlabeled_patterns,
                                         std::vector<Peregrine::AnalyzedPattern> &unlabeled_analyzed_patterns,
                                         const bool extension_strategy,
                                         const std::unordered_set<uint64_t> &frequent_edges_hash,
                                         const uint32_t batched_size = 10000)
{
    candidate_patterns.clear();

    if (freq_patterns.size() == 0)
    {
        return;
    }

    assert(freq_patterns[0].num_true_edges() >= 1 && "Backtrack only works for pattern size > 1");

    /* generate size - 1 unlabeled patterns*/
    uint32_t prev_step = step - 1;
    std::vector<Peregrine::SmallGraph> reduced_unlabeled_patterns = Peregrine::PatternGenerator::all(prev_step, false, false);
    std::vector<Peregrine::AnalyzedPattern> reduced_analyzed_patterns(reduced_unlabeled_patterns.size());
    for (size_t i = 0; i < reduced_unlabeled_patterns.size(); i++)
    {
        reduced_unlabeled_patterns[i].set_unlabeled_pattern_idx(i);
        reduced_analyzed_patterns[i] = Peregrine::AnalyzedPattern(reduced_unlabeled_patterns[i]);
    }

    /* generate size - 1 frequent pattern labeling key */
    std::unordered_set<std::vector<uint32_t>> freq_labeling_key;
    uint32_t freq_process_counter = 0;
    std::vector<Peregrine::SmallGraph> batched_freq_patterns;
    while (freq_process_counter < freq_patterns.size())
    {
        batched_freq_patterns.clear();
        for (uint32_t i = 0; i < batched_size && freq_process_counter < freq_patterns.size(); ++i)
        {
            batched_freq_patterns.push_back(freq_patterns[freq_process_counter]);
            freq_process_counter++;
        }

        for (auto &fp : batched_freq_patterns)
        {
            fp.set_labelling(Peregrine::Graph::LABELLED);
            std::vector<uint32_t> fp_labeling_key = Peregrine::gen_unique_labeling_key(fp, reduced_unlabeled_patterns, reduced_analyzed_patterns);
            freq_labeling_key.insert(fp_labeling_key);
        }
    }

    // extend the frequent patterns
    std::unordered_set<std::vector<uint32_t>> extended_freq_labeling_key;
    batched_freq_patterns.clear();
    freq_process_counter = 0;
    while (freq_process_counter < freq_patterns.size())
    {
        batched_freq_patterns.clear();
        for (uint32_t i = 0; i < batched_size && freq_process_counter < freq_patterns.size(); ++i)
        {
            batched_freq_patterns.push_back(freq_patterns[freq_process_counter]);
            freq_process_counter++;
        }

        printf("batched input freq_patterns size: %lu\n", batched_freq_patterns.size());

        std::vector<Peregrine::SmallGraph> extended_freq_patterns = Peregrine::PatternGenerator::extend(batched_freq_patterns, extension_strategy, false, frequent_edges_hash);

        // different number of patterns in extended_freq_patterns and batched_freq_patterns due to the label range extraction in extend function
        // printf("extended_freq_patterns size: %lu\n", extended_freq_patterns.size());
        uint32_t prof_batch_cand_size = 0;

        for (auto &fp : extended_freq_patterns)
        {
            fp.set_labelling(Peregrine::Graph::LABELLED);
            std::vector<uint32_t> fp_labeling_key = Peregrine::gen_unique_labeling_key(fp, unlabeled_patterns, unlabeled_analyzed_patterns);

            if (extended_freq_labeling_key.find(fp_labeling_key) == extended_freq_labeling_key.end())
            {
                // new unique pattern not in the extended_freq_labeling_key
                bool is_frequent = true;

                std::vector<std::vector<uint32_t>> reduced_labeling_key = fp.gen_componment_subgraph_labeling_keys(reduced_unlabeled_patterns, reduced_analyzed_patterns);
                for (auto &rlk : reduced_labeling_key)
                {
                    if (freq_labeling_key.find(rlk) == freq_labeling_key.end())
                    {
                        is_frequent = false;
                        break;
                    }
                }

                if (is_frequent)
                {
                    extended_freq_labeling_key.insert(fp_labeling_key);
                    uint32_t unlabeled_pattern_idx = fp_labeling_key.back();
                    std::vector<uint32_t> labels_arr = fp_labeling_key;
                    labels_arr.pop_back();
                    candidate_patterns.push_back(Peregrine::SmallGraph(unlabeled_patterns[unlabeled_pattern_idx], labels_arr));
                    prof_batch_cand_size++;
                }
            }
        }

        print_proc_mem("proc_mem after batch extension - ");
        printf("batched output candidate_patterns size: %u\n", prof_batch_cand_size);
    }

    printf("candidate_patterns size: %lu\n", candidate_patterns.size());
}

// TODO: use a global context for the unlabeled_patterns and unlabeled_analyzed_patterns
// Updated function to process frequent patterns from a file
void extend_candidate_patterns_backtrack_ooc(const std::string &candidate_patterns_filename,
                                             const std::string &freq_patterns_filename,
                                             const uint32_t step,
                                             std::vector<Peregrine::SmallGraph> &unlabeled_patterns,
                                             std::vector<Peregrine::AnalyzedPattern> &unlabeled_analyzed_patterns,
                                             const bool extension_strategy,
                                             const std::unordered_set<uint64_t> &frequent_edges_hash,
                                             uint32_t batched_size = 10000)
{
    if (step == 1)
    {
        return;
    }

    assert(step > 1 && "Backtrack only works for step > 1");

    /* generate size - 1 unlabeled patterns*/
    uint32_t prev_step = step - 1;
    std::vector<Peregrine::SmallGraph> reduced_unlabeled_patterns = Peregrine::PatternGenerator::all(prev_step, false, false);
    std::vector<Peregrine::AnalyzedPattern> reduced_analyzed_patterns(reduced_unlabeled_patterns.size());
    for (size_t i = 0; i < reduced_unlabeled_patterns.size(); i++)
    {
        reduced_unlabeled_patterns[i].set_unlabeled_pattern_idx(i);
        reduced_analyzed_patterns[i] = Peregrine::AnalyzedPattern(reduced_unlabeled_patterns[i]);
    }

    /* generate size - 1 frequent pattern labeling key */
    std::ifstream in_file(freq_patterns_filename);
    if (!in_file)
    {
        throw std::runtime_error("Error: Cannot open file for reading: " + freq_patterns_filename);
    }

    // printf("in_file opened\n");

    std::vector<std::vector<uint32_t>> freq_labeling_key;
    if (!load_frequent_pattern_labeling_keys(freq_labeling_key, in_file))
    {
        throw std::runtime_error("Error: Cannot read frequent pattern labeling keys from file: " + freq_patterns_filename);
    }
    std::unordered_set<std::vector<uint32_t>> freq_labeling_key_set(freq_labeling_key.begin(), freq_labeling_key.end());
    in_file.close();

    printf("freq_labeling_key size: %lu\n", freq_labeling_key.size());

    /* generate size frequent pattern labeling key */
    uint32_t cand_pattern_size = 0;
    std::ofstream out_file(candidate_patterns_filename);
    if (!out_file)
    {
        throw std::runtime_error("Error: Cannot open file for writing: " + candidate_patterns_filename);
    }
    init_store_frequent_patterns_batched(out_file);

    uint32_t freq_process_counter = 0;
    std::unordered_set<std::vector<uint32_t>> extended_freq_labeling_key_set;
    while (freq_process_counter < freq_labeling_key.size())
    {
        std::vector<Peregrine::SmallGraph> batched_freq_patterns;
        for (uint32_t i = 0; i < batched_size && freq_process_counter < freq_labeling_key.size(); ++i)
        {
            std::vector<uint32_t> labels = freq_labeling_key[freq_process_counter];
            uint32_t unlabeled_pattern_idx = labels.back();
            labels.pop_back();
            // TODO: a check is missing here for the unlabeled pattern size and the labeling key pattern size
            batched_freq_patterns.push_back(Peregrine::SmallGraph(reduced_unlabeled_patterns[unlabeled_pattern_idx], labels));
            freq_process_counter++;
        }

        printf("batched input freq_patterns size: %lu\n", batched_freq_patterns.size());

        std::vector<Peregrine::SmallGraph> extended_freq_patterns = Peregrine::PatternGenerator::extend(batched_freq_patterns, extension_strategy, false, frequent_edges_hash);

        uint32_t prof_batch_cand_size = 0;
        std::vector<std::vector<uint32_t>> extended_freq_labeling_key;
        for (auto &fp : extended_freq_patterns)
        {
            fp.set_labelling(Peregrine::Graph::LABELLED);
            std::vector<uint32_t> fp_labeling_key = Peregrine::gen_unique_labeling_key(fp, unlabeled_patterns, unlabeled_analyzed_patterns);

            if (extended_freq_labeling_key_set.find(fp_labeling_key) == extended_freq_labeling_key_set.end())
            {
                // new unique pattern not in the extended_freq_labeling_key
                bool is_frequent = true;

                std::vector<std::vector<uint32_t>> reduced_labeling_key = fp.gen_componment_subgraph_labeling_keys(reduced_unlabeled_patterns, reduced_analyzed_patterns);
                for (auto &rlk : reduced_labeling_key)
                {
                    if (freq_labeling_key_set.find(rlk) == freq_labeling_key_set.end())
                    {
                        is_frequent = false;
                        break;
                    }
                }

                if (is_frequent)
                {

                    // printf("extended_freq_labeling_key: %s\n", utils::vec_to_string(fp_labeling_key).c_str());
                    extended_freq_labeling_key_set.insert(fp_labeling_key);
                    extended_freq_labeling_key.push_back(fp_labeling_key);
                    prof_batch_cand_size++;
                }
            }
        }

        print_proc_mem("proc_mem after batch extension - ");
        printf("batched output candidate_patterns size: %u\n", prof_batch_cand_size);

        cand_pattern_size += extended_freq_labeling_key.size();
        store_frequent_patterns_labeling_key_batched(extended_freq_labeling_key, out_file);
    }
    done_store_frequent_patterns_batched(cand_pattern_size, out_file);
    out_file.close();

    printf("Candidate patterns size: %u\n", cand_pattern_size);
}

void extend_candidate_patterns_backtrack_ooc_sql(sqlite3 *db,
                                                 std::string &cand_pattern_table_name,
                                                 std::string &freq_pattern_table_name,
                                                 const uint32_t step,
                                                 std::vector<Peregrine::SmallGraph> &unlabeled_patterns,
                                                 std::vector<Peregrine::AnalyzedPattern> &unlabeled_analyzed_patterns,
                                                 const bool extension_strategy,
                                                 const std::unordered_set<uint64_t> &frequent_edges_hash,
                                                 uint32_t batched_size = 10000)
{
    if (step == 1)
    {
        return;
    }

    assert(step > 1 && "Backtrack only works for step > 1");

    clear_table_db(db, cand_pattern_table_name);

    /* generate size - 1 unlabeled patterns*/
    uint32_t prev_step = step - 1;
    std::vector<Peregrine::SmallGraph> reduced_unlabeled_patterns = Peregrine::PatternGenerator::all(prev_step, false, false);
    std::vector<Peregrine::AnalyzedPattern> reduced_analyzed_patterns(reduced_unlabeled_patterns.size());
    for (size_t i = 0; i < reduced_unlabeled_patterns.size(); i++)
    {
        reduced_unlabeled_patterns[i].set_unlabeled_pattern_idx(i);
        reduced_analyzed_patterns[i] = Peregrine::AnalyzedPattern(reduced_unlabeled_patterns[i]);
    }

    uint32_t freq_process_counter = 0;
    uint32_t total_freq_patterns = read_table_length_db(db, freq_pattern_table_name);

    printf("Total frequent patterns: %u\n", total_freq_patterns);

    while (freq_process_counter < total_freq_patterns)
    {
        std::vector<Peregrine::SmallGraph> batched_freq_patterns;
        read_labeling_keys_to_patterns_db(batched_freq_patterns,
                                          reduced_unlabeled_patterns,
                                          db,
                                          freq_pattern_table_name,
                                          freq_process_counter,
                                          batched_size);

        freq_process_counter += batched_freq_patterns.size();

        std::vector<Peregrine::SmallGraph> extended_freq_patterns = Peregrine::PatternGenerator::extend(batched_freq_patterns, extension_strategy, false, frequent_edges_hash);

        uint32_t prof_batch_cand_size = 0;

        for (auto &fp : extended_freq_patterns)
        {
            fp.set_labelling(Peregrine::Graph::LABELLED);
            std::vector<uint32_t> fp_labeling_key = Peregrine::gen_unique_labeling_key(fp, unlabeled_patterns, unlabeled_analyzed_patterns);

            if (!is_labeling_key_present_db(db, cand_pattern_table_name, fp_labeling_key))
            {
                // new unique pattern not in the extended_freq_labeling_key
                bool is_frequent = true;

                std::vector<std::vector<uint32_t>> reduced_labeling_key = fp.gen_componment_subgraph_labeling_keys(reduced_unlabeled_patterns, reduced_analyzed_patterns);
                for (auto &rlk : reduced_labeling_key)
                {
                    if (!is_labeling_key_present_db(db, freq_pattern_table_name, rlk))
                    {
                        is_frequent = false;
                        break;
                    }
                }

                if (is_frequent)
                {
                    std::vector<std::vector<uint32_t>> labeling_keys;
                    labeling_keys.push_back(fp_labeling_key);
                    insert_labeling_keys_db(db, cand_pattern_table_name, labeling_keys);
                    prof_batch_cand_size++;
                }
            }
        }

        print_proc_mem("proc_mem after batch extension - ");
        printf("batched output candidate_patterns size: %u\n", prof_batch_cand_size);
    }

    uint32_t cand_pattern_size = read_table_length_db(db, cand_pattern_table_name);
    printf("Candidate patterns size: %u\n", cand_pattern_size);
}

void extend_candidate_patterns_backtrack_ooc_folder(std::string cand_pattern_folder,
                                                    std::string freq_pattern_folder,
                                                    const uint32_t step,
                                                    std::vector<Peregrine::SmallGraph> &unlabeled_patterns,
                                                    std::vector<Peregrine::AnalyzedPattern> &unlabeled_analyzed_patterns,
                                                    const bool extension_strategy,
                                                    const std::unordered_set<uint64_t> &frequent_edges_hash,
                                                    Peregrine::DataGraph &data_graph,
                                                    uint32_t batched_size = 10000)
{
    if (step == 1)
    {
        return;
    }

    assert(step > 1 && "Backtrack only works for step > 1");

    clear_pattern_folder(cand_pattern_folder);

    /* generate size - 1 unlabeled patterns*/
    uint32_t prev_step = step - 1;
    std::vector<Peregrine::SmallGraph> reduced_unlabeled_patterns = Peregrine::PatternGenerator::all(prev_step, false, false);
    std::vector<Peregrine::AnalyzedPattern> reduced_analyzed_patterns(reduced_unlabeled_patterns.size());
    for (size_t i = 0; i < reduced_unlabeled_patterns.size(); i++)
    {
        reduced_unlabeled_patterns[i].set_unlabeled_pattern_idx(i);
        reduced_analyzed_patterns[i] = Peregrine::AnalyzedPattern(reduced_unlabeled_patterns[i]);
    }

    uint32_t freq_process_counter = 0;
    uint32_t total_freq_patterns = count_pattern_folder(freq_pattern_folder);

    printf("Total frequent patterns: %u\n", total_freq_patterns);

    std::filesystem::directory_iterator dir_iter(freq_pattern_folder);
    std::filesystem::directory_iterator end_iter;

    while (freq_process_counter < total_freq_patterns)
    {
        std::vector<Peregrine::SmallGraph> batched_freq_patterns;
        std::vector<std::vector<uint32_t>> batched_freq_labeling_keys;
        read_labeling_keys_to_patterns_folder(batched_freq_patterns,
                                              reduced_unlabeled_patterns,
                                              dir_iter,
                                              end_iter,
                                              batched_size);

        freq_process_counter += batched_freq_patterns.size();

        std::vector<Peregrine::SmallGraph> extended_freq_patterns = Peregrine::PatternGenerator::extend(batched_freq_patterns, extension_strategy, false, frequent_edges_hash);

        uint32_t prof_batch_cand_size = 0;

        for (auto &fp : extended_freq_patterns)
        {
            fp.set_labelling(Peregrine::Graph::LABELLED);
            std::vector<uint32_t> fp_labeling_key = Peregrine::gen_unique_labeling_key(fp, unlabeled_patterns, unlabeled_analyzed_patterns);

            if (!is_labeling_key_exists_folder(cand_pattern_folder, fp_labeling_key))
            {
                // new unique pattern not in the extended_freq_labeling_key
                bool is_frequent = true;

                std::vector<std::vector<uint32_t>> reduced_labeling_key = fp.gen_componment_subgraph_labeling_keys(reduced_unlabeled_patterns, reduced_analyzed_patterns);
                for (auto &rlk : reduced_labeling_key)
                {
                    if (!is_labeling_key_exists_folder(freq_pattern_folder, rlk))
                    {
                        is_frequent = false;
                        break;
                    }
                }

                if (is_frequent)
                {
                    std::vector<std::vector<uint32_t>> labeling_keys;
                    labeling_keys.push_back(fp_labeling_key);
                    store_labeling_keys_folder(cand_pattern_folder, labeling_keys);
                    prof_batch_cand_size++;
                }
            }
        }

        print_proc_mem("proc_mem after batch extension - ");
        printf("VMRSS KB: %lu\n", get_proc_vmrss_kb());
        printf("dg KB: %lu\n", data_graph.get_estimate_memory_usage() / 1024);
        printf("VMRSS without base: %lu\n", get_proc_vmrss_kb() - data_graph.get_estimate_memory_usage() / 1024);
        printf("batched output candidate_patterns size: %u\n", prof_batch_cand_size);
    }

    uint32_t cand_pattern_size = count_pattern_folder(cand_pattern_folder);
    printf("Candidate patterns size: %u\n", cand_pattern_size);
}

void gen_all_candidate_labeling(std::unordered_map<std::vector<uint32_t>, std::vector<uint32_t>> &candidate_perm_map, std::unordered_map<std::vector<uint32_t>, Peregrine::AnalyzedPattern> &candidate_pattern_labeling_map, std::vector<Peregrine::SmallGraph> &candidate_patterns, std::vector<Peregrine::SmallGraph> &unlabeled_patterns)
{
    candidate_perm_map.clear();
    candidate_pattern_labeling_map.clear();

    // populate the canonical labeling for candidate patterns
    for (auto &cp : candidate_patterns)
    {
        uint32_t unlabeled_pattern_idx = INVALID32;
        for (uint32_t i = 0; i < unlabeled_patterns.size(); ++i)
        {
            // INFO_PRINT("cp: %s, hash: %lu\n", cp.to_string().c_str(), cp.unlabeled_bliss_hash());
            // INFO_PRINT("patterns[%u]: %s, hash: %lu\n", i, patterns[i].to_string().c_str(), patterns[i].unlabeled_bliss_hash());
            if (cp.unlabeled_bliss_hash() == unlabeled_patterns[i].unlabeled_bliss_hash())
            {
                unlabeled_pattern_idx = i;
                break;
            }
        }

        assert(unlabeled_pattern_idx != INVALID32 && "Candidate pattern not found in the unlabeled patterns");
        assert(unlabeled_pattern_idx == unlabeled_patterns[unlabeled_pattern_idx].get_unlabeled_pattern_idx());

        Peregrine::SmallGraph template_pattern = Peregrine::SmallGraph(unlabeled_patterns[unlabeled_pattern_idx], std::vector<uint32_t>(unlabeled_patterns[unlabeled_pattern_idx].num_vertices(), 0));
        template_pattern.set_labelling(Peregrine::Graph::LABELLED);

        std::vector<uint32_t> isomorphic_labeling(template_pattern.num_vertices());
        template_pattern.generate_labeling_from_isomorphic_structure(cp, isomorphic_labeling);

        Peregrine::AnalyzedPattern ap_tp(template_pattern);
        auto result = ap_tp.get_canonical_labeling_and_vseq(isomorphic_labeling, std::vector<uint32_t>(cp.num_vertices()));

        Peregrine::SmallGraph current(template_pattern, result.first);
        Peregrine::AnalyzedPattern current_ap(current);
        // INFO_PRINT("Current graph: %s\n", current.to_string().c_str());

        // get all the automorphism mappings
        std::vector<std::vector<uint32_t>> ap_tp_aut_unlabeled_mappings = ap_tp.get_aut_unlabeled_mappings();
        std::vector<uint32_t> ap_tp_aut_sorted_v = ap_tp.get_aut_sorted_v();

        // INFO_PRINT("ap_tp_aut_sorted_v %s\n", utils::vec_to_string(ap_tp_aut_sorted_v).c_str());

        // print each one of them
        for (std::vector<uint32_t> mapping : ap_tp_aut_unlabeled_mappings)
        {
            // INFO_PRINT("mapping: %s\n", utils::vec_to_string(mapping).c_str());
            std::vector<uint32_t> tmp_mapped_labels(template_pattern.num_vertices());
            std::vector<uint32_t> perm(template_pattern.num_vertices());
            for (size_t i = 0; i < template_pattern.num_vertices(); i++)
            {
                perm[i] = ap_tp_aut_sorted_v[mapping[i]];
                tmp_mapped_labels[i] = result.first[perm[i]];
            }

            tmp_mapped_labels.push_back(unlabeled_pattern_idx);

            candidate_perm_map[tmp_mapped_labels] = current.get_inverse_permutation(perm);

            // INFO_PRINT("result.first: %s\n", utils::vec_to_string(result.first).c_str());
            // INFO_PRINT("perm: %s\n", utils::vec_to_string(perm).c_str());
            // INFO_PRINT("tmp_mapped_labels: %s\n", utils::vec_to_string(tmp_mapped_labels).c_str());
        }

        // INFO_PRINT("result.first: %s\n", utils::vec_to_string(result.first).c_str());

        std::vector<uint32_t> labeling_key = result.first;

        // print labels
        // INFO_PRINT("labeling key: %s\n", utils::vec_to_string(labeling_key).c_str());

        labeling_key.push_back(unlabeled_pattern_idx);

        // generate the analyzed pattern from canonical labeling
        candidate_pattern_labeling_map[labeling_key] = current_ap;
    }
}

void gen_all_candidate_labeling_from_keys(std::unordered_map<std::vector<uint32_t>, std::vector<uint32_t>> &candidate_perm_map, std::unordered_map<std::vector<uint32_t>, Peregrine::AnalyzedPattern> &candidate_pattern_labeling_map, std::vector<std::vector<uint32_t>> &candidate_patterns_labeling_keys, std::vector<Peregrine::SmallGraph> &unlabeled_patterns)
{
    candidate_perm_map.clear();
    candidate_pattern_labeling_map.clear();

    // populate the canonical labeling for candidate patterns
    for (uint32_t i = 0; i < candidate_patterns_labeling_keys.size(); ++i)
    {
        auto &cp_labeling_key = candidate_patterns_labeling_keys[i];
        uint32_t unlabeled_pattern_idx = cp_labeling_key.back();

        Peregrine::SmallGraph template_pattern = Peregrine::SmallGraph(unlabeled_patterns[unlabeled_pattern_idx], std::vector<uint32_t>(unlabeled_patterns[unlabeled_pattern_idx].num_vertices(), 0));
        template_pattern.set_labelling(Peregrine::Graph::LABELLED);

        std::vector<uint32_t> canonical_labeling = cp_labeling_key;
        canonical_labeling.pop_back();

        // get all the automorphism mappings
        Peregrine::AnalyzedPattern ap_tp(template_pattern);
        std::vector<std::vector<uint32_t>> ap_tp_aut_unlabeled_mappings = ap_tp.get_aut_unlabeled_mappings();
        std::vector<uint32_t> ap_tp_aut_sorted_v = ap_tp.get_aut_sorted_v();

        // get all possible isomorphic labeling mapping and store the val as the inverse permutation to get back to canonical labeling
        for (std::vector<uint32_t> mapping : ap_tp_aut_unlabeled_mappings)
        {
            std::vector<uint32_t> tmp_mapped_labels(template_pattern.num_vertices());
            std::vector<uint32_t> perm(template_pattern.num_vertices());
            for (size_t i = 0; i < template_pattern.num_vertices(); i++)
            {
                perm[i] = ap_tp_aut_sorted_v[mapping[i]];
                tmp_mapped_labels[i] = canonical_labeling[perm[i]];
            }

            tmp_mapped_labels.push_back(unlabeled_pattern_idx);
            candidate_perm_map[tmp_mapped_labels] = get_inverse_permutation(perm);
        }

        // generate the analyzed pattern from canonical labeling
        candidate_pattern_labeling_map[cp_labeling_key] = Peregrine::AnalyzedPattern(Peregrine::SmallGraph(template_pattern, canonical_labeling));
    }
}
