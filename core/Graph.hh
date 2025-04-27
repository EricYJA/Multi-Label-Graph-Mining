#ifndef GRAPH_HH
#define GRAPH_HH

#include <execution>
#include <map>
#include <algorithm>
#include <fstream>
#include <sstream>
#include <set>
#include <iterator>
#include <queue>
#include <cmath>
#include <unordered_set>
#include <unordered_map>
#include <boost/functional/hash.hpp>
#include "PO.hh"
#include "utils.hh"
#include "./bliss-0.77/graph.hh"


namespace Peregrine
{
  // forward declaration to allow friendship with SmallGraph
  struct PatternGenerator;
  struct AnalyzedPattern;
  struct SmallGraph;
  class DataGraph;

  std::vector<uint32_t> gen_unique_labeling_key(Peregrine::SmallGraph input_pattern, 
                                                std::vector<Peregrine::SmallGraph> &unlabeled_patterns, 
                                                std::vector<Peregrine::AnalyzedPattern> &unlabeled_analyzed_patterns);

  bool serialize_pattern(const SmallGraph &pattern, 
                         std::vector<Peregrine::SmallGraph> &unlabeled_patterns,
                         std::vector<Peregrine::AnalyzedPattern> &unlabeled_analyzed_patterns, 
                         std::ofstream &out_file);

  bool deserialize_pattern(SmallGraph &pattern, 
                           std::vector<Peregrine::SmallGraph> &unlabeled_patterns,
                           std::vector<Peregrine::AnalyzedPattern> &unlabeled_analyzed_patterns, 
                           std::ifstream &in_file);

  namespace Graph
  {
    enum Labelling
    {
      UNLABELLED,
      LABELLED,
      PARTIALLY_LABELLED,
      DISCOVER_LABELS
    };
  } // namespace Graph

  class SmallGraph
  {
    private:
      friend class AnalyzedPattern;
      friend struct ::Peregrine::PatternGenerator;
      friend class ::Peregrine::DataGraph;
      friend class PatternAnalyzer;
      std::unordered_map<uint32_t, std::vector<uint32_t>> true_adj_list;
      std::unordered_map<uint32_t, std::vector<uint32_t>> anti_adj_list;
      std::vector<uint32_t> labels;
      Graph::Labelling labelling = Graph::UNLABELLED;

      // for identifying the pattern in the unlabeled pattern vector
      uint32_t unlabeled_pattern_idx;

    public:
      uint64_t get_mem_usage() const {
        uint64_t mem_usage = 0;

        auto map_mem_usage = [](const std::unordered_map<uint32_t, std::vector<uint32_t>>& m) {
            // Start with the size of the container object itself
            size_t totalSize = sizeof(m);

            // Add the bucket array overhead (implementation dependent)
            totalSize += m.bucket_count() * sizeof(void*);

            // Add the overhead for each element in the map
            for (const auto& kv : m) {
                // The pair (key + vector)
                totalSize += sizeof(kv);
                // The memory for the vector's internal array
                totalSize += kv.second.capacity() * sizeof(uint32_t);
            }

            return totalSize;
        };

        mem_usage += map_mem_usage(true_adj_list);
        mem_usage += map_mem_usage(anti_adj_list);
        mem_usage += sizeof(uint32_t) * labels.capacity();
        mem_usage += sizeof(uint32_t);

        return mem_usage;
      }

      // Eric: ugly helper method, tmp fix here to expose it to public
      std::vector<uint32_t> get_inverse_permutation(std::vector<uint32_t>& perm) {
        std::vector<uint32_t> inverse_perm(perm.size());

        // printf("perm size: %lu\n", perm.size());
        for (uint32_t i = 0; i < perm.size(); i++) {
          assert(perm[i] < perm.size());

          // printf("perm[%d]: %d\n", i, perm[i]);
          inverse_perm[perm[i]] = i;
        }
        return inverse_perm;
      }

      void normalize_vertex_ids()
      {
        if (true_adj_list.empty())
            return;

        // Extract all vertex IDs (keys) from the adjacency list.
        std::vector<uint32_t> keys;
        for (const auto& entry : true_adj_list)
            keys.push_back(entry.first);

        // Sort the keys so that we can check whether they're consecutive.
        std::sort(keys.begin(), keys.end());

        // Check if keys are consecutive starting from 1.
        bool consecutive = (!keys.empty() && keys.front() == 1);
        for (size_t i = 1; i < keys.size() && consecutive; ++i)
        {
            if (keys[i] != keys[i - 1] + 1)
                consecutive = false;
        }

        // If already consecutive, no work is needed.
        if (consecutive)
            return;

        // Create a mapping from old vertex IDs to new consecutive IDs.
        std::unordered_map<uint32_t, uint32_t> id_mapping;
        for (size_t i = 0; i < keys.size(); ++i)
        {
            id_mapping[keys[i]] = static_cast<uint32_t>(i + 1);
        }

        // Rebuild the adjacency list using new vertex IDs.
        std::unordered_map<uint32_t, std::vector<uint32_t>> new_adj_list;
        for (const auto& entry : true_adj_list)
        {
            uint32_t new_key = id_mapping[entry.first];
            std::vector<uint32_t> new_neighbors;
            for (uint32_t neighbor : entry.second)
            {
                new_neighbors.push_back(id_mapping[neighbor]);
            }
            new_adj_list[new_key] = new_neighbors;
        }
        true_adj_list = std::move(new_adj_list);

        // Permute the labels vector accordingly.
        // Create a new labels vector of the same size as the number of vertices.
        std::vector<uint32_t> new_labels(keys.size());
        for (size_t i = 0; i < keys.size(); ++i)
        {
            uint32_t old_id = keys[i];
            uint32_t new_id = id_mapping[old_id]; // This will be i+1.
            // Since the original labels vector is indexed from 0 (vertex id - 1),
            // copy the label for the old vertex to the new position.
            new_labels[new_id - 1] = labels[old_id - 1];
        }
        labels = std::move(new_labels);
      }

      std::vector<std::pair<uint32_t, uint32_t>> get_loop_edges() {
        // First, collect all vertices (since true_adj_list may not include isolated vertices).
        std::unordered_set<uint32_t> vertices;
        for (const auto &kv : true_adj_list) {
            vertices.insert(kv.first);
            for (auto v : kv.second) {
                vertices.insert(v);
            }
        }
        
        // Data structures for DFS-based bridge detection.
        std::unordered_map<uint32_t, bool> visited;
        std::unordered_map<uint32_t, int> disc; // discovery time
        std::unordered_map<uint32_t, int> low;  // lowest reachable discovery time
        int time = 0;
        // We'll store bridges as ordered pairs (min, max) to avoid duplicates.
        std::unordered_set<std::pair<uint32_t, uint32_t>,
                          boost::hash<std::pair<uint32_t, uint32_t>>> bridges;
        
        // Initialize all vertices.
        for (auto v : vertices) {
            visited[v] = false;
            disc[v] = -1;
            low[v] = -1;
        }
        
        // DFS function (using a lambda) to compute disc and low values.
        std::function<void(uint32_t, int)> dfs = [&](uint32_t u, int parent) {
            visited[u] = true;
            disc[u] = low[u] = time++;
            for (uint32_t v : true_adj_list[u]) {
                if (!visited[v]) {
                    dfs(v, u);
                    low[u] = std::min(low[u], low[v]);
                    // If the lowest vertex reachable from v is after u,
                    // then the edge u-v is a bridge.
                    if (low[v] > disc[u]) {
                        bridges.insert({std::min(u, v), std::max(u, v)});
                    }
                } else if (v != static_cast<uint32_t>(parent)) {
                    // Update low value to the minimum discovery time seen.
                    low[u] = std::min(low[u], disc[v]);
                }
            }
        };
        
        // Run DFS on every connected component.
        for (auto v : vertices) {
            if (!visited[v]) {
                dfs(v, -1);
            }
        }
        
        // Now, loop over all edges. For an undirected graph, we add each edge
        // in ordered form (min, max) only once.
        std::set<std::pair<uint32_t, uint32_t>> loop_edges;
        for (const auto &kv : true_adj_list) {
            uint32_t u = kv.first;
            for (auto v : kv.second) {
                auto edge = std::make_pair(std::min(u, v), std::max(u, v));
                // If this edge is not a bridge, it lies on a cycle.
                if (bridges.find(edge) == bridges.end()) {
                    loop_edges.insert(edge);
                }
            }
        }
        
        // Convert set to vector and return.
        return std::vector<std::pair<uint32_t, uint32_t>>(loop_edges.begin(), loop_edges.end());
    }    

    // a list of edges whose removal reduce the edge-induced graph size by 1 and not disconnect the graph
    std::vector<std::pair<uint32_t, uint32_t>> get_CC_preserved_edges() {
      std::vector<std::pair<uint32_t, uint32_t>> CC_preserved_edges;
      
      // edges that is the end point (one of the vertices is an end vertex)
      for (const auto &[v, adj] : true_adj_list) {
        if (adj.size() == 1) {
          for (auto u : adj) {
            CC_preserved_edges.push_back({std::min(u, v), std::max(u, v)});
          }
        }
      }

      // edges that is part of a existing loop
      std::vector<std::pair<uint32_t, uint32_t>> loop_edges = get_loop_edges();
      for (auto edge : loop_edges) {
        CC_preserved_edges.push_back(edge);
      }

      return CC_preserved_edges;
    }

    std::vector<std::pair<uint32_t, uint32_t>> get_loop_edges_extending(uint32_t v0, uint32_t v1) {
      // Verify that the edge to be added doesn't exist.
      assert(std::find(true_adj_list[v0].begin(), true_adj_list[v0].end(), v1) == true_adj_list[v0].end() && "Edge already exists");
      assert(std::find(true_adj_list[v1].begin(), true_adj_list[v1].end(), v0) == true_adj_list[v1].end() && "Edge already exists");
  
      // We want to find all simple paths from v1 to v0 (existing edges only).
      // Each such path, when combined with the edge (v0, v1), forms a cycle.
      // We collect all edges that appear in any such cycle.
      std::unordered_set<std::pair<uint32_t, uint32_t>,
                          boost::hash<std::pair<uint32_t, uint32_t>>> cycleEdgeSet;
  
      // Helper lambda: dfs(current, path, visited)
      std::function<void(uint32_t, std::vector<uint32_t>&, std::unordered_set<uint32_t>&)> dfs =
      [&](uint32_t current, std::vector<uint32_t>& path, std::unordered_set<uint32_t>& visited) {
          if (current == v0) {  // Found a path from v1 to v0
              // For cycle: path from v1 ... v0 and then edge (v0, v1)
              for (size_t i = 0; i + 1 < path.size(); i++) {
                  uint32_t a = path[i], b = path[i+1];
                  // To avoid duplicate representation, we can choose to store as (a,b)
                  cycleEdgeSet.insert({std::min(a, b), std::max(a, b)});
              }
              return;
          }
          // Explore neighbors of current vertex
          for (uint32_t neighbor : true_adj_list[current]) {
              // Avoid revisiting vertices in current path to keep it simple
              if (visited.find(neighbor) == visited.end()) {
                  visited.insert(neighbor);
                  path.push_back(neighbor);
                  dfs(neighbor, path, visited);
                  path.pop_back();
                  visited.erase(neighbor);
              }
          }
      };
  
      // Initialize DFS from v1
      std::vector<uint32_t> path;
      std::unordered_set<uint32_t> visited;
      path.push_back(v1);
      visited.insert(v1);
      dfs(v1, path, visited);
  
      // Convert the set to a vector for return.
      std::vector<std::pair<uint32_t, uint32_t>> result;
      for (const auto& edge : cycleEdgeSet) {
          result.push_back(edge);
      }
      return result;
  }
  
  std::vector<std::pair<uint32_t, uint32_t>> get_extension_add_v_replace_edges(uint32_t v0) {
    std::vector<std::pair<uint32_t, uint32_t>> replace_edges = get_CC_preserved_edges();
    // remove the edge that contains v0 of v0 is an end vertex
    if (true_adj_list[v0].size() == 1) {
      for (auto it = replace_edges.begin(); it != replace_edges.end(); ) {
        if (it->first == v0 || it->second == v0) {
          it = replace_edges.erase(it);
        } else {
          ++it;
        }
      }
    }
    return replace_edges;
  }

  std::vector<std::pair<uint32_t, uint32_t>> get_extension_add_e_replace_edges(uint32_t v0, uint32_t v1) {
    std::vector<std::pair<uint32_t, uint32_t>> replace_loop_edges = get_loop_edges_extending(v0, v1);
    std::vector<std::pair<uint32_t, uint32_t>> replace_edges = get_CC_preserved_edges();
    
    // remove the duplicate edges
    for (auto it = replace_loop_edges.begin(); it != replace_loop_edges.end(); ) {
      if (std::find(replace_edges.begin(), replace_edges.end(), *it) != replace_edges.end()) {
        it = replace_loop_edges.erase(it);
      } else {
        ++it;
      }
    }

    return replace_loop_edges;
  }

  // Delete an edge between vertices v0 and v1.
  // In this code the function first checks whether an edge exists between v0 and v1. If it does not, it prints a message. 
  // If one of the vertices has only one neighbor (an end vertex), it removes that vertex from the graph and then rebuilds the graph so that the vertex identifiers become consecutive. 
  // If deleting the edge would break the graph into two disconnected parts, it prints a warning message and restores the edge. 
  // Otherwise the edge is simply removed from both adjacency lists.
  // Delete an edge between vertices v0 and v1.
  void reduce_edge_induced_size(uint32_t v0, uint32_t v1) {
    // Check if v0 and v1 exist and if the edge exists.
    if (true_adj_list.find(v0) == true_adj_list.end() ||
        true_adj_list.find(v1) == true_adj_list.end() ||
        std::find(true_adj_list[v0].begin(), true_adj_list[v0].end(), v1) == true_adj_list[v0].end()) {
      std::cout << "No edge between " << v0 << " and " << v1 << std::endl;
      return;
    }
    
    // Check if either vertex is an end vertex (has degree 1).
    bool v0_end = (true_adj_list[v0].size() == 1);
    bool v1_end = (true_adj_list[v1].size() == 1);
    if (v0_end && v1_end) {
      std::cout << "Graph is an edge" << std::endl;
      return;
    }
    
    if (v0_end || v1_end) {
      // If one of the vertices has only one edge, remove that vertex (or both if applicable).
      uint32_t vertexToRemove = v0_end ? v0 : v1;
      remove_edge(v0, v1);

      if (true_adj_list.find(vertexToRemove) != true_adj_list.end()) {
        true_adj_list.erase(vertexToRemove);
      }

      if (labelling == Graph::LABELLED) {
        labels[vertexToRemove - 1] = static_cast<uint32_t>(-1);
      }

      return;
    }
    
    // Check if removing the edge would disconnect the graph.
    // Assume we have already done the bridge edge check at the replace edge generation step
    // TODO: may need to check later
    remove_edge(v0, v1);

    // std::cout << "Removing edge between " << v0 << " and " << v1 << " not connected." << std::endl;
  }

  // Generate size - 1 graph 
  std::vector<std::vector<uint32_t>> gen_componment_subgraph_labeling_keys(std::vector<Peregrine::SmallGraph> &unlabeled_patterns, std::vector<Peregrine::AnalyzedPattern> & unlabeled_analyzed_patterns) {
    std::vector<std::vector<uint32_t>> component_subgraph_labeling_keys;

    std::vector <std::pair<uint32_t, uint32_t>> CC_preserved_edges = get_CC_preserved_edges();

    for (auto edge : CC_preserved_edges) {
      uint32_t v0 = edge.first;
      uint32_t v1 = edge.second;

      Peregrine::SmallGraph g(*this, labels);
      g.reduce_edge_induced_size(v0, v1);
      g.normalize_vertex_ids();
      std::vector<uint32_t> labeling_key = gen_unique_labeling_key(g, unlabeled_patterns, unlabeled_analyzed_patterns);

      // print g
      // std::cout << "Component subgraph: " << g.to_string() << std::endl;
      // std::cout << "Component subgraph labeling key: ";
      // for (auto key : labeling_key) {
      //   std::cout << key << " ";
      // }
      // std::cout << std::endl;

      component_subgraph_labeling_keys.push_back(labeling_key);
    }
    return component_subgraph_labeling_keys;
  }

      friend std::ostream &operator<<(std::ostream &os, const SmallGraph &p)
      {
        os << p.to_string();
        return os;
      }

      uint32_t num_vertices() const
      {
        return v_list().size();
      }

      uint32_t num_anti_vertices() const
      {
        uint32_t c = 0;
        for (const auto &[u, _] : anti_adj_list)
        {
          if (true_adj_list.at(u).empty()) c += 1;
        }
        return c;
      }

      const std::vector<uint32_t> &get_neighbours(uint32_t v) const
      {
        return true_adj_list.at(v);
      }

      const std::vector<uint32_t> &get_anti_neighbours(uint32_t v) const
      {
        return anti_adj_list.at(v);
      }

      uint32_t num_true_edges() const
      {
        uint32_t count = 0;
        for (const auto &[u, nbrs] : true_adj_list)
        {
          count += nbrs.size();
        }

        return count / 2;
      }

      uint32_t num_anti_edges() const
      {
        uint32_t count = 0;
        for (const auto &[u, nbrs] : anti_adj_list)
        {
          count += nbrs.size();
        }

        return count / 2;
      }

      // returns only true vertices
      std::vector<uint32_t> v_list() const
      {
        std::vector<uint32_t> vs;
        for (const auto &[v, adj] : true_adj_list)
        {
          if (!adj.empty())
          {
            vs.push_back(v);
          }
        }

        // if the pattern consists of a single vertex
        if (vs.empty() && true_adj_list.size() == 1)
        {
          uint32_t v = true_adj_list.begin()->first;
          if (anti_adj_list.at(v).empty())
          {
            vs.push_back(true_adj_list.begin()->first);
          }
        }

        std::sort(std::execution::unseq, vs.begin(), vs.end());
        return vs;
      }

      const std::vector<uint32_t> &get_labels() const
      {
        return labels;
      }

      uint32_t label(uint32_t qv) const
      {
        return labels[qv-1];
      }

      void set_labelling(Graph::Labelling l)
      {
        labelling = l;
      }

      Graph::Labelling get_labelling() const
      {
        return labelling;
      }

      std::unique_ptr<bliss::Graph> bliss_graph(bool use_labels = true) const
      {
        bliss::Graph bliss_qg;
        if (use_labels && labelling != Graph::UNLABELLED && labelling != Graph::DISCOVER_LABELS)
        {
          for (size_t i = 0; i < num_vertices(); i++)
          {
              bliss_qg.add_vertex(labels[i]);
          }
        }
        else
        {
          for (size_t i = 0; i < num_vertices(); i++)
          {
              bliss_qg.add_vertex();
          }
        }

        for (const auto &[u, nbrs] : true_adj_list)
        {
          for (uint32_t v : nbrs)
          {
            if (u < v)
            {
              bliss_qg.add_edge(u - 1, v - 1);
            }
          }
        }

        bliss::Stats s;

        // // print permutation
        // printf("Permutation: ");
        // for (size_t i = 0; i < num_vertices(); i++)
        // {
        //   printf("%d ", bliss_qg.canonical_form(s, NULL, NULL)[i]);
        // }
        // printf("\n");

        // // print labeling
        // printf("Labeling: ");
        // for (size_t i = 0; i < num_vertices(); i++)
        // {
        //   printf("%d ", labels[i]);
        // }
        // printf("\n");

        return std::unique_ptr<bliss::Graph>(bliss_qg.permute(bliss_qg.canonical_form(s, NULL, NULL)));
      }

      std::vector<uint32_t> get_canonical_form_permutation() 
      {
        // do the permutation based on the unlabeled graph
        bliss::Graph bliss_qg;

        {
          for (size_t i = 0; i < num_vertices(); i++)
          {
              bliss_qg.add_vertex();
          }
        }

        for (const auto &[u, nbrs] : true_adj_list)
        {
          for (uint32_t v : nbrs)
          {
            if (u < v)
            {
              bliss_qg.add_edge(u - 1, v - 1);
            }
          }
        }

        bliss::Stats s;

        // printf("num_vertices: %d\n", num_vertices());

        const unsigned int * perm_arr = bliss_qg.canonical_form(s, NULL, NULL);
        std::vector<uint32_t> canonical_permutation_vec;
        for (size_t i = 0; i < num_vertices(); i++)
        {
          canonical_permutation_vec.push_back(perm_arr[i]);
        }

        return canonical_permutation_vec;
      }

      /**
       * Only works for undirected patterns with only true edges/vertices.
       */
      uint64_t bliss_hash() const
      {
        auto new_graph = bliss_graph();
        return new_graph->get_hash();
      }

      uint64_t unlabeled_bliss_hash() const
      {
        auto new_graph = bliss_graph(false);
        return new_graph->get_hash();
      }

      /**
      * Only works for undirected patterns with only true edges/vertices.
      * Hashes all the edges, if unlabelled vertex -> default label = 0
      * More efficient and less error prone than SmallGraph::bliss_hash()
      */
      uint64_t hash() const
      {
          bliss::UintSeqHash h;
          std::vector<uint32_t> edges;
          for (auto & [v, es] : true_adj_list) {
              edges = {es.begin(), es.end()};

              // sort adj list
              std::sort(edges.begin(), edges.end());

              // erase duplicate edges
              edges.erase(std::unique(edges.begin(), edges.end()), edges.end());
              edges.shrink_to_fit();

              for (auto e:edges){
                  if (v > e) {
                      uint32_t label_v = 0, label_e = 0;
                      if (v < labels.size()) {
                          label_v = labels[v];
                      }
                      if (e < labels.size()) {
                          label_e = labels[e];
                      }

                      // hash edges by hashing their connecting vertex labels
                      h.update(label_v);
                      h.update(label_e);
                  }
              }

          }
          return h.get_value();
      }


      std::string to_string() const {
        std::string res("");
        if (labelling != Graph::UNLABELLED && labelling != Graph::DISCOVER_LABELS)
        {
          for (uint32_t u = 1; u <= num_vertices(); ++u)
          {
            uint32_t l1 = label(u);
            const auto &nbrs = true_adj_list.at(u);
            for (auto v : nbrs)
            {
              if (u > v) continue;
              uint32_t l2 = label(v);
              res += "[";
              res += std::to_string(u) + "," + std::to_string(l1);
              res += "-";
              res += std::to_string(v) + "," + std::to_string(l2);
              res += "]";
            }

            const auto &anbrs = anti_adj_list.at(u);
            for (auto v : anbrs)
            {
              if (u > v) continue;
              uint32_t l2 = label(v);
              res += "(";
              res += std::to_string(u) + "," + std::to_string(l1);
              res += "~";
              res += std::to_string(v) + "," + std::to_string(l2);
              res += ")";
            }
          }
        }
        else
        {
          for (uint32_t u = 1; u <= num_vertices(); ++u)
          {
            const auto &nbrs = true_adj_list.at(u);
            for (auto v : nbrs)
            {
              if (u > v) continue;
              res += "[";
              res += std::to_string(u);
              res += "-";
              res += std::to_string(v);
              res += "]";
            }

            const auto &anbrs = anti_adj_list.at(u);
            for (auto v : anbrs)
            {
              if (u > v) continue;
              res += "(";
              res += std::to_string(u);
              res += "~";
              res += std::to_string(v);
              res += ")";
            }
          }
        }
        return res;
      }

      void generate_labeling_from_isomorphic_structure(Peregrine::SmallGraph &p, std::vector<uint32_t> &isomorphic_labeling) {
        if (p.unlabeled_bliss_hash() != unlabeled_bliss_hash()) {
          printf("Error: generate_labeling_from_isomorphic_structure called with non-isomorphic unlabeled graph\n");
          return;
        }

        assert(num_vertices() == isomorphic_labeling.size());

        std::vector<uint32_t> canonical_perm = get_canonical_form_permutation();
        // // print canonical_perm
        // printf("canonical_perm: ");
        // for (size_t i = 0; i < num_vertices(); i++)
        // {
        //   printf("%d ", canonical_perm[i]);
        // }
        // printf("\n");

        // printf("canonical_perm size: %lu\n", canonical_perm.size());
        std::vector<uint32_t> inv_canonical_perm = get_inverse_permutation(canonical_perm);

        std::vector<uint32_t> p_canonical_form_permutation = p.get_canonical_form_permutation();
        std::vector<uint32_t> p_canonical_labels = p.get_labels();
        for (size_t i = 0; i < num_vertices(); i++)
        {
          p_canonical_labels[p_canonical_form_permutation[i]] = p.get_labels()[i];
        }

        // //print inv_canonical_perm
        // printf("inv_canonical_perm: ");
        // for (size_t i = 0; i < num_vertices(); i++)
        // {
        //   printf("%d ", inv_canonical_perm[i]);
        // }
        // printf("\n");

        // // print p_canonical_labels
        // printf("p_canonical_labels: ");
        // for (size_t i = 0; i < num_vertices(); i++)
        // {
        //   printf("%d ", p_canonical_labels[i]);
        // }
        // printf("\n");

        for (size_t i = 0; i < num_vertices(); i++)
        {
          isomorphic_labeling[inv_canonical_perm[i]] = p_canonical_labels[i];
        }

        // // print isomorphic_labeling
        // printf("isomorphic_labeling: ");
        // for (size_t i = 0; i < num_vertices(); i++)
        // {
        //   printf("%d ", isomorphic_labeling[i]);
        // }
        // printf("\n");
      }

      void set_unlabeled_pattern_idx(uint32_t idx) {
        unlabeled_pattern_idx = idx;
      }

      uint32_t get_unlabeled_pattern_idx() {
        return unlabeled_pattern_idx;
      }

      SmallGraph() {}

      SmallGraph(const SmallGraph &other, const std::vector<uint32_t> &labels)
        : true_adj_list(other.true_adj_list),
          anti_adj_list(other.anti_adj_list),
          labels(labels),
          labelling(determine_labelling())
        {
        }

      Graph::Labelling determine_labelling() const
      {
        if (labels.size() == num_vertices())
        {
          Graph::Labelling l = Graph::LABELLED;

          uint32_t v = 1;
          for (uint32_t l : labels)
          {
            if (l == static_cast<uint32_t>(-1) && !is_anti_vertex(v))
            {
              l = Graph::PARTIALLY_LABELLED;
            }
            v += 1;
          }

          return l;
        }
        else
        {
          return Graph::UNLABELLED;
        }
      }

      SmallGraph(std::vector<std::pair<uint32_t,uint32_t>> iedge_list)
        : labelling(Graph::UNLABELLED)
      {
        for (const auto &edge : iedge_list) {

            true_adj_list[edge.first].push_back(edge.second);
            true_adj_list[edge.second].push_back(edge.first);
        }
        labels.resize(num_vertices());

        // make sure anti_adj_list.at() doesn't fail
        for (auto [v, _] : true_adj_list) anti_adj_list[v];
      }

      /**
       * Note: no anti-edges are passed!
       */
      SmallGraph(const std::unordered_map<uint32_t, std::vector<uint32_t>> &adj,
          const std::vector<uint32_t> &labels = {0})
        : true_adj_list(adj),
          labels(labels)
      {
        if (labels.size() != adj.size())
        {
          labelling = Graph::UNLABELLED;
        }
        else if (utils::search(labels, static_cast<uint32_t>(-1)))
        {
          labelling = Graph::PARTIALLY_LABELLED;
        }
        else
        {
          labelling = Graph::LABELLED;
        }

        // make sure anti_adj_list.at() doesn't fail
        for (auto [v, _] : true_adj_list) anti_adj_list[v];
      }

      SmallGraph(std::string inputfile)
      {
          std::ifstream query_graph(inputfile.c_str());
          std::string line;
          while (std::getline(query_graph, line))
          {
              std::istringstream iss(line);
              std::vector<uint32_t> vs(std::istream_iterator<uint32_t>{iss}, std::istream_iterator<uint32_t>());

              uint32_t a, b;
              if (vs.size() == 2)
              {
                a = vs[0]; b = vs[1];
                true_adj_list[a].push_back(b);
                true_adj_list[b].push_back(a);
              } else if (vs.size() == 3) { // anti-edge
                a = vs[0]; b = vs[1];
                anti_adj_list[a].push_back(b);
                anti_adj_list[b].push_back(a);
              } else if (vs.size() == 4) { // edge with labelled vertices
                labelling = Graph::LABELLED;
                uint32_t alabel, blabel;
                a = vs[0]; b = vs[2];
                alabel = vs[1]; blabel = vs[3];
                true_adj_list[a].push_back(b);
                true_adj_list[b].push_back(a);
                labels.resize(std::max({(uint32_t)labels.size(), a, b}));
                labels[a-1] = alabel;
                labels[b-1] = blabel;
              } else if (vs.size() == 5) { // anti-edge with labelled vertices
                labelling = Graph::LABELLED;
                uint32_t alabel, blabel;
                a = vs[0]; b = vs[2];
                alabel = vs[1]; blabel = vs[3];
                anti_adj_list[a].push_back(b);
                anti_adj_list[b].push_back(a);
                labels.resize(std::max({(uint32_t)labels.size(), a, b}));
                labels[a-1] = alabel;
                labels[b-1] = blabel;
              }
          }

          if (num_vertices() == 0) {
            throw std::invalid_argument("Found 0 vertices in file '" + inputfile + "'");
          }

          // check if labelled or partially labelled
          if (utils::search(labels, static_cast<uint32_t>(-1)))
          {
            labelling = Graph::PARTIALLY_LABELLED;
          }

          // make sure anti_adj_list.at() doesn't fail
          for (auto [v, _] : true_adj_list) anti_adj_list[v];

          // make sure true_adj_list.at() doesn't fail
          for (auto [v, _] : anti_adj_list) true_adj_list[v];
      }

      /**
       * unchecked! may result in duplicate/invalid edges
       */
      SmallGraph &add_anti_edge(uint32_t u, uint32_t v)
      {
        anti_adj_list[u].push_back(v);
        anti_adj_list[v].push_back(u);

        if (labelling == Graph::PARTIALLY_LABELLED || labelling == Graph::LABELLED)
        {
          // may have added a anti-vertex: in which case we need to give it a label
          if (v > num_vertices())
          {
            labels.push_back(static_cast<uint32_t>(-1));
          }
        }

        true_adj_list[u];
        true_adj_list[v];

        return *this;
      }

      /**
       * unchecked! may result in duplicate/invalid edges
       */
      SmallGraph &add_edge(uint32_t u, uint32_t v)
      {
        true_adj_list[u].push_back(v);
        true_adj_list[v].push_back(u);

        if (labelling == Graph::PARTIALLY_LABELLED || labelling == Graph::LABELLED)
        {
          // may have added a vertex: in which case we need to give it a label
          if (v > num_vertices())
          {
            labels.push_back(static_cast<uint32_t>(-3)); // just some random label
          }
        }

        anti_adj_list[u];
        anti_adj_list[v];

        return *this;
      }

      SmallGraph &set_label(uint32_t u, uint32_t l)
      {
        // resize always: don't assume all edges have already been added
        labels.resize(std::max({u, num_vertices(), static_cast<uint32_t>(labels.size())}));

        labels[u-1] = l;
        labelling = l == static_cast<uint32_t>(-1) ? Graph::PARTIALLY_LABELLED : Graph::LABELLED;

        return *this;
      }

      bool is_anti_vertex(uint32_t v) const
      {
        return !anti_adj_list.at(v).empty() && true_adj_list.at(v).empty();
      }

      SmallGraph &remove_edge(uint32_t u, uint32_t v)
      {
        if (!is_anti_vertex(u) && !is_anti_vertex(v))
        {
          std::erase(true_adj_list[u], v);
          std::erase(true_adj_list[v], u);
        }

        std::erase(anti_adj_list[u], v);
        std::erase(anti_adj_list[v], u);

        return *this;
      }

      /**
       * This is very expensive! It exists only for testing/debug purposes
       */
      bool operator==(const SmallGraph &other) const
      {
        // XXX: is there a better way to warn? Maybe suggest what to do instead
        utils::Log{}
          << "WARNING: comparing SmallGraphs for equality is expensive and should be avoided"
          << "\n";
        return bliss_graph()->cmp(*other.bliss_graph()) == 0;
      }
  };

  class AnalyzedPattern
  {
    public:
      SmallGraph query_graph;
      std::vector<SmallGraph> vgs; // all the possible permutations of the rbi

      std::vector<std::vector<std::vector<uint32_t>>> qs;
      std::vector<std::vector<uint32_t>> cond_adj;
      // important! conditions show only a subset of symmetric vertices
      std::vector<std::pair<uint32_t, uint32_t>> conditions;
      std::vector<uint32_t> aut_map;
      uint32_t nautsets = 0;

      // for storing all the possible automorphism mapping for the unlabeled query graph
      // used to generate canonical labelings when inputing labels 
      std::vector<std::vector<uint32_t>> aut_unlabeled_mappings;
      std::vector<uint32_t> aut_sorted_v;

      std::vector<uint32_t> ncore_vertices;
      std::vector<uint32_t> anti_vertices;

      // vmap[i][j][k] is the query_graph vertex corresponding to
      // the jth vertex in the kth query sequence of the ith vgs
      std::vector<std::vector<std::vector<uint32_t>>> vmap;
      std::vector<uint32_t> global_order;
      std::vector<std::vector<uint32_t>> qo_book;
      // bounds[i] gives a list of potential bounds for ith non-core vertex
      // take the min/max of the list as necessary
      std::vector<std::vector<uint32_t>> lower_bounds;
      std::vector<std::vector<uint32_t>> upper_bounds;

      std::vector<uint32_t> sibling_groups;
      std::vector<bool> check_sibg_bound;

      std::vector<std::vector<uint32_t>> order_groups;
      std::vector<uint32_t> candidate_idxs;

      // sets of non-core vertices with partial orderings between them, but with no orderings across sets
      std::vector<std::vector<uint32_t>> indsets;

      SmallGraph rbi_v; // core pattern for matching

      bool is_star = false;

      bool m_is_clique_flag;

      uint64_t get_mem_usage() {
        uint64_t mem_usage = 0;
        
        auto approximate2DSize = [](const std::vector<std::vector<uint32_t>>& data) {
            size_t totalSize = sizeof(data);
            totalSize += data.capacity() * sizeof(std::vector<uint32_t>);
            for (const auto& row : data) {
                totalSize += sizeof(row);
                totalSize += row.capacity() * sizeof(uint32_t);
            }
            return totalSize;
        };

        // Lambda for 3D vector
        auto approximate3DSize = [](const std::vector<std::vector<std::vector<uint32_t>>>& data) {
            size_t totalSize = sizeof(data);
            totalSize += data.capacity() * sizeof(std::vector<std::vector<uint32_t>>);
            for (const auto& plane : data) {
                totalSize += sizeof(plane);
                totalSize += plane.capacity() * sizeof(std::vector<uint32_t>);
                for (const auto& row : plane) {
                    totalSize += sizeof(row);
                    totalSize += row.capacity() * sizeof(uint32_t);
                }
            }
            return totalSize;
        };

        mem_usage += query_graph.get_mem_usage();

        mem_usage += vgs.capacity() * sizeof(SmallGraph);
        for (const auto& vg : vgs) {
            mem_usage += vg.get_mem_usage();
        }

        mem_usage += approximate3DSize(qs);
        mem_usage += approximate2DSize(cond_adj);

        mem_usage += conditions.capacity() * sizeof(std::pair<uint32_t, uint32_t>);
        for (const auto& cond : conditions) {
            mem_usage += sizeof(cond) + sizeof(uint32_t) * 2;
        }

        mem_usage += aut_map.capacity() * sizeof(uint32_t);
        mem_usage += sizeof(uint32_t);

        mem_usage += approximate2DSize(aut_unlabeled_mappings);
        mem_usage += aut_sorted_v.capacity() * sizeof(uint32_t);

        mem_usage += ncore_vertices.capacity() * sizeof(uint32_t);
        mem_usage += anti_vertices.capacity() * sizeof(uint32_t);

        mem_usage += approximate3DSize(vmap);
        mem_usage += global_order.capacity() * sizeof(uint32_t);
        mem_usage += approximate2DSize(qo_book);

        mem_usage += approximate2DSize(lower_bounds);
        mem_usage += approximate2DSize(upper_bounds);

        mem_usage += sibling_groups.capacity() * sizeof(uint32_t);
        mem_usage += check_sibg_bound.capacity() * sizeof(bool);

        mem_usage += approximate2DSize(order_groups);
        mem_usage += candidate_idxs.capacity() * sizeof(uint32_t);
        mem_usage += approximate2DSize(indsets);

        return mem_usage;
      }

      AnalyzedPattern() {}

      AnalyzedPattern(const SmallGraph &p)
        : query_graph(p)
      {
        check_connected();
        get_anti_vertices();
        check_anti_vertices();
        check_labels();
        conditions = get_conditions();
        build_rbi_graph();
      }

      AnalyzedPattern(std::string inputfile)
        : query_graph(inputfile)
      {
        check_connected();
        get_anti_vertices();
        check_anti_vertices();
        check_labels();
        conditions = get_conditions();
        build_rbi_graph();
      }

      Graph::Labelling labelling_type() const
      {
        return query_graph.labelling;
      }


      bool is_anti_vertex(uint32_t v) const
      {
        return query_graph.is_anti_vertex(v);
      }


      /**
       * If the pattern is edge-induced, returns whether this pattern has
       * anti-edges connected to regular vertices
       *
       * If the pattern is vertex-induced, returns false
       */
      bool has_anti_edges() const
      {
        if (anti_vertices.empty())
        {
          if (query_graph.num_anti_edges() == 0) return false;
        }
        else
        {
          uint32_t ae = 0;
          for (uint32_t av : anti_vertices)
          {
            ae += query_graph.anti_adj_list.at(av).size();
          }

          // all anti-edges come from anti-vertices
          if (ae == query_graph.num_anti_edges()) return false;
        }

        // false iff vertex-induced
        uint32_t m = query_graph.num_anti_edges() + query_graph.num_true_edges();
        uint32_t n = query_graph.num_vertices();
        return m != (n*(n-1))/2;
      }

      void check_connected() const
      {
        if (!is_connected(query_graph.v_list(), query_graph.true_adj_list))
        {
          throw std::runtime_error(query_graph.to_string() + " is not connected and cannot be matched.");
        }
      }

      void check_labels() const
      {
        if (labelling_type() == Graph::PARTIALLY_LABELLED)
        {
          uint32_t l = std::count(query_graph.labels.cbegin(),
              query_graph.labels.cend(),
              static_cast<uint32_t>(-1));

          if (l > 1)
          {
            throw std::runtime_error("Cannot match multiple unlabelled vertices in a partially labelled pattern. Try building up to this pattern from a smaller partially labelled pattern.");
          }
          else if (l < 1)
          {
            throw std::runtime_error("Partially-labelled pattern has no '*'-labelled vertex");
          }
        }
      }

      void check_anti_vertices() const
      {
        for (uint32_t av : anti_vertices)
        {
          // make sure these are actually anti-vertices
          // don't know how this could happen but can never be too careful
          if (!is_anti_vertex(av))
          {
            throw std::runtime_error(std::to_string(av) + " mistakenly classified as anti-vertex.");
          }

          // make sure anti-vertex comes after all regular vertices
          if (av <= query_graph.num_vertices())
          {
            throw std::runtime_error(std::to_string(av) + " has a smaller ID than the regular vertices");
          }

          // make sure anti-vertices aren't connected to other anti-vertices
          for (uint32_t v : query_graph.get_anti_neighbours(av))
          {
            if (is_anti_vertex(v))
            {
              throw std::runtime_error("Anti-vertex " + std::to_string(av) + " is connected to another anti-vertex " + std::to_string(v) + "; this pattern is impossible to match");
            }
          }
        }
      }

      void get_anti_vertices()
      {
        for (const auto &lst : query_graph.anti_adj_list)
        {
          uint32_t v = lst.first;
          if (is_anti_vertex(v))
          {
            anti_vertices.push_back(v);
          }
        }
      }

      bool is_clique() const
      {
        assert(query_graph.num_vertices() != 0);
        uint32_t n = query_graph.num_vertices();
        return n > 2 && anti_vertices.empty() && query_graph.num_true_edges() == (n*(n-1))/2;
      }

      uint32_t match_po(const std::vector<uint32_t> &v_list, const std::vector<std::pair<uint32_t, uint32_t>> &po)
      {
          uint32_t internal_po_count = 0;
          for (const auto &po_pair : po)
          {
              if (utils::search(v_list, po_pair.first) && utils::search(v_list, po_pair.second))
              {
                  internal_po_count++;
              }
          }
          return internal_po_count;
      }

      bool is_connected(const std::set<uint32_t> &vertex_set, const std::unordered_map<uint32_t, std::vector<uint32_t>> &adj_list) const
      {
          std::vector<uint32_t> vertex_cover(vertex_set.cbegin(), vertex_set.cend());
          return is_connected(vertex_cover, adj_list);
      }

      bool is_connected(const std::vector<uint32_t> &vertex_cover, const std::unordered_map<uint32_t, std::vector<uint32_t>> &adj_list) const
      {
          std::vector<std::vector<uint32_t>> graph(*max_element(vertex_cover.begin(), vertex_cover.end()) + 1);
          for (auto &[v, adj] : adj_list)
          {
            if (!adj.empty())
            {
              graph[v] = adj;
            }
          }
          std::vector<bool> visited(graph.size() + 1, true);

          for (auto vertex_id : vertex_cover)
          {
              visited[vertex_id] = false;
          }
          std::queue<int> q;
          q.push(vertex_cover[0]);
          visited[vertex_cover[0]] = true;
          while (!q.empty())
          {
              uint32_t current_node = q.front();
              q.pop();
              for (auto vertex_id : graph[current_node])
              {
                  if (!visited[vertex_id])
                  {
                      q.push(vertex_id);
                      visited[vertex_id] = true;
                  }
              }
          }
          for (size_t i = 1; i <= graph.size(); i++)
          {
              if (!visited[i])
                  return false;
          }
          return true;
      }

      SmallGraph get_mvcv(uint32_t id, uint32_t *status)
      {
        if (is_clique() && labelling_type() == Graph::UNLABELLED)
        {
          std::vector<std::pair<uint32_t, uint32_t>> edge_list;
          for (uint32_t u = 1; u < query_graph.num_vertices(); ++u)
          {
            for (uint32_t v = u+1; v < query_graph.num_vertices(); ++v)
            {
              edge_list.emplace_back(u, v);
            }
          }

          return edge_list;
        }

        std::set<uint32_t> vertex_cover;
        // this ensures anti-vertex is never chosen so long as num_vertices()
        // counts regular vertices, since we start at num_vertices() and go down
        uint32_t vid = query_graph.num_vertices();
        while (id)
        {
            if (id % 2)
                vertex_cover.insert(vid);
            vid -= 1;
            id /= 2;
        }

        SmallGraph v_cover_graph;
        for (uint32_t v : vertex_cover)
        {
          v_cover_graph.true_adj_list[v];
          v_cover_graph.anti_adj_list[v];
        }

        if (labelling_type() == Graph::LABELLED || labelling_type() == Graph::PARTIALLY_LABELLED)
        {
          v_cover_graph.labels.resize(query_graph.num_vertices());
        }
        for (const auto &[u, nbrs] : query_graph.true_adj_list)
        {
          for (uint32_t v : nbrs)
          {
            if (u > v) continue;
            bool e1 = (vertex_cover.find(u) != vertex_cover.end());
            bool e2 = (vertex_cover.find(v) != vertex_cover.end());
            if (e1 && e2)
            {
              v_cover_graph.true_adj_list[u].push_back(v);
              v_cover_graph.true_adj_list[v].push_back(u);

              if (labelling_type() == Graph::LABELLED || labelling_type() == Graph::PARTIALLY_LABELLED)
              {
                v_cover_graph.labels[u-1] = query_graph.labels[u-1];
                v_cover_graph.labels[v-1] = query_graph.labels[v-1];
              }
            }
            if (!e1 && !e2)
            {
              *status = -1;
              return v_cover_graph;
            }
          }
        }

        for (const auto &[u, nbrs] : query_graph.anti_adj_list)
        {
          for (uint32_t v : nbrs)
          {
            if (u > v) continue;

            // for safety: explicitly check to disallow anti-vertices
            // don't need to cover anti-vertex edges: hence we never select an anti-vertex
            if (is_anti_vertex(u) || is_anti_vertex(v)) continue;

            bool e1 = (vertex_cover.find(u) != vertex_cover.end());
            bool e2 = (vertex_cover.find(v) != vertex_cover.end());
            if (e1 && e2)
            {
              // it's an anti edge
              v_cover_graph.anti_adj_list[u].push_back(v);
              v_cover_graph.anti_adj_list[v].push_back(u);

              if (labelling_type() == Graph::LABELLED || labelling_type() == Graph::PARTIALLY_LABELLED)
              {
                v_cover_graph.labels[u-1] = query_graph.labels[u-1];
                v_cover_graph.labels[v-1] = query_graph.labels[v-1];
              }
            }
            if (!e1 && !e2)
            {
              *status = -1;
              return v_cover_graph;
            }
          }
        }

        if (!is_connected(vertex_cover, v_cover_graph.true_adj_list))
        {
          *status = -1;
        }

        return v_cover_graph;
      }

      bool is_valid_qseq(const std::vector<uint32_t> &v_list, std::vector<std::pair<uint32_t, uint32_t>> po)
      {
          for (auto po_pair : po)
          {
              bool matched = false;
              for (size_t i = 0; i < v_list.size(); i++)
              {
                  for (size_t j = i + 1; j < v_list.size(); j++)
                  {
                      if (po_pair.first == v_list[i] && po_pair.second == v_list[j])
                      {
                          matched = true;
                          break;
                      }
                  }
                  if (matched)
                      break;
              }
              if (!matched)
                  return false;
          }
          return true;
      }

      SmallGraph normalize_vseq(std::vector<uint32_t> vseq, const SmallGraph &patt)
      {
        std::map<uint32_t, uint32_t> v_map;
        uint32_t new_vid = 0;
        for (auto vertex_id : vseq)
        {
            v_map.insert({vertex_id, new_vid + 1});
            new_vid++;
        }
        SmallGraph n_vseq;
        n_vseq.labels.resize(new_vid);
        for (auto &v : vseq)
        {
          uint32_t current_vid = v_map.find(v)->second;
          for (size_t j = 0; j < patt.true_adj_list.at(v).size(); j++)
          {
            uint32_t old_nbr_vid = patt.true_adj_list.at(v)[j];
            uint32_t new_nbr_vid = v_map.find(old_nbr_vid)->second;

            if (labelling_type() == Graph::LABELLED || labelling_type() == Graph::PARTIALLY_LABELLED)
            {
              n_vseq.labels[new_nbr_vid-1] = patt.labels[old_nbr_vid-1];
            }

            n_vseq.true_adj_list[current_vid].push_back(new_nbr_vid);
          }

          if (!patt.anti_adj_list.at(v).empty())
          {
            for (size_t j = 0; j < patt.anti_adj_list.at(v).size(); j++)
            {
              uint32_t old_nbr_vid = patt.anti_adj_list.at(v)[j];
              uint32_t new_nbr_vid = v_map.find(old_nbr_vid)->second;

              if (labelling_type() == Graph::LABELLED || labelling_type() == Graph::PARTIALLY_LABELLED)
              {
                n_vseq.labels[new_nbr_vid-1] = patt.labels[old_nbr_vid-1];
              }

              n_vseq.anti_adj_list[current_vid].push_back(new_nbr_vid);
            }
          }
        }

        for (auto [u, _] : n_vseq.true_adj_list)
        {
          n_vseq.anti_adj_list[u];
        }

        for (auto [u, _] : n_vseq.anti_adj_list)
        {
          n_vseq.true_adj_list[u];
        }

        return n_vseq;
      }

      bool is_same_vseq(SmallGraph &vs1, SmallGraph &vs2)
      {
          assert(vs1.true_adj_list.size() == vs2.true_adj_list.size());

          if ((labelling_type() == Graph::LABELLED || labelling_type() == Graph::PARTIALLY_LABELLED)
              && vs1.labels != vs2.labels)
          {
            return false;
          }

          for (auto &v : vs1.v_list())
          {
              if (vs2.true_adj_list[v].size() != vs1.true_adj_list[v].size())
              {
                  return false;
              }

              if (vs2.anti_adj_list[v].size() != vs1.anti_adj_list[v].size())
              {
                  return false;
              }

              sort(vs1.true_adj_list[v].begin(), vs1.true_adj_list[v].end());
              sort(vs2.true_adj_list[v].begin(), vs2.true_adj_list[v].end());

              for (size_t j = 0; j < vs2.true_adj_list[v].size(); j++)
              {
                  if (vs2.true_adj_list[v][j] != vs1.true_adj_list[v][j])
                      return false;
              }

              sort(vs1.anti_adj_list[v].begin(), vs1.anti_adj_list[v].end());
              sort(vs2.anti_adj_list[v].begin(), vs2.anti_adj_list[v].end());

              for (size_t j = 0; j < vs2.anti_adj_list[v].size(); j++)
              {
                  if (vs2.anti_adj_list[v][j] != vs1.anti_adj_list[v][j])
                      return false;
              }
          }

          return true;
      }

      std::vector<SmallGraph> remove_duplicate_vseq(std::vector<SmallGraph> vseq)
      {
          std::vector<SmallGraph> unique_vseq;
          for (size_t i = 0; i < vseq.size(); i++)
          {
              bool is_dup = false;
              for (size_t j = i + 1; j < vseq.size(); j++)
              {
                  if (is_same_vseq(vseq[i], vseq[j]))
                  {
                      is_dup = true;
                      break;
                  }
              }
              if (!is_dup)
              {
                  unique_vseq.push_back(vseq[i]);
              }
          }
          return unique_vseq;
      }

      uint32_t num_aut_sets() const
      {
        return nautsets;
      }

      std::vector<std::pair<uint32_t, uint32_t>> get_conditions()
      {
        std::vector<std::pair<uint32_t, uint32_t>> result;
        // XXX: and no anti-edges or vertices, and no labels
        if (is_clique() && labelling_type() == Graph::UNLABELLED)
        {
          for (uint32_t u = 1; u <= query_graph.num_vertices(); ++u)
          {
            for (uint32_t v = u+1; v <= query_graph.num_vertices(); ++v)
            {
              result.emplace_back(u, v);
            }
          }
          aut_map.resize(query_graph.num_vertices(), 0);
          nautsets = 1;

          // aut_mappings is empty here
          // the canonical labeling of cliques is just sorting the labels
        }
        else
        {
          bliss::Graph bliss_qg;
          uint32_t max_v = query_graph.num_vertices();

          std::vector<uint32_t> mapping(max_v);
          // construct bliss graph with vertices sorted by degree
          std::vector<uint32_t> degs(max_v);
          // regular vertex anti-edges should not

          std::vector<std::vector<uint32_t>> nbr_degs(max_v);

          for (const auto &[u, nbrs] : query_graph.true_adj_list)
          {
            // anti-vertices will still be in true_adj_list with empty lists
            if (!nbrs.empty())
            {
              degs[u-1] = nbrs.size();
              for (uint32_t v : nbrs)
              {
                nbr_degs[u-1].push_back(v);
              }
            }
          }

          std::vector<uint32_t> sorted_v(max_v);
          for (uint32_t i = 0; i < max_v; ++i)
          {
            sorted_v[i] = i;
          }

          if (labelling_type() != Graph::UNLABELLED && labelling_type() != Graph::DISCOVER_LABELS)
          {
            std::sort(sorted_v.begin(), sorted_v.end(),
                [&degs, &nbr_degs, this](uint32_t a, uint32_t b)
                {
                  return degs[a] > degs[b]
                    || (degs[a] == degs[b] && nbr_degs[a] > nbr_degs[b])
                    || (degs[a] == degs[b] && nbr_degs[a] == nbr_degs[b] && query_graph.labels[a] < query_graph.labels[b]);
                });
          }
          else
          {
            std::sort(sorted_v.begin(), sorted_v.end(),
                [&degs, &nbr_degs](uint32_t a, uint32_t b)
                {
                  return degs[a] > degs[b]
                    || (degs[a] == degs[b] && nbr_degs[a] > nbr_degs[b]);
                    //|| (degs[a] == degs[b] && nbr_degs[a] == nbr_degs[b] && a > b);
                });
          }

          for (uint32_t i = 0; i < max_v; ++i)
          {
            mapping[sorted_v[i]] = i;
          }

          if (labelling_type() == Graph::LABELLED || labelling_type() == Graph::PARTIALLY_LABELLED)
          {
            for (size_t i = 0; i < max_v; i++)
            {
              bliss_qg.add_vertex(query_graph.labels[sorted_v[i]]);
            }
          }
          else
          {
            for (size_t i = 0; i < max_v; i++)
            {
                bliss_qg.add_vertex(0);
            }
          }

          for (const auto &[u, nbrs] : query_graph.true_adj_list)
          {
            for (uint32_t v : nbrs)
            {
              if (u < v)
              {
                bliss_qg.add_edge(mapping[u - 1], mapping[v - 1]);
              }
            }
          }

          // give anti-vertices special label
          uint32_t vv = max_v;
          for (uint32_t av : anti_vertices)
          {
            bliss_qg.add_vertex(static_cast<uint32_t>(-2));
            for (uint32_t avn : query_graph.anti_adj_list.at(av))
            {
              bliss_qg.add_edge(vv, mapping[avn - 1]);
            }
            vv += 1;
          }

          auto conds = PO::findPOs(bliss_qg);

          for (const auto &cond : conds)
          {
            // make sure anti-vertex conditions are not used
            if (cond.first <= max_v && cond.second <= max_v)
            {
              uint32_t u = sorted_v[cond.first-1] + 1;
              uint32_t v = sorted_v[cond.second-1] + 1;
              assert(!is_anti_vertex(u) && !is_anti_vertex(v));
              result.emplace_back(u, v);
            }
            else
            {
              // anti-vertex should never be symmetric with regular vertices!
              assert(is_anti_vertex(cond.first) && is_anti_vertex(cond.second));
            }
          }

          auto autsets = PO::automorphicSets(bliss_qg);

          aut_map.resize(query_graph.num_vertices());
          for (const auto &set : autsets)
          {
            for (auto v : set)
            {
              if (v < max_v) // anti-vertices will only be automorphic to other anti-vertices
              {
                aut_map[sorted_v[v]] = nautsets;
              }
            }

            nautsets += 1;
          }

          // if (labelling_type() == Graph::UNLABELLED) {
            // only the unlabeled case need to do canonical labeling generation
          auto aut_label_mappings = PO::getAutomorphisms(bliss_qg);
          
          if (is_clique() && aut_label_mappings.size() == 0)
          {
            printf("current graph: %s\n", query_graph.to_string().c_str());
            printf("aut_label_mappings size: %lu\n", aut_label_mappings.size());

            // populate all possible automorphisms for cliques
            for (uint32_t i = 0; i < query_graph.num_vertices(); ++i)
            {
              std::vector<uint32_t> aut_mapping(query_graph.num_vertices());
              for (uint32_t j = 0; j < query_graph.num_vertices(); ++j)
              {
                aut_mapping[j] = (i + j) % query_graph.num_vertices();
              }
              aut_label_mappings.push_back(aut_mapping);
            }

            //print all aut_mappings
            printf("All automorphisms for clique:\n");
            for (const auto &mapping : aut_label_mappings)
            {
              for (const auto &v : mapping)
              {
                printf("%u ", v);
              }
              printf("\n");
            }
            printf("\n");
            
          }

          aut_unlabeled_mappings = aut_label_mappings;
          aut_sorted_v = sorted_v;
          // }
        }


        // turn off conditions:
        // result = {};

        cond_adj.resize(query_graph.num_vertices());
        for (const auto &cond : result)
        {
          cond_adj[cond.first-1].push_back(cond.second-1);
          cond_adj[cond.second-1].push_back(cond.first-1);
        }

        return result;
      }

      // an independent function t generate the automorphism mappings for the unlabeled query graph
      // for query graphs that is originally unlabeled, the aut_mappings will be generated in get_conditions
      // depricated function, to be removed in the future
      void gen_unlabeled_autmorphism_mappings() {
        bliss::Graph bliss_qg;
        uint32_t max_v = query_graph.num_vertices();

        std::vector<uint32_t> mapping(max_v);
        // construct bliss graph with vertices sorted by degree
        std::vector<uint32_t> degs(max_v);
        // regular vertex anti-edges should not

        std::vector<std::vector<uint32_t>> nbr_degs(max_v);

        // TODO: add cluque check here

        for (const auto &[u, nbrs] : query_graph.true_adj_list)
        {
          // anti-vertices will still be in true_adj_list with empty lists
          if (!nbrs.empty())
          {
            degs[u-1] = nbrs.size();
            for (uint32_t v : nbrs)
            {
              nbr_degs[u-1].push_back(v);
            }
          }
        }

        std::vector<uint32_t> sorted_v(max_v);
        for (uint32_t i = 0; i < max_v; ++i)
        {
          sorted_v[i] = i;
        }


        std::sort(sorted_v.begin(), sorted_v.end(),
            [&degs, &nbr_degs](uint32_t a, uint32_t b)
            {
              return degs[a] > degs[b]
                || (degs[a] == degs[b] && nbr_degs[a] > nbr_degs[b]);
                //|| (degs[a] == degs[b] && nbr_degs[a] == nbr_degs[b] && a > b);
            });

        for (uint32_t i = 0; i < max_v; ++i)
        {
          mapping[sorted_v[i]] = i;
        }

        // add vertex as unlabeled
        for (size_t i = 0; i < max_v; i++)
        {
            bliss_qg.add_vertex(0);
        }


        for (const auto &[u, nbrs] : query_graph.true_adj_list)
        {
          for (uint32_t v : nbrs)
          {
            if (u < v)
            {
              bliss_qg.add_edge(mapping[u - 1], mapping[v - 1]);
            }
          }
        }

        // give anti-vertices special label
        uint32_t vv = max_v;
        for (uint32_t av : anti_vertices)
        {
          bliss_qg.add_vertex(static_cast<uint32_t>(-2));
          for (uint32_t avn : query_graph.anti_adj_list.at(av))
          {
            bliss_qg.add_edge(vv, mapping[avn - 1]);
          }
          vv += 1;
        }

        auto aut_label_mappings = PO::getAutomorphisms(bliss_qg);
        DEBUG_PRINT("Function call gen canonical: Check Unlabeled Automorphism group size: %lu\n", aut_label_mappings.size());

        INFO_PRINT("Function call gen canonical");

        aut_unlabeled_mappings = aut_label_mappings;
        aut_sorted_v = sorted_v;
        
      }

      std::pair<std::vector<uint32_t>, std::vector<uint32_t>> get_canonical_labeling_and_vseq(std::vector<uint32_t> input_labels, std::vector<uint32_t> input_vseq)
      {
        std::vector<uint32_t> mapped_vseq = input_vseq;
        std::vector<uint32_t> mapped_labels = input_labels;

        if (is_clique()) {
          std::vector<size_t> indices(input_labels.size());
          for (size_t i = 0; i < indices.size(); ++i) {
              indices[i] = i;
          }

          // Sort the indices based on the values in vector 'a'
          std::sort(indices.begin(), indices.end(), [&input_labels](size_t i1, size_t i2) {
              return input_labels[i1] < input_labels[i2];
          });

          // Apply the sorted order to both 'a' and 'b'
          for (size_t i = 0; i < indices.size(); ++i) {
              mapped_vseq[i] = input_vseq[indices[i]];
              mapped_labels[i] = input_labels[indices[i]];
          }

        } else {
          DEBUG_PRINT("Unlabeled Automorphism group size: %lu\n", aut_unlabeled_mappings.size());
          
          std::vector<uint32_t> tmp_mapped_labels(query_graph.num_vertices());
          std::vector<uint32_t> tmp_mapped_vseq(query_graph.num_vertices());
          
          for (auto &&f : aut_unlabeled_mappings)
          {
            for (size_t i = 0; i < query_graph.num_vertices(); i++)
            {
              tmp_mapped_labels[i] = input_labels[aut_sorted_v[f[i]]];
              tmp_mapped_vseq[i] = input_vseq[aut_sorted_v[f[i]]];
            }

            if (tmp_mapped_labels < mapped_labels)
            {
              mapped_labels = tmp_mapped_labels;
              mapped_vseq = tmp_mapped_vseq;
            }
          }
        }

        DEBUG_PRINT("Canonical labels: %s\n", utils::vec_to_string(mapped_labels).c_str());
        DEBUG_PRINT("Canonical vseq: %s\n", utils::vec_to_string(mapped_vseq).c_str());

        return std::make_pair(mapped_labels, mapped_vseq);
      }

      void update_canonical_labeling_and_vseq(std::vector<uint32_t>& input_labels,
                                     std::vector<uint32_t>& input_vseq)
      {
          if (is_clique()) {
              // Reorder input_labels and input_vseq in place based on the sorted order of input_labels
              std::vector<size_t> indices(input_labels.size());
              for (size_t i = 0; i < indices.size(); ++i) {
                  indices[i] = i;
              }

              // Sort the indices according to the values in input_labels
              std::sort(indices.begin(), indices.end(), 
                        [&input_labels](size_t i1, size_t i2) {
                            return input_labels[i1] < input_labels[i2];
                        });

              // Create temporaries to store the rearranged data
              std::vector<uint32_t> temp_labels(indices.size());
              std::vector<uint32_t> temp_vseq(indices.size());
              
              // Apply the new ordering
              for (size_t i = 0; i < indices.size(); ++i) {
                  temp_labels[i] = input_labels[indices[i]];
                  temp_vseq[i]   = input_vseq[indices[i]];
              }

              // Copy back into the original vectors (now input_labels and input_vseq are updated in place)
              input_labels = std::move(temp_labels);
              input_vseq   = std::move(temp_vseq);
          }
          else {
              DEBUG_PRINT("Unlabeled Automorphism group size: %lu\n", aut_unlabeled_mappings.size());

              // Keep track of the "best" (canonical) arrangement
              std::vector<uint32_t> best_labels = input_labels;
              std::vector<uint32_t> best_vseq   = input_vseq;

              // Temporary containers used during each comparison
              std::vector<uint32_t> tmp_mapped_labels(query_graph.num_vertices());
              std::vector<uint32_t> tmp_mapped_vseq  (query_graph.num_vertices());

              for (auto&& f : aut_unlabeled_mappings) {
                  for (size_t i = 0; i < query_graph.num_vertices(); i++) {
                      tmp_mapped_labels[i] = input_labels[aut_sorted_v[f[i]]];
                      tmp_mapped_vseq[i]   = input_vseq  [aut_sorted_v[f[i]]];
                  }

                  if (tmp_mapped_labels < best_labels) {
                      best_labels = tmp_mapped_labels;
                      best_vseq   = tmp_mapped_vseq;
                  }
              }

              // Update the original vectors in place with the best (canonical) arrangement
              input_labels = std::move(best_labels);
              input_vseq   = std::move(best_vseq);
          }

          DEBUG_PRINT("Canonical labels: %s\n", utils::vec_to_string(input_labels).c_str());
          DEBUG_PRINT("Canonical vseq: %s\n", utils::vec_to_string(input_vseq).c_str());
      }

      std::vector<std::vector<uint32_t>> get_aut_unlabeled_mappings() {
        return aut_unlabeled_mappings;
      }

      std::vector<uint32_t> get_aut_sorted_v() {
        return aut_sorted_v;
      }

      void get_rbi_v()
      {
        uint32_t status = 0;
        uint32_t po_match_count = 0;
        if (is_clique() && labelling_type() == Graph::UNLABELLED)
        {
          rbi_v = get_mvcv(1, &status);
        }
        else
        {
          uint32_t v_count = query_graph.num_vertices();
          // DEBUG_PRINT("get_rbi_v v_count: %d\n", v_count);
          for (int32_t i = 1; i <= (1 << query_graph.num_vertices()) - 1; i++)
          {
            status = 0;
            SmallGraph vertex_cover = get_mvcv(i, &status);
            if (status == 0)
            {
              if (vertex_cover.num_vertices() == v_count)
              {
                uint32_t current_po_match_count = match_po(vertex_cover.v_list(), conditions);
                if (current_po_match_count > po_match_count)
                {
                  po_match_count = current_po_match_count;
                  rbi_v = vertex_cover;
                  v_count = vertex_cover.num_vertices();
                }
                else if (current_po_match_count == po_match_count)
                {
                  if (vertex_cover.num_true_edges() >= rbi_v.num_true_edges())
                  {
                    rbi_v = vertex_cover;
                    v_count = vertex_cover.num_vertices();
                  }
                }
              }
              else if (vertex_cover.num_vertices() < v_count)
              {
                rbi_v = vertex_cover;
                v_count = vertex_cover.num_vertices();
              }
            }
          }
        }
      }

      // XXX: this is wrong, no? rbi_v is normalized! need to convert it to
      // core vertex through vmap or whatever
      bool is_core_vertex(uint32_t v) const
      {
        return rbi_v.true_adj_list.contains(v);
      }

      void get_matching_groups()
      {
        // Sibling groups share the same candidate set.
        // Order groups are totally ordered subsets of sibling groups.
        // Non-core-independent vertices are non-core vertices independent of the
        // other non-core vertices (i.e. not in any order group). They may be still
        // dependent on core vertices.
        // So, we need to generate sibling groups, and for each one
        // generate order groups and non-core-independent vertices
        std::vector<std::vector<uint32_t>> cond_outadj(query_graph.num_vertices());
        for (const auto &cond : conditions)
        {
          cond_outadj[cond.first - 1].push_back(cond.second - 1);
        }

        // put the noncore vertices in their partial ordering
        // note that anti-vertices should not be present in sibling/order groups
        std::vector<bool> visited(query_graph.num_vertices(), false);
        std::vector<uint32_t> ordering;
        for (uint32_t nrv = 1; nrv <= query_graph.num_vertices(); ++nrv)
        {
          if (visited[nrv-1] || // visited
              is_core_vertex(nrv) || // core vertex
              is_anti_vertex(nrv)) // anti-vertex
          {
            continue;
          }

          std::queue<uint32_t> q;
          q.push(nrv-1);
          while (!q.empty())
          {
            uint32_t v = q.front();
            q.pop();
            ordering.push_back(v+1);

            for (uint32_t s : cond_outadj[v])
            {
              if (!visited[s] && !is_core_vertex(s+1))
              {
                visited[s] = true;
                q.push(s);
              }
            }
          }
        }

        // now we group them with their siblings
        std::vector<bool> visited2(ordering.size(), false);
        for (uint32_t i = 0; i < ordering.size(); ++i)
        {
          if (visited2[i]) continue;

          std::vector<uint32_t> group = {ordering[i]};
          for (uint32_t j = i+1; j < ordering.size(); ++j)
          {
            // have same candidate sets
            if (query_graph.true_adj_list.at(ordering[i]) == query_graph.true_adj_list.at(ordering[j]) &&
                query_graph.anti_adj_list.at(ordering[i]) == query_graph.anti_adj_list.at(ordering[j]))
            {
              visited2[j] = true;
              group.push_back(ordering[j]);
            }
          }

          // generate order groups
          // group are already partially ordered, just need to extract connected components
          // i.e., order groups are just indsets in a SiblingGroup's group
          std::vector<bool> visited(cond_adj.size(), false);
          for (uint32_t uu = 0; uu < group.size(); ++uu)
          {
            uint32_t u = group[uu] - 1;
            if (visited[u]) continue;
            visited[u] = true;
            std::vector<uint32_t> ordg = {u+1};

            // bfs from u to find connected component
            std::queue<uint32_t> q;
            q.push(u);
            while (!q.empty())
            {
              uint32_t v = q.front();
              q.pop();

              for (uint32_t s : cond_adj[v])
              {
                // s must be a member of the sibling group
                if (!visited[s] && utils::search(group, s+1))
                {
                  visited[s] = true;
                  q.push(s);
                  ordg.push_back(s+1);
                }
              }
            }

            // sort ordg based on the conditions. Otherwise a mismatch can
            // occur depending on the order of the input pattern vertices (for
            // example, condition 2 < 1 and order group {1, 2}) which leads to
            // 0 matches!
            std::sort(ordg.begin(), ordg.end(),
                [&cond_outadj](uint32_t u, uint32_t v)
                {
                  // u comes before v if u < v is a condition
                  return utils::search(cond_outadj[u-1], v-1);
                });


            // push sibling group after sorting so that its bounds are
            // guaranteed correct
            sibling_groups.push_back(ordg.front());
            check_sibg_bound.push_back(true);

            // now we need to check if the ordg should be broken up
            // this only happens with anti-edges.
            // e.g. [1-2][1-3][1-4](2~3)(3~4): 2 < 3 < 4 and 2 and 4 have the
            // same core neighbours. But upper_bound[2] == lower_bound[4] == 3.
            // We can only do this now that the order group is sorted wrt conds,
            // otherwise checking the previous member of the order group
            // doesn't make sense.
            if (has_anti_edges())
            {
              unsigned sz = ordg.size();
              for (unsigned i = 1; i < sz; ++i)
              {
                uint32_t u = ordg[i-1];
                uint32_t v = ordg[i];

                if (upper_bounds[u] == lower_bounds[v])
                {
                  std::vector<uint32_t> partition(&ordg[0], &ordg[i]);
                  order_groups.push_back(partition);
                  candidate_idxs.push_back(rbi_v.num_vertices() + sibling_groups.size()-1);
                  ordg.erase(ordg.begin(), std::next(ordg.begin(), i));
                  sz = ordg.size();
                  check_sibg_bound.back() = false;
                }
              }
            }

            order_groups.push_back(ordg);
            candidate_idxs.push_back(rbi_v.num_vertices() + sibling_groups.size()-1);
          }
        }

        // This drastically improves performance on 4-stars with certain labellings, when normally
        // the larger order group is scheduled first
        // Is this a general optimization? Why exactly does it matter?
        {
          // sort candidate_idxs to match sorted order_groups
          std::vector<uint32_t> sorted_candidate_idxs(candidate_idxs.size());
          std::iota(sorted_candidate_idxs.begin(), sorted_candidate_idxs.end(), 0);

          std::sort(sorted_candidate_idxs.begin(), sorted_candidate_idxs.end(),
              [&](auto i, auto j)
              {
                return order_groups[i].size() < order_groups[j].size();
              });

          std::vector<uint32_t> t(candidate_idxs.size());
          for (uint32_t i = 0; i < sorted_candidate_idxs.size(); ++i)
          {
            t[i] = candidate_idxs[sorted_candidate_idxs[i]];
          }
          candidate_idxs.assign(t.cbegin(), t.cend());

          // then sort order groups
          std::sort(order_groups.begin(), order_groups.end(), [](auto &&a, auto &&b) { return a.size() < b.size(); });
        }
      }

      // connected components of graph given by conditions
      void get_indsets()
      {
        std::vector<bool> visited(query_graph.num_vertices(), false);
        for (uint32_t u = 0; u < query_graph.num_vertices(); ++u)
        {
          if (visited[u]) continue;
          visited[u] = true;
          uint32_t indset_idx = indsets.size();
          indsets.push_back({u+1});

          // bfs from u to find connected component
          std::queue<uint32_t> q;
          q.push(u);
          while (!q.empty())
          {
            uint32_t v = q.front();
            q.pop();

            for (uint32_t s : cond_adj[v])
            {
              if (!visited[s])
              {
                visited[s] = true;
                q.push(s);
                indsets[indset_idx].push_back(s+1);
              }
            }
          }
        }
      }

      void get_bounds()
      {
          // vertices whose intersections with core parents need to be discarded from noncore candidates
          std::vector<uint32_t> core_v(rbi_v.v_list());
          for (uint32_t i = 1; i <= query_graph.num_vertices(); ++i) {
            if (!is_core_vertex(i) && !is_anti_vertex(i))
            {
              ncore_vertices.push_back(i);
            }
          }

          // get bounds
          lower_bounds.resize(query_graph.num_vertices()+1);
          upper_bounds.resize(query_graph.num_vertices()+1);
          if (is_clique() && labelling_type() == Graph::UNLABELLED)
          {
            lower_bounds[query_graph.num_vertices()].push_back(core_v.back());
          }
          else
          {
            std::unordered_map<uint32_t, std::vector<uint32_t>> lower_adj;
            std::unordered_map<uint32_t, std::vector<uint32_t>> upper_adj;
            for (uint32_t j = 0; j < conditions.size(); ++j) {
              // things smaller
              lower_adj[conditions[j].second].push_back(conditions[j].first);
              // things larger
              upper_adj[conditions[j].first].push_back(conditions[j].second);
            }

            for (uint32_t i = 0; i < ncore_vertices.size(); ++i) {
              uint32_t v = ncore_vertices[i];

              // find transitive relations that tighten the bounds
              for (uint32_t u : lower_adj[v]) {
                // u < v, so for all x < u, x is superseded by u
                // and for all x > u, u is superseded by x if x < v
                // so just need to check if there are any x > u such that x < v
                bool minimal = true;
                for (uint32_t x : upper_adj[u]) {
                  if (std::find(lower_adj[v].begin(), lower_adj[v].end(), x) != lower_adj[v].end()) {
                    minimal = false;
                    break;
                  }
                }

                // no need to consider noncore vertices: order groups handle that
                auto is_core = is_core_vertex(u);
                if (minimal && is_core) {
                  lower_bounds[v].push_back(u);
                }
              }

              for (uint32_t u : upper_adj[v]) {
                // u > v, so for all x > u, x is superseded by u
                // and for all x < u, u is superseded by x if x > v
                // so just need to check if there are any x < u such that x > v
                bool maximal = true;
                for (uint32_t x : lower_adj[u]) {
                  if (std::find(upper_adj[v].begin(), upper_adj[v].end(), x) != upper_adj[v].end()) {
                    maximal = false;
                    break;
                  }
                }

                auto is_core = is_core_vertex(u);
                if (maximal && is_core) {
                  upper_bounds[v].push_back(u);
                }
              }
            }
          }
      }

      void handle_star()
      {
        is_star = true;
        // unnecessary
        global_order = {1};

        uint32_t centre = *rbi_v.v_list().begin();
        qo_book.push_back({1});
        qs.emplace_back(std::vector<std::vector<uint32_t>>{1});
        vgs.push_back(SmallGraph());
        vgs[0].true_adj_list.insert({1, {}});
        vgs[0].anti_adj_list.insert({1, {}});
        vgs[0].set_labelling(labelling_type());
        if (!query_graph.labels.empty())
        {
          vgs[0].labels = {query_graph.labels[centre-1]};
        }
        vmap = {{{}, {centre}}};
        get_bounds();
        get_indsets();
        get_matching_groups();
      }

      void build_rbi_graph()
      {
          get_rbi_v();
          std::vector<uint32_t> core_v(rbi_v.v_list());
          // DEBUG_PRINT("build_rbi_graph core_v: %d\n", core_v.size());

          // special case for stars
          if (core_v.size() == 1) {
            handle_star();
            return;
          }

          get_bounds();
          get_indsets();
          get_matching_groups();

          std::vector<uint32_t> core_vmap;
          core_vmap.push_back(0);
          for (auto v : core_v)
          {
              core_vmap.push_back(v);
          }

          std::vector<std::pair<uint32_t, uint32_t>> core_po;
          for (const auto &po_pair: conditions)
          {
              uint32_t v1 = po_pair.first;
              uint32_t v2 = po_pair.second;
              if (utils::search(core_v, v1) && utils::search(core_v, v2))
              {
                for (uint32_t i = 1; i < core_vmap.size(); i++)
                {
                  if (v1 == core_vmap[i])
                  {
                    v1 = i;
                    break;
                  }
                }
                for (uint32_t i = 1; i < core_vmap.size(); i++)
                {
                  if (v2 == core_vmap[i])
                  {
                    v2 = i;
                    break;
                  }
                }
                core_po.push_back({v1,v2});
              }
          }

          rbi_v = normalize_vseq(core_v, rbi_v);

          std::vector<std::vector<uint32_t>> valid_qseq;
          std::vector<uint32_t> n_core_v(rbi_v.v_list());
          if (is_clique() && labelling_type() == Graph::UNLABELLED)
          {
            valid_qseq.push_back(n_core_v);
          }
          else
          {
            do
            {
                if (is_valid_qseq(n_core_v, core_po))
                    valid_qseq.push_back(n_core_v);
            } while (next_permutation(n_core_v.begin(), n_core_v.end()));
          }

          for (size_t i = 0; i < valid_qseq.size(); i++)
          {
              SmallGraph curr_vgs = normalize_vseq(valid_qseq[i], rbi_v);

              bool dup = false;
              for (size_t j = 0; j < vgs.size(); j++)
              {
                  SmallGraph past_vgs = vgs[j];
                  if (is_same_vseq(curr_vgs, past_vgs))
                  {
                      for (size_t k = 0; k < valid_qseq[i].size(); k++)
                          vmap[j][k + 1].push_back(core_vmap[valid_qseq[i][k]]);

                      qs[j].push_back(valid_qseq[i]);
                      dup = true;
                      break;
                  }
              }

              if (!dup)
              {
                  std::vector<std::vector<uint32_t>> curr_vmap(valid_qseq[i].size() + 1);
                  for (size_t k = 0; k < valid_qseq[i].size(); k++)
                      curr_vmap[k + 1].push_back(core_vmap[valid_qseq[i][k]]);

                  vmap.push_back(curr_vmap);
                  vgs.push_back(curr_vgs);
                  qs.push_back({valid_qseq[i]});
              }
          }

          global_order = rbi_v.v_list();
          build_qo_order();

          // make sure .at() never throws
          // and fix labellings
          {
            for (uint32_t i = 0; i < vgs.size(); ++i)
            {
              auto &s = vgs[i];
              for (const auto &lst : s.true_adj_list)
              {
                uint32_t v = lst.first;
                s.anti_adj_list[v];
              }

              s.set_labelling(labelling_type());
              if (s.get_labelling() != Graph::UNLABELLED && s.get_labelling() != Graph::DISCOVER_LABELS)
              {
                for (const auto &lst : s.true_adj_list)
                {
                  uint32_t v = lst.first;
                  s.set_label(v, query_graph.label(vmap[i][v][0]));
                }
              }
            }
          }

        for (uint32_t i = 0; i < rbi_v.num_vertices(); ++i)
        {
          rbi_v.anti_adj_list[i+1];
        }
      }

      void get_qo(const SmallGraph &vgs, uint32_t source, uint32_t vgs_id, std::vector<bool> &visited)
      {
        qo_book[vgs_id].push_back(source);
        visited[source] = true;
        for (auto neighbour : vgs.true_adj_list.at(source))
        {
          if (!visited[neighbour])
          {
            get_qo(vgs,neighbour,vgs_id,visited);
          }
        }
      }

      void build_qo_order()
      {
        qo_book.resize(vgs.size());
        auto vgs_id = 0;
        for(const SmallGraph &vgs : this->vgs)
        {
          std::vector<bool> visited(vgs.num_vertices()+1, false);
          get_qo(vgs, global_order[vgs.num_vertices()-1], vgs_id, visited);
          vgs_id++;
        }
      }
  };

} // namespace Peregrine

namespace std
{

  template <>
  struct hash<Peregrine::SmallGraph>
  {
    // Note! this only works if you're comparing the true edges of graphs
    std::size_t operator()(const Peregrine::SmallGraph &k) const
    {
      return k.bliss_hash();
    }
  };

  template <>
  struct equal_to<Peregrine::SmallGraph>
  {
    bool operator()(const Peregrine::SmallGraph &lhs, const Peregrine::SmallGraph &rhs) const
    {
      return lhs.bliss_graph()->cmp(*rhs.bliss_graph()) == 0;
    }
  };
}

#endif
