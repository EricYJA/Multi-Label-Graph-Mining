#include "pattern_analyzer.hh"

namespace Peregrine {

    // is_connected give a pattern, and set of sub vertices of the pattern, check if sub vertices are connected
    bool PatternAnalyzer::is_connected(int p_index, const std::unordered_set<uint32_t> &sub_vertices) {
        if (sub_vertices.empty()) return true;
        std::unordered_set<uint32_t> visited;
        std::vector<uint32_t> stack{*sub_vertices.begin()};

        while (!stack.empty()) {
            uint32_t v = stack.back();
            stack.pop_back();
            visited.insert(v);

            for (uint32_t neighbor: patterns[p_index].true_adj_list[v]) {
                if (sub_vertices.count(neighbor) && !visited.count(neighbor)) {
                    stack.push_back(neighbor);
                }
            }
        }

        return visited.size() == sub_vertices.size();
    }

    // cn_merging recursively merge neighbors combinations to find SCS
    void PatternAnalyzer::cn_merging(int p_index, int v_index,  // pattern index, vertex index,
                                     std::vector<uint32_t> &vertices,  // list of all vertices
                                     std::unordered_map<uint32_t, std::unordered_set<uint32_t>> &adj_set,  // adjacent or neighbor set
                                     std::vector<uint32_t> &n_cs,  // not connected sub vertices
                                     std::unordered_set<uint32_t> &cs, // connected sub vertices
                                     std::unordered_set<uint64_t> &scs_hash // SCS hash for maintaining unique SCS for a particular pattern
                                     ) {

        // check if scs found -> SCS U N_SCS = Total vertices
        if(n_cs.size() + cs.size() == vertices.size()) {

            // convert SCS vertices to a connected graph.
            SmallGraph scs;
            bliss::Graph bliss_qg;

            std::unordered_map<uint32_t, uint32_t > normalized_cs;
            int i=0;
            for (uint32_t scs_v:cs) {
                normalized_cs[scs_v] =i++;

                if (patterns[p_index].labelling != Graph::UNLABELLED) {
                    scs.set_label(scs_v, patterns[p_index].labels[scs_v]);
                    bliss_qg.add_vertex(patterns[p_index].labels[scs_v]);
                } else {
                    bliss_qg.add_vertex();
                }
            }
            std::unordered_set<uint32_t> visited;
            std::vector<uint32_t> stack{*cs.begin()};
            while (!stack.empty()) {
                uint32_t v = stack.back();
                stack.pop_back();
                visited.insert(v);
                for (uint32_t neighbor: patterns[p_index].true_adj_list[v]) {
                    if (cs.count(neighbor) && !visited.count(neighbor)) {
                        bliss_qg.add_edge(normalized_cs[v], normalized_cs[neighbor]);
                        scs.add_edge(v, neighbor);
                        stack.push_back(neighbor);
                    }
                }
            }

            // TODO: maybe a better way to hash? Check Kaleido paper
            bliss::Stats s;
            uint64_t hash = bliss_qg.permute(bliss_qg.canonical_form(s, NULL, NULL))->get_hash();

            if (scs_hash.find(hash) == scs_hash.end()) {
                scs_hash.insert(hash);
                scs_graphs[p_index].push_back(scs);
            }
            return;
        }


        for (int i = v_index; i <vertices.size(); i++) {

            // a vertex can not belong to both cs and n_cs
            if (cs.find(vertices[i]) == cs.end()) {

                std::unordered_set<uint32_t> new_cs;
                new_cs.insert(adj_set[vertices[i]].begin(), adj_set[vertices[i]].end());
                new_cs.insert(cs.begin(), cs.end());

                if (is_connected(p_index, new_cs)) {
                    n_cs.push_back(vertices[i]);
                    cn_merging( p_index,i+1, vertices, adj_set, n_cs, new_cs, scs_hash);
                    n_cs.pop_back();
                }
            }

        }
    }

    PatternAnalyzer::PatternAnalyzer(const std::vector<SmallGraph> &ps) : patterns(ps), scs_graphs(ps.size()) {}

    // extract_scs extract all unique scs from all the pattern graphs
    void PatternAnalyzer::extract_scs() {
        std::unordered_map<uint32_t, std::unordered_set<uint32_t>> adj_set;
        std::vector<uint32_t> vertices;
        std::vector<uint32_t> n_cs;
        std::unordered_set<uint32_t> cs;
        std::unordered_set<uint64_t> scs_hash;
        for (int p_index = 0; p_index < patterns.size(); p_index++) {
            adj_set.clear();
            vertices.clear();
            for (const auto &pair: patterns[p_index].true_adj_list) {
                vertices.push_back(pair.first);
                adj_set[pair.first] = std::unordered_set<uint32_t>(pair.second.begin(), pair.second.end());
            }
            n_cs.clear();
            cs.clear();
            scs_hash.clear();
            cn_merging(p_index, 0, vertices, adj_set, n_cs, cs, scs_hash);
        }
    }
} // namespace Peregrine