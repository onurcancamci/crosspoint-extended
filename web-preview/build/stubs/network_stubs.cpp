// Browser-safe network stubs. The preview does not reach the host network:
// fetch/connect attempts fail cleanly instead of pulling in POSIX sockets.

#include <NetworkClient.h>
#include <SimHttpRoutes.h>
#include <Stream.h>

struct NetworkClient::Impl {
  explicit Impl(SimSocket) {}
};

NetworkClient::NetworkClient(SimSocket fd) : impl_(std::make_shared<Impl>(fd)) {}

int NetworkClient::connect(const char*, uint16_t) { return 0; }

size_t NetworkClient::write(const uint8_t*, size_t) { return 0; }

size_t NetworkClient::write(Stream&) { return 0; }

void NetworkClient::stop() { impl_.reset(); }

uint8_t NetworkClient::connected() { return 0; }

namespace sim_http_routes {

Result respond(const std::string&, const char*, const std::map<std::string, std::string>&, int&,
               std::map<std::string, std::string>&, std::string&) {
  return Result::Refused;
}

}  // namespace sim_http_routes
