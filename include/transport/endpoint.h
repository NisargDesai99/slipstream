#ifndef SLIPSTREAM_ENDPOINT_H
#define SLIPSTREAM_ENDPOINT_H

#include <cstdint>
#include <format>
#include <string>
#include <string_view>
#include <utility>

namespace transport {

class Endpoint {
 public:
  Endpoint() = default;
  Endpoint(const std::string_view host, const std::uint16_t port)
      : host_{std::move(host)}, port_{port} {}
  Endpoint(const Endpoint& other) = default;
  Endpoint(Endpoint&& other) = default;
  Endpoint& operator=(const Endpoint& other) = default;
  Endpoint& operator=(Endpoint&& other) = default;

  [[nodiscard]] std::string_view host() const noexcept { return host_; }
  [[nodiscard]] std::uint16_t port() const noexcept { return port_; }
  std::string& host() noexcept { return host_; }
  std::uint16_t& port() noexcept { return port_; }

 private:
  std::string host_;
  std::uint16_t port_;
};

}  // namespace transport

template <>
struct std::formatter<transport::Endpoint> : std::formatter<std::string_view> {
  auto format(const transport::Endpoint& endpoint,
              std::format_context& ctx) const {
    const auto text = std::format("{}:{}", endpoint.host(), endpoint.port());
    return std::formatter<std::string_view>::format(text, ctx);
  }
};

#endif  // SLIPSTREAM_ENDPOINT_H
