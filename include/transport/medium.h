#ifndef SLIPSTREAM_TRANSPORT_MEDIUM_H
#define SLIPSTREAM_TRANSPORT_MEDIUM_H

#include <cctype>
#include <stdexcept>
#include <string>

namespace transport {

enum class Medium {
  TCP,
  gRPC,
  UDPMulticast,
};

inline Medium ParseTransportMedium(const std::string& transport_medium) {
  std::string normalized = transport_medium;
  for (char& ch : normalized) {
    ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
  }

  if (normalized == "tcp") {
    return Medium::TCP;
  }
  if (normalized == "grpc") {
    return Medium::gRPC;
  }
  if (normalized == "udp-multicast") {
    return Medium::UDPMulticast;
  }
  throw std::invalid_argument(
      "Invalid transport medium '" + transport_medium +
      "' provided: expected tcp, grpc, or udp-multicast");
}

}  // namespace transport

#endif  // SLIPSTREAM_TRANSPORT_MEDIUM_H
