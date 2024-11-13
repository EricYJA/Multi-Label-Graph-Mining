#ifndef PATTERN_ANALYZER_HH
#define PATTERN_ANALYZER_HH

#include "Graph.hh"

#include <utility>
#include <vector>
#include <unordered_map>
#include <unordered_set>
#include <algorithm>

namespace Peregrine {

    class PatternsMatchingScheme {
        friend class PatternAnalyzer;

    private:
        struct PatternProperties {
            std::unordered_map<std::string, std::unordered_map<uint32_t, uint32_t>> nscs_bitmap;
            std::unordered_map<uint32_t, uint32_t> canon_labels;
        };
        struct Scheme {
            SmallGraph scs_graph;
            std::unordered_map< uint32_t, PatternProperties> patterns_properties;
        };

        std::vector<Scheme> schemes;
        PatternsMatchingScheme() = default;
    };

    class PatternAnalyzer {
    private:

        struct ReducedPattern {
            uint32_t pattern_index;
            uint64_t hash;
            uint32_t scs_cost;
            SmallGraph scs_graph;
            uint32_t nscs_cost;
            std::unordered_map<std::string, std::unordered_map<uint32_t, uint32_t>> nscs_bitmap; // bits -> label -> count
            std::unordered_map<uint32_t, uint32_t> canon_labels;

            ReducedPattern(uint32_t pi, uint64_t h, SmallGraph sg,
                           std::unordered_map<std::string,
                           std::unordered_map<uint32_t, uint32_t>> bm, std::unordered_map<uint32_t, uint32_t> cl) :
                           pattern_index(pi),
                           hash(h),
                           scs_cost(0),
                           scs_graph(std::move(sg)),
                           nscs_cost(0),
                           nscs_bitmap(std::move(bm)),
                           canon_labels(std::move(cl)) {}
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
        std::unique_ptr<PatternsMatchingScheme> create_patterns_matching_scheme();
    };

} // namespace Peregrine

#endif //PATTERN_ANALYZER_HH