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

#include "utils.hh"
#include "Graph.hh"
#include "DataGraph.hh"

namespace Peregrine
{
  void DataGraph::from_smallgraph(const SmallGraph &pp)
  {
    SmallGraph p(pp);
    graph_in_memory = std::make_unique<uint32_t[]>(2 * p.num_true_edges());
    data_graph = std::make_unique<adjlist[]>(p.num_vertices()+1);

    uint32_t cursor = 0;
    for (uint32_t v = 1; v <= p.num_vertices(); ++v) {
      std::sort(p.true_adj_list.at(v).begin(), p.true_adj_list.at(v).end());

      std::memcpy(&graph_in_memory[cursor], &p.true_adj_list.at(v)[0], p.true_adj_list.at(v).size() * sizeof(uint32_t));
      data_graph[v-1].ptr = &graph_in_memory[cursor];
      data_graph[v-1].length = p.true_adj_list.at(v).size();
      cursor += p.true_adj_list.at(v).size();
    }

    vertex_count = p.num_vertices();
    edge_count = p.num_true_edges();

    labels = std::make_unique<uint32_t[]>(vertex_count+1);
    if (p.labelling == Graph::LABELLED)
    {
      labelled_graph = true;
      for (uint32_t u = 0; u < p.labels.size(); ++u)
      {
        labels[u+1] = p.labels[u];
      }

      uint32_t min_label = *std::min_element(p.labels.cbegin(), p.labels.cend());
      uint32_t max_label = *std::max_element(p.labels.cbegin(), p.labels.cend());
      label_range = std::make_pair(min_label, max_label);
    }


    ids = std::make_unique<uint32_t[]>(vertex_count+1);
    std::iota(&ids[0], &ids[vertex_count+1], 0);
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
      uint64_t body_count = data_count-3;
      graph_in_memory = std::make_unique<uint32_t[]>(body_count);

      INFO_PRINT("Data graph has %u vertices and %lu edges\n", vertex_count, edge_count);
      INFO_PRINT("Data graph file size: %lu B\n", file_size);
      INFO_PRINT("Data graph body size: %lu B\n", body_count);

      uint64_t curr_read_offset = 0;
      uint64_t read_batch_size = 2147479552;
      while (curr_read_offset/4 <= body_count)
      {
        input_graph.read(reinterpret_cast<char *>(graph_in_memory.get() + curr_read_offset/4), std::min(read_batch_size, (body_count)*4-curr_read_offset));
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

      labels = std::make_unique<uint32_t[]>(vertex_count+1);
      std::ifstream labels_file(data_graph_path / "labels.bin", std::ios::binary);
      if (labels_file)
      {
        uint32_t min_label = UINT_MAX;
        uint32_t max_label = 0;
        labelled_graph = true;

        for (uint32_t i = 0; i < vertex_count; ++i)
        {
          uint32_t buf[2];
          labels_file.read(reinterpret_cast<char *>(buf), 2*sizeof(uint32_t));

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
          ids = std::make_unique<uint32_t[]>(vertex_count+1);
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

    DataGraph::DataGraph(const std::string &e_path_str, const std::string &v_multi_valued_path_str)
  {
    std::unordered_map<uint32_t, std::vector<uint32_t>> local_adj_list;
    // for reading edges only 
    std::ifstream e_file(e_path_str);
    if (!e_file.is_open()) {
        std::cerr << "Error: Could not open file " << e_path_str << std::endl;
        exit(1);
    }

    edge_count = 0;
    int u, v;
    std::string line;
    
    while (std::getline(e_file, line)) {
        std::stringstream ss(line);
        if (ss >> u >> v) {
            // process edge u-v here
            local_adj_list[u].push_back(v);
            local_adj_list[v].push_back(u);
            edge_count++;
        }
    }

    e_file.close();

    std::vector<uint32_t> local_labels;
    std::unordered_map<uint32_t, std::vector<uint32_t>> local_extended_labels_map;
    // for reading vertices only
    // load graph in memory and store labels
    // TODO do not use unordered_map for storing the labels, set a fixed number to do it
    std::ifstream v_file(v_multi_valued_path_str);
    if (!v_file.is_open()) {
        std::cerr << "Error: Could not open file " << v_multi_valued_path_str << std::endl;
        exit(1);
    }

    while (std::getline(v_file, line)) {
        std::stringstream ss(line);
        int vertexId;
        ss >> vertexId;  // First column is the vertex ID
        int num_label = 0;

        // Read the rest of the labels for the vertex
        int bool_label;
        while (ss >> bool_label) {
          num_label++;
          if (bool_label == 1) {
            local_extended_labels_map[vertexId].push_back(num_label);
          }
        }

        // Store the labels for the vertex in the map
        local_labels[vertexId] = local_extended_labels_map[vertexId].front();
    }

    // writing to the class members
    // Peregrine writes the data graph in memory arrays instead of files 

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
            rbi.query_graph.labels.cend(), static_cast<uint32_t>(-1))
          );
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
    return data_graph[v-1];
  }

  const SmallGraph &DataGraph::get_vgs(unsigned vgsi) const
  {
    return rbi.vgs[vgsi];
  }

  uint32_t DataGraph::original_id(uint32_t v) const
  {
    return ids[v];
  }

  const SmallGraph &DataGraph::get_pattern() const {
    return rbi.query_graph;
  }

  const std::vector<std::vector<uint32_t>> &DataGraph::get_qs(unsigned vgsi) const
  {
    return rbi.qs[vgsi];
  }

  uint32_t DataGraph::label(uint32_t dv) const
  {
    return labels[dv];
  }

  std::vector<uint32_t> &DataGraph::extended_labels(uint32_t dv)
  {
    if (extended_labels_map.find(dv) == extended_labels_map.end())
    {
      DEBUG_PRINT("WARNING: No extended labels for vertex %u\n", dv);
    }

    return extended_labels_map[dv];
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

uint32_t DataGraph::get_estimate_memory_usage() const
{
    uint32_t memory_usage = 0;

    // Direct data members
    memory_usage += sizeof(vertex_count);
    memory_usage += sizeof(edge_count);
    memory_usage += sizeof(forest_count);
    memory_usage += sizeof(labelled_graph);
    memory_usage += sizeof(label_range);
    memory_usage += sizeof(known_labels);
    memory_usage += sizeof(rbi);
    memory_usage += sizeof(new_label);

    // Labels and ids arrays, accounting for dynamic memory
    if (labels) {
        memory_usage += sizeof(uint32_t) * (vertex_count + 1);  // Dynamic memory for labels array
    }
    if (ids) {
        memory_usage += sizeof(uint32_t) * (vertex_count + 1);  // Dynamic memory for ids array
    }

    // data_graph array
    if (data_graph) {
        memory_usage += sizeof(adjlist) * (vertex_count + 1);  // Dynamic memory for data_graph array
    }

    // graph_in_memory array
    if (graph_in_memory) {
        memory_usage += sizeof(uint32_t) * 2 * edge_count;  // Dynamic memory for graph_in_memory
    }

    // Size of known_labels unordered_set
    memory_usage += sizeof(uint32_t) * known_labels.size();

    // Extended labels map: dynamic size for each key-value pair in the map
    for (const auto& vec : extended_labels_map) {
        memory_usage += sizeof(uint32_t);  // Size of the key (uint32_t)
        memory_usage += sizeof(uint32_t) * vec.second.capacity();  // Size of the vector (its dynamic array)
    }

    return memory_usage;
}

}
