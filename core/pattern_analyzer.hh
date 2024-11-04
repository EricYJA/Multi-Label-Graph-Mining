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


/*
#include <vector>
#include <unordered_set>
#include <algorithm>
#include <limits>

struct ReducedPattern {
    uint64_t hash;
    // Other members...
};

using PatternGroup = std::vector<ReducedPattern>;
using Result = std::vector<std::pair<ReducedPattern, std::vector<int>>>;

class PatternCombinator {
private:
    std::vector<PatternGroup> patterns;
    std::vector<Result> allCombinations;
    int minLength = std::numeric_limits<int>::max();
    const int MAX_COMBINATIONS = 1000000; // Limit for number of combinations

    void dfs(int groupIndex, Result& currentCombination, std::unordered_set<uint64_t>& usedHashes) {
        if (allCombinations.size() >= MAX_COMBINATIONS) return;

        if (groupIndex == patterns.size()) {
            if (currentCombination.size() < minLength) {
                minLength = currentCombination.size();
                allCombinations.clear();
            }
            if (currentCombination.size() == minLength) {
                allCombinations.push_back(currentCombination);
            }
            return;
        }

        for (int i = 0; i < patterns[groupIndex].size(); ++i) {
            const auto& pattern = patterns[groupIndex][i];
            if (usedHashes.find(pattern.hash) == usedHashes.end()) {
                usedHashes.insert(pattern.hash);
                currentCombination.push_back({pattern, {groupIndex}});
                dfs(groupIndex + 1, currentCombination, usedHashes);
                currentCombination.back().second.push_back(groupIndex);
                usedHashes.erase(pattern.hash);
            } else {
                for (auto& combo : currentCombination) {
                    if (combo.first.hash == pattern.hash) {
                        combo.second.push_back(groupIndex);
                        dfs(groupIndex + 1, currentCombination, usedHashes);
                        combo.second.pop_back();
                        break;
                    }
                }
            }
        }

        if (currentCombination.empty() || currentCombination.back().second.back() != groupIndex) {
            dfs(groupIndex + 1, currentCombination, usedHashes);
        }
    }

public:
    PatternCombinator(const std::vector<PatternGroup>& input) : patterns(input) {}

    std::vector<Result> findMinCombinations() {
        Result currentCombination;
        std::unordered_set<uint64_t> usedHashes;
        dfs(0, currentCombination, usedHashes);
        return allCombinations;
    }
};

// Usage example
int main() {
    std::vector<PatternGroup> input = {
        {{1}, {2}},
        {{2}, {3}},
        {{3}, {4}}
    };

    PatternCombinator combinator(input);
    auto results = combinator.findMinCombinations();

    for (const auto& result : results) {
        for (const auto& [pattern, groupIndices] : result) {
            std::cout << "Hash: " << pattern.hash << ", Groups: ";
            for (int index : groupIndices) {
                std::cout << index << " ";
            }
            std::cout << std::endl;
        }
        std::cout << "---" << std::endl;
    }

    return 0;
}
 */