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

            std::unordered_set<uint32_t> scs = cs;
            std::vector<uint32_t> n_scs = n_cs;

            if (scs.size() == 1 && n_scs.size() == 1) {
                return;
            }

            // when there is only 1 vertex in the scs graph, creating a small graph with just 1 vertex is not possible. Better to avoid it
            if (scs.size() == 1 && !n_scs.empty()) {
                // make any one of the vertex as a scs vertex
                scs.insert(n_scs.back());
                n_scs.pop_back();
            }

            // convert SCS vertices to a connected graph.
            bliss::Graph bliss_qg, canon_qg;

            std::unordered_map<uint32_t, uint32_t > normalized_cs;
            int i=0;
            for (uint32_t scs_v:scs) {
                normalized_cs[scs_v] =i++;
                bliss_qg.add_vertex();
            }
            std::unordered_set<uint32_t> visited;
            std::vector<uint32_t> stack;
            if (!scs.empty()) {
                stack.push_back(*scs.begin());
            }
            while (!stack.empty()) {
                uint32_t v = stack.back();
                stack.pop_back();
                visited.insert(v);
                for (uint32_t neighbor: patterns[p_index].true_adj_list[v]) {
                    if (scs.count(neighbor) && !visited.count(neighbor)) {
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
                std::unordered_map<std::string, std::vector<uint32_t>> nscs_bitmap; // bit -> original indexes
                for (uint32_t n_cs_v:n_scs) {
                    std::string bits(scs.size(), '0');
                    for(uint32_t neighbor: patterns[p_index].true_adj_list[n_cs_v]) {
                        if (scs.find(neighbor) != scs.end()) {
                            bits[canonical_perm[normalized_cs[neighbor]]] = '1';
                        }
                    }
                    nscs_bitmap[bits].push_back(n_cs_v);
                }

                // create a canonical small graph of scs vertices
                SmallGraph canon_g;
                std::unordered_map<uint32_t, uint32_t> original_indexes;
                visited.clear();
                stack.clear();
                if (!scs.empty()) {
                    stack.push_back(*scs.begin());
                }
                while (!stack.empty()) {
                    uint32_t v = stack.back();
                    stack.pop_back();
                    visited.insert(v);
                    for (uint32_t neighbor: patterns[p_index].true_adj_list[v]) {
                        if (scs.count(neighbor) && !visited.count(neighbor)) {
                            original_indexes[canonical_perm[normalized_cs[v]] + 1] = v;
                            original_indexes[canonical_perm[normalized_cs[neighbor]] + 1] = neighbor;
                            canon_g.add_edge(canonical_perm[normalized_cs[v]] + 1, canonical_perm[normalized_cs[neighbor]] + 1);
                            stack.push_back(neighbor);
                        }
                    }
                }

                reduced_patterns[p_index].emplace_back(p_index, hash, canon_g, nscs_bitmap, original_indexes);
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
            if (reduced_patterns[p_index].empty()) {
                ReducedPattern rp;
                rp.pattern_index = p_index;
                rp.hash = patterns[p_index].bliss_hash();
                rp.scs_graph =  patterns[p_index];
                rp.nscs_cost = 0;
                rp.scs_cost = 0;
                reduced_patterns[p_index].push_back(rp);
            }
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

                for(int i=1;i <= rp.scs_graph.true_adj_list.size();i++) {
                    int num_i = 0;

                    for(int neighbor : rp.scs_graph.true_adj_list[i]) {
                        if (neighbor < i) {
                            num_i++;
                        }
                    }

                    rp.scs_cost += num_i*std::pow(avg_degree, i-1);
                }

                int inst_k = std::pow(avg_degree, rp.scs_graph.true_adj_list.size());

                for (auto &v : rp.nscs_bitmap) {
                    rp.nscs_cost += v.second.size()*inst_k;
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

    PatternsMatchingScheme PatternAnalyzer::create_patterns_matching_scheme() {
        PatternsMatchingScheme pss;
        for (const auto& [_, rps] : grouped_patterns) {
            PatternsMatchingScheme::Scheme s;
            uint64_t hash = 0;
            std::unique_ptr<bliss::Graph> blissg;
            std::vector<std::vector<uint32_t>> automorphs;
            for (auto &rp:rps) {
                if (s.scs_graph.true_adj_list.empty()) {
                    s.scs_graph = rp.scs_graph;
                    hash = rp.hash;
                    blissg = rp.scs_graph.bliss_graph(true);
                    automorphs = PO::getAutomorphisms(*blissg);
                }
                if (!rp.nscs_bitmap.empty() || rp.nscs_cost != 0) {
                    for (auto &automorph:automorphs) {
                        PatternsMatchingScheme::PatternProperties pp;
                        std::unordered_map<std::string,  std::vector<uint32_t>> autom_nscs_bitmap;
                        std::unordered_map<uint32_t, uint32_t> autom_original_indexes;

                        for(const auto &[canon_index, original_index]:rp.original_indexes) {
                            autom_original_indexes[automorph[canon_index-1] + 1] = original_index;
                        }
                        for(const auto& [bits, nscs_indexes]: rp.nscs_bitmap) {
                            std::string autom_bits(bits.length(), ' ');

                            for (uint32_t i=0; i< automorph.size(); i++) {
                                autom_bits[automorph[i]] = bits[i];
                            }
                            autom_nscs_bitmap[autom_bits] = nscs_indexes;
                        }

                        pp.nscs_bitmap = autom_nscs_bitmap;
                        pp.original_indexes = autom_original_indexes;
                        s.patterns_properties.insert({rp.pattern_index, pp});
                    }
                } else {
                    PatternsMatchingScheme::PatternProperties pp;
                    pp.nscs_bitmap = rp.nscs_bitmap;
                    pp.original_indexes = rp.original_indexes;
                    s.patterns_properties.insert({rp.pattern_index, pp});
                }
            }
            pss.schemes[hash] = s;
        }
        return pss;
    }

    std::vector<SmallGraph> PatternsMatchingScheme::get_reduced_patterns() {
        std::vector<SmallGraph> sgs(schemes.size());
        uint32_t i=0;
        for (auto &[hash_id, scheme]:schemes) {
            sgs[i] = scheme.scs_graph;
            i++;
        }
        return sgs;
    }
} // namespace Peregrine