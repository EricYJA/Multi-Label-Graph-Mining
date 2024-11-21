/**
 * This file contains a simple program to compare two log files containing frequent patterns.
 * Used a command-line parser to read the input and output file paths. <CLI11.hpp>
 */
#include <sys/types.h>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>
#include <iostream>
#include <fstream>
#include <string>
#include <utility>
#include <unordered_map>

#include "Peregrine.hh"
#include "Domain.hh"
#include "../include/CLI11.hpp" // command-line parser

// Define a struct to encapsulate a graph and its frequency count
struct GraphAndFreq {
    Peregrine::SmallGraph graph;
    int frequency;
};

/**
 * Reads frequent patterns from a log file, mapping them into a Peregrine::SmallGraph.
 * 
 * @param log_path Path to the log file.
 * @return A vector of Peregrine::SmallGraph instances representing the frequent patterns.
 * 
 */
std::vector<GraphAndFreq> read_patterns(const std::string &log_path) {
    std::ifstream log_file(log_path);
    if (!log_file.is_open()) {
        std::cerr << "Error: Could not open log file: " << log_path << std::endl;
        exit(EXIT_FAILURE);
    }

    // Find the line with frequent patterns
    std::string line;
    while (std::getline(log_file, line)) {
        if (line.find("frequent patterns") != std::string::npos) {
            break;
        }
    }

    // Read the frequent patterns
    std::vector<GraphAndFreq> graph_with_counts;
    while (std::getline(log_file, line)) {
        if (line.empty()) break; // Stop when reaching the end of the patterns section

        // Parse the pattern line, e.g., [1,2-2,2][1,2-3,2][2,2-3,2]: 173
        size_t colon_pos = line.find(':');
        if (colon_pos == std::string::npos) continue;

        std::string pattern = line.substr(0, colon_pos);
        int freq_count = std::stoi(line.substr(colon_pos + 1));

        Peregrine::SmallGraph graph;
        size_t pos = 0;

        // Parse the pattern into edges
        while ((pos = pattern.find('[')) != std::string::npos) {
            size_t end_pos = pattern.find(']', pos);
            if (end_pos == std::string::npos) break;

            std::string edge = pattern.substr(pos + 1, end_pos - pos - 1);
            pattern = pattern.substr(end_pos + 1);

            int u, u_label, v, v_label;
            sscanf(edge.c_str(), "%d,%d-%d,%d", &u, &u_label, &v, &v_label);

            graph.set_label(u, u_label);
            graph.set_label(v, v_label);
            graph.add_edge(u, v);
        }
        graph_with_counts.push_back({graph, freq_count});
    }

    return graph_with_counts;
}

/**
 * Prints the parsed graph information using the graph's to_string method.
 * 
 * @param graphs_with_counts Vector of SmallGraphs with their frequency counts.
 * @param graph_name The name of the graph set (e.g., "Graph Set 1").
 */
std::string print_graphs(const std::vector<GraphAndFreq> &graphs_with_counts, const std::string &graph_name) {
    std::ostringstream oss;

    oss << graph_name << ":\n";
    oss << "Number of Frequent Patterns: " << graphs_with_counts.size() << "\n";

    for (size_t i = 0; i < graphs_with_counts.size(); ++i) {
        oss << "Graph " << i + 1 << ":\n";
        oss << graphs_with_counts[i].graph << "\n";
        oss << "Frequency: " << graphs_with_counts[i].frequency << "\n";
    }
    oss << "-------------------\n\n";

    return oss.str();
}

/**
 * Compares two sets of graphs and their frequency counts.
 * 
 * @param graphSet1 Baseline set of GraphAndFreq.
 * @param graphSet2 Target set of GraphAndFreq.
 * @return A string detailing the differences, or an empty string if they match.
 */
std::string compare_graphs(
    const std::vector<GraphAndFreq> &graphSet1,
    const std::vector<GraphAndFreq> &graphSet2) {

    std::ostringstream differences;

    // Populate a hash table with bliss_hashes from graphSet2
    std::unordered_map<size_t, int> hash_table; // Stores bliss_hash and frequency count
    for (const auto &entry : graphSet2) {
        size_t hash = entry.graph.bliss_hash();
        hash_table[hash] = entry.frequency;
    }

    // Check for graphs in baseline (file 1) that are missing or mismatched in file 2
    differences << "Differences (Baseline vs Target):\n\n";
    for (const auto &entry : graphSet1) {
        size_t hash = entry.graph.bliss_hash();
        auto it = hash_table.find(hash);

        if (it == hash_table.end()) {
            differences << "Graph missing in target: " << entry.graph << "\n";
        } else if (it->second != entry.frequency) {
            differences << "Frequency mismatch for graph: " << entry.graph << "\n"
                        << "Baseline frequency: " << entry.frequency << "\n"
                        << "Target frequency: " << it->second << "\n"
                        << "-------------------\n";
        }
    }

    // Check for graphs in file 2 that are not in baseline (extra in file 2)
    std::unordered_map<size_t, int> hash_table_baseline; // For reverse lookup
    for (const auto &entry : graphSet1) {
        hash_table_baseline[entry.graph.bliss_hash()] = entry.frequency;
    }

    for (const auto &entry : graphSet2) {
        size_t hash = entry.graph.bliss_hash();
        if (hash_table_baseline.find(hash) == hash_table_baseline.end()) {
            differences << "Extra graph in target: " << entry.graph << "\n";
        }
    }

    // If no differences are found
    if (differences.str() == "Differences (Baseline vs Target):\n\n") {
        return "";
    }

    return differences.str();
}


/**
 * Main function to check graph isomorphism between two log files.
 * 
 * compile: make -j CC=g++-10
 * run: bin/freq-pattern-comp <path-to-base-log-file>.txt <path-to-permutate-log-file>.txt -o <optional: output path>
 */
int main(int argc, char** argv) {
    CLI::App app{"Frequent Pattern Comparison Tool"};

    // Declare arguments
    std::string base_file, permutated_file, output_file = "tests/out/comp.txt";
    app.add_option("base", base_file, "Path to the ground truth log file")
       ->required()
       ->check(CLI::ExistingFile);
    app.add_option("permutated", permutated_file, "Path to the permutated log file")
       ->required()
       ->check(CLI::ExistingFile);
    app.add_option("-o,--output", output_file, "Path to the output file")
       ->default_val("tests/out/comp.txt"); // Default output path

    CLI11_PARSE(app, argc, argv);

    try {
        auto graphSet1 = read_patterns(base_file);
        auto graphSet2 = read_patterns(permutated_file);

        // Print the parsed graphs
        std::ostringstream result;
        result << print_graphs(graphSet1, "Graph Set 1");
        result << print_graphs(graphSet2, "Graph Set 2");

        // Compare the graphs and prepare the result
        std::string differences = compare_graphs(graphSet1, graphSet2);
        if (!differences.empty()) {
            std::cout << "The graphs are not identical in both files.\n";
            result << differences;
        } 
        else {
            std::cout << "The graphs are identical in both files.\n";
            result << "The graphs are identical in both files.\n";
        }

        // Write the result
        std::ofstream ofs(output_file);
        if (!ofs.is_open()) {
            throw std::runtime_error("Unable to open output file: " + output_file);
        }
        ofs << result.str();
        ofs.close();

        std::cout << "Result written to: " << output_file << "\n";
        return EXIT_SUCCESS;
    } catch (const std::exception &e) {
        std::cerr << "Error: " << e.what() << std::endl;
        return EXIT_FAILURE;
    }
}
