#ifndef PATTERN_HASH_HH
#define PATTERN_HASH_HH

#include <vector>
#include <unordered_map>
#include <cstddef>

namespace Peregrine
{
  using Pattern = std::vector<uint32_t>;
}

namespace std
{
  template <>
  struct hash<Peregrine::Pattern>
  {
    std::size_t operator()(const Peregrine::Pattern &k) const
    {
      std::size_t seed = k.size();
      for (auto &i : k) {
        seed ^= i + 0x9e3779b9 + (seed << 6) + (seed >> 2);
      }
      return seed;
    }
  };
}

#endif
