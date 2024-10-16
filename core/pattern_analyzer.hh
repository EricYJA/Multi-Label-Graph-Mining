#ifndef PATTERN_ANALYZER_HH
#define PATTERN_ANALYZER_HH

#include "Graph.hh"

#include <vector>
#include <unordered_map>
#include <unordered_set>
#include <algorithm>

namespace Peregrine {
    class PatternAnalyzer {
    private:
        std::vector<SmallGraph> patterns;
        std::vector<std::vector<SmallGraph>> scs_graphs;

        bool is_connected(const int p_index, const std::unordered_set<uint32_t> &sub_vertices);
        void cn_merging(int p_index, int v_index,  std::vector<uint32_t> &vertices,
                        std::unordered_map<uint32_t, std::unordered_set<uint32_t>> &adj_set,
                      std::vector<uint32_t> &n_cs,
                      std::unordered_set<uint32_t> &cs,
                      std::unordered_set<uint32_t> &scs_hash);

    public:
        PatternAnalyzer(const std::vector<SmallGraph> &ps);
        std::vector<std::vector<SmallGraph>> extract_scs();
    };

} // namespace Peregrine

#endif //PATTERN_ANALYZER_HH
