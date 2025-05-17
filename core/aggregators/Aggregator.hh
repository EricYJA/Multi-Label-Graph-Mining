#ifndef AGGREGATOR_HH
#define AGGREGATOR_HH

#include "../Options.hh"
#include "../Barrier.hh"
#include "../OutputManager.hh"

#include "../pattern_hash.hh"

#include "tbb/concurrent_unordered_map.h"
#include <unordered_map>

#include <mutex>
#include <cassert>

// Eric fix for unordered_map, moved to ../pattern_hash.hh
// namespace std
// {
//   template <>
//   struct hash<Peregrine::Pattern>
//   {
//     std::size_t operator()(const Peregrine::Pattern &k) const
//     {
//       std::size_t seed = k.size();

//       for (auto &i : k) {
//         seed ^= i + 0x9e3779b9 + (seed << 6) + (seed >> 2);
//       }
//       return seed;
//     }
//   };
// }

namespace Peregrine
{
  template <typename AggKeyT, typename AggValueT>
  struct MapAggItem
  {
    std::unordered_map<AggKeyT, AggValueT> *v;
    bool fresh;
  };

  template <typename AggKeyT, typename AggValueT, OnTheFlyOption onthefly, StoppableOption stoppable, typename ViewFunc, OutputOption Output = NONE>
  struct MapAggHandle;

  template <typename AggKeyT, typename AggValueT, OnTheFlyOption onthefly, StoppableOption stoppable, typename ViewFunc, OutputOption Output = NONE>
  struct MapAggregator
  {
    using ViewType = decltype(std::declval<ViewFunc>()(std::declval<AggValueT>()));
    using AggHandle = MapAggHandle<AggKeyT, AggValueT, onthefly, stoppable, ViewFunc, Output>;

    MapAggregator(uint32_t nworkers, ViewFunc &vf)
        : values(nworkers),
          handles(nworkers),
          flag({false, false}),
          viewer(vf),
          max_MNI_column_size(0)
    {
    }

    MapAggregator(MapAggregator &) = delete;
    ~MapAggregator()
    {
      for (auto handle : handles)
        delete handle;
    }

    std::unordered_map<AggKeyT, AggValueT> global;
    std::unordered_map<AggKeyT, AggValueT> mtx_global;
    std::vector<std::atomic<MapAggItem<AggKeyT, AggValueT>>> values;
    std::vector<AggHandle *> handles;
    std::atomic<flag_t> flag;
    ViewFunc viewer;
    tbb::concurrent_unordered_map<AggKeyT, ViewType, std::hash<AggKeyT>> latest_result;
    uint64_t max_MNI_column_size;

    uint64_t pf_total_unlabeled_match_count;
    uint64_t pf_total_match_count;
    uint64_t pf_valid_match_count;
    utils::timestamp_t pf_total_unlabeled_match_time;
    utils::timestamp_t pf_max_unlabeled_match_time;
    utils::timestamp_t pf_total_match_time;
    utils::timestamp_t pf_max_match_time;
    uint64_t pf_local_total_MNI_count;
    uint64_t pf_local_total_MNI_size;
    uint64_t pf_local_thread_max_MNI_count;
    uint64_t pf_agg_mem_size;
    uint64_t agg_handle_size_sum;

    // Per-key mutex map
    std::unordered_map<AggKeyT, std::unique_ptr<std::mutex>> key_mutexes;

    // Initialize both the global map and the per-key mutexes
    void mtx_init_global_map(std::vector<AggKeyT> &keys)
    {
      printf("========== Initializing mtx_global map with %lu keys\n", keys.size());
      for (const auto &key : keys)
      {
        mtx_global.emplace(key, AggValueT());
        key_mutexes.emplace(key, std::make_unique<std::mutex>());

        // Eric test code, make AggValueT full in the beginning
        // mtx_global[key].add_all(std::vector<uint32_t>(key.size(), 1), std::vector<uint32_t>(key.size(), 1), 180);
      }
    }

    uint64_t get_mem_usage()
    {
      uint64_t mem_size = 0;
      mem_size += global.bucket_count() * sizeof(void *);
      for (const auto &kv : global)
      {
        // The pair (key + vector)
        mem_size += sizeof(kv);
        // The memory for the vector's internal array
        mem_size += kv.first.capacity() * sizeof(uint32_t);
        mem_size += kv.second.get_mem_size();
      }

      mem_size += values.size() * sizeof(void *);
      for (const auto &val : values)
      {
        mem_size += sizeof(val);
        mem_size += val.load().v->bucket_count() * sizeof(void *);
        for (const auto &kv : *val.load().v)
        {
          // The pair (key + vector)
          mem_size += sizeof(kv);
          // The memory for the vector's internal array
          mem_size += kv.first.capacity() * sizeof(uint32_t);
          mem_size += kv.second.get_mem_size();
        }
      }

      for (const auto &handle : handles)
      {
        mem_size += handle->pf_hd_agg_handle_size;
      }

      return mem_size;
    }

    bool stale(uint32_t id) const
    {
      return !values[id].load().fresh;
    }

    void set_fresh(uint32_t id)
    {
      values[id].store({values[id].load().v, true});
    }

    void get_result()
    {
      // wait for aggregator thread to stop
      flag_t expected = ON();
      while (!flag.compare_exchange_weak(expected, OFF()))
        ;

      update_unchecked();

      for (auto &handle : handles)
      {
        handle->submit();

        pf_total_unlabeled_match_count += handle->pf_hd_total_unlabeled_match_count;
        pf_total_match_count += handle->pf_hd_total_match_count;
        pf_valid_match_count += handle->pf_hd_valid_match_count;
        pf_total_unlabeled_match_time += handle->pf_hd_total_unlabeled_match_time;
        pf_max_unlabeled_match_time = std::max(pf_max_unlabeled_match_time, handle->pf_hd_max_unlabeled_match_time);
        pf_total_match_time += handle->pf_hd_total_match_time;
        pf_max_match_time = std::max(pf_max_match_time, handle->pf_hd_max_match_time);
        pf_local_total_MNI_count += handle->other.size();
        pf_local_thread_max_MNI_count = std::max(pf_local_thread_max_MNI_count, handle->other.size());

        // TODO: check if it's domain
        for (const auto &[k, v] : handle->other)
        {
          pf_local_total_MNI_size += v.get_mem_size();
        }
      }
      update_unchecked();

      pf_agg_mem_size = get_mem_usage();
    }

    void update()
    {
      flag_t expected = ON();
      if (flag.compare_exchange_strong(expected, WORKING()))
      {
        update_unchecked();
        flag_t e = WORKING();
        assert(flag.compare_exchange_strong(e, ON()));
      }
    }

    void update_unchecked()
    {
      for (auto &val : values)
      {
        if (val.load().fresh)
        {
          std::unordered_map<AggKeyT, AggValueT> *map = val.load().v;
          // for (uint32_t i = 0; i < vec->size(); ++i)
          for (const auto &[i, v] : *map)
          {
            global[i] += v;
            latest_result[i] = viewer(global[i]);
            max_MNI_column_size = std::max(max_MNI_column_size, global[i].get_max_cardinality());
          }
          val.store({map, false});
        }
      }
    }

    void update_latest_result_from_mtx_global()
    {
      for (auto &[i, v] : mtx_global)
      {
        latest_result[i] = viewer(v);
        max_MNI_column_size = std::max(max_MNI_column_size, v.get_max_cardinality());
        v.opt_roaring_mem_layout();
      }

      uint64_t mem_size = 0;
      uint64_t max_val_size = 0;
      uint32_t max_col_num = 0;
      uint32_t max_card = 0;
      for (auto &kv : mtx_global) {
        // The pair (key + vector)
        mem_size += sizeof(kv);
        // The memory for the vector's internal array
        mem_size += kv.first.capacity() * sizeof(uint32_t);
        mem_size += kv.second.get_mem_size();
        max_val_size = std::max(max_val_size, kv.second.get_mem_size());
        max_col_num = std::max(max_col_num, uint32_t(kv.second.sets.size()));
        max_card = std::max(max_card, uint32_t(kv.second.get_max_cardinality()));
      }
      
      printf("========== mtx_global map size: %lu, max_val_size: %lu, max_col_num: %u, max_card: %u\n", mem_size, max_val_size, max_col_num, max_card);
    }

    void reset()
    {
      pf_total_unlabeled_match_count = 0;
      pf_total_match_count = 0;
      pf_valid_match_count = 0;
      pf_total_unlabeled_match_time = 0;
      pf_max_unlabeled_match_time = 0;
      pf_total_match_time = 0;
      pf_max_match_time = 0;
      pf_local_total_MNI_count = 0;
      pf_local_thread_max_MNI_count = 0;
      pf_local_total_MNI_size = 0;

      global.clear();
      latest_result.clear();

      max_MNI_column_size = 0;

      // cmp_exchg isn't really necessary but
      flag_t expected = OFF();
      flag.compare_exchange_strong(expected, ON());
    }

    void register_handle(uint32_t id, AggHandle *ah)
    {
      values[id] = {&ah->other, false};
      handles[id] = ah;
    }
  };

  template <typename AggKeyT, typename AggValueT, OnTheFlyOption onthefly, StoppableOption stoppable, typename ViewFunc, OutputOption Output>
  struct MapAggHandle
  {
    using ViewType = decltype(std::declval<ViewFunc>()(std::declval<AggValueT>()));
    using Aggregator = MapAggregator<AggKeyT, AggValueT, onthefly, stoppable, ViewFunc, Output>;

    std::unordered_map<AggKeyT, AggValueT> curr;
    std::unordered_map<AggKeyT, AggValueT> other;

    uint32_t id;
    Aggregator *agg;
    Barrier &barrier;

    OutputManager<Output> bm;

    uint64_t pf_hd_total_unlabeled_match_count;
    uint64_t pf_hd_total_match_count;
    uint64_t pf_hd_valid_match_count;
    utils::timestamp_t pf_hd_total_unlabeled_match_time;
    utils::timestamp_t pf_hd_max_unlabeled_match_time;
    utils::timestamp_t pf_hd_total_match_time;
    utils::timestamp_t pf_hd_max_match_time;
    uint64_t pf_hd_agg_handle_size;

    uint64_t get_mem_size()
    {
      uint64_t mem_size = 0;

      mem_size += sizeof(Aggregator *);
      mem_size += sizeof(Barrier);
      mem_size += sizeof(uint32_t);

      mem_size += curr.bucket_count() * sizeof(void *);
      for (const auto &kv : curr)
      {
        // The pair (key + vector)
        mem_size += sizeof(kv);
        // The memory for the vector's internal array
        mem_size += kv.first.capacity() * sizeof(uint32_t);
        mem_size += kv.second.get_mem_size();
      }

      mem_size += other.bucket_count() * sizeof(void *);
      for (const auto &kv : other)
      {
        // The pair (key + vector)
        mem_size += sizeof(kv);
        // The memory for the vector's internal array
        mem_size += kv.first.capacity() * sizeof(uint32_t);
        mem_size += kv.second.get_mem_size();
      }

      return mem_size;
    }

    MapAggHandle(uint32_t tid, Aggregator *a, Barrier &b)
        : id(tid),
          agg(a),
          barrier(b)
    {
    }

    // Important! Writing AggValueT &v ruins performance.
    // Consider FSM: AggValueT is Domain, but we map vectors, so each call to
    // map constructs a Domain from the vector. Using auto instead means
    // we use the vector, saving the unnecessary construction.
    void map(const auto &k, const auto &v)
    {
      curr[k] += v;
    }

    // Eric: workaround to include the automorphism mapping into the MNI table aggregation
    void map_with_aut(const auto &k, const auto &v, const auto &aut)
    {
      curr[k].add(v, aut);
    }

    // Eric: test workaround to fill the MNI table
    void map_with_all(const auto &k, const auto &v, const auto &aut, const uint32_t all_size)
    {
      curr[k].add_all(v, aut, all_size);
    }

    // Thread-safe update into mtx_global with per-key locking
    void mtx_global_map_with_aut(const auto &k,
                                 const auto &v,
                                 const auto &aut)
    {
      auto it = agg->mtx_global.find(k);
      if (it == agg->mtx_global.end()){
        printf("mtx_global map size: %lu\n", agg->mtx_global.size());
        printf("k: %s\n", utils::vec_to_string(k).c_str());
        throw std::runtime_error("Error: key not found in mtx_global map");
        // return;
      }
        
      auto &global_val = it->second;
      assert(v.size() == aut.size());

      // Obtain the mutex for this key
      auto it_m = agg->key_mutexes.find(k);
      if (it_m == agg->key_mutexes.end())
        throw std::runtime_error("Key missing in key_mutexes");
      auto &mtx_ptr = it_m->second;

      for (uint32_t i = 0; i < v.size(); ++i)
      {
        // optimistic check without locking
        if (global_val.peek_col(aut[i], v[i])) {
          continue;
        }
          
        // only lock around the add_col call
        std::lock_guard<std::mutex> guard(*mtx_ptr);
        if (!global_val.peek_col(aut[i], v[i])) {
          global_val.add_col(aut[i], v[i]);
        }
      }
    }

    void pf_update_match_param(uint32_t match_count, uint32_t valid_match_count, utils::timestamp_t match_time)
    {
      pf_hd_total_match_count += match_count;
      pf_hd_valid_match_count += valid_match_count;
      pf_hd_total_match_time += match_time;
      pf_hd_max_match_time = std::max(pf_hd_max_match_time, match_time);
    }

    void pf_update_unlabeled_match_param(uint32_t unlabeled_match_count, utils::timestamp_t match_time)
    {
      pf_hd_total_unlabeled_match_count += unlabeled_match_count;
      pf_hd_total_unlabeled_match_time += match_time;
      pf_hd_max_unlabeled_match_time = std::max(pf_hd_max_unlabeled_match_time, match_time);
    }

    void reset()
    {
      pf_hd_total_unlabeled_match_count = 0;
      pf_hd_total_match_count = 0;
      pf_hd_valid_match_count = 0;
      pf_hd_total_unlabeled_match_time = 0;
      pf_hd_max_unlabeled_match_time = 0;
      pf_hd_total_match_time = 0;
      pf_hd_max_match_time = 0;

      curr.clear();
      other.clear();
      if constexpr (Output != NONE)
      {
        bm.reset(id);
      }
    }

    ViewType read_value(const auto &k)
    {
      return agg->latest_result[k];
    }

    void stop()
    {
      if constexpr (stoppable == STOPPABLE)
      {
        barrier.stopAll();
      }
      else
      {
        // XXX: I would like to get a nice error message like this at compile time
        throw std::runtime_error("stop() called on handle to unstoppable aggregator.\n\
            If you want early termination, make sure you call match with the STOPPABLE template argument.\n\
            E.g. `match<Pattern, long, ON_THE_FLY, STOPPABLE>(...)'");
      }
    }

    void submit()
    {
      pf_hd_agg_handle_size = get_mem_size();
      // if other has been read
      if (agg && agg->stale(id))
      {
        // swap curr and other
        std::swap(curr, other);
        curr.clear();

        // set freshness
        agg->set_fresh(id);
      }

      if constexpr (Output != NONE)
      {
        // flush output buffer
        bm.flush();
      }
    }

    template <OutputFormat fmt>
      requires(Output != NONE)
    void output(const std::vector<uint32_t> &vertices)
    {
      bm.template output<fmt>(vertices);
    }
  };
}

#endif
