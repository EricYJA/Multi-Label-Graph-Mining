#include <iostream>
#include "roaring/roaring.hh"

int main() {
    // Create an empty Roaring Bitmap
    Roaring r;

    // Check if the bitmap is empty
    std::cout << "Is bitmap empty? " << (r.isEmpty() ? "Yes" : "No") << std::endl;
    
    // Check the cardinality (number of values stored)
    std::cout << "Cardinality: " << r.cardinality() << std::endl;

    // Calculate the size of the serialized empty Roaring Bitmap
    size_t sizeInBytes = r.getSizeInBytes();
    std::cout << "Size of empty Roaring Bitmap (in bytes): " << sizeInBytes << std::endl;

    return 0;
}
