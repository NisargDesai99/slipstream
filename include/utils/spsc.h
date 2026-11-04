#ifndef SLIPSTREAM_UTILS_SPSC_H
#define SLIPSTREAM_UTILS_SPSC_H

#include <iostream>

namespace utils {

template <typename T>
class SPSC {
 public:
  void Push(const T& item) { std::cout << "Pushing item" << std::endl; }

 private:
};

}  // namespace utils

#endif  // SLIPSTREAM_UTILS_SPSC_H
