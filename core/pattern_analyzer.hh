#ifndef PATTERN_ANALYZER_HH
#define PATTERN_ANALYZER_HH

#include "Graph.hh"

#include <utility>
#include <vector>
#include <unordered_map>
#include <unordered_set>
#include <algorithm>

namespace Peregrine {
    class PatternAnalyzer {
    private:

        struct ReducedPattern {
            uint32_t pattern_index;
            uint64_t hash;
            uint32_t scs_cost;
            std::vector<uint32_t> scs_vertices;
            uint32_t nscs_cost;
            std::vector<uint32_t> nscs_vertices;

            ReducedPattern(uint32_t pi, uint64_t h, std::vector<uint32_t> s, std::vector<uint32_t> n) : pattern_index(pi), hash(h), scs_cost(0),
                scs_vertices(std::move(s)), nscs_cost(0), nscs_vertices(std::move(n)) {}
        };

        std::vector<SmallGraph> patterns;
        std::vector<std::vector<ReducedPattern>> reduced_patterns; // patterns -> list of ReducedPattern
        std::unordered_map<uint64_t, std::vector<ReducedPattern>> grouped_patterns;

        bool is_connected(int p_index, const std::unordered_set<uint32_t> &sub_vertices);
        void cn_merging(int p_index, int v_index,  std::vector<uint32_t> &vertices,
                        std::unordered_map<uint32_t, std::unordered_set<uint32_t>> &adj_set,
                      std::vector<uint32_t> &n_cs,
                      std::unordered_set<uint32_t> &cs,
                      std::unordered_set<uint64_t> &scs_hash);
        void group_patterns(int p_index,
                            std::unordered_map<uint64_t, std::vector<ReducedPattern>>& minCombination,
                            std::unordered_map<uint64_t, std::vector<ReducedPattern>>& currentCombination,
                            uint32_t current_scs_cost, uint32_t current_mnscs_cost, uint32_t &min_cost);

    public:
        PatternAnalyzer(const std::vector<SmallGraph> &ps);
        void extract_scs();
        void calculate_cost();
        void group_scs_patterns();
    };

} // namespace Peregrine

#endif //PATTERN_ANALYZER_HH