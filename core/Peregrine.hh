#ifndef PEREGRINE_HH
#define PEREGRINE_HH

#include <type_traits>
#include <thread>
#include <chrono>
#include <mutex>
#include <condition_variable>
#include <filesystem>
#include <memory>

#include "Options.hh"
#include "Graph.hh"
#include "PatternGenerator.hh"
#include "PatternMatching.hh"
#include "pattern_analyzer.hh"

#define CALL_COUNT_LOOP(L, has_anti_vertices)                                        \
  {                                                                                  \
    switch (L)                                                                       \
    {                                                                                \
    case Graph::LABELLED:                                                            \
      lcount += count_loop<Graph::LABELLED, has_anti_vertices>(dg, cands);           \
      break;                                                                         \
    case Graph::UNLABELLED:                                                          \
      lcount += count_loop<Graph::UNLABELLED, has_anti_vertices>(dg, cands);         \
      break;                                                                         \
    case Graph::PARTIALLY_LABELLED:                                                  \
      lcount += count_loop<Graph::PARTIALLY_LABELLED, has_anti_vertices>(dg, cands); \
      break;                                                                         \
    case Graph::DISCOVER_LABELS:                                                     \
      lcount += count_loop<Graph::DISCOVER_LABELS, has_anti_vertices>(dg, cands);    \
      break;                                                                         \
    }                                                                                \
  }

#define CALL_MATCH_LOOP(L, has_anti_edges, has_anti_vertices)                                                                        \
  {                                                                                                                                  \
    switch (L)                                                                                                                       \
    {                                                                                                                                \
    case Graph::LABELLED:                                                                                                            \
      match_loop<Graph::LABELLED, has_anti_edges, has_anti_vertices, OnTheFly, Stoppable>(stoken, dg, process, cands, ah);           \
      break;                                                                                                                         \
    case Graph::UNLABELLED:                                                                                                          \
      match_loop<Graph::UNLABELLED, has_anti_edges, has_anti_vertices, OnTheFly, Stoppable>(stoken, dg, process, cands, ah);         \
      break;                                                                                                                         \
    case Graph::PARTIALLY_LABELLED:                                                                                                  \
      match_loop<Graph::PARTIALLY_LABELLED, has_anti_edges, has_anti_vertices, OnTheFly, Stoppable>(stoken, dg, process, cands, ah); \
      break;                                                                                                                         \
    case Graph::DISCOVER_LABELS:                                                                                                     \
      match_loop<Graph::DISCOVER_LABELS, has_anti_edges, has_anti_vertices, OnTheFly, Stoppable>(stoken, dg, process, cands, ah);    \
      break;                                                                                                                         \
    }                                                                                                                                \
  }

namespace Peregrine
{
  // XXX: construct for each application?
  // so that e.g. gcount isn't accessible from a match()
  // or so task_ctr can't be modified at runtime
  namespace Context
  {
    std::shared_ptr<AnalyzedPattern> current_pattern;
    DataGraph *data_graph;
    std::atomic<uint64_t> task_ctr(0);
    std::atomic<uint64_t> gcount(0);
    std::vector<uint32_t> c_labels_set_permutation;
    uint32_t max_MNI_column_size;

    uint64_t pf_total_unlabeled_match_count;
    uint64_t pf_total_match_count;
    uint64_t pf_valid_match_count;
    utils::timestamp_t pf_total_unlabeled_match_time;
    utils::timestamp_t pf_max_unlabeled_match_time;
    utils::timestamp_t pf_total_match_time;
    utils::timestamp_t pf_max_match_time;
    uint64_t pf_local_total_MNI_count;
    uint64_t pf_local_total_MNI_size;
    uint64_t pf_local_max_MNI_count;
    uint64_t pf_local_max_MNI_size;
    uint64_t pf_local_thread_max_MNI_count;
    uint64_t pf_agg_mem_size;
  }

  struct flag_t
  {
    bool on, working;
  };
  static constexpr flag_t ON() { return {true, false}; }
  static constexpr flag_t WORKING() { return {true, true}; }
  static constexpr flag_t OFF() { return {false, false}; }
}

#include "OutputManager.hh"
#include "aggregators/SingleValueAggregator.hh"
#include "aggregators/VectorAggregator.hh"
#include "aggregators/Aggregator.hh"
#include "Barrier.hh"

void print_proc_mem(std::string log = "")
{
  pid_t pid = getpid();

  std::string status_file = "/proc/" + std::to_string(pid) + "/status";
  std::ifstream file(status_file);
  std::string line;

  while (std::getline(file, line))
  {
    if (line.find("VmSize:") != std::string::npos || line.find("VmRSS:") != std::string::npos)
    {
      std::cout << log << line << std::endl;
    }
  }
}

uint64_t get_proc_vmrss_kb()
{
  pid_t pid = getpid();
  std::string status_path = "/proc/" + std::to_string(pid) + "/status";
  std::ifstream status_file(status_path);
  if (!status_file.is_open())
  {
    return 0;
  }

  std::string line;
  while (std::getline(status_file, line))
  {
    // line starts with "VmRSS:"
    if (line.rfind("VmRSS:", 0) == 0)
    {
      std::istringstream iss(line);
      std::string label;
      uint64_t value_kb;
      std::string unit;
      if (iss >> label >> value_kb >> unit)
      {
        return value_kb;
      }
    }
  }

  return 0;
}

namespace Peregrine
{
  template <Graph::Labelling L,
            bool has_anti_edges,
            bool has_anti_vertices,
            OnTheFlyOption OnTheFly,
            StoppableOption Stoppable,
            typename Func,
            typename HandleType>
  inline void match_loop(std::stop_token stoken, DataGraph *dg, const Func &process, std::vector<std::vector<uint32_t>> &cands, HandleType &a)
  {
    uint32_t vgs_count = dg->get_vgs_count();
    uint32_t num_vertices = dg->get_vertex_count();
    uint64_t num_tasks = num_vertices * vgs_count;

    // Match vgs to data graph

    uint64_t task = 0;
    while ((task = Context::task_ctr.fetch_add(1, std::memory_order_relaxed) + 1) <= num_tasks) // the core of distributing the workload among threads
    {
      uint32_t v = (task - 1) / vgs_count + 1;
      uint32_t vgsi = task % vgs_count;
      Matcher<has_anti_vertices, Stoppable, decltype(process)> m(stoken, dg->rbi, dg, vgsi, cands, process);
      m.template map_into<L, has_anti_edges>(v);

      if constexpr (Stoppable == STOPPABLE)
      {
        if (stoken.stop_requested())
          throw StopExploration();
      }

      if constexpr (OnTheFly == ON_THE_FLY)
      {
        a->submit();
      }
    }
  }

  template <Graph::Labelling L, bool has_anti_vertices>
  inline uint64_t count_loop(DataGraph *dg, std::vector<std::vector<uint32_t>> &cands)
  {
    uint32_t vgs_count = dg->get_vgs_count();
    uint32_t num_vertices = dg->get_vertex_count();
    uint64_t num_tasks = num_vertices * vgs_count;

    uint64_t lcount = 0;

    uint64_t task = 0;
    while ((task = Context::task_ctr.fetch_add(1, std::memory_order_relaxed) + 1) <= num_tasks)
    {
      uint32_t v = (task - 1) / vgs_count + 1;
      uint32_t vgsi = task % vgs_count;
      Counter<has_anti_vertices> m(dg->rbi, dg, vgsi, cands);
      lcount += m.template map_into<L>(v);
    }

    return lcount;
  }

  void count_worker(std::stop_token stoken, unsigned tid, DataGraph *dg, Barrier &b)
  {
    (void)tid; // unused

    // an extra pre-allocated cand vector for scratch space, and one for anti-vertex
    std::vector<std::vector<uint32_t>> cands(dg->rbi.query_graph.num_vertices() + 2);

    while (b.hit())
    {
      Graph::Labelling L = dg->rbi.labelling_type();
      bool has_anti_edges = dg->rbi.has_anti_edges();
      bool has_anti_vertices = !dg->rbi.anti_vertices.empty();

      cands.resize(dg->rbi.query_graph.num_vertices() + 2);
      for (auto &cand : cands)
      {
        cand.clear();
        cand.reserve(10000);
      }

      uint64_t lcount = 0;

      if (has_anti_edges)
      {
        // unstoppable guarantees no exceptions thrown
        constexpr StoppableOption Stoppable = UNSTOPPABLE;
        constexpr OnTheFlyOption OnTheFly = AT_THE_END;

        const auto process = [&lcount](const CompleteMatch &)
        { lcount += 1; };
        // dummy
        struct
        {
          void submit() {}
        } ah;

        // TODO anti-edges ruin a lot of optimizations, but not all,
        // is there no way to handle them in Counter?
        if (has_anti_vertices)
        {
          CALL_MATCH_LOOP(L, true, true);
        }
        else
        {
          CALL_MATCH_LOOP(L, true, false);
        }
      }
      else
      {
        if (has_anti_vertices)
        {
          CALL_COUNT_LOOP(L, true);
        }
        else
        {
          CALL_COUNT_LOOP(L, false);
        }
      }

      Context::gcount += lcount;
    }
  }

  template <
      typename AggKeyT,
      typename AggValueT,
      OnTheFlyOption OnTheFly,
      StoppableOption Stoppable,
      typename AggregatorType,
      typename F,
      OutputOption Output = NONE>
  void map_worker(std::stop_token stoken, unsigned tid, DataGraph *dg, Barrier &b, AggregatorType &a, F &&p)
  {
    // an extra pre-allocated cand vector for scratch space, and one for anti-vertex
    std::vector<std::vector<uint32_t>> cands(dg->rbi.query_graph.num_vertices() + 2);

    using ViewFunc = decltype(a.viewer);
    auto *ah = new MapAggHandle<AggKeyT, AggValueT, OnTheFly, Stoppable, ViewFunc, Output>(tid, &a, b);
    a.register_handle(tid, ah);

    while (b.hit())
    {
      ah->reset();
      const auto process = [&ah, &p](const CompleteMatch &cm)
      {
        p(*ah, cm);
      };
      Graph::Labelling L = dg->rbi.labelling_type();
      bool has_anti_edges = dg->rbi.has_anti_edges();
      bool has_anti_vertices = !dg->rbi.anti_vertices.empty();

      cands.resize(dg->rbi.query_graph.num_vertices() + 2);
      for (auto &cand : cands)
      {
        cand.clear();
        cand.reserve(10000);
      }

      Context::pf_agg_mem_size += 10000 * dg->rbi.query_graph.num_vertices() + 2 * sizeof(std::vector<uint32_t>) * sizeof(uint32_t);

      try
      {
        if (has_anti_edges)
        {
          if (has_anti_vertices)
          {
            CALL_MATCH_LOOP(L, true, true);
          }
          else
          {
            CALL_MATCH_LOOP(L, true, false);
          }
        }
        else
        {
          if (has_anti_vertices)
          {
            CALL_MATCH_LOOP(L, false, true);
          }
          else
          {
            CALL_MATCH_LOOP(L, false, false);
          }
        }
      }
      catch (StopExploration &)
      {
      }
    }
  }

  template <
      typename AggValueT,
      OnTheFlyOption OnTheFly,
      StoppableOption Stoppable,
      typename AggregatorType,
      typename F,
      OutputOption Output = NONE>
  void single_worker(std::stop_token stoken, unsigned tid, DataGraph *dg, Barrier &b, AggregatorType &a, F &&p)
  {
    // an extra pre-allocated cand vector for scratch space, and one for anti-vertex
    std::vector<std::vector<uint32_t>> cands(dg->rbi.query_graph.num_vertices() + 2);

    using ViewFunc = decltype(a.viewer);
    auto *ah = new SVAggHandle<AggValueT, OnTheFly, Stoppable, ViewFunc, Output>(tid, &a, b);
    a.register_handle(tid, ah);

    while (b.hit())
    {
      ah->reset();
      const auto process = [&ah, &p](const CompleteMatch &cm)
      { p(*ah, cm); };

      Graph::Labelling L = dg->rbi.labelling_type();
      bool has_anti_edges = dg->rbi.has_anti_edges();
      bool has_anti_vertices = !dg->rbi.anti_vertices.empty();

      cands.resize(dg->rbi.query_graph.num_vertices() + 2);
      for (auto &cand : cands)
      {
        cand.clear();
        cand.reserve(10000);
      }

      try
      {
        if (has_anti_edges)
        {
          if (has_anti_vertices)
          {
            CALL_MATCH_LOOP(L, true, true);
          }
          else
          {
            CALL_MATCH_LOOP(L, true, false);
          }
        }
        else
        {
          if (has_anti_vertices)
          {
            CALL_MATCH_LOOP(L, false, true);
          }
          else
          {
            CALL_MATCH_LOOP(L, false, false);
          }
        }
      }
      catch (StopExploration &)
      {
      }
    }
  }

  template <
      typename AggValueT,
      OnTheFlyOption OnTheFly,
      StoppableOption Stoppable,
      typename AggregatorType,
      typename F,
      OutputOption Output = NONE>
  void vector_worker(std::stop_token stoken, unsigned tid, DataGraph *dg, Barrier &b, AggregatorType &a, F &&p)
  {
    // an extra pre-allocated cand vector for scratch space, and one for anti-vertex
    std::vector<std::vector<uint32_t>> cands(dg->rbi.query_graph.num_vertices() + 2);

    using ViewFunc = decltype(a.viewer);
    auto *ah = new VecAggHandle<AggValueT, OnTheFly, Stoppable, ViewFunc, Output>(tid, &a, b);
    a.register_handle(tid, ah);

    while (b.hit())
    {
      ah->reset();
      const auto process = [&ah, &p](const CompleteMatch &cm)
      { p(*ah, cm); };

      Graph::Labelling L = dg->rbi.labelling_type();
      bool has_anti_edges = dg->rbi.has_anti_edges();
      bool has_anti_vertices = !dg->rbi.anti_vertices.empty();

      cands.resize(dg->rbi.query_graph.num_vertices() + 2);
      for (auto &cand : cands)
      {
        cand.clear();
        cand.reserve(10000);
      }

      try
      {
        if (has_anti_edges)
        {
          if (has_anti_vertices)
          {
            CALL_MATCH_LOOP(L, true, true);
          }
          else
          {
            CALL_MATCH_LOOP(L, true, false);
          }
        }
        else
        {
          if (has_anti_vertices)
          {
            CALL_MATCH_LOOP(L, false, true);
          }
          else
          {
            CALL_MATCH_LOOP(L, false, false);
          }
        }
      }
      catch (StopExploration &)
      {
      }
    }
  }

  template <typename AggregatorType>
  void aggregator_thread(Barrier &barrier, AggregatorType &agg)
  {
    using namespace std::chrono_literals;

    while (!barrier.finished())
    {
      agg.update();
      std::this_thread::sleep_for(300ms);
    }
  }

  template <typename T>
  struct trivial_wrapper
  {
    trivial_wrapper() : val() {}
    trivial_wrapper(T v) : val(v) {}
    trivial_wrapper<T> &operator+=(const trivial_wrapper<T> &other)
    {
      val += other.val;
      return *this;
    }
    void reset() { val = T(); }
    T val;
  };

  template <typename T>
  T default_viewer(T v) { return v; }

  template <typename AggKeyT>
  using OutputKeyType = std::conditional_t<std::is_same_v<AggKeyT, Pattern>, SmallGraph, AggKeyT>;

  template <OutputOption Output, typename VF, typename AggKeyT, typename GivenAggValueT>
  using ResultType = std::conditional_t<Output == DISK,
                                        std::vector<std::tuple<SmallGraph, decltype(std::declval<VF>()(std::declval<GivenAggValueT>())), std::filesystem::path>>,
                                        std::vector<std::pair<OutputKeyType<AggKeyT>, decltype(std::declval<VF>()(std::declval<GivenAggValueT>()))>>>;

  template <
      typename AggKeyT,
      typename GivenAggValueT,
      OnTheFlyOption OnTheFly,
      StoppableOption Stoppable,
      typename DataGraphT,
      typename PF,
      typename VF = decltype(default_viewer<GivenAggValueT>),
      OutputOption Output = NONE>
  ResultType<Output, VF, AggKeyT, GivenAggValueT>
  match(DataGraphT &&data_graph,
        const std::vector<SmallGraph> &patterns,
        uint32_t nworkers,
        PF &&process,
        VF viewer = default_viewer<GivenAggValueT>)
  {
    if (patterns.empty())
    {
      return {};
    }

    for (const auto &p : patterns)
    {
      Context::max_MNI_column_size = std::max(Context::max_MNI_column_size, p.num_vertices());
    }

    // automatically wrap trivial types so they have .reset() etc
    constexpr bool should_be_wrapped = std::is_trivial<GivenAggValueT>::value;
    using AggValueT = typename std::conditional<should_be_wrapped,
                                                trivial_wrapper<GivenAggValueT>, GivenAggValueT>::type;
    auto view = [&viewer](auto &&v)
    {
      if constexpr (should_be_wrapped)
      {
        return viewer(std::move(v.val));
      }
      else
      {
        return viewer(v);
      }
    };

    if constexpr (std::is_same_v<std::decay_t<DataGraphT>, DataGraph>)
    {
      Context::data_graph = &data_graph;
    }
    else if constexpr (std::is_same_v<std::decay_t<DataGraphT>, DataGraph *>)
    {
      Context::data_graph = data_graph;
    }
    else
    {
      Context::data_graph = new DataGraph(data_graph);
      utils::Log{} << "Finished reading datagraph: |V| = " << Context::data_graph->get_vertex_count()
                   << " |E| = " << Context::data_graph->get_edge_count()
                   << "\n";
    }

    ResultType<Output, VF, AggKeyT, GivenAggValueT> result;

    // optimize AggKeyT == Pattern
    if constexpr (std::is_same_v<AggKeyT, Pattern>)
    {
      Context::data_graph->set_known_labels(patterns);

      std::vector<SmallGraph> single;
      std::vector<SmallGraph> vector;
      std::vector<SmallGraph> multi;

      for (const auto &p : patterns)
      {
        Graph::Labelling l = p.get_labelling();
        switch (l)
        {
        case Graph::LABELLED:
        case Graph::UNLABELLED:
          // Eric: temporary fix for the multi
          // Always use multi as it would add new entries to the MNI table map
          // single.emplace_back(p);
          multi.emplace_back(p);
          break;
        case Graph::PARTIALLY_LABELLED:
          vector.emplace_back(p);
          break;
        case Graph::DISCOVER_LABELS:
          multi.emplace_back(p);
          break;
        }
      }

      DEBUG_PRINT("Single: %ld, Vector: %ld, Multi: %ld\n", single.size(), vector.size(), multi.size());

      if (!single.empty() && std::is_integral_v<GivenAggValueT> && Stoppable == UNSTOPPABLE && OnTheFly == AT_THE_END)
      {
        utils::Log{}
            << "WARNING: If you are counting, Peregrine::count() is much faster!\n";
      }

      result = match_single<AggValueT, OnTheFly, Stoppable, Output>(process, view, nworkers, single);
      auto vector_result = match_vector<AggValueT, OnTheFly, Stoppable, Output>(process, view, nworkers, vector);
      auto multi_result = match_multi<AggKeyT, AggValueT, OnTheFly, Stoppable, Output>(process, view, nworkers, multi);

      result.insert(result.end(), vector_result.begin(), vector_result.end());
      result.insert(result.end(), multi_result.begin(), multi_result.end());

      return result;
    }
    else
    {
      result = match_multi<AggKeyT, AggValueT, OnTheFly, Stoppable, Output>(process, view, nworkers, patterns);
    }

    if constexpr (!std::is_same_v<std::decay_t<DataGraphT>, DataGraph> && !std::is_same_v<std::decay_t<DataGraphT>, DataGraph *>)
    {
      delete Context::data_graph;
    }

    return result;
  }

  template <
      typename AggKeyT,
      typename GivenAggValueT,
      OnTheFlyOption OnTheFly,
      StoppableOption Stoppable,
      typename DataGraphT,
      typename PF,
      typename VF = decltype(default_viewer<GivenAggValueT>),
      OutputOption Output = NONE>
  ResultType<Output, VF, AggKeyT, GivenAggValueT>
  match_abstract(DataGraphT &&data_graph,
                 const std::vector<SmallGraph> &patterns,
                 uint32_t nworkers,
                 PF &&process,
                 std::vector<SmallGraph> &expanding_patterns,
                 std::vector<uint32_t> &expanding_patterns_max_sup,
                 VF viewer = default_viewer<GivenAggValueT>)
  {
    if (patterns.empty())
    {
      return {};
    }

    for (const auto &p : patterns)
    {
      Context::max_MNI_column_size = std::max(Context::max_MNI_column_size, p.num_vertices());
    }

    Context::pf_total_unlabeled_match_count = 0;
    Context::pf_total_match_count = 0;
    Context::pf_valid_match_count = 0;
    Context::pf_total_unlabeled_match_time = 0;
    Context::pf_max_unlabeled_match_time = 0;
    Context::pf_total_match_time = 0;
    Context::pf_max_match_time = 0;
    Context::pf_local_total_MNI_count = 0;
    Context::pf_local_total_MNI_size = 0;
    Context::pf_local_max_MNI_count = 0;
    Context::pf_local_max_MNI_size = 0;
    Context::pf_local_thread_max_MNI_count = 0;
    Context::pf_agg_mem_size = 0;

    // automatically wrap trivial types so they have .reset() etc
    constexpr bool should_be_wrapped = std::is_trivial<GivenAggValueT>::value;
    using AggValueT = typename std::conditional<should_be_wrapped,
                                                trivial_wrapper<GivenAggValueT>, GivenAggValueT>::type;
    auto view = [&viewer](auto &&v)
    {
      if constexpr (should_be_wrapped)
      {
        return viewer(std::move(v.val));
      }
      else
      {
        return viewer(v);
      }
    };

    if constexpr (std::is_same_v<std::decay_t<DataGraphT>, DataGraph>)
    {
      Context::data_graph = &data_graph;
    }
    else if constexpr (std::is_same_v<std::decay_t<DataGraphT>, DataGraph *>)
    {
      Context::data_graph = data_graph;
    }
    else
    {
      Context::data_graph = new DataGraph(data_graph);
      utils::Log{} << "Finished reading datagraph: |V| = " << Context::data_graph->get_vertex_count()
                   << " |E| = " << Context::data_graph->get_edge_count()
                   << "\n";
    }

    ResultType<Output, VF, AggKeyT, GivenAggValueT> result;

    // optimize AggKeyT == Pattern
    if constexpr (std::is_same_v<AggKeyT, Pattern>)
    {
      Context::data_graph->set_known_labels(patterns);

      std::vector<SmallGraph> single;
      std::vector<SmallGraph> vector;
      std::vector<SmallGraph> multi;

      for (const auto &p : patterns)
      {
        Graph::Labelling l = p.get_labelling();
        switch (l)
        {
        case Graph::LABELLED:
        case Graph::UNLABELLED:
          // Eric: temporary fix for the multi
          // Always use multi as it would add new entries to the MNI table map
          multi.emplace_back(p);
          break;
        case Graph::PARTIALLY_LABELLED:
          vector.emplace_back(p);
          break;
        case Graph::DISCOVER_LABELS:
          multi.emplace_back(p);
          break;
        }
      }

      DEBUG_PRINT("Single: %ld, Vector: %ld, Multi: %ld\n", single.size(), vector.size(), multi.size());

      if (!single.empty() && std::is_integral_v<GivenAggValueT> && Stoppable == UNSTOPPABLE && OnTheFly == AT_THE_END)
      {
        utils::Log{}
            << "WARNING: If you are counting, Peregrine::count() is much faster!\n";
      }

      result = match_single<AggValueT, OnTheFly, Stoppable, Output>(process, view, nworkers, single);
      auto vector_result = match_vector<AggValueT, OnTheFly, Stoppable, Output>(process, view, nworkers, vector);
      auto multi_result = match_multi_abstract<AggKeyT, AggValueT, OnTheFly, Stoppable, Output>(process, view, nworkers, multi, expanding_patterns, expanding_patterns_max_sup);

      assert(result.empty());
      assert(vector_result.empty());
      assert(!multi_result.empty());

      INFO_PRINT("Match multi abstract finished: %ld\n", multi_result.size());

      result.insert(result.end(), vector_result.begin(), vector_result.end());
      result.insert(result.end(), multi_result.begin(), multi_result.end());

      // return result;
    }
    else
    {
      result = match_multi<AggKeyT, AggValueT, OnTheFly, Stoppable, Output>(process, view, nworkers, patterns);
    }

    if constexpr (!std::is_same_v<std::decay_t<DataGraphT>, DataGraph> && !std::is_same_v<std::decay_t<DataGraphT>, DataGraph *>)
    {
      delete Context::data_graph;
    }

    std::cout << "total_unlabeled_match_count: " << Context::pf_total_unlabeled_match_count << "\n";
    std::cout << "total_match_count: " << Context::pf_total_match_count << "\n";
    std::cout << "valid_match_count: " << Context::pf_valid_match_count << "\n";
    // std::cout << "total_unlabeled_match_time: " << Context::pf_total_unlabeled_match_time / 1e6 << "s " << "\n";
    // std::cout << "max_unlabeled_match_time: " << Context::pf_max_unlabeled_match_time / 1e6 << "s " << "\n";
    // std::cout << "total_match_time: " << Context::pf_total_match_time / 1e6 << "s " << "\n";
    // std::cout << "max_match_time: " << Context::pf_max_match_time / 1e6 << "s " << "\n";
    std::cout << "local_total_MNI_count: " << Context::pf_local_total_MNI_count << "\n";
    std::cout << "local_total_MNI_size: " << Context::pf_local_total_MNI_size / 1e3 << " KB " << "\n";
    std::cout << "local_max_MNI_count: " << Context::pf_local_max_MNI_count << "\n";
    std::cout << "local_thread_max_MNI_count: " << Context::pf_local_thread_max_MNI_count << "\n";
    std::cout << "local_max_MNI_size: " << Context::pf_local_max_MNI_size / 1e3 << " KB " << "\n";
    std::cout << "agg_mem_size: " << Context::pf_agg_mem_size / 1e3 << " KB " << "\n";

    return result;
  }

  template <
      typename AggKeyT,
      typename GivenAggValueT,
      OnTheFlyOption OnTheFly,
      StoppableOption Stoppable,
      typename DataGraphT,
      typename PF,
      typename VF = decltype(default_viewer<GivenAggValueT>),
      OutputOption Output = NONE>
  std::vector<std::pair<Peregrine::Pattern, uint32_t>>
  match_cand_mtx(DataGraphT &&data_graph,
                 const std::vector<SmallGraph> &patterns,
                 uint32_t nworkers,
                 PF &&process,
                 std::vector<std::vector<uint32_t>> &cand_pattern_labeling_keys,
                 uint64_t& max_MNI_col_size,
                 VF viewer = default_viewer<GivenAggValueT>)
  {
    if (patterns.empty())
    {
      return {};
    }

    for (const auto &p : patterns)
    {
      Context::max_MNI_column_size = std::max(Context::max_MNI_column_size, p.num_vertices());
    }

    Context::pf_total_unlabeled_match_count = 0;
    Context::pf_total_match_count = 0;
    Context::pf_valid_match_count = 0;
    Context::pf_total_unlabeled_match_time = 0;
    Context::pf_max_unlabeled_match_time = 0;
    Context::pf_total_match_time = 0;
    Context::pf_max_match_time = 0;
    Context::pf_local_total_MNI_count = 0;
    Context::pf_local_total_MNI_size = 0;
    Context::pf_local_max_MNI_count = 0;
    Context::pf_local_max_MNI_size = 0;
    Context::pf_local_thread_max_MNI_count = 0;
    Context::pf_agg_mem_size = 0;

    // automatically wrap trivial types so they have .reset() etc
    constexpr bool should_be_wrapped = std::is_trivial<GivenAggValueT>::value;
    using AggValueT = typename std::conditional<should_be_wrapped,
                                                trivial_wrapper<GivenAggValueT>, GivenAggValueT>::type;
    auto view = [&viewer](auto &&v)
    {
      if constexpr (should_be_wrapped)
      {
        return viewer(std::move(v.val));
      }
      else
      {
        return viewer(v);
      }
    };

    if constexpr (std::is_same_v<std::decay_t<DataGraphT>, DataGraph>)
    {
      Context::data_graph = &data_graph;
    }
    else if constexpr (std::is_same_v<std::decay_t<DataGraphT>, DataGraph *>)
    {
      Context::data_graph = data_graph;
    }
    else
    {
      Context::data_graph = new DataGraph(data_graph);
      utils::Log{} << "Finished reading datagraph: |V| = " << Context::data_graph->get_vertex_count()
                   << " |E| = " << Context::data_graph->get_edge_count()
                   << "\n";
    }

    std::vector<std::pair<Peregrine::Pattern, uint32_t>> result;

    // optimize AggKeyT == Pattern
    if constexpr (std::is_same_v<AggKeyT, Pattern>)
    {
      Context::data_graph->set_known_labels(patterns);

      std::vector<SmallGraph> multi;

      for (const auto &p : patterns)
      {
        Graph::Labelling l = p.get_labelling();
        assert(l == Graph::UNLABELLED && "Cand mtx only supports unlabelled patterns");
        multi.emplace_back(p);
      }

      result = match_multi_cand_mtx<AggKeyT, AggValueT, OnTheFly, Stoppable, Output>(process, view, nworkers, multi, cand_pattern_labeling_keys, max_MNI_col_size);

      INFO_PRINT("Match multi abstract finished: %ld\n", result.size());
    }
    else
    {
      // give warning that only Pattern as key is supported
      utils::Log{} << "WARNING: Cand mtx only supports unlabelled patterns\n";
      return {};
    }

    std::cout << "total_unlabeled_match_count: " << Context::pf_total_unlabeled_match_count << "\n";
    std::cout << "total_match_count: " << Context::pf_total_match_count << "\n";
    std::cout << "valid_match_count: " << Context::pf_valid_match_count << "\n";
    // std::cout << "total_unlabeled_match_time: " << Context::pf_total_unlabeled_match_time / 1e6 << "s " << "\n";
    // std::cout << "max_unlabeled_match_time: " << Context::pf_max_unlabeled_match_time / 1e6 << "s " << "\n";
    // std::cout << "total_match_time: " << Context::pf_total_match_time / 1e6 << "s " << "\n";
    // std::cout << "max_match_time: " << Context::pf_max_match_time / 1e6 << "s " << "\n";
    std::cout << "local_total_MNI_count: " << Context::pf_local_total_MNI_count << "\n";
    std::cout << "local_total_MNI_size: " << Context::pf_local_total_MNI_size / 1e3 << " KB " << "\n";
    std::cout << "local_max_MNI_count: " << Context::pf_local_max_MNI_count << "\n";
    std::cout << "local_thread_max_MNI_count: " << Context::pf_local_thread_max_MNI_count << "\n";
    std::cout << "local_max_MNI_size: " << Context::pf_local_max_MNI_size / 1e3 << " KB " << "\n";
    std::cout << "agg_mem_size: " << Context::pf_agg_mem_size / 1e3 << " KB " << "\n";

    return result;
  }

  template <
      typename AggKeyT,
      typename GivenAggValueT,
      OnTheFlyOption OnTheFly,
      StoppableOption Stoppable,
      typename DataGraphT,
      typename PF,
      typename VF = decltype(default_viewer<GivenAggValueT>),
      OutputOption Output = NONE>
  ResultType<Output, VF, AggKeyT, GivenAggValueT>
  match_abstract_sumpa(DataGraphT &&data_graph,
                       const std::vector<SmallGraph> &patterns,
                       const std::vector<SmallGraph> &original_patterns,
                       uint32_t nworkers,
                       PF &&process,
                       std::vector<SmallGraph> &expanding_patterns,
                       std::vector<uint32_t> &expanding_patterns_max_sup,
                       VF viewer = default_viewer<GivenAggValueT>)
  {
    if (patterns.empty())
    {
      return {};
    }

    for (const auto &p : patterns)
    {
      Context::max_MNI_column_size = std::max(Context::max_MNI_column_size, p.num_vertices());
    }

    Context::pf_total_unlabeled_match_count = 0;
    Context::pf_total_match_count = 0;
    Context::pf_valid_match_count = 0;
    Context::pf_total_unlabeled_match_time = 0;
    Context::pf_max_unlabeled_match_time = 0;
    Context::pf_total_match_time = 0;
    Context::pf_max_match_time = 0;
    Context::pf_local_total_MNI_count = 0;
    Context::pf_local_total_MNI_size = 0;
    Context::pf_local_max_MNI_count = 0;
    Context::pf_local_max_MNI_size = 0;
    Context::pf_local_thread_max_MNI_count = 0;
    Context::pf_agg_mem_size = 0;

    // automatically wrap trivial types so they have .reset() etc
    constexpr bool should_be_wrapped = std::is_trivial<GivenAggValueT>::value;
    using AggValueT = typename std::conditional<should_be_wrapped,
                                                trivial_wrapper<GivenAggValueT>, GivenAggValueT>::type;
    auto view = [&viewer](auto &&v)
    {
      if constexpr (should_be_wrapped)
      {
        return viewer(std::move(v.val));
      }
      else
      {
        return viewer(v);
      }
    };

    if constexpr (std::is_same_v<std::decay_t<DataGraphT>, DataGraph>)
    {
      Context::data_graph = &data_graph;
    }
    else if constexpr (std::is_same_v<std::decay_t<DataGraphT>, DataGraph *>)
    {
      Context::data_graph = data_graph;
    }
    else
    {
      Context::data_graph = new DataGraph(data_graph);
      utils::Log{} << "Finished reading datagraph: |V| = " << Context::data_graph->get_vertex_count()
                   << " |E| = " << Context::data_graph->get_edge_count()
                   << "\n";
    }

    ResultType<Output, VF, AggKeyT, GivenAggValueT> result;

    // optimize AggKeyT == Pattern
    if constexpr (std::is_same_v<AggKeyT, Pattern>)
    {
      Context::data_graph->set_known_labels(patterns);

      std::vector<SmallGraph> single;
      std::vector<SmallGraph> vector;
      std::vector<SmallGraph> multi;

      for (const auto &p : patterns)
      {
        Graph::Labelling l = p.get_labelling();
        switch (l)
        {
        case Graph::LABELLED:
        case Graph::UNLABELLED:
          // Eric: temporary fix for the multi
          // Always use multi as it would add new entries to the MNI table map
          multi.emplace_back(p);
          break;
        case Graph::PARTIALLY_LABELLED:
          vector.emplace_back(p);
          break;
        case Graph::DISCOVER_LABELS:
          multi.emplace_back(p);
          break;
        }
      }

      DEBUG_PRINT("Single: %ld, Vector: %ld, Multi: %ld\n", single.size(), vector.size(), multi.size());

      if (!single.empty() && std::is_integral_v<GivenAggValueT> && Stoppable == UNSTOPPABLE && OnTheFly == AT_THE_END)
      {
        utils::Log{}
            << "WARNING: If you are counting, Peregrine::count() is much faster!\n";
      }

      result = match_single<AggValueT, OnTheFly, Stoppable, Output>(process, view, nworkers, single);
      auto vector_result = match_vector<AggValueT, OnTheFly, Stoppable, Output>(process, view, nworkers, vector);
      auto multi_result = match_multi_abstract_sumpa<AggKeyT, AggValueT, OnTheFly, Stoppable, Output>(process, view, nworkers, multi, expanding_patterns, expanding_patterns_max_sup, original_patterns);

      assert(result.empty());
      assert(vector_result.empty());
      assert(!multi_result.empty());

      INFO_PRINT("Match multi abstract finished: %ld\n", multi_result.size());

      result.insert(result.end(), vector_result.begin(), vector_result.end());
      result.insert(result.end(), multi_result.begin(), multi_result.end());

      // return result;
    }
    else
    {
      result = match_multi_sumpa<AggKeyT, AggValueT, OnTheFly, Stoppable, Output>(process, view, nworkers, patterns, original_patterns);
    }

    if constexpr (!std::is_same_v<std::decay_t<DataGraphT>, DataGraph> && !std::is_same_v<std::decay_t<DataGraphT>, DataGraph *>)
    {
      delete Context::data_graph;
    }

    std::cout << "total_unlabeled_match_count: " << Context::pf_total_unlabeled_match_count << "\n";
    std::cout << "total_match_count: " << Context::pf_total_match_count << "\n";
    std::cout << "valid_match_count: " << Context::pf_valid_match_count << "\n";
    // std::cout << "total_unlabeled_match_time: " << Context::pf_total_unlabeled_match_time / 1e6 << "s " << "\n";
    // std::cout << "max_unlabeled_match_time: " << Context::pf_max_unlabeled_match_time / 1e6 << "s " << "\n";
    // std::cout << "total_match_time: " << Context::pf_total_match_time / 1e6 << "s " << "\n";
    // std::cout << "max_match_time: " << Context::pf_max_match_time / 1e6 << "s " << "\n";
    std::cout << "local_total_MNI_count: " << Context::pf_local_total_MNI_count << "\n";
    std::cout << "local_total_MNI_size: " << Context::pf_local_total_MNI_size / 1e3 << " KB " << "\n";
    std::cout << "local_max_MNI_count: " << Context::pf_local_max_MNI_count << "\n";
    std::cout << "local_thread_max_MNI_count: " << Context::pf_local_thread_max_MNI_count << "\n";
    std::cout << "local_max_MNI_size: " << Context::pf_local_max_MNI_size / 1e3 << " KB " << "\n";
    std::cout << "agg_mem_size: " << Context::pf_agg_mem_size / 1e3 << " KB " << "\n";

    return result;
  }

  template <typename AggKeyT, typename AggValueT, OnTheFlyOption OnTheFly, StoppableOption Stoppable, OutputOption Output, typename PF, typename VF>
  ResultType<Output, VF, AggKeyT, AggValueT>
  match_multi(PF &&process, VF &&viewer, uint32_t nworkers, const std::vector<SmallGraph> &patterns)
  {
    ResultType<Output, VF, AggKeyT, AggValueT> results;

    if (patterns.empty())
      return results;

    // initialize
    Barrier barrier(nworkers);
    std::vector<std::jthread> pool;
    DataGraph *dg(Context::data_graph);
    dg->set_rbi(patterns.front());

    Context::current_pattern = std::make_shared<AnalyzedPattern>(AnalyzedPattern(dg->rbi));

    DEBUG_PRINT("Check automorphism mapping: %s, size: %d\n", utils::vec_to_string(Context::current_pattern->aut_map).c_str(), Context::current_pattern->nautsets);

    MapAggregator<AggKeyT, AggValueT, OnTheFly, Stoppable, decltype(viewer), Output> aggregator(nworkers, viewer);

    for (uint32_t i = 0; i < nworkers; ++i)
    {
      pool.emplace_back(map_worker<
                            AggKeyT,
                            AggValueT,
                            OnTheFly,
                            Stoppable,
                            decltype(aggregator),
                            PF,
                            Output>,
                        i,
                        dg,
                        std::ref(barrier),
                        std::ref(aggregator),
                        std::ref(process));
    }

    std::thread agg_thread;
    if constexpr (OnTheFly == ON_THE_FLY)
    {
      agg_thread = std::thread(aggregator_thread<decltype(aggregator)>, std::ref(barrier), std::ref(aggregator));
    }

    // make sure the threads are all running
    barrier.join();

    auto t1 = utils::get_timestamp();
    for (const auto &p : patterns)
    {

      DEBUG_PRINT("Pattern matching: %s\n", p.to_string().c_str());
      // reset state
      Context::task_ctr = 0;

      // set new pattern
      dg->set_rbi(p);
      Context::current_pattern = std::make_shared<AnalyzedPattern>(AnalyzedPattern(dg->rbi));
      // prepare handles for the next pattern
      aggregator.reset();

      // begin matching
      barrier.release();

      // sleep until matching finished
      bool called_stop = barrier.join();

      if (called_stop)
      {
        // cancel
        barrier.finish();
        for (auto &th : pool)
        {
          // pthread_cancel(th.native_handle());
          th.request_stop();
        }

        // wait for them all to end
        for (auto &th : pool)
        {
          th.join();
        }

        pool.clear();
        barrier.reset();

        // don't need to get thread-local values before killing threads, since
        // their lifetime is separate from the threads;
        // however we do need to extract results before restarting the workers,
        // which will register new handles.
        aggregator.get_result();

        // before restarting workers, delete old handles
        for (auto handle : aggregator.handles)
          delete handle;

        // restart workers
        for (uint32_t i = 0; i < nworkers; ++i)
        {
          pool.emplace_back(map_worker<
                                AggKeyT,
                                AggValueT,
                                OnTheFly,
                                Stoppable,
                                decltype(aggregator),
                                PF,
                                Output>,
                            i,
                            dg,
                            std::ref(barrier),
                            std::ref(aggregator),
                            std::ref(process));
        }

        barrier.join();
      }
      else
      {
        aggregator.get_result();
      }

      DEBUG_PRINT("Pattern matching multi finished: %s, result: %ld\n", p.to_string().c_str(), aggregator.latest_result.size());

      for (auto &[k, v] : aggregator.latest_result)
      {
        DEBUG_PRINT("Result: %s, %ld\n", utils::vec_to_string(k).c_str(), v);
        if constexpr (std::is_same_v<AggKeyT, Pattern>)
        {
          if constexpr (Output == DISK)
          {
            results.emplace_back(SmallGraph(p, k), v, OutputManager<DISK>::get_path());
          }
          else
          {
            results.emplace_back(SmallGraph(p, k), v);
          }
        }
        else
        {
          results.emplace_back(k, v);
        }
      }

      Context::pf_total_unlabeled_match_count += aggregator.pf_total_unlabeled_match_count;
      Context::pf_total_match_count += aggregator.pf_total_match_count;
      Context::pf_valid_match_count += aggregator.pf_valid_match_count;
      Context::pf_total_unlabeled_match_time += aggregator.pf_total_unlabeled_match_time;
      Context::pf_max_unlabeled_match_time = std::max(Context::pf_max_unlabeled_match_time, aggregator.pf_max_unlabeled_match_time);
      Context::pf_total_match_time += aggregator.pf_total_match_time;
      Context::pf_max_match_time = std::max(Context::pf_max_match_time, aggregator.pf_max_match_time);
      Context::pf_local_total_MNI_count += aggregator.pf_local_total_MNI_count;
      Context::pf_local_total_MNI_size += aggregator.pf_local_total_MNI_size;
      Context::pf_local_max_MNI_count = std::max(Context::pf_local_max_MNI_count, aggregator.pf_local_total_MNI_count);
      Context::pf_local_thread_max_MNI_count = std::max(Context::pf_local_thread_max_MNI_count, aggregator.pf_local_thread_max_MNI_count);
      Context::pf_local_max_MNI_size = std::max(Context::pf_local_max_MNI_size, aggregator.pf_local_total_MNI_size);
      Context::pf_agg_mem_size += aggregator.pf_agg_mem_size;
    }
    auto t2 = utils::get_timestamp();

    barrier.finish();
    for (auto &th : pool)
    {
      th.join();
    }

    if constexpr (OnTheFly == ON_THE_FLY)
    {
      agg_thread.join();
    }

    utils::Log{} << "-------" << "\n";
    utils::Log{} << "ENGINE: match_multi finished after " << (t2 - t1) / 1e6 << "s" << "\n";

    return results;
  }

  template <typename AggKeyT, typename AggValueT, OnTheFlyOption OnTheFly, StoppableOption Stoppable, OutputOption Output, typename PF, typename VF>
  ResultType<Output, VF, AggKeyT, AggValueT>
  match_multi_abstract(PF &&process, VF &&viewer, uint32_t nworkers, const std::vector<SmallGraph> &patterns, std::vector<SmallGraph> &expanding_patterns, std::vector<uint32_t> &expanding_patterns_max_sup)
  {
    ResultType<Output, VF, AggKeyT, AggValueT> results;

    if (patterns.empty())
      return results;

    // initialize
    Barrier barrier(nworkers);
    std::vector<std::jthread> pool;
    DataGraph *dg(Context::data_graph);
    dg->set_rbi(patterns.front());

    Context::current_pattern = std::make_shared<AnalyzedPattern>(AnalyzedPattern(dg->rbi));

    DEBUG_PRINT("Check automorphism mapping: %s, size: %d\n", utils::vec_to_string(Context::current_pattern->aut_map).c_str(), Context::current_pattern->nautsets);

    MapAggregator<AggKeyT, AggValueT, OnTheFly, Stoppable, decltype(viewer), Output> aggregator(nworkers, viewer);

    for (uint32_t i = 0; i < nworkers; ++i)
    {
      pool.emplace_back(map_worker<
                            AggKeyT,
                            AggValueT,
                            OnTheFly,
                            Stoppable,
                            decltype(aggregator),
                            PF,
                            Output>,
                        i,
                        dg,
                        std::ref(barrier),
                        std::ref(aggregator),
                        std::ref(process));
    }

    std::thread agg_thread;
    if constexpr (OnTheFly == ON_THE_FLY)
    {
      agg_thread = std::thread(aggregator_thread<decltype(aggregator)>, std::ref(barrier), std::ref(aggregator));
    }

    // make sure the threads are all running
    barrier.join();

    auto t1 = utils::get_timestamp();
    for (const auto &p : patterns)
    {

      INFO_PRINT("Pattern matching: %s\n", p.to_string().c_str());
      // reset state
      Context::task_ctr = 0;

      // set new pattern
      dg->set_rbi(p);
      Context::current_pattern = std::make_shared<AnalyzedPattern>(AnalyzedPattern(dg->rbi));
      // prepare handles for the next pattern
      aggregator.reset();

      // begin matching
      barrier.release();

      // sleep until matching finished
      bool called_stop = barrier.join();

      if (called_stop)
      {
        // cancel
        barrier.finish();
        for (auto &th : pool)
        {
          // pthread_cancel(th.native_handle());
          th.request_stop();
        }

        // wait for them all to end
        for (auto &th : pool)
        {
          th.join();
        }

        pool.clear();
        barrier.reset();

        // don't need to get thread-local values before killing threads, since
        // their lifetime is separate from the threads;
        // however we do need to extract results before restarting the workers,
        // which will register new handles.
        aggregator.get_result();

        // before restarting workers, delete old handles
        for (auto handle : aggregator.handles)
          delete handle;

        // restart workers
        for (uint32_t i = 0; i < nworkers; ++i)
        {
          pool.emplace_back(map_worker<
                                AggKeyT,
                                AggValueT,
                                OnTheFly,
                                Stoppable,
                                decltype(aggregator),
                                PF,
                                Output>,
                            i,
                            dg,
                            std::ref(barrier),
                            std::ref(aggregator),
                            std::ref(process));
        }

        barrier.join();
      }
      else
      {
        aggregator.get_result();
      }

      print_proc_mem("proc_mem after batched matching - ");

      INFO_PRINT("Pattern matching multi finished: %s, result: %ld\n", p.to_string().c_str(), aggregator.latest_result.size());

      // print all the keys
      // for (auto &[k, v] : aggregator.latest_result)
      // {
      //   INFO_PRINT("Latest Result: %s, %ld\n", utils::vec_to_string(k).c_str(), v);
      // }

      uint32_t max_sup = 0;
      for (auto &[k, v] : aggregator.latest_result)
      {
        if constexpr (std::is_same_v<AggKeyT, Pattern>)
        {
          if constexpr (Output == DISK)
          {
            results.emplace_back(SmallGraph(p, k), v, OutputManager<DISK>::get_path());
          }
          else
          {
            results.emplace_back(SmallGraph(p, k), v);
          }
        }
        else
        {
          results.emplace_back(k, v);
        }

        uint32_t curr_sup = v;
        max_sup = std::max(max_sup, curr_sup);
      }

      // record the unlabeled patterns we need to expand from abstract labels to real labels
      if (aggregator.latest_result.size() > 0)
      {
        expanding_patterns.push_back(p);
        expanding_patterns_max_sup.push_back(max_sup);
      }

      Context::pf_total_unlabeled_match_count += aggregator.pf_total_unlabeled_match_count;
      Context::pf_total_match_count += aggregator.pf_total_match_count;
      Context::pf_valid_match_count += aggregator.pf_valid_match_count;
      Context::pf_total_unlabeled_match_time += aggregator.pf_total_unlabeled_match_time;
      Context::pf_max_unlabeled_match_time = std::max(Context::pf_max_unlabeled_match_time, aggregator.pf_max_unlabeled_match_time);
      Context::pf_total_match_time += aggregator.pf_total_match_time;
      Context::pf_max_match_time = std::max(Context::pf_max_match_time, aggregator.pf_max_match_time);
      Context::pf_local_total_MNI_count += aggregator.pf_local_total_MNI_count;
      Context::pf_local_total_MNI_size += aggregator.pf_local_total_MNI_size;
      Context::pf_local_max_MNI_count = std::max(Context::pf_local_max_MNI_count, aggregator.pf_local_total_MNI_count);
      Context::pf_local_thread_max_MNI_count = std::max(Context::pf_local_thread_max_MNI_count, aggregator.pf_local_thread_max_MNI_count);
      Context::pf_local_max_MNI_size = std::max(Context::pf_local_max_MNI_size, aggregator.pf_local_total_MNI_size);
      Context::pf_agg_mem_size += aggregator.pf_agg_mem_size;
    }
    auto t2 = utils::get_timestamp();

    barrier.finish();
    for (auto &th : pool)
    {
      th.join();
    }

    if constexpr (OnTheFly == ON_THE_FLY)
    {
      agg_thread.join();
    }

    utils::Log{} << "-------" << "\n";
    utils::Log{} << "ENGINE: match_multi_abstract finished after " << (t2 - t1) / 1e6 << "s" << "\n";

    return results;
  }

  template <typename AggKeyT, typename AggValueT, OnTheFlyOption OnTheFly, StoppableOption Stoppable, OutputOption Output, typename PF, typename VF>
  std::vector<std::pair<Peregrine::Pattern, uint32_t>>
  match_multi_cand_mtx(PF &&process, VF &&viewer, uint32_t nworkers, const std::vector<SmallGraph> &patterns, std::vector<std::vector<uint32_t>> &cand_pattern_labeling_keys, uint64_t& max_MNI_col_size)
  {
    std::vector<std::pair<Peregrine::Pattern, uint32_t>> results;

    if (patterns.empty())
      return results;

    // initialize
    Barrier barrier(nworkers);
    std::vector<std::jthread> pool;
    DataGraph *dg(Context::data_graph);
    dg->set_rbi(patterns.front());

    Context::current_pattern = std::make_shared<AnalyzedPattern>(AnalyzedPattern(dg->rbi));

    print_proc_mem("proc_mem before aggregator - ");

    MapAggregator<AggKeyT, AggValueT, OnTheFly, Stoppable, decltype(viewer), Output> aggregator(nworkers, viewer);

    print_proc_mem("proc_mem before agg init - ");

    aggregator.mtx_init_global_map(cand_pattern_labeling_keys);

    INFO_PRINT("Cand pattern labeling keys size: %ld\n", cand_pattern_labeling_keys.size());

    print_proc_mem("proc_mem before matching function thread loop - ");

    for (uint32_t i = 0; i < nworkers; ++i)
    {
      pool.emplace_back(map_worker<
                            AggKeyT,
                            AggValueT,
                            OnTheFly,
                            Stoppable,
                            decltype(aggregator),
                            PF,
                            Output>,
                        i,
                        dg,
                        std::ref(barrier),
                        std::ref(aggregator),
                        std::ref(process));
    }

    print_proc_mem("proc_mem after matching thread added to pool - ");

    std::thread agg_thread;
    if constexpr (OnTheFly == ON_THE_FLY)
    {
      agg_thread = std::thread(aggregator_thread<decltype(aggregator)>, std::ref(barrier), std::ref(aggregator));
    }

    // make sure the threads are all running
    barrier.join();

    auto t1 = utils::get_timestamp();
    for (const auto &p : patterns)
    {

      INFO_PRINT("Pattern matching: %s\n", p.to_string().c_str());
      // reset state
      Context::task_ctr = 0;

      // set new pattern
      dg->set_rbi(p);
      Context::current_pattern = std::make_shared<AnalyzedPattern>(AnalyzedPattern(dg->rbi));
      // prepare handles for the next pattern
      aggregator.reset();

      // begin matching
      barrier.release();

      // sleep until matching finished
      bool called_stop = barrier.join();

      if (called_stop)
      {
        // cancel
        barrier.finish();
        for (auto &th : pool)
        {
          // pthread_cancel(th.native_handle());
          th.request_stop();
        }

        // wait for them all to end
        for (auto &th : pool)
        {
          th.join();
        }

        pool.clear();
        barrier.reset();

        // don't need to get thread-local values before killing threads, since
        // their lifetime is separate from the threads;
        // however we do need to extract results before restarting the workers,
        // which will register new handles.
        aggregator.get_result();

        // before restarting workers, delete old handles
        for (auto handle : aggregator.handles)
          delete handle;

        // restart workers
        for (uint32_t i = 0; i < nworkers; ++i)
        {
          pool.emplace_back(map_worker<
                                AggKeyT,
                                AggValueT,
                                OnTheFly,
                                Stoppable,
                                decltype(aggregator),
                                PF,
                                Output>,
                            i,
                            dg,
                            std::ref(barrier),
                            std::ref(aggregator),
                            std::ref(process));
        }

        barrier.join();
      }
      else
      {
        aggregator.get_result();
      }

      print_proc_mem("proc_mem after batched matching - ");

      INFO_PRINT("Pattern matching multi finished: %s, result: %ld\n", p.to_string().c_str(), aggregator.latest_result.size());

      // // print all the keys
      // for (auto &[k, v] : aggregator.latest_result)
      // {
      //   INFO_PRINT("Latest Result: %s, %ld\n", utils::vec_to_string(k).c_str(), v);
      // }

      // for (auto &[k, v] : aggregator.latest_result)
      // {
      //   if constexpr (std::is_same_v<AggKeyT, Pattern>)
      //   {
      //     if constexpr (Output == DISK)
      //     {
      //       results.emplace_back(SmallGraph(p, k), v, OutputManager<DISK>::get_path());
      //     }
      //     else
      //     {
      //       results.emplace_back(SmallGraph(p, k), v);
      //     }
      //   }
      //   else
      //   {
      //     results.emplace_back(k, v);
      //   }
      // }

      Context::pf_total_unlabeled_match_count += aggregator.pf_total_unlabeled_match_count;
      Context::pf_total_match_count += aggregator.pf_total_match_count;
      Context::pf_valid_match_count += aggregator.pf_valid_match_count;
      Context::pf_total_unlabeled_match_time += aggregator.pf_total_unlabeled_match_time;
      Context::pf_max_unlabeled_match_time = std::max(Context::pf_max_unlabeled_match_time, aggregator.pf_max_unlabeled_match_time);
      Context::pf_total_match_time += aggregator.pf_total_match_time;
      Context::pf_max_match_time = std::max(Context::pf_max_match_time, aggregator.pf_max_match_time);
      Context::pf_local_total_MNI_count += aggregator.pf_local_total_MNI_count;
      Context::pf_local_total_MNI_size += aggregator.pf_local_total_MNI_size;
      Context::pf_local_max_MNI_count = std::max(Context::pf_local_max_MNI_count, aggregator.pf_local_total_MNI_count);
      Context::pf_local_thread_max_MNI_count = std::max(Context::pf_local_thread_max_MNI_count, aggregator.pf_local_thread_max_MNI_count);
      Context::pf_local_max_MNI_size = std::max(Context::pf_local_max_MNI_size, aggregator.pf_local_total_MNI_size);
      Context::pf_agg_mem_size += aggregator.pf_agg_mem_size;
    }

    // load data from mtx global map instead of regular global map
    aggregator.update_latest_result_from_mtx_global();

    // we only keep one copy of the pattern in aggregator and none in handle from local threads
    for (auto &[k, v] : aggregator.latest_result)
    {
      uint32_t pattern_index = k.back();
      results.emplace_back(k, v);
      // INFO_PRINT("Latest Result after mtx: %s, %ld\n", SmallGraph(patterns[pattern_index], k).to_string().c_str(), v);
    }

    print_proc_mem("proc_mem after mtx global map update - ");

    max_MNI_col_size = aggregator.max_MNI_column_size;

    auto t2 = utils::get_timestamp();

    barrier.finish();
    for (auto &th : pool)
    {
      th.join();
    }

    if constexpr (OnTheFly == ON_THE_FLY)
    {
      agg_thread.join();
    }

    utils::Log{} << "-------" << "\n";
    utils::Log{} << "ENGINE: match_multi_abstract finished after " << (t2 - t1) / 1e6 << "s" << "\n";

    return results;
  }

  template <typename AggKeyT, typename AggValueT, OnTheFlyOption OnTheFly, StoppableOption Stoppable, OutputOption Output, typename PF, typename VF>
  ResultType<Output, VF, AggKeyT, AggValueT>
  match_multi_abstract_sumpa(PF &&process, VF &&viewer, uint32_t nworkers, const std::vector<SmallGraph> &patterns, std::vector<SmallGraph> &expanding_patterns, std::vector<uint32_t> &expanding_patterns_max_sup, const std::vector<SmallGraph> &original_patterns)
  {
    ResultType<Output, VF, AggKeyT, AggValueT> results;

    if (patterns.empty())
      return results;

    // initialize
    Barrier barrier(nworkers);
    std::vector<std::jthread> pool;
    DataGraph *dg(Context::data_graph);
    dg->set_rbi(patterns.front());

    Context::current_pattern = std::make_shared<AnalyzedPattern>(AnalyzedPattern(dg->rbi));

    DEBUG_PRINT("Check automorphism mapping: %s, size: %d\n", utils::vec_to_string(Context::current_pattern->aut_map).c_str(), Context::current_pattern->nautsets);

    MapAggregator<AggKeyT, AggValueT, OnTheFly, Stoppable, decltype(viewer), Output> aggregator(nworkers, viewer);

    for (uint32_t i = 0; i < nworkers; ++i)
    {
      pool.emplace_back(map_worker<
                            AggKeyT,
                            AggValueT,
                            OnTheFly,
                            Stoppable,
                            decltype(aggregator),
                            PF,
                            Output>,
                        i,
                        dg,
                        std::ref(barrier),
                        std::ref(aggregator),
                        std::ref(process));
    }

    std::thread agg_thread;
    if constexpr (OnTheFly == ON_THE_FLY)
    {
      agg_thread = std::thread(aggregator_thread<decltype(aggregator)>, std::ref(barrier), std::ref(aggregator));
    }

    // make sure the threads are all running
    barrier.join();

    auto t1 = utils::get_timestamp();
    for (const auto &p : patterns)
    {

      INFO_PRINT("Pattern matching: %s\n", p.to_string().c_str());
      // reset state
      Context::task_ctr = 0;

      // set new pattern
      dg->set_rbi(p);
      Context::current_pattern = std::make_shared<AnalyzedPattern>(AnalyzedPattern(dg->rbi));
      // prepare handles for the next pattern
      aggregator.reset();

      // begin matching
      barrier.release();

      // sleep until matching finished
      bool called_stop = barrier.join();

      if (called_stop)
      {
        // cancel
        barrier.finish();
        for (auto &th : pool)
        {
          // pthread_cancel(th.native_handle());
          th.request_stop();
        }

        // wait for them all to end
        for (auto &th : pool)
        {
          th.join();
        }

        pool.clear();
        barrier.reset();

        // don't need to get thread-local values before killing threads, since
        // their lifetime is separate from the threads;
        // however we do need to extract results before restarting the workers,
        // which will register new handles.
        aggregator.get_result();

        // before restarting workers, delete old handles
        for (auto handle : aggregator.handles)
          delete handle;

        // restart workers
        for (uint32_t i = 0; i < nworkers; ++i)
        {
          pool.emplace_back(map_worker<
                                AggKeyT,
                                AggValueT,
                                OnTheFly,
                                Stoppable,
                                decltype(aggregator),
                                PF,
                                Output>,
                            i,
                            dg,
                            std::ref(barrier),
                            std::ref(aggregator),
                            std::ref(process));
        }

        barrier.join();
      }
      else
      {
        aggregator.get_result();
      }

      print_proc_mem("proc_mem after batched matching - ");

      INFO_PRINT("Pattern matching multi finished: %s, result: %ld\n", p.to_string().c_str(), aggregator.latest_result.size());

      uint32_t max_sup = 0;
      for (auto &[k, v] : aggregator.latest_result)
      {
        std::vector<uint32_t> new_k = k;
        uint32_t pattern_index = new_k.back();
        new_k.pop_back();
        if constexpr (std::is_same_v<AggKeyT, Pattern>)
        {
          if constexpr (Output == DISK)
          {
            results.emplace_back(SmallGraph(original_patterns[pattern_index], new_k), v, OutputManager<DISK>::get_path());
          }
          else
          {
            results.emplace_back(SmallGraph(original_patterns[pattern_index], new_k), v);
          }
        }
        else
        {
          results.emplace_back(new_k, v);
        }

        uint32_t curr_sup = v;
        max_sup = std::max(max_sup, curr_sup);
      }

      // record the unlabeled patterns we need to expand from abstract labels to real labels
      if (aggregator.latest_result.size() > 0)
      {
        expanding_patterns.push_back(p);
        expanding_patterns_max_sup.push_back(max_sup);
      }

      Context::pf_total_unlabeled_match_count += aggregator.pf_total_unlabeled_match_count;
      Context::pf_total_match_count += aggregator.pf_total_match_count;
      Context::pf_valid_match_count += aggregator.pf_valid_match_count;
      Context::pf_total_unlabeled_match_time += aggregator.pf_total_unlabeled_match_time;
      Context::pf_max_unlabeled_match_time = std::max(Context::pf_max_unlabeled_match_time, aggregator.pf_max_unlabeled_match_time);
      Context::pf_total_match_time += aggregator.pf_total_match_time;
      Context::pf_max_match_time = std::max(Context::pf_max_match_time, aggregator.pf_max_match_time);
      Context::pf_local_total_MNI_count += aggregator.pf_local_total_MNI_count;
      Context::pf_local_total_MNI_size += aggregator.pf_local_total_MNI_size;
      Context::pf_local_max_MNI_count = std::max(Context::pf_local_max_MNI_count, aggregator.pf_local_total_MNI_count);
      Context::pf_local_thread_max_MNI_count = std::max(Context::pf_local_thread_max_MNI_count, aggregator.pf_local_thread_max_MNI_count);
      Context::pf_local_max_MNI_size = std::max(Context::pf_local_max_MNI_size, aggregator.pf_local_total_MNI_size);
      Context::pf_agg_mem_size += aggregator.pf_agg_mem_size;
    }
    auto t2 = utils::get_timestamp();

    barrier.finish();
    for (auto &th : pool)
    {
      th.join();
    }

    if constexpr (OnTheFly == ON_THE_FLY)
    {
      agg_thread.join();
    }

    utils::Log{} << "-------" << "\n";
    utils::Log{} << "ENGINE: match_multi_abstract finished after " << (t2 - t1) / 1e6 << "s" << "\n";

    return results;
  }

  template <typename AggValueT, OnTheFlyOption OnTheFly, StoppableOption Stoppable, OutputOption Output, typename PF, typename VF>
  ResultType<Output, VF, Pattern, AggValueT>
  match_single(PF &&process, VF &&viewer, uint32_t nworkers, const std::vector<SmallGraph> &patterns)
  {
    ResultType<Output, VF, Pattern, AggValueT> results;

    if (patterns.empty())
      return results;

    // initialize
    Barrier barrier(nworkers);
    std::vector<std::jthread> pool;
    DataGraph *dg(Context::data_graph);
    dg->set_rbi(patterns.front());

    Context::current_pattern = std::make_shared<AnalyzedPattern>(AnalyzedPattern(dg->rbi));

    SVAggregator<AggValueT, OnTheFly, Stoppable, decltype(viewer), Output> aggregator(nworkers, viewer);

    for (uint32_t i = 0; i < nworkers; ++i)
    {
      pool.emplace_back(single_worker<
                            AggValueT,
                            OnTheFly,
                            Stoppable,
                            decltype(aggregator),
                            PF,
                            Output>,
                        i,
                        dg,
                        std::ref(barrier),
                        std::ref(aggregator),
                        std::ref(process));
    }

    std::thread agg_thread;
    if constexpr (OnTheFly == ON_THE_FLY)
    {
      agg_thread = std::thread(aggregator_thread<decltype(aggregator)>, std::ref(barrier), std::ref(aggregator));
    }

    // make sure the threads are all running
    barrier.join();

    auto t1 = utils::get_timestamp();
    for (const auto &p : patterns)
    {
      // reset state
      Context::task_ctr = 0;

      // set new pattern
      dg->set_rbi(p);
      Context::current_pattern = std::make_shared<AnalyzedPattern>(AnalyzedPattern(dg->rbi));
      // prepare handles for the next pattern
      aggregator.reset();

      // begin matching
      barrier.release();

      // sleep until matching finished
      bool called_stop = barrier.join();

      if (called_stop)
      {
        // cancel
        barrier.finish();
        for (auto &th : pool)
        {
          // pthread_cancel(th.native_handle());
          th.request_stop();
        }

        // wait for them all to end
        for (auto &th : pool)
        {
          th.join();
        }

        pool.clear();
        barrier.reset();

        // don't need to get thread-local values before killing threads, since
        // their lifetime is separate from the threads;
        // however we do need to extract results before restarting the workers,
        // which will register new handles.
        aggregator.get_result();

        // before restarting workers, delete old handles
        for (auto handle : aggregator.handles)
          delete handle;

        // restart workers
        for (uint32_t i = 0; i < nworkers; ++i)
        {
          pool.emplace_back(single_worker<
                                AggValueT,
                                OnTheFly,
                                Stoppable,
                                decltype(aggregator),
                                PF,
                                Output>,
                            i,
                            dg,
                            std::ref(barrier),
                            std::ref(aggregator),
                            std::ref(process));
        }

        barrier.join();
      }
      else
      {
        aggregator.get_result();
      }

      auto &&v = aggregator.latest_result.load();
      if constexpr (Output == DISK)
      {
        results.emplace_back(p, v, OutputManager<DISK>::get_path());
      }
      else
      {
        results.emplace_back(p, v);
      }

      DEBUG_PRINT("Pattern matching single finished: %s, result: %ld\n", p.to_string().c_str(), results.size());
    }
    auto t2 = utils::get_timestamp();

    barrier.finish();
    for (auto &th : pool)
    {
      th.join();
    }

    if constexpr (OnTheFly == ON_THE_FLY)
    {
      agg_thread.join();
    }

    utils::Log{} << "-------" << "\n";
    utils::Log{} << "ENGINE: match_single finished after " << (t2 - t1) / 1e6 << "s" << "\n";

    return results;
  }

  template <typename AggValueT, OnTheFlyOption OnTheFly, StoppableOption Stoppable, OutputOption Output, typename PF, typename VF>
  ResultType<Output, VF, Pattern, AggValueT>
  match_vector(PF &&process, VF &&viewer, uint32_t nworkers, const std::vector<SmallGraph> &patterns)
  {
    ResultType<Output, VF, Pattern, AggValueT> results;

    if (patterns.empty())
      return results;

    // initialize
    Barrier barrier(nworkers);
    std::vector<std::jthread> pool;
    DataGraph *dg(Context::data_graph);
    dg->set_rbi(patterns.front());

    Context::current_pattern = std::make_shared<AnalyzedPattern>(AnalyzedPattern(dg->rbi));

    VecAggregator<AggValueT, OnTheFly, Stoppable, decltype(viewer), Output> aggregator(nworkers, viewer);

    for (uint32_t i = 0; i < nworkers; ++i)
    {
      pool.emplace_back(vector_worker<
                            AggValueT,
                            OnTheFly,
                            Stoppable,
                            decltype(aggregator),
                            PF,
                            Output>,
                        i,
                        dg,
                        std::ref(barrier),
                        std::ref(aggregator),
                        std::ref(process));
    }

    std::thread agg_thread;
    if constexpr (OnTheFly == ON_THE_FLY)
    {
      agg_thread = std::thread(aggregator_thread<decltype(aggregator)>, std::ref(barrier), std::ref(aggregator));
    }

    // make sure the threads are all running
    barrier.join();

    auto t1 = utils::get_timestamp();
    for (const auto &p : patterns)
    {
      // reset state
      Context::task_ctr = 0;

      // set new pattern
      dg->set_rbi(p);
      Context::current_pattern = std::make_shared<AnalyzedPattern>(AnalyzedPattern(dg->rbi));
      // prepare handles for the next pattern
      aggregator.reset();

      // begin matching
      barrier.release();

      // sleep until matching finished
      bool called_stop = barrier.join();

      if (called_stop)
      {
        // cancel
        barrier.finish();
        for (auto &th : pool)
        {
          // pthread_cancel(th.native_handle());
          th.request_stop();
        }

        // wait for them all to end
        for (auto &th : pool)
        {
          th.join();
        }

        pool.clear();
        barrier.reset();

        // don't need to get thread-local values before killing threads, since
        // their lifetime is separate from the threads;
        // however we do need to extract results before restarting the workers,
        // which will register new handles.
        aggregator.get_result();

        // before restarting workers, delete old handles
        for (auto handle : aggregator.handles)
          delete handle;

        // restart workers
        for (uint32_t i = 0; i < nworkers; ++i)
        {
          pool.emplace_back(vector_worker<
                                AggValueT,
                                OnTheFly,
                                Stoppable,
                                decltype(aggregator),
                                PF,
                                Output>,
                            i,
                            dg,
                            std::ref(barrier),
                            std::ref(aggregator),
                            std::ref(process));
        }

        barrier.join();
      }
      else
      {
        aggregator.get_result();
      }

      std::vector<uint32_t> ls(p.get_labels().cbegin(), p.get_labels().cend());
      uint32_t pl = dg->new_label;
      uint32_t l = 0;
      for (auto &m : aggregator.latest_result)
      {
        ls[pl] = aggregator.VEC_AGG_OFFSET + l;
        if constexpr (Output == DISK)
        {
          results.emplace_back(SmallGraph(p, ls), m.load(), OutputManager<DISK>::get_path());
        }
        else
        {
          results.emplace_back(SmallGraph(p, ls), m.load());
        }
        l += 1;
      }

      DEBUG_PRINT("Pattern matching vector finished: %s, result: %ld\n", p.to_string().c_str(), aggregator.latest_result.size());
    }
    auto t2 = utils::get_timestamp();

    barrier.finish();
    for (auto &th : pool)
    {
      th.join();
    }

    if constexpr (OnTheFly == ON_THE_FLY)
    {
      agg_thread.join();
    }

    utils::Log{} << "-------" << "\n";
    utils::Log{} << "ENGINE: match_vector finished after " << (t2 - t1) / 1e6 << "s" << "\n";

    return results;
  }

  // for each pattern, calculate the vertex-based count
  std::vector<std::pair<SmallGraph, uint64_t>> convert_counts(std::vector<std::pair<SmallGraph, uint64_t>> edge_based, const std::vector<SmallGraph> &original_patterns)
  {
    std::vector<std::pair<SmallGraph, uint64_t>> vbased(edge_based.size());

    for (int32_t i = edge_based.size() - 1; i >= 0; --i)
    {
      uint64_t count = edge_based[i].second;
      for (uint32_t j = i + 1; j < edge_based.size(); ++j)
      {
        // mapping edge_based[i].first into edge_based[j].first
        uint32_t n = num_mappings(edge_based[j].first, edge_based[i].first);
        uint64_t inc = n * vbased[j].second;
        count -= inc;
      }
      vbased[i] = {original_patterns[i], count};
    }

    return vbased;
  }

  template <typename DataGraphT>
  std::vector<std::pair<SmallGraph, uint64_t>>
  count(DataGraphT &&data_graph, const std::vector<SmallGraph> &patterns, uint32_t nworkers)
  {
    // initialize
    std::vector<std::pair<SmallGraph, uint64_t>> results;
    if (patterns.empty())
      return results;

    // optimize if all unlabelled vertex-induced patterns of a certain size
    // TODO: if a subset is all unlabelled vertex-induced patterns of a certain
    // size it can be optimized too
    uint32_t sz = patterns.front().num_vertices();
    auto is_same_size = [&sz](const SmallGraph &p)
    {
      return p.num_vertices() == sz && p.num_anti_vertices() == 0;
    };
    auto is_unlabelled = [&sz](const SmallGraph &p)
    {
      return p.get_labelling() == Graph::UNLABELLED;
    };
    auto is_vinduced = [](const SmallGraph &p)
    {
      uint32_t m = p.num_anti_edges() + p.num_true_edges();
      uint32_t n = p.num_vertices();
      return m == (n * (n - 1)) / 2;
    };
    uint32_t num_possible_topologies[] = {
        0,
        1,
        1,
        2,      // size 3
        6,      // size 4
        21,     // size 5
        112,    // size 6
        853,    // size 7
        11117,  // size 8
        261080, // size 9
    };

    bool must_convert_counts = false;
    std::vector<SmallGraph> new_patterns;
    if (std::all_of(patterns.cbegin(), patterns.cend(), is_same_size) && std::all_of(patterns.cbegin(), patterns.cend(), is_unlabelled) && std::all_of(patterns.cbegin(), patterns.cend(), is_vinduced) && (sz < 10 && patterns.size() == num_possible_topologies[sz]))
    {
      must_convert_counts = true;
      new_patterns = PatternGenerator::all(sz, PatternGenerator::VERTEX_BASED, PatternGenerator::EXCLUDE_ANTI_EDGES);
    }
    else
    {
      new_patterns.assign(patterns.cbegin(), patterns.cend());
    }

    Barrier barrier(nworkers);
    std::vector<std::jthread> pool;

    DataGraph *dg;
    if constexpr (std::is_same_v<std::decay_t<DataGraphT>, DataGraph>)
    {
      dg = &data_graph;
    }
    else if constexpr (std::is_same_v<std::decay_t<DataGraphT>, DataGraph *>)
    {
      dg = data_graph;
    }
    else
    {
      dg = new DataGraph(data_graph);
      utils::Log{} << "Finished reading datagraph: |V| = " << dg->get_vertex_count()
                   << " |E| = " << dg->get_edge_count()
                   << "\n";
    }

    dg->set_rbi(new_patterns.front());
    dg->set_known_labels(new_patterns);

    for (uint32_t i = 0; i < nworkers; ++i)
    {
      pool.emplace_back(count_worker,
                        i,
                        dg,
                        std::ref(barrier));
    }

    // make sure the threads are all running
    barrier.join();

    auto t1 = utils::get_timestamp();
    for (const auto &p : new_patterns)
    {
      // reset state
      Context::task_ctr = 0;
      Context::gcount = 0;

      // set new pattern
      dg->set_rbi(p);

      // begin matching
      barrier.release();

      // sleep until matching finished
      barrier.join();

      // get counts
      uint64_t global_count = Context::gcount;
      results.emplace_back(p, global_count);
    }
    auto t2 = utils::get_timestamp();

    barrier.finish();
    for (auto &th : pool)
    {
      th.join();
    }

    if (must_convert_counts)
    {
      results = convert_counts(results, patterns);
    }

    if constexpr (!std::is_same_v<std::decay_t<DataGraphT>, DataGraph> && !std::is_same_v<std::decay_t<DataGraphT>, DataGraph *>)
    {
      delete dg;
    }

    utils::Log{} << "ENGINE: count after " << (t2 - t1) / 1e6 << "s" << "\n";

    return results;
  }

  template <
      typename AggKeyT,
      typename GivenAggValueT,
      OnTheFlyOption OnTheFly,
      StoppableOption Stoppable,
      typename DataGraphT,
      typename PF,
      typename VF = decltype(default_viewer<GivenAggValueT>)>
  std::vector<std::tuple<SmallGraph, decltype(std::declval<VF>()(std::declval<GivenAggValueT>())), std::filesystem::path>>
  output(DataGraphT &&data_graph,
         const std::vector<SmallGraph> &patterns,
         uint32_t nworkers,
         PF &&process,
         VF &&viewer = default_viewer<GivenAggValueT>,
         const std::filesystem::path &result_dir = ".")
  {
    OutputManager<DISK>::set_root_directory(result_dir);
    return match<AggKeyT, GivenAggValueT, OnTheFly, Stoppable, DataGraphT, PF, VF, DISK>(data_graph, patterns, nworkers, process, viewer);
  }

  template <OutputFormat fmt, typename DataGraphT>
  std::vector<std::tuple<SmallGraph, uint64_t, std::filesystem::path>>
  output(DataGraphT &&data_graph,
         const std::vector<SmallGraph> &patterns,
         uint32_t nworkers,
         const std::filesystem::path &result_dir = ".")
  {
    const auto process = [](auto &&a, auto &&cm)
    { a.map(cm.pattern, 1); a.template output<fmt>(cm.mapping); };
    const auto viewer = [](uint64_t v)
    { return v; };
    return output<Pattern, uint64_t, AT_THE_END, UNSTOPPABLE>(std::forward<DataGraphT>(data_graph), patterns, nworkers, process, viewer, result_dir);
  }

} // namespace Peregrine

#endif
