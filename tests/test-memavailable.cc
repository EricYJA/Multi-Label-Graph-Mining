#include <iostream>
#include <fstream>
#include <string>

size_t getAvailableMemoryLinux() {
    std::ifstream meminfo("/proc/meminfo");
    std::string line;
    size_t availableMemory = 0;

    while (std::getline(meminfo, line)) {
        if (line.find("MemAvailable:") == 0) {
            // Remove the label "MemAvailable:" and trim spaces
            size_t pos = line.find_first_of("0123456789");
            availableMemory = std::stoul(line.substr(pos)) * 1024; // Convert from KB to bytes
            break;
        }
    }

    return availableMemory;
}

int main() {
    std::cout << "Available memory: " << getAvailableMemoryLinux() << " bytes" << std::endl;
    return 0;
}
