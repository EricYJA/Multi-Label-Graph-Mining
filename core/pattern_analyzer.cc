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
            bliss::Graph bliss_qg, canon_qg;

            std::unordered_map<uint32_t, uint32_t > normalized_cs;
            int i=0;
            for (uint32_t scs_v:cs) {
                normalized_cs[scs_v] =i++;
                bliss_qg.add_vertex();
            }
            std::unordered_set<uint32_t> visited;
            std::vector<uint32_t> stack;
            if (!cs.empty()) {
                stack.push_back(*cs.begin());
            }
            while (!stack.empty()) {
                uint32_t v = stack.back();
                stack.pop_back();
                visited.insert(v);
                for (uint32_t neighbor: patterns[p_index].true_adj_list[v]) {
                    if (cs.count(neighbor) && !visited.count(neighbor)) {
                        bliss_qg.add_edge(normalized_cs[v], normalized_cs[neighbor]);
                        stack.push_back(neighbor);
                    }
                }
            }

            // TODO: maybe a better way to hash? Check Kaleido paper
            bliss::Stats s;
            const unsigned int* canonical_perm = bliss_qg.canonical_form(s, NULL, NULL);
            canon_qg = *bliss_qg.permute(canonical_perm);
            uint64_t hash = canon_qg.get_hash();

            if (scs_hash.find(hash) == scs_hash.end()) {
                scs_hash.insert(hash);

                //TODO better way to represent bits? (instead of string)
                std::unordered_map<std::string, std::unordered_map<uint32_t, uint32_t>> nscs_bitmap;
                for (uint32_t n_cs_v:n_cs) {
                    std::string bits(cs.size(), '0');
                    for(uint32_t neighbor: patterns[p_index].true_adj_list[n_cs_v]) {
                        if (cs.find(neighbor) != cs.end()) {
                            bits[canonical_perm[normalized_cs[neighbor]]] = '1';
                        }
                    }
                    uint32_t n_cs_v_label = 0;
                    if (n_cs_v <= patterns[p_index].labels.size()) {
                        n_cs_v_label = patterns[p_index].label(n_cs_v);
                    }
                    nscs_bitmap[bits][n_cs_v_label]++;
                }

                // create a canonical small graph of scs vertices
                SmallGraph canon_g;
                std::unordered_map<uint32_t, uint32_t> canon_labels;
                visited.clear();
                stack.clear();
                if (!cs.empty()) {
                    stack.push_back(*cs.begin());
                }
                while (!stack.empty()) {
                    uint32_t v = stack.back();
                    stack.pop_back();
                    visited.insert(v);
                    for (uint32_t neighbor: patterns[p_index].true_adj_list[v]) {
                        if (cs.count(neighbor) && !visited.count(neighbor)) {
                            canon_g.add_edge(canonical_perm[normalized_cs[v]] + 1, canonical_perm[normalized_cs[neighbor]] + 1);
                            if (v <= patterns[p_index].labels.size()) canon_labels[canonical_perm[normalized_cs[v]] + 1] = patterns[p_index].label(v);
                            if (neighbor <= patterns[p_index].labels.size()) canon_labels[canonical_perm[normalized_cs[neighbor]] + 1] = patterns[p_index].label(neighbor);
                            stack.push_back(neighbor);
                        }
                    }
                }

                reduced_patterns[p_index].emplace_back(p_index, hash, canon_g, nscs_bitmap, canon_labels);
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

    void PatternAnalyzer::group_patterns(int p_index,
                                         std::unordered_map<uint64_t, std::vector<ReducedPattern>>& minCombination,
                                         std::unordered_map<uint64_t, std::vector<ReducedPattern>>& currentCombination,
                                         uint32_t current_scs_cost, uint32_t current_mnscs_cost, uint32_t &min_cost) {

        if (min_cost < current_scs_cost + current_mnscs_cost) {
            return;
        }
        if (p_index == reduced_patterns.size()) {
            minCombination = currentCombination;
            min_cost = current_scs_cost + current_mnscs_cost;
            return;
        }

        for (int i = 0; i < reduced_patterns[p_index].size(); ++i) {
            const auto& reduced_pattern = reduced_patterns[p_index][i];
            if (currentCombination.find(reduced_pattern.hash) == currentCombination.end()) {
                currentCombination[reduced_pattern.hash].push_back(reduced_pattern);
                group_patterns(p_index + 1, minCombination, currentCombination, current_scs_cost + reduced_pattern.scs_cost, std::max(reduced_pattern.nscs_cost, current_mnscs_cost), min_cost);
                currentCombination.erase(reduced_pattern.hash);
            } else {
                currentCombination[reduced_pattern.hash].push_back(reduced_pattern);
                group_patterns(p_index + 1, minCombination, currentCombination, current_scs_cost, std::max(reduced_pattern.nscs_cost, current_mnscs_cost), min_cost);
                currentCombination[reduced_pattern.hash].pop_back();
            }
        }
    }

    PatternAnalyzer::PatternAnalyzer(const std::vector<SmallGraph> &ps) : patterns(ps), reduced_patterns(ps.size()) {}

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

    // calculate_cost calculate cost for
    void PatternAnalyzer::calculate_cost() {
        for (int p_index = 0; p_index < patterns.size(); p_index++) {
            double total_edges = 0;
            for (const auto& [vertex, neighbors] : patterns[p_index].true_adj_list) {
                total_edges += neighbors.size();
            }
            double avg_degree = total_edges / patterns[p_index].true_adj_list.size();

            for (ReducedPattern &rp :reduced_patterns[p_index]) {

                for(int i=1;i <= rp.scs_graph.num_vertices();i++) {
                    int num_i = 0;

                    for(int neighbor : rp.scs_graph.true_adj_list[i]) {
                        if (neighbor < i) {
                            num_i++;
                        }
                    }

                    rp.scs_cost += num_i*std::pow(avg_degree, i-1);
                }

                int inst_k = std::pow(avg_degree, rp.scs_graph.num_vertices());

                for (auto &v : rp.nscs_bitmap) {
                    for (auto c:v.second) {
                        rp.nscs_cost += c.second*inst_k;
                    }
                }
            }
        }
    }

    void PatternAnalyzer::group_scs_patterns() {
        std::unordered_map<uint64_t, std::vector<ReducedPattern>> minCombination, currentCombination;
        uint32_t min_cost = INT32_MAX;
        group_patterns(0, minCombination, currentCombination, 0, 0, min_cost);
        grouped_patterns = minCombination;
    }

    std::unique_ptr<PatternsMatchingScheme> PatternAnalyzer::create_patterns_matching_scheme() {
        PatternsMatchingScheme pss;
        for (const auto& [_, rps] : grouped_patterns) {
            PatternsMatchingScheme::Scheme s;
            for (auto &rp:rps) {
                if (s.scs_graph.num_vertices() == 0) {
                    s.scs_graph = rp.scs_graph;
                }
                PatternsMatchingScheme::PatternProperties pp;
                pp.nscs_bitmap = rp.nscs_bitmap;
                pp.canon_labels = rp.canon_labels;
                s.patterns_properties[rp.pattern_index] = pp;
            }
            pss.schemes.push_back(s);
        }
        return std::unique_ptr<PatternsMatchingScheme>(&pss);
    }
} // namespace Peregrine