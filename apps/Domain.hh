#ifndef DOMAIN_HH
#define DOMAIN_HH

#include "roaring/roaring.hh"

struct Domain
{
  /**
   * Default constructor is needed by Peregrine.
   */
  Domain() : sets(Peregrine::Context::current_pattern->num_aut_sets())
  {
  }

  /**
   * 'Copy' constructor is needed by Peregrine.
   *
   * Note that this is not a true copy constructor since it copies not from
   * Domain but from what actually gets mapped in the callback in fsm.cc.
   * You could also use Domain instead of std::vector as the type for m, but
   * it might be less efficient.
   */
  Domain(const std::vector<uint32_t> &m) : sets(Peregrine::Context::current_pattern->num_aut_sets())
  {
    for (uint32_t i = 0; i < m.size(); ++i)
    {
      uint32_t u = m[i];
      uint32_t set = Peregrine::Context::current_pattern->aut_map[i];
      sets[set].add(u);
    }
  }

  /**
   * A sum operator is needed by Peregrine.
   */
  Domain &operator+=(const Domain &d)
  {
    uint32_t i = 0;
    for (const auto &set : d.get_sets())
    {
      sets[i++] |= set;
    }

    return *this;
  }

  /**
   * Specialization of the sum operator for efficiency.
   *
   * Avoids building Roaring bitsets with a single element just so they can
   * be added to another Domain. Add new elements directly.
   */
  Domain &operator+=(const std::vector<uint32_t> &m)
  {
    for (uint32_t i = 0; i < m.size(); ++i)
    {
      uint32_t u = m[i];
      uint32_t set = Peregrine::Context::current_pattern->aut_map[i];
      sets[set].add(u);
    }

    return *this;
  }

  /**
   * reset() method is required by Peregrine.
   *
   * Resets the data structure for the next pattern to be matched.
   */
  void reset()
  {
    sets.clear();
    sets.resize(Peregrine::Context::current_pattern->num_aut_sets());
  }

  /**
   * Returns trivially-copyable type for the view function.
   */
  uint64_t get_support()
  {
    uint64_t s = sets.front().cardinality();
    for (uint32_t i = 1; i < sets.size(); ++i)
    {
      s = std::min(s, sets[i].cardinality());
    }

    return s;
  }

  const std::vector<Roaring> &get_sets() const
  {
    return sets;
  }

  uint64_t get_mem_size() const
  {
    uint64_t s = 0;
    for (const auto &set : sets)
    {
      s += set.getSizeInBytes();
    }

    return s;
  }

  std::vector<Roaring> sets;
};

// label discovery with one or two edges: num_edges should be either 1 or 2
template <unsigned int num_edges>
struct DiscoveryDomain
{
  DiscoveryDomain() : sets(num_edges)
  {
  }

  DiscoveryDomain(const std::pair<std::vector<uint32_t>, uint32_t> &p) : sets(num_edges + p.second)
  {
    auto &m = p.first;

    sets[0].add(m[0]);
    if constexpr (num_edges == 2)
      sets[1].add(m[1]);
    sets[p.second].add(m[num_edges]); // if merge
  }

  DiscoveryDomain &operator+=(const DiscoveryDomain &d)
  {
    sets.resize(d.sets.size());

    uint32_t i = 0;
    for (const auto &set : d.get_sets())
    {
      sets[i++] |= set;
    }

    return *this;
  }

  DiscoveryDomain &operator+=(const std::pair<std::vector<uint32_t>, uint32_t> &p)
  {
    sets.resize(1 + p.second);
    auto &m = p.first;
    sets[0].add(m[0]);
    if constexpr (num_edges == 2)
      sets[1].add(m[1]);
    sets[p.second].add(m[num_edges]); // if merge

    return *this;
  }

  uint64_t get_support()
  {
    uint64_t s = sets.front().cardinality();
    for (uint32_t i = 1; i < sets.size(); ++i)
    {
      s = std::min(s, sets[i].cardinality());
    }

    return s;
  }

  void reset()
  {
    sets.clear();
    sets.resize(Peregrine::Context::current_pattern->num_aut_sets());
  }

  const std::vector<Roaring> &get_sets() const
  {
    return sets;
  }

  uint64_t get_mem_size() const
  {
    uint64_t s = 0;
    for (const auto &set : sets)
    {
      s += set.getSizeInBytes();
    }

    return s;
  }

  std::vector<Roaring> sets;
};

struct TestDomain
{
  /**
   * Default constructor is needed by Peregrine.
   */
  TestDomain() : sets(Peregrine::Context::current_pattern->query_graph.num_vertices() > 5 ? Peregrine::Context::current_pattern->num_aut_sets() : 5)
  {
  }

  /**
   * 'Copy' constructor is needed by Peregrine.
   *
   * Note that this is not a true copy constructor since it copies not from
   * Domain but from what actually gets mapped in the callback in fsm.cc.
   * You could also use Domain instead of std::vector as the type for m, but
   * it might be less efficient.
   */
  TestDomain(const std::vector<uint32_t> &m) : sets(Peregrine::Context::current_pattern->num_aut_sets())
  {
    for (uint32_t i = 0; i < m.size(); ++i)
    {
      uint32_t u = m[i];
      uint32_t set = i; // Peregrine::Context::current_pattern->aut_map[i];
      sets[set].add(u);
    }
  }

  /**
   * A sum operator is needed by Peregrine.
   */
  TestDomain &operator+=(const TestDomain &d)
  {
    uint32_t i = 0;
    for (const auto &set : d.get_sets())
    {
      sets[i++] |= set;
    }

    return *this;
  }

  /**
   * Specialization of the sum operator for efficiency.
   *
   * Avoids building Roaring bitsets with a single element just so they can
   * be added to another Domain. Add new elements directly.
   */
  TestDomain &operator+=(const std::vector<uint32_t> &m)
  {
    for (uint32_t i = 0; i < m.size(); ++i)
    {
      uint32_t u = m[i];
      uint32_t set = i; // Peregrine::Context::current_pattern->aut_map[i];
      // DEBUG_PRINT("Simple Check setsize: %ld, curset %ld\n", sets.size(), set);
      sets[set].add(u);
    }

    return *this;
  }

  /**
   * reset() method is required by Peregrine.
   *
   * Resets the data structure for the next pattern to be matched.
   */
  void reset()
  {
    sets.clear();
    sets.resize(Peregrine::Context::current_pattern->num_aut_sets());
  }

  /**
   * Returns trivially-copyable type for the view function.
   */
  uint64_t get_support()
  {
    uint64_t s = sets.front().cardinality();
    for (uint32_t i = 1; i < sets.size(); ++i)
    {
      s = std::min(s, sets[i].cardinality());
    }

    return s;
  }

  const std::vector<Roaring> &get_sets() const
  {
    return sets;
  }

  uint64_t get_mem_size() const
  {
    uint64_t s = 0;
    for (const auto &set : sets)
    {
      s += set.getSizeInBytes();
    }

    return s;
  }

  std::vector<Roaring> sets;
};

struct IndyDomain
{
  /**
   * Default constructor is needed by Peregrine.
   */
  IndyDomain() : sets(Peregrine::Context::max_MNI_column_size)
  {
    assert(Peregrine::Context::max_MNI_column_size > 0);
  }

  /**
   * A sum operator is needed by Peregrine.
   */
  IndyDomain &operator+=(const IndyDomain &d)
  {
    uint32_t i = 0;
    for (const auto &set : d.get_sets())
    {
      sets[i++] |= set;
    }

    return *this;
  }

  /**
   * Specialization of the sum operator for efficiency.
   *
   * Avoids building Roaring bitsets with a single element just so they can
   * be added to another Domain. Add new elements directly.
   */
  IndyDomain &operator+=(const std::vector<uint32_t> &m)
  {
    for (uint32_t i = 0; i < m.size(); ++i)
    {
      uint32_t u = m[i];
      uint32_t set = i; // Peregrine::Context::current_pattern->aut_map[i];
      // DEBUG_PRINT("Simple Check setsize: %ld, curset %ld\n", sets.size(), set);
      sets[set].add(u);
    }

    return *this;
  }

  void add_col(uint32_t set_id, uint32_t u) {
    sets[set_id].add(u);
  }

  bool peek_col(uint32_t set_id, uint32_t u) {
    return sets[set_id].contains(u);
  }
    

  void add(const std::vector<uint32_t> &m, const std::vector<uint32_t> &aut_map)
  {
    for (uint32_t i = 0; i < m.size(); ++i)
    {
      uint32_t u = m[i];
      uint32_t set = aut_map[i];
      sets[set].add(u);
    }
  }

  void add_all(const std::vector<uint32_t> &m, const std::vector<uint32_t> &aut_map, const uint32_t all_size)
  {
    assert(m.size() < 10);
    assert(aut_map.size() < 10);
    assert(all_size > 0);
    for (uint32_t i = 0; i < sets.size(); ++i)
    {
      for (uint32_t j = 0; j < all_size; ++j)
      {
        // Eric: hach for different sparsity pattern
        sets[i].add(j * 2);
      }
    }
  }

  /**
   * reset() method is required by Peregrine.
   *
   * Resets the data structure for the next pattern to be matched.
   */
  void reset()
  {
    sets.clear();
    sets.resize(Peregrine::Context::current_pattern->num_aut_sets());
  }

  /**
   * Returns trivially-copyable type for the view function.
   */
  uint64_t get_support()
  {
    uint64_t s = sets.front().cardinality();
    uint64_t m = sets.front().cardinality();
    for (uint32_t i = 1; i < sets.size(); ++i)
    {
      if (sets[i].cardinality() == 0)
        continue; // skip empty sets
      s = std::min(s, sets[i].cardinality());
      m = std::max(m, sets[i].cardinality());
    }

    return s;
  }

  uint64_t get_max_cardinality()
  {
    uint64_t m = sets.front().cardinality();
    for (uint32_t i = 1; i < sets.size(); ++i)
    {
      if (sets[i].cardinality() == 0)
        continue; // skip empty sets
      m = std::max(m, sets[i].cardinality());
    }

    return m;
  }

  const std::vector<Roaring> &get_sets() const
  {
    return sets;
  }

  uint64_t get_mem_size() const
  {
    uint64_t s = 0;
    for (const auto &set : sets)
    {
      s += set.getSizeInBytes();
    }

    return s;
  }

  void opt_roaring_mem_layout() {
    for (auto &set : sets) {
      set.runOptimize();
      set.shrinkToFit();
    }
  }

  std::vector<Roaring> sets;
  uint32_t aut_map_size;
};

#endif
