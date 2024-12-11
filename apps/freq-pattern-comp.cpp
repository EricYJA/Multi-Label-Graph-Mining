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

// A struct to encapsulate a graph and its frequency count
struct GraphAndFreq {
    Peregrine::SmallGraph graph;
    int frequency;
};

/**
 * Reads frequent patterns from a log file, mapping them into a Peregrine::SmallGraph.
 * 
 * @param input_stream The input stream to read from.
 * 
 * @return A vector of Peregrine::SmallGraph instances representing the frequent patterns.
 */
std::vector<GraphAndFreq> read_patterns(std::istream &input_stream) {
    std::vector<GraphAndFreq> graph_with_counts;
    std::string line;
    
    try {
        while (std::getline(input_stream, line)) {
            if (line.find("frequent patterns") != std::string::npos) {
                break;
            }
        }

        // Read the frequent patterns
        while (std::getline(input_stream, line)) {
            if (line.empty()) break;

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
                if (sscanf(edge.c_str(), "%d,%d-%d,%d", &u, &u_label, &v, &v_label) != 4) {
                    throw std::runtime_error("Error parsing edge: " + edge);
                }

                graph.set_label(u, u_label);
                graph.set_label(v, v_label);
                graph.add_edge(u, v);
            }
            graph_with_counts.push_back({graph, freq_count});
        }
    } catch (...) {
        throw;
    }

    return graph_with_counts;
}

/**
 * Prints the parsed graph information using the graph's to_string method.
 * 
 * @param graphs_with_counts Vector of SmallGraphs with their frequency counts.
 * @param graph_name The name of the graph set.
 * 
 * @return A string containing the graph information.
 */
std::string get_graph_string(const std::vector<GraphAndFreq> &graphs_with_counts, const std::string &graph_name) {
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
 * @param base_graphs Baseline set of GraphAndFreq.
 * @param target_graphs Target set of GraphAndFreq.
 * 
 * @return A string detailing the differences, or an empty string if they match.
 */
std::string compare_graphs(
    const std::vector<GraphAndFreq> &base_graphs,
    const std::vector<GraphAndFreq> &target_graphs) {

    std::ostringstream differences;

    // Hash table for baseline graphs
    std::unordered_map<size_t, int> baseline_hash_table;
    for (const auto &entry : base_graphs) {
        size_t hash = entry.graph.bliss_hash();
        baseline_hash_table[hash] = entry.frequency;
    }

    // Hash table for target graphs
    std::unordered_map<size_t, int> target_hash_table;
    for (const auto &entry : target_graphs) {
        size_t hash = entry.graph.bliss_hash();
        target_hash_table[hash] = entry.frequency;
    }

    // Compare baseline to target
    for (const auto &entry : base_graphs) {
        size_t hash = entry.graph.bliss_hash();
        auto it = target_hash_table.find(hash);

        if (it == target_hash_table.end()) {
            differences << "Graph missing in target: " << entry.graph << "\n"
                        << "Frequency in baseline: " << entry.frequency << "\n";
        } else if (it->second != entry.frequency) {
            differences << "Frequency mismatch for graph: " << entry.graph << "\n"
                        << "Frequency in baseline: " << entry.frequency << "\n"
                        << "Frequency in target: " << it->second << "\n";
        }
    }

    // Compare target to baseline
    for (const auto &entry : target_graphs) {
        size_t hash = entry.graph.bliss_hash();
        auto it = baseline_hash_table.find(hash);

        if (it == baseline_hash_table.end()) {
            differences << "Extra graph in target: " << entry.graph << "\n"
                        << "Frequency in target: " << entry.frequency << "\n";
        }
    }

    if (differences.str().empty()) {
        return "No differences found. The graphs are identical.\n";
    }

    return differences.str();
}


/**
 * Main function to check graph isomorphism between two log files.
 * 
 * compile: make -j CC=g++-10
 * run: bin/freq-pattern-comp -b <path-to-base-log-file>.log -t <path-to-target-log-file>.log -o <optional: output-path>.txt
 * 
 * @param argc Number of command-line arguments.
 * @param argv Array of command-line arguments.
 * 
 * @return EXIT_SUCCESS if the program runs successfully, EXIT_FAILURE otherwise.
 */
int main(int argc, char** argv) {
    CLI::App app{"Frequent Pattern Comparison Tool"};

    // Declare arguments
    std::string baseline_file, target_file, output_file = "tests/out/comp.txt";
    app.add_option("-b, --base, --baseline", baseline_file, "Path to the ground truth log file") // -b can be omitted
       ->required() // Required argument, program will quit if this option is not present
       ->check(CLI::ExistingFile);
    app.add_option("-t, --target", target_file, "Path to the target log file")
       ->required()
       ->check(CLI::ExistingFile);
    app.add_option("-o, --output", output_file, "Path to the output file")
       ->default_val("tests/out/comp.txt"); // Default output path

    CLI11_PARSE(app, argc, argv);

    try {
        // Read the baseline and target files
        std::ifstream baseline_file_stream(baseline_file);
        if (!baseline_file_stream.is_open()) {
            throw std::runtime_error("Error: Could not open baseline file: " + baseline_file);
        }
        std::ifstream target_file_stream(target_file);
        if (!target_file_stream.is_open()) {
            throw std::runtime_error("Error: Could not open target file: " + target_file);
        }

        auto baselineGraphSet = read_patterns(baseline_file_stream);
        auto targetGraphSet = read_patterns(target_file_stream);

        // Print the parsed graphs
        std::ostringstream result;
        result << get_graph_string(baselineGraphSet, "Baseline Graph Set");
        result << get_graph_string(targetGraphSet, "Target Graph Set");

        // Compare the graphs and prepare the result
        std::string differences = compare_graphs(baselineGraphSet, targetGraphSet);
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

        std::cout << "Result written to: " << output_file << std::endl;
        return EXIT_SUCCESS;
    } catch (const std::exception &e) {
        std::cerr << "Error: " << e.what() << std::endl;
        return EXIT_FAILURE;
    }
}
