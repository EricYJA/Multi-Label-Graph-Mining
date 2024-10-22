#ifndef DATA_CONVERTER_HH
#define DATA_CONVERTER_HH

#include <string>

const int MAX_LABELS = 10; // Assuming a maximum of 10 labels per vertex

namespace Peregrine
{
  namespace DataConverter
  {
    void convert_data(const std::string &edge_file,
        const std::string &label_file,
        const std::string &out_dir, 
        bool is_multi_valued = false);
  }
}

#endif
