#include <iostream>
#include <memory>

#include <string>
#include <cstring>
#include <algorithm>
#include <unordered_set>

#include <unistd.h>
#include <sys/types.h>
#include <sys/stat.h>

#include <filesystem>

#include "DataGraph.hh"

#include "pattern_hash.hh"

namespace Peregrine
{
  void DataGraph::from_smallgraph(const SmallGraph &pp)
  {
    SmallGraph p(pp);
    graph_in_memory = std::make_unique<uint32_t[]>(2 * p.num_true_edges());
    data_graph = std::make_unique<adjlist[]>(p.num_vertices() + 1);

    uint32_t cursor = 0;
    for (uint32_t v = 1; v <= p.num_vertices(); ++v)
    {
      std::sort(p.true_adj_list.at(v).begin(), p.true_adj_list.at(v).end());

      std::memcpy(&graph_in_memory[cursor], &p.true_adj_list.at(v)[0], p.true_adj_list.at(v).size() * sizeof(uint32_t));
      data_graph[v - 1].ptr = &graph_in_memory[cursor];
      data_graph[v - 1].length = p.true_adj_list.at(v).size();
      cursor += p.true_adj_list.at(v).size();
    }

    vertex_count = p.num_vertices();
    edge_count = p.num_true_edges();

    labels = std::make_unique<uint32_t[]>(vertex_count + 1);
    if (p.labelling == Graph::LABELLED)
    {
      labelled_graph = true;
      for (uint32_t u = 0; u < p.labels.size(); ++u)
      {
        labels[u + 1] = p.labels[u];
      }

      uint32_t min_label = *std::min_element(p.labels.cbegin(), p.labels.cend());
      uint32_t max_label = *std::max_element(p.labels.cbegin(), p.labels.cend());
      label_range = std::make_pair(min_label, max_label);
    }

    ids = std::make_unique<uint32_t[]>(vertex_count + 1);
    std::iota(&ids[0], &ids[vertex_count + 1], 0);
  }

  DataGraph::DataGraph(const SmallGraph &p)
  {
    from_smallgraph(p);
  }

  DataGraph::DataGraph(const std::string &path_str)
  {
    std::filesystem::path data_graph_path(path_str);
    if (std::filesystem::is_directory(data_graph_path))
    {
      std::filesystem::path data_path(data_graph_path / "data.bin");
      if (!std::filesystem::exists(data_path))
      {
        std::cerr << "ERROR: Data graph could not be opened." << std::endl;
        exit(1);
      }

      std::ifstream input_graph(data_path, std::ios::binary);
      input_graph.read(reinterpret_cast<char *>(&vertex_count), sizeof(vertex_count));
      input_graph.read(reinterpret_cast<char *>(&edge_count), sizeof(edge_count));

      uint64_t file_size = std::filesystem::file_size(data_path);
      assert(file_size % 4 == 0);
      uint64_t data_count = file_size / 4;
      // don't count the header (num vertices - 32-bit integer, num edges - 64-bit integer)
      uint64_t body_count = data_count - 3;
      graph_in_memory = std::make_unique<uint32_t[]>(body_count);

      INFO_PRINT("Data graph has %u vertices and %lu edges\n", vertex_count, edge_count);
      INFO_PRINT("Data graph file size: %lu B\n", file_size);
      INFO_PRINT("Data graph body size: %lu B\n", body_count);

      uint64_t curr_read_offset = 0;
      uint64_t read_batch_size = 2147479552;
      while (curr_read_offset / 4 <= body_count)
      {
        input_graph.read(reinterpret_cast<char *>(graph_in_memory.get() + curr_read_offset / 4), std::min(read_batch_size, (body_count) * 4 - curr_read_offset));
        curr_read_offset += read_batch_size;
      }

      data_graph = std::make_unique<adjlist[]>(vertex_count);

      uint32_t cursor = 0;
      for (uint32_t i = 0; i < vertex_count; i++)
      {
        data_graph[i].length = graph_in_memory[cursor];
        data_graph[i].ptr = &graph_in_memory[++cursor];
        cursor += data_graph[i].length;
      }

      labels = std::make_unique<uint32_t[]>(vertex_count + 1);
      std::ifstream labels_file(data_graph_path / "labels.bin", std::ios::binary);
      if (labels_file)
      {
        uint32_t min_label = UINT_MAX;
        uint32_t max_label = 0;
        labelled_graph = true;

        for (uint32_t i = 0; i < vertex_count; ++i)
        {
          uint32_t buf[2];
          labels_file.read(reinterpret_cast<char *>(buf), 2 * sizeof(uint32_t));

          uint32_t v = buf[0];
          uint32_t label = buf[1];
          min_label = std::min(min_label, label);
          max_label = std::max(max_label, label);
          labels[v] = label;
        }

        label_range = {min_label, max_label};
      }

      {
        std::ifstream ids_file(data_graph_path / "ids.bin", std::ios::binary);

        if (!ids_file)
        {
          std::cerr << "WARNING: Could not open ID file for data graph." << std::endl;
        }
        else
        {
          ids = std::make_unique<uint32_t[]>(vertex_count + 1);

          for (uint32_t i = 1; i <= vertex_count; ++i)
          {
            ids_file.read(reinterpret_cast<char *>(&ids[i]), sizeof(uint32_t));
          }
        }
      }
    }
    else if (std::filesystem::is_regular_file(data_graph_path))
    {
      from_smallgraph(path_str);
    }
    else
    {
      std::cerr << "ERROR: Data graph could not be opened." << std::endl;
      exit(1);
    }
  }

  // Main constructor for building multi-labeled data graphs
  DataGraph::DataGraph(const std::string &path_str, bool is_multi_valued)
  {
    if (!is_multi_valued)
    {
      INFO_PRINT("WARNING: Loading single labeled data graph from %s in a multi-labeled constructor\n", path_str.c_str());
    }

    m_is_multi_valued = is_multi_valued;

    std::filesystem::path data_graph_path(path_str);
    if (std::filesystem::is_directory(data_graph_path))
    {
      std::filesystem::path data_path(data_graph_path / "data.bin");
      if (!std::filesystem::exists(data_path))
      {
        std::cerr << "ERROR: Data graph could not be opened: " << data_path << std::endl;
        exit(1);
      }

      std::ifstream input_graph(data_path, std::ios::binary);
      input_graph.read(reinterpret_cast<char *>(&vertex_count), sizeof(vertex_count));
      input_graph.read(reinterpret_cast<char *>(&edge_count), sizeof(edge_count));

      uint64_t file_size = std::filesystem::file_size(data_path);
      assert(file_size % 4 == 0);
      uint64_t data_count = file_size / 4;
      // don't count the header (num vertices - 32-bit integer, num edges - 64-bit integer)
      uint64_t body_count = data_count - 3;
      graph_in_memory = std::make_unique<uint32_t[]>(body_count);

      INFO_PRINT("Data graph has %u vertices and %lu edges\n", vertex_count, edge_count);
      INFO_PRINT("Data graph file size: %lu B\n", file_size);
      INFO_PRINT("Data graph body size: %lu B\n", body_count);

      uint64_t curr_read_offset = 0;
      uint64_t read_batch_size = 2147479552;
      while (curr_read_offset / 4 <= body_count)
      {
        input_graph.read(reinterpret_cast<char *>(graph_in_memory.get() + curr_read_offset / 4), std::min(read_batch_size, (body_count) * 4 - curr_read_offset));
        curr_read_offset += read_batch_size;
      }

      data_graph = std::make_unique<adjlist[]>(vertex_count);

      uint32_t cursor = 0;
      for (uint32_t i = 0; i < vertex_count; i++)
      {
        data_graph[i].length = graph_in_memory[cursor];
        data_graph[i].ptr = &graph_in_memory[++cursor];
        cursor += data_graph[i].length;
      }

      INFO_PRINT("Connectivity data loaded\n");

      labels = std::make_unique<uint32_t[]>((vertex_count + 1) * (MAX_LABELS + 1)); // Allocate space for MAX_LABELS per vertex

      // init the param and set everything to INVALID32
      m_labels_valid = std::make_unique<uint32_t[]>((vertex_count + 1) * (MAX_LABELS + 1)); // Allocate space for MAX_LABELS per vertex
      std::fill(m_labels_valid.get(), m_labels_valid.get() + (vertex_count + 1) * (MAX_LABELS + 1), INVALID32);

      m_labels_size = std::make_unique<uint32_t[]>(vertex_count + 1); // Allocate space for 
      m_max_label_per_vertex = 0;

      std::ifstream labels_file(data_graph_path / "labels.bin", std::ios::binary);
      if (labels_file)
      {
        uint32_t min_label = UINT_MAX;
        uint32_t max_label = 0;
        labelled_graph = true;
        for (uint32_t i = 0; i < vertex_count; ++i)
        {
          // Create a buffer to read vertex ID and MAX_LABELS labels
          uint32_t buf[MAX_LABELS + 1]; // Buffer holds vertex ID + MAX_LABELS labels
          labels_file.read(reinterpret_cast<char *>(buf), (MAX_LABELS + 1) * sizeof(uint32_t));

          uint32_t v = buf[0]; // Vertex ID is the first element in the buffer

          // Loop through the MAX_LABELS labels
          uint32_t label_count = 0;
          for (uint32_t label_idx = 0; label_idx < MAX_LABELS; ++label_idx)
          {
            uint32_t label = buf[label_idx + 1]; // Labels start from buf[1] to buf[MAX_LABELS]

            if (label != INVALID32)
            {
              // only count valid labels
              min_label = std::min(min_label, label);
              max_label = std::max(max_label, label);
              label_count++;
            }

            // Store the label at the appropriate position in the labels array
            // storeregardless of whether the label is valid or not to maintain the correct indexing
            labels[v * MAX_LABELS + label_idx] = label;
          }

          // Store the number of valid labels for the vertex
          m_max_label_per_vertex = std::max(m_max_label_per_vertex, label_count);
          m_labels_size[v] = label_count;
        }
        label_range = std::make_pair(min_label, max_label);
      }

      INFO_PRINT("Labels loaded\n");

      {
        std::ifstream ids_file(data_graph_path / "ids.bin", std::ios::binary);

        if (!ids_file)
        {
          std::cerr << "WARNING: Could not open ID file for data graph." << std::endl;
        }
        else
        {
          ids = std::make_unique<uint32_t[]>(vertex_count + 1);
          for (uint32_t i = 1; i <= vertex_count; ++i)
          {
            ids_file.read(reinterpret_cast<char *>(&ids[i]), sizeof(uint32_t));
          }
        }
      }

      INFO_PRINT("IDs loaded\n");
    }
    else if (std::filesystem::is_regular_file(data_graph_path))
    {
      from_smallgraph(path_str);
    }
    else
    {
      std::cerr << "ERROR: Data graph could not be opened:" << data_graph_path << std::endl;
      exit(1);
    }

    m_max_label_freq = gen_max_label_freq();
    printf("Max label frequency: %u\n", m_max_label_freq);
    
    m_max_degree = 0;
    for (uint32_t i = 0; i < vertex_count; ++i)
    {
      m_max_degree = std::max(m_max_degree, data_graph[i].length);
    }
    printf("Max degree: %u\n", m_max_degree);
  }

  DataGraph::DataGraph(DataGraph &&other)
      : rbi(other.rbi),
        vertex_count(other.vertex_count),
        edge_count(other.edge_count),
        forest_count(other.forest_count),
        labelled_graph(other.labelled_graph),
        labels(std::move(other.labels)),
        label_range(other.label_range),
        ids(std::move(other.ids)),
        data_graph(std::move(other.data_graph)),
        graph_in_memory(std::move(other.graph_in_memory)),
        known_labels(other.known_labels)
  {
    other.vertex_count = 0;
    other.edge_count = 0;
  }

  void DataGraph::set_rbi(const AnalyzedPattern &new_rbi)
  {
    rbi = new_rbi;
    forest_count = rbi.vgs.size();
    if (rbi.labelling_type() == Graph::PARTIALLY_LABELLED)
    {
      new_label = std::distance(rbi.query_graph.labels.cbegin(),
                                std::find(rbi.query_graph.labels.cbegin(),
                                          rbi.query_graph.labels.cend(), static_cast<uint32_t>(-1)));
    }
  }

  void DataGraph::set_known_labels(const std::vector<SmallGraph> &patterns)
  {
    for (const auto &p : patterns)
    {
      known_labels.insert(p.labels.cbegin(), p.labels.cend());
    }
  }

  void DataGraph::set_known_labels(const std::vector<uint32_t> &labels)
  {
    known_labels.insert(labels.cbegin(), labels.cend());
  }

  bool DataGraph::known_label(const uint32_t label) const
  {
    return known_labels.contains(label);
  }

  const std::vector<uint32_t> &DataGraph::get_upper_bounds(uint32_t v) const
  {
    return rbi.upper_bounds[v];
  }

  const std::vector<uint32_t> &DataGraph::get_lower_bounds(uint32_t v) const
  {
    return rbi.lower_bounds[v];
  }

  const std::pair<uint32_t, uint32_t> &DataGraph::get_label_range() const
  {
    return label_range;
  }

  const adjlist &DataGraph::get_adj(uint32_t v) const
  {
    return data_graph[v - 1];
  }

  const SmallGraph &DataGraph::get_vgs(unsigned vgsi) const
  {
    return rbi.vgs[vgsi];
  }

  uint32_t DataGraph::original_id(uint32_t v) const
  {
    return ids[v];
  }

  const SmallGraph &DataGraph::get_pattern() const
  {
    return rbi.query_graph;
  }

  const std::vector<std::vector<uint32_t>> &DataGraph::get_qs(unsigned vgsi) const
  {
    return rbi.qs[vgsi];
  }

  uint32_t DataGraph::label(uint32_t dv) const
  {
    if (m_is_multi_valued)
    {
      return labels[dv * MAX_LABELS];
    }

    return labels[dv];
  }

  std::vector<uint32_t> DataGraph::all_labels(uint32_t dv)
  {
    std::vector<uint32_t> result(&labels[dv * MAX_LABELS], &labels[(dv + 1) * MAX_LABELS]);

    result.erase(std::remove(result.begin(), result.end(), INVALID32), result.end());

    return result;
  }

  std::span<uint32_t> DataGraph::all_labels_span(uint32_t dv)
  {
    assert(m_labels_size[dv] <= MAX_LABELS);
    uint32_t *start = labels.get() + dv * MAX_LABELS;
    uint64_t count = m_labels_size[dv];
    return std::span<uint32_t>(start, count);
  }

  std::vector<uint32_t> DataGraph::all_labels_valid_status(uint32_t dv)
  {
    std::vector<uint32_t> result(&m_labels_valid[dv * MAX_LABELS], &m_labels_valid[(dv + 1) * MAX_LABELS]);

    result.erase(std::remove(result.begin(), result.end(), INVALID32), result.end());

    return result;
  }

  std::span<uint32_t> DataGraph::all_labels_valid_status_span(uint32_t dv)
  {
    assert(m_labels_size[dv] <= MAX_LABELS);
    uint32_t *start = m_labels_valid.get() + dv * MAX_LABELS;
    uint64_t count = m_labels_size[dv];
    return std::span<uint32_t>(start, count);
  }

  std::vector<uint32_t> DataGraph::all_label_sets(uint32_t dv)
  {
    std::vector<uint32_t> result(&m_label_set_ids[dv * MAX_LABELS], &m_label_set_ids[(dv + 1) * MAX_LABELS]);

    result.erase(std::remove(result.begin(), result.end(), INVALID32), result.end());

    return result;
  }

  std::pair<uint32_t *, uint64_t> DataGraph::all_label_sets_ptr(uint32_t dv)
  {
    assert(m_label_set_ids_size[dv] <= MAX_LABELS);

    // Calculate the starting pointer for the given dv
    uint32_t *start = m_label_set_ids.get() + dv * MAX_LABELS;

    uint32_t count = m_label_set_ids_size[dv];

    return std::make_pair(start, count);
  }

  std::span<uint32_t> DataGraph::all_label_sets_span(uint32_t dv)
  {
    assert(m_label_set_ids_size[dv] <= MAX_LABELS);
    uint32_t *start = m_label_set_ids.get() + dv * MAX_LABELS;
    uint64_t count = m_label_set_ids_size[dv];
    return std::span<uint32_t>(start, count);
  }

  void DataGraph::set_label_set_valid(uint32_t dv, uint32_t set_idx, uint32_t step)
  {
    m_label_set_ids_valid[dv * MAX_LABELS + set_idx] = step;
  }

  std::vector<uint32_t> DataGraph::all_label_sets_valid_status(uint32_t dv)
  {
    std::vector<uint32_t> result(&m_label_set_ids_valid[dv * MAX_LABELS], &m_label_set_ids_valid[(dv + 1) * MAX_LABELS]);

    result.erase(std::remove(result.begin(), result.end(), INVALID32), result.end());

    return result;
  }

  std::span<uint32_t> DataGraph::all_label_sets_valid_status_span(uint32_t dv)
  {
    assert(m_label_set_ids_size[dv] <= MAX_LABELS);
    uint32_t *start = m_label_set_ids_valid.get() + dv * MAX_LABELS;
    uint64_t count = m_label_set_ids_size[dv];
    return std::span<uint32_t>(start, count);
  }

  void DataGraph::reset_all_valid_label_sets()
  {
    // only set all the 1s to 0s
    for (uint32_t i = 0; i < (vertex_count + 1) * (MAX_LABELS + 1); ++i)
    {
      if (m_label_set_ids_valid[i] == INVALID32)
      {
        assert(m_label_set_ids_valid[i] == m_label_set_ids[i]);
      }

      if (m_label_set_ids_valid[i] == 1)
      {
        m_label_set_ids_valid[i] = 0;
      }
    }
  }

  std::unordered_set<uint32_t> &DataGraph::get_label_set(uint32_t set_id)
  {
    return m_label_sets[set_id];
  }

  std::vector<uint32_t> DataGraph::valid_label_sets(uint32_t dv)
  {
    std::vector<uint32_t> result(&m_label_set_ids[dv * MAX_LABELS], &m_label_set_ids[(dv + 1) * MAX_LABELS]);

    result.erase(std::remove(result.begin(), result.end(), INVALID32), result.end());

    // remove the element that is the last label set
    result.erase(std::remove(result.begin(), result.end(), m_label_sets.size() - 1), result.end());

    return result;
  }

  uint32_t DataGraph::vmap_at(unsigned vgsi, uint32_t v, unsigned qsi) const
  {
    return rbi.vmap[vgsi][v][qsi];
  }

  const std::vector<uint32_t> &DataGraph::get_qo(uint32_t vgsi) const
  {
    return rbi.qo_book[vgsi];
  }

  uint32_t DataGraph::get_vgs_count() const
  {
    return rbi.vgs.size();
  }

  uint32_t DataGraph::get_vertex_count() const
  {
    return vertex_count;
  }

  uint64_t DataGraph::get_edge_count() const
  {
    return edge_count;
  }

  uint32_t DataGraph::get_max_label_freq() const
  {
    return m_max_label_freq;
  }

  uint64_t DataGraph::get_estimate_memory_usage() const
  {
    // helper to model glibc’s alignment and header per allocation
    auto round_alloc = [](uint64_t req)
    {
      uint64_t ALIGN = 16;  // glibc rounds up to 16 bytes
      uint64_t HEADER = 16; // per-allocation metadata
      uint64_t aligned = ((req + ALIGN - 1) / ALIGN) * ALIGN;
      return aligned + HEADER;
    };

    uint64_t memory_usage = 0;

    // 1. the DataGraph object itself (all direct members, padding, bool flags, etc.)
    memory_usage += sizeof(DataGraph);

    printf("====0 memopry usage %lu\n", memory_usage);

    // 2. dynamic arrays owned by unique_ptrs

    // labels array: vertex_count+1 entries
    if (labels)
    {
      memory_usage += (vertex_count + 1) * sizeof(uint32_t);
    }

    // actual label sizes: same length
    if (m_labels_size)
    {
      memory_usage += (vertex_count + 1) * sizeof(uint32_t);
    }

    // original ids
    if (ids)
    {
      memory_usage += (vertex_count + 1) * sizeof(uint32_t);
    }

    printf("====0 memopry usage %lu\n", memory_usage);

    // adjacency lists: array of adjlist + each neighbor buffer
    if (data_graph)
    {
      uint64_t structs_bytes = (vertex_count + 1) * sizeof(adjlist);
      memory_usage += round_alloc(structs_bytes);

      // 2. For each adjlist, `ptr` points to one contiguous uint32_t[] of length `length`
      for (uint32_t i = 0; i < vertex_count; ++i)
      {
        uint64_t neighbor_bytes = data_graph[i].length * sizeof(uint32_t);
        memory_usage += round_alloc(neighbor_bytes);
      }
    }

    printf("====1 memopry usage %lu\n", memory_usage);

    // flat edge storage
    if (graph_in_memory)
    {
      memory_usage += 2 * edge_count * sizeof(uint32_t);
    }

    // label‐set ids
    if (m_label_set_ids)
    {
      memory_usage += (vertex_count + 1) * (MAX_LABELS + 1) * sizeof(uint32_t);
    }
    // sizes of those label‐set ids
    if (m_label_set_ids_size)
    {
      memory_usage += (vertex_count + 1) * sizeof(uint32_t);
    }

    // valid-label arrays
    if (m_labels_valid)
    {
      memory_usage += (vertex_count + 1) * (MAX_LABELS + 1) * sizeof(uint32_t);
    }
    if (m_label_set_ids_valid)
    {
      memory_usage += (vertex_count + 1) * (MAX_LABELS + 1) * sizeof(uint32_t);
    }

    // 3. known_labels unordered_set: buckets + nodes
    {
      auto &s = known_labels;
      memory_usage += s.bucket_count() * sizeof(void *);                  // bucket array
      memory_usage += s.size() * (sizeof(uint32_t) + 2 * sizeof(void *)); // each node: key + 2 pointers
    }

    printf("====2 memopry usage %lu\n", memory_usage);

    // 4. vector of unordered_sets: the vector object + its buffer + each set inside
    // the vector object itself is sizeof(vector)
    memory_usage += sizeof(m_label_sets);
    // its buffer of unordered_set objects
    memory_usage += m_label_sets.capacity() * sizeof(std::unordered_set<uint32_t>);
    // now each unordered_set inside
    for (const auto &set : m_label_sets)
    {
      memory_usage += set.bucket_count() * sizeof(void *);
      memory_usage += set.size() * (sizeof(uint32_t) + 2 * sizeof(void *));
    }

    printf("====3 memopry usage %lu\n", memory_usage);

    // 5. m_labels_mapping vector: object + buffer
    memory_usage += sizeof(m_labels_mapping);
    memory_usage += m_labels_mapping.capacity() * sizeof(uint32_t);

    memory_usage = memory_usage * 1.3; // add 30% for the binary files loaded 

    memory_usage = memory_usage + 5 * 1024 * 1024; // add 5MB for the allocator overhead

    return memory_usage;
  }

  uint32_t DataGraph::gen_max_label_freq() {
    std::vector<uint32_t> label_frequency(label_range.second + 1, 0);
    for (uint32_t v = 1; v <= vertex_count; ++v)
    {
      for (uint32_t i = 0; i < MAX_LABELS; ++i)
      {
        uint32_t label = labels[v * MAX_LABELS + i];
        if (label != INVALID32)
        {
          label_frequency[label]++;
        }
      }
    }

    uint32_t max_label_freq = *std::max_element(label_frequency.cbegin(), label_frequency.cend());
    return max_label_freq;
  }

  void DataGraph::generate_label_sets(uint32_t support_threshold, uint32_t num_label_sets)
  {
    if (!m_is_multi_valued)
    {
      assert(false && "DataGraph::generate_label_sets: Data graph is not multi-valued\n");
      return;
    }

    m_label_set_ids = std::make_unique<uint32_t[]>((vertex_count + 1) * (MAX_LABELS + 1));
    m_label_set_ids_size = std::make_unique<uint32_t[]>(vertex_count + 1);
    m_label_set_ids_valid = std::make_unique<uint32_t[]>((vertex_count + 1) * (MAX_LABELS + 1));
    m_label_sets = std::vector<std::unordered_set<uint32_t>>(num_label_sets, std::unordered_set<uint32_t>());
    m_labels_mapping = std::vector<uint32_t>(label_range.second + 1, INVALID32);

    std::fill(m_label_set_ids.get(), m_label_set_ids.get() + (vertex_count + 1) * (MAX_LABELS + 1), INVALID32);
    std::fill(m_label_set_ids_valid.get(), m_label_set_ids_valid.get() + (vertex_count + 1) * (MAX_LABELS + 1), INVALID32);

    uint32_t total_label_frequency = 0;
    std::vector<uint32_t> label_frequency(label_range.second + 1, 0);
    for (uint32_t v = 1; v <= vertex_count; ++v)
    {
      for (uint32_t i = 0; i < MAX_LABELS; ++i)
      {
        uint32_t label = labels[v * MAX_LABELS + i];
        if (label != INVALID32)
        {
          label_frequency[label]++;
          total_label_frequency++;
        }
      }
    }

    // sort labels by frequency, get the index
    std::vector<uint32_t> label_order(label_range.second + 1);
    std::iota(label_order.begin(), label_order.end(), 0);
    std::sort(label_order.begin(), label_order.end(), [&label_frequency](uint32_t a, uint32_t b)
              { return label_frequency[a] > label_frequency[b]; });

    // get the total label set frequency that meets the support threshold
    uint32_t last_label_set_idx = num_label_sets - 1;
    uint32_t total_label_freq_meet_threshold = 0;
    for (uint32_t i = 0; i < label_order.size(); ++i)
    {
      uint32_t label = label_order[i];
      uint32_t label_freq = label_frequency[label];

      if (label_freq >= support_threshold)
      {
        total_label_freq_meet_threshold += label_freq;
      }
      else
      {
        // if the label doesn't meet the support threshold, put it in the last label set
        m_label_sets[last_label_set_idx].insert(label);
        m_labels_mapping[label] = last_label_set_idx;
      }
    }

    // make each label set have the same frequency of labels
    uint32_t label_set_freq = total_label_freq_meet_threshold / (num_label_sets - 1);

    // printf("Total label frequency: %d\n", total_label_frequency);
    // printf("Label set frequency: %d\n", label_set_freq);

    uint32_t current_label_set_idx = 0;
    uint32_t current_label_set_freq = 0;
    for (uint32_t i = 0; i < label_order.size(); ++i)
    {
      uint32_t label = label_order[i];
      uint32_t label_freq = label_frequency[label];

      if (label_freq < support_threshold)
      {
        break;
      }

      assert(current_label_set_idx < last_label_set_idx);

      m_label_sets[current_label_set_idx].insert(label);
      m_labels_mapping[label] = current_label_set_idx;
      current_label_set_freq += label_freq;

      if (current_label_set_freq > label_set_freq)
      {
        current_label_set_idx++;
        current_label_set_freq = 0;
      }
    }

    // fill the label set ids
    for (uint32_t v = 1; v <= vertex_count; ++v)
    {
      std::set<uint32_t> current_v_label_set_ids;
      for (uint32_t i = 0; i < MAX_LABELS; ++i)
      {
        uint32_t label = labels[v * MAX_LABELS + i];
        if (label != INVALID32)
        {
          if (m_label_sets[m_labels_mapping[label]].size() == 0 || m_labels_mapping[label] == last_label_set_idx)
          {
            // if the label set is empty or the label is in the last label set, skip it
            continue;
          }

          current_v_label_set_ids.insert(m_labels_mapping[label]);
        }
      }

      // fill the m_label_set_ids for actual matching
      uint32_t local_i = 0;
      for (uint32_t label_set_idx : current_v_label_set_ids)
      {
        m_label_set_ids[v * MAX_LABELS + local_i] = label_set_idx;
        m_label_set_ids_valid[v * MAX_LABELS + local_i] = 0;
        local_i++;
      }

      m_label_set_ids_size[v] = local_i;
    }

    // INFO_PRINT("all label sets for v(%d): %s\n", 10, utils::vec_to_string(all_label_sets(10)).c_str());
    // INFO_PRINT("all label sets for v(%d): %s\n", 15, utils::vec_to_string(all_label_sets(15)).c_str());

    // // check m_label_set_ids
    // printf("Label set ids:\n");
    // for (uint32_t v = 1; v <= vertex_count; ++v)
    // {
    //   for (uint32_t i = 0; i < MAX_LABELS; ++i)
    //   {
    //     printf ("%d ", m_label_set_ids[v * MAX_LABELS + i]);
    //   }
    // }
    // printf("\n");

    // // check m_labels_mapping
    // printf("Labels mapping:\n");
    // for (uint32_t i = 0; i < m_labels_mapping.size(); ++i)
    // {
    //   printf ("%d ", m_labels_mapping[i]);
    // }

    // // check m_label_sets
    // printf("Label sets:\n");
    // for (uint32_t i = 0; i < m_label_sets.size(); ++i)
    // {
    //   printf("Label set %d - %d : ", i, m_label_sets[i].size());
    //   for (uint32_t label : m_label_sets[i])
    //   {
    //     printf("%d ", label);
    //   }
    //   printf("\n");
    // }
  }

  void DataGraph::extend_label_sets_to_candidate_pattern_hash(Peregrine::SmallGraph &p, std::unordered_set<uint64_t> &cand_hashes)
  {

    const std::vector<uint32_t> &label_set_ids = p.get_labels();

    // INFO_PRINT("label_set_ids: %s\n", utils::vec_to_string(label_set_ids).c_str());

    std::vector<uint32_t> perm_idxs(label_set_ids.size(), 0);
    uint32_t num_perm = 1;
    for (uint32_t i = 0; i < label_set_ids.size(); ++i)
    {
      num_perm *= m_label_sets[label_set_ids[i]].size();
    }

    // printf("num_perm: %d\n", num_perm);

    uint32_t num_perm_count = 0;
    while (num_perm_count < num_perm)
    {
      std::vector<uint32_t> current_real_labels;

      for (uint32_t i = 0; i < label_set_ids.size(); ++i)
      {
        current_real_labels.push_back(*std::next(m_label_sets[label_set_ids[i]].begin(), perm_idxs[i]));
      }

      // create a new small graph amd use the bliss hash

      // INFO_PRINT("Current Real Labels: %s\n", utils::vec_to_string(current_real_labels).c_str());

      uint64_t hash = SmallGraph(p, current_real_labels).bliss_hash();

      cand_hashes.insert(hash);

      for (uint32_t i = label_set_ids.size() - 1; i < INVALID32 - 1; --i)
      {
        perm_idxs[i] += 1;
        if (perm_idxs[i] >= m_label_sets[label_set_ids[i]].size())
        {
          perm_idxs[i] = 0;
        }
        else
        {
          break;
        }
      }

      num_perm_count++;
    }
  }

  void DataGraph::extend_label_sets_to_candidate_labeling_map(Peregrine::SmallGraph &p, Peregrine::SmallGraph &template_p, std::unordered_map<std::vector<uint32_t>, Peregrine::AnalyzedPattern> &candidate_pattern_labeling_map)
  {
    const std::vector<uint32_t> &label_set_ids = p.get_labels();

    // INFO_PRINT("label_set_ids: %s\n", utils::vec_to_string(label_set_ids).c_str());

    std::vector<uint32_t> perm_idxs(label_set_ids.size(), 0);
    uint32_t num_perm = 1;
    for (uint32_t i = 0; i < label_set_ids.size(); ++i)
    {
      num_perm *= m_label_sets[label_set_ids[i]].size();
    }

    // printf("num_perm: %d\n", num_perm);

    uint32_t num_perm_count = 0;
    while (num_perm_count < num_perm)
    {
      std::vector<uint32_t> current_real_labels;

      for (uint32_t i = 0; i < label_set_ids.size(); ++i)
      {
        current_real_labels.push_back(*std::next(m_label_sets[label_set_ids[i]].begin(), perm_idxs[i]));
      }

      Peregrine::AnalyzedPattern ap_tp(template_p);
      auto result = ap_tp.get_canonical_labeling_and_vseq(current_real_labels, std::vector<uint32_t>(p.num_vertices()));

      std::vector<uint32_t> labeling_key = result.first;

      uint32_t unlabeled_pattern_idx = template_p.get_unlabeled_pattern_idx();
      labeling_key.push_back(unlabeled_pattern_idx);

      // generate the analyzed pattern from canonical labeling
      candidate_pattern_labeling_map[labeling_key] = Peregrine::AnalyzedPattern(Peregrine::SmallGraph(template_p, result.first));

      for (uint32_t i = label_set_ids.size() - 1; i < INVALID32 - 1; --i)
      {
        perm_idxs[i] += 1;
        if (perm_idxs[i] >= m_label_sets[label_set_ids[i]].size())
        {
          perm_idxs[i] = 0;
        }
        else
        {
          break;
        }
      }

      num_perm_count++;
    }
  }

  void DataGraph::update_valid_actual_labels_from_valid_label_sets(uint32_t step)
  {
    for (uint32_t v = 1; v <= vertex_count; ++v)
    {
      std::span<uint32_t> label_set_ids_span = all_label_sets_span(v);
      std::span<uint32_t> label_set_ids_valid_status_span = all_label_sets_valid_status_span(v);

      // get all the valid actual labels
      std::unordered_set<uint32_t> valid_actual_labels;
      for (uint32_t i = 0; i < label_set_ids_span.size(); ++i)
      {
        uint32_t label_set_id = label_set_ids_span[i];
        uint32_t valid_status = label_set_ids_valid_status_span[i];

        if (valid_status == step)
        {
          for (uint32_t label : get_label_set(label_set_id))
          {
            valid_actual_labels.insert(label);
          }
        }
      }

      // update the valid status for each actual label
      for (uint32_t i = 0; i < MAX_LABELS; ++i)
      {
        if (labels[v * MAX_LABELS + i] != INVALID32)
        {
          if (valid_actual_labels.find(labels[v * MAX_LABELS + i]) != valid_actual_labels.end())
          {
            m_labels_valid[v * MAX_LABELS + i] = step;
          }
          else
          {
            m_labels_valid[v * MAX_LABELS + i] = 0;
          }
        }
      }
    }
  }

  void DataGraph::disconnect_vertex(uint32_t vertex_id)
  {
    // Step 1: Get the adjacency list of the vertex to disconnect
    adjlist &target_adj = get_adj_mod(vertex_id);

    if (target_adj.length == 0)
    {
      // The vertex is already disconnected
      return;
    }

    // Step 2: Iterate through the neighbors and remove `vertex_id` from their adjacency lists
    for (uint32_t i = 0; i < target_adj.length; ++i)
    {
      uint32_t neighbor = target_adj.ptr[i];
      adjlist &neighbor_adj = get_adj_mod(neighbor);

      // Modify the neighbor's adjacency list in place
      uint32_t write_idx = 0;
      for (uint32_t j = 0; j < neighbor_adj.length; ++j)
      {
        if (neighbor_adj.ptr[j] != vertex_id)
        {
          neighbor_adj.ptr[write_idx++] = neighbor_adj.ptr[j];
        }
      }

      // Update the length of the adjacency list
      neighbor_adj.length = write_idx;
    }

    // Step 3: Empty the adjacency list of `vertex_id`
    target_adj.length = 0; // Simply set the length to 0
                           // No need to free memory or set `ptr` to nullptr because the structure is reused
  }
}
