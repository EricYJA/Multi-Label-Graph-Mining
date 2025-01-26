#include <iostream>
#include <vector>
#include <unordered_map>
#include <sys/types.h>
#include <set>

#include "utils.hh"

namespace utils
{
std::mutex logging_mutex;

timestamp_t get_timestamp() {
  struct timeval now;
  gettimeofday (&now, NULL);
  return  now.tv_usec + (timestamp_t)now.tv_sec * 1000000;
}

timestamp_t get_thread_cpu_time_ns() {
    struct timespec ts;
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts);
    return static_cast<timestamp_t>(ts.tv_sec) * 1000000000LL + ts.tv_nsec;
}

} // namespace utils
