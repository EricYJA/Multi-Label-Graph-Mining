#ifndef BUFFER_HH
#define BUFFER_HH

#include <vector>
#include <string>
#include <unordered_map>
#include <map>
#include <list>
#include <unordered_set>
#include <stdint.h> // uint32_t
#include <span>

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
    std::span<uint32_t> all_labels_span(uint32_t dv);
    std::vector<uint32_t> all_labels_valid_status(uint32_t dv);
    std::span<uint32_t> all_labels_valid_status_span(uint32_t dv);

    const std::vector<uint32_t> &get_qo(uint32_t fi) const;
    uint32_t original_id(uint32_t v) const;
    const std::pair<uint32_t, uint32_t> &get_label_range() const;
    uint64_t get_estimate_memory_usage() const;

    void update_label_partition_info()
    {
      uint32_t fsm_k = 3;

      uint64_t memory = getAvailableMemoryLinux(); // in Bytes

      INFO_PRINT("Available memory: %lu GB\n", memory / (1024 * 1024 * 1024));

      // Eric: TEST: test with 10GB available memory
      memory = uint64_t(128) * uint64_t(1024) * uint64_t(1024) * uint64_t(1024);

      // show the available memory in GB
      INFO_PRINT("Constrained memory: %lu GB\n", memory / (1024 * 1024 * 1024));

      uint32_t bitmap_size = getBitmapSize();

      uint64_t max_MNI_count_in_memory = memory / (bitmap_size * fsm_k); // max number of mni tables in memory

      INFO_PRINT("Max MNI count in memory: %lu\n", max_MNI_count_in_memory);

      // let n be max_labels
      // (n P 3 + n) * 3 == max_MNI_count_in_memory
      // C here means combination
      // specifically for fsm_k = 3
      // n P 3 = n * (n - 1) * (n - 2) / 6

      auto approximateN = [&](double x)
      {
        // Internal function f(n) = 3( (n(n-1)(n-2))/6 + n ) - x
        // which simplifies to f(n) = 0.5*n^3 - 1.5*n^2 + 4*n - x
        auto f = [&](double n)
        {
          return 0.5 * n * n * n - 1.5 * n * n + 4.0 * n - x;
        };

        // Simple binary search on [0, 1e9] to find n where f(n) ~ 0
        double left = 0.0;
        double right = 1e9;
        for (int i = 0; i < 200; i++)
        {
          double mid = (left + right) / 2.0;
          if (f(mid) < 0.0)
          {
            left = mid;
          }
          else
          {
            right = mid;
          }
        }

        // Return the midpoint as the approximate solution
        return (left + right) / 2.0;
      };

      uint64_t n = uint64_t(approximateN(double(max_MNI_count_in_memory)));

      INFO_PRINT("Approximate max labels per vertex: %lu\n", n);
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

    void generate_label_sets(uint32_t support_threshold, uint32_t num_label_sets);
    std::unordered_set<uint32_t> &get_label_set(uint32_t set_id);
    std::vector<uint32_t> all_label_sets(uint32_t dv);
    std::pair<uint32_t *, size_t> all_label_sets_ptr(uint32_t dv);
    std::span<uint32_t> all_label_sets_span(uint32_t dv);
    std::vector<uint32_t> valid_label_sets(uint32_t dv);
    void extend_label_sets_to_candidate_pattern_hash(Peregrine::SmallGraph &p, std::unordered_set<uint64_t> &cand_hashes);
    void extend_label_sets_to_candidate_labeling_map(Peregrine::SmallGraph &p, Peregrine::SmallGraph &template_p, std::unordered_map<std::vector<uint32_t>, Peregrine::AnalyzedPattern> &candidate_pattern_labeling_map);

    void set_label_set_valid(uint32_t dv, uint32_t set_idx, uint32_t step);
    std::vector<uint32_t> all_label_sets_valid_status(uint32_t dv);
    std::span<uint32_t> all_label_sets_valid_status_span(uint32_t dv);
    void reset_all_valid_label_sets();
    void update_valid_actual_labels_from_valid_label_sets(uint32_t step);

    void disconnect_vertex(uint32_t vertex_id);

    uint32_t get_max_label_per_vertex() {
      return m_max_label_per_vertex;
    }

    uint32_t gen_max_label_freq();
    uint32_t get_max_label_freq() const;

    uint32_t get_max_degree() const
    {
      return m_max_degree;
    }

    void print_current_label_sets()
    {
      INFO_PRINT("m_label_sets: \n");
      for (uint32_t i = 0; i < m_label_sets.size(); ++i)
      {
        printf("Label set %d - %ld : ", i, m_label_sets[i].size());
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

    adjlist &get_adj_mod(uint32_t v)
    {
      return data_graph[v - 1];
    }

    uint32_t vertex_count;
    uint64_t edge_count;
    unsigned forest_count;
    uint32_t m_max_degree;
    uint32_t m_max_label_per_vertex;
    bool labelled_graph = false;
    bool m_is_multi_valued = false;
    std::unique_ptr<uint32_t[]> labels;        // set to the #v * MAX_LABELS
    std::unique_ptr<uint32_t[]> m_labels_size; // the actuall lanbel size
    std::pair<uint32_t, uint32_t> label_range;
    std::unique_ptr<uint32_t[]> ids;             // original id
    std::unique_ptr<adjlist[]> data_graph;       // adjacency list
    std::unique_ptr<uint32_t[]> graph_in_memory; // intermediate storage for data_graph
    std::unordered_set<uint32_t> known_labels;

    // TODO: maybe we could mask inactive labels
    uint32_t m_max_label_freq;
    std::unique_ptr<uint32_t[]> m_label_set_ids;
    std::unique_ptr<uint32_t[]> m_label_set_ids_size;
    std::vector<std::unordered_set<uint32_t>> m_label_sets;
    std::vector<uint32_t> m_labels_mapping;

    std::unique_ptr<uint32_t[]> m_labels_valid;
    std::unique_ptr<uint32_t[]> m_label_set_ids_valid;
  };
}

#endif
