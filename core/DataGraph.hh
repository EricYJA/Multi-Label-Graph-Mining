#ifndef BUFFER_HH
#define BUFFER_HH

#include <vector>
#include <string>
#include <unordered_map>
#include <map>
#include <list>
#include <unordered_set>
#include <stdint.h> // uint32_t

#include "Graph.hh"
#include "DataConverter.hh"

#include "roaring/roaring.hh"

namespace Peregrine
{

  struct adjlist
  {
    adjlist() : length(0), ptr(nullptr) {}
    adjlist(uint32_t l, uint32_t *p) : length(l), ptr(p) {}
    uint32_t length;
    uint32_t *ptr;
  };

  class DataGraph
  {
  public:
    DataGraph(const std::string &data_graph_path);
    DataGraph(const std::string &path_str, bool is_multi_valued);
    DataGraph(const SmallGraph &p);
    DataGraph(DataGraph &&other);
    DataGraph(DataGraph &) = delete;

    void set_rbi(const AnalyzedPattern &rbi);
    void set_known_labels(const std::vector<SmallGraph> &patterns);
    void set_known_labels(const std::vector<uint32_t> &labels);
    bool known_label(const uint32_t label) const;

    const std::vector<uint32_t> &get_upper_bounds(uint32_t v) const;
    const std::vector<uint32_t> &get_lower_bounds(uint32_t v) const;
    const adjlist &get_adj(uint32_t v) const;
    uint32_t get_vgs_count() const;
    uint32_t get_vertex_count() const;
    uint64_t get_edge_count() const;
    const SmallGraph &get_vgs(unsigned fi) const;
    const SmallGraph &get_pattern() const;
    const std::vector<std::vector<uint32_t>> &get_qs(unsigned fi) const;
    uint32_t vmap_at(unsigned fi, uint32_t v, unsigned qsi) const;
    uint32_t label(uint32_t dv) const;
    std::vector<uint32_t> all_labels(uint32_t dv);
    const std::vector<uint32_t> &get_qo(uint32_t fi) const;
    uint32_t original_id(uint32_t v) const;
    const std::pair<uint32_t, uint32_t> &get_label_range() const;
    uint32_t get_estimate_memory_usage() const;

    void update_label_partition_info(uint32_t fsm_k)
    {
      uint64_t memory = getAvailableMemoryLinux(); // in Bytes

      // Eric: TEST: test with 10GB available memory
      memory = uint64_t(10) * uint64_t(1024) * uint64_t(1024) * uint64_t(1024);

      // show the available memory in GB
      INFO_PRINT("Available memory: %lu GB\n", memory / (1024 * 1024 * 1024));

      uint32_t bitmap_size = getBitmapSize();

      uint64_t max_bitmap_count_in_memory = memory / (bitmap_size * fsm_k); // max number of mni tables in memory

      m_label_set_size = pow(max_bitmap_count_in_memory, 1.0 / fsm_k);

      //Eric: TEST: test with label set size 5
      m_label_set_size = 5;

      m_num_label_set = ((label_range.second - label_range.first) / m_label_set_size);
      if ((label_range.second - label_range.first) % m_label_set_size != 0)
      {
        // if there are some labels left
        m_num_label_set++;
      }

      INFO_PRINT("Label set size: %u\n", m_label_set_size);
      INFO_PRINT("Number of label sets: %u\n", m_num_label_set);
    }

    /*
    // This gets the total physical memory in the system
    // debate on whether this is the right way to do the estimation

    #include <unistd.h>

    unsigned long long getTotalSystemMemory()
    {
        long pages = sysconf(_SC_PHYS_PAGES);
        long page_size = sysconf(_SC_PAGE_SIZE);
        return pages * page_size;
    }
    */


    std::vector<std::vector<uint32_t>> gen_current_label_set_permutation(const SmallGraph &p) {
      std::vector<std::vector<uint32_t>> label_set_permutation;
      
      uint32_t num_v = p.num_vertices();

      std::vector<uint32_t> current(num_v, 0);

      //TODO: break the symmetry here
      while (true) {
          // Add the current combination to the result
          label_set_permutation.push_back(current);

          // Generate the next combination
          uint32_t i = 0;
          while (i < num_v) {
              current[i]++;
              if (current[i] < m_num_label_set) {
                  break; // No carry-over, so we can stop
              }
              current[i] = 0; // Reset this element and carry over to the next
              i++;
          }

          // If we've reset all elements, we're done
          if (i == num_v) {
              break;
          }
      }

      return label_set_permutation;
    }

    std::pair<uint32_t, uint32_t> get_label_set_range(uint32_t label_set_idx) const
    {
      uint32_t start = label_range.first + label_set_idx * m_label_set_size;
      uint32_t end = start + m_label_set_size;
      return std::make_pair(start, end);
    }

    void generate_label_sets(uint32_t support_threshold, uint32_t num_label_sets);
    std::vector<uint32_t> all_label_sets(uint32_t dv);
    void extend_label_sets_to_hash(Peregrine::SmallGraph &p, std::unordered_set<uint64_t> &cand_hashes);

    void print_current_label_sets() {
      INFO_PRINT("m_label_sets: \n");
      for (uint32_t i = 0; i < m_label_sets.size(); ++i)
      {
        printf("Label set %d - %d : ", i, m_label_sets[i].size());
        for (uint32_t label : m_label_sets[i])
        {
          printf("%d ", label);
        }
        printf("\n");
      }
    }

    AnalyzedPattern rbi;
    uint32_t new_label;

  private:
    void from_smallgraph(const SmallGraph &p);

    uint64_t getAvailableMemoryLinux()
    {
      std::ifstream meminfo("/proc/meminfo");
      std::string line;
      uint64_t availableMemory = 0;

      while (std::getline(meminfo, line))
      {
        if (line.find("MemAvailable:") == 0)
        {
          // Remove the label "MemAvailable:" and trim spaces
          uint64_t pos = line.find_first_of("0123456789");
          availableMemory = std::stoul(line.substr(pos)) * 1024; // Convert from KB to bytes
          break;
        }
      }

      return availableMemory;
    }

    uint32_t getBitmapSize()
    {
      Roaring r;
      for (uint32_t i = 0; i < vertex_count; ++i)
      {
        r.add(i);
      }
      return r.getSizeInBytes();
    }

    uint32_t vertex_count;
    uint64_t edge_count;
    unsigned forest_count;
    bool labelled_graph = false;
    bool m_is_multi_valued = false;
    std::unique_ptr<uint32_t[]> labels; // make this a CSR structure to store all labels
    std::pair<uint32_t, uint32_t> label_range;
    std::unique_ptr<uint32_t[]> ids;             // original id
    std::unique_ptr<adjlist[]> data_graph;       // adjacency list // TODO: maybe we could mask inactive edges
    std::unique_ptr<uint32_t[]> graph_in_memory; // intermediate storage for data_graph
    std::unordered_set<uint32_t> known_labels;

    // TODO: maybe we could mask inactive labels
    std::unique_ptr<uint32_t[]> m_label_set_ids;
    std::vector<std::unordered_set<uint32_t>> m_label_sets;
    std::vector<uint32_t> m_labels_mapping;
  };
}

#endif
