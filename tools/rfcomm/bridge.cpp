// SPDX-License-Identifier: GPL-2.0-only

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>
#include <ws2bth.h>
#else
#include <arpa/inet.h>
#include <bluetooth/bluetooth.h>
#include <bluetooth/rfcomm.h>
#include <bluetooth/sdp.h>
#include <bluetooth/sdp_lib.h>
#include <fcntl.h>
#include <netinet/tcp.h>
#include <unistd.h>
#endif

#include <array>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>

#ifdef _WIN32
void scanBluetoothDevices();
void pairBluetoothDevice(const std::array<unsigned char, 6> &peer);
#endif

namespace {

#ifdef _WIN32
using SocketHandle = SOCKET;
using SocketLength = int;
constexpr auto invalidSocket = INVALID_SOCKET;
#else
using SocketHandle = int;
using SocketLength = socklen_t;
constexpr auto invalidSocket = -1;
#endif

constexpr unsigned short serverPort = 24800;
constexpr unsigned short clientPort = 24801;
using Clock = std::chrono::steady_clock;
Clock::time_point deadline = Clock::time_point::max();
volatile std::sig_atomic_t stopping = 0;
std::atomic_bool controlStopped{false};

bool running()
{
  return !stopping && !controlStopped && Clock::now() < deadline;
}

int socketError()
{
#ifdef _WIN32
  return WSAGetLastError();
#else
  return errno;
#endif
}

bool retryable(int error)
{
#ifdef _WIN32
  return error == WSAEWOULDBLOCK || error == WSAEINTR;
#else
  return error == EAGAIN || error == EWOULDBLOCK || error == EINTR;
#endif
}

std::runtime_error failure(const char *operation)
{
  return std::runtime_error(std::string(operation) + ": socket error " + std::to_string(socketError()));
}

struct Socket
{
  explicit Socket(SocketHandle handle) : fd(handle)
  {
    if (fd == invalidSocket)
      throw failure("socket/accept");
  }

  Socket(const Socket &) = delete;
  Socket &operator=(const Socket &) = delete;
  Socket(Socket &&other) noexcept : fd(std::exchange(other.fd, invalidSocket))
  {
  }

  ~Socket()
  {
    if (fd == invalidSocket)
      return;
#ifdef _WIN32
    closesocket(fd);
#else
    close(fd);
#endif
  }

  SocketHandle fd;
};

template <class Address> const sockaddr *socketAddress(const Address &address)
{
  return reinterpret_cast<const sockaddr *>(&address);
}

void nonblocking(SocketHandle fd)
{
#ifdef _WIN32
  unsigned long enabled = 1;
  if (ioctlsocket(fd, FIONBIO, &enabled))
#else
  const int flags = fcntl(fd, F_GETFL);
  if (flags < 0 || fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0)
#endif
    throw failure("enable nonblocking I/O");
}

void setOption(SocketHandle fd, int level, int option, const void *value, SocketLength length)
{
  if (setsockopt(fd, level, option, static_cast<const char *>(value), length))
    throw failure("setsockopt");
}

sockaddr_in loopback(unsigned short port)
{
  sockaddr_in address{};
  address.sin_family = AF_INET;
  address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  address.sin_port = htons(port);
  return address;
}

void noDelay(SocketHandle fd)
{
  const int enabled = 1;
  setOption(fd, IPPROTO_TCP, TCP_NODELAY, &enabled, sizeof(enabled));
}

struct Direction
{
  SocketHandle source;
  SocketHandle destination;
  std::array<char, 16384> bytes{};
  int offset = 0;
  int size = 0;
  std::uint64_t forwarded = 0;
};

void relay(SocketHandle first, SocketHandle second)
{
  nonblocking(first);
  nonblocking(second);
  Direction flows[] = {{first, second}, {second, first}};
  bool open = true;
  while (running() && open) {
    fd_set readSet, writeSet;
    FD_ZERO(&readSet);
    FD_ZERO(&writeSet);
    for (const auto &flow : flows) {
      if (flow.size == 0)
        FD_SET(flow.source, &readSet);
      else
        FD_SET(flow.destination, &writeSet);
    }
    timeval delay{0, 250000};
    const int ready =
        select(static_cast<int>((first > second ? first : second) + 1), &readSet, &writeSet, nullptr, &delay);
    if (ready < 0) {
      if (retryable(socketError()))
        continue;
      throw failure("relay select");
    }

    for (auto &flow : flows) {
      if (FD_ISSET(flow.source, &readSet)) {
        const auto count = recv(flow.source, flow.bytes.data(), static_cast<int>(flow.bytes.size()), 0);
        if (count == 0 || (count < 0 && !retryable(socketError()))) {
          open = false;
          break;
        }
        if (count > 0) {
          flow.offset = 0;
          flow.size = static_cast<int>(count);
        }
      }
      if (FD_ISSET(flow.destination, &writeSet)) {
        const auto count = send(flow.destination, flow.bytes.data() + flow.offset, flow.size, 0);
        if (count == 0 || (count < 0 && !retryable(socketError()))) {
          open = false;
          break;
        }
        if (count > 0) {
          flow.offset += static_cast<int>(count);
          flow.size -= static_cast<int>(count);
          flow.forwarded += static_cast<std::uint64_t>(count);
        }
      }
    }
  }
  std::cout << "Session ended; forwarded bytes " << flows[0].forwarded << " / " << flows[1].forwarded << std::endl;
}

bool acceptReady(SocketHandle fd)
{
  while (running()) {
    fd_set descriptors;
    FD_ZERO(&descriptors);
    FD_SET(fd, &descriptors);
    timeval delay{0, 250000};
    const int ready = select(static_cast<int>(fd + 1), &descriptors, nullptr, nullptr, &delay);
    if (ready > 0)
      return true;
    if (ready < 0 && !retryable(socketError()))
      throw failure("listener select");
  }
  return false;
}

unsigned long number(const char *value, unsigned long max)
{
  if (*value == '\0' || std::strspn(value, "0123456789") != std::strlen(value))
    throw std::runtime_error("Expected a positive decimal number");
  const auto parsed = std::strtoul(value, nullptr, 10);
  if (parsed == 0 || parsed > max)
    throw std::runtime_error("Number outside supported range");
  return parsed;
}

std::array<unsigned char, 6> peerAddress(const char *value)
{
  std::array<unsigned char, 6> bytes{};
  if (std::strlen(value) != 17)
    throw std::runtime_error("Peer must be a Bluetooth address (XX:XX:XX:XX:XX:XX)");
  for (std::size_t i = 0; i < bytes.size(); ++i) {
    const char hex[] = {value[3 * i], value[3 * i + 1], '\0'};
    if (std::strspn(hex, "0123456789ABCDEFabcdef") != 2 || (i != 5 && value[3 * i + 2] != ':'))
      throw std::runtime_error("Invalid peer Bluetooth address");
    bytes[i] = static_cast<unsigned char>(std::strtoul(hex, nullptr, 16));
  }
  return bytes;
}

#ifdef _WIN32
// 2efd2865-5a4b-43a3-85d7-61cbfcd7be45
GUID serviceId{0x2efd2865, 0x5a4b, 0x43a3, {0x85, 0xd7, 0x61, 0xcb, 0xfc, 0xd7, 0xbe, 0x45}};

struct Winsock
{
  Winsock()
  {
    WSADATA data{};
    const auto status = WSAStartup(MAKEWORD(2, 2), &data);
    if (status)
      throw std::runtime_error("WSAStartup failed: " + std::to_string(status));
  }
  ~Winsock()
  {
    WSACleanup();
  }
};

struct ServiceRegistration
{
  explicit ServiceRegistration(SOCKADDR_BTH &address)
  {
    endpoint.LocalAddr = {reinterpret_cast<sockaddr *>(&address), sizeof(address)};
    endpoint.iSocketType = SOCK_STREAM;
    endpoint.iProtocol = BTHPROTO_RFCOMM;
    query.dwSize = sizeof(query);
    query.dwNameSpace = NS_BTH;
    query.lpszServiceInstanceName = label;
    query.lpServiceClassId = &serviceId;
    query.dwNumberOfCsAddrs = 1;
    query.lpcsaBuffer = &endpoint;
    if (WSASetServiceW(&query, RNRSERVICE_REGISTER, 0))
      throw failure("register RFCOMM SDP service");
  }

  ~ServiceRegistration()
  {
    if (WSASetServiceW(&query, RNRSERVICE_DELETE, 0))
      std::cerr << failure("remove RFCOMM SDP service").what() << '\n';
  }

  wchar_t label[16] = L"Deskflow RFCOMM";
  CSADDR_INFO endpoint{};
  WSAQUERYSETW query{};
};

void serve(const std::array<unsigned char, 6> &peer, unsigned short port)
{
  Winsock winsock;
  BTH_ADDR allowed = 0;
  for (const auto byte : peer)
    allowed = (allowed << 8) | byte;

  Socket listener(socket(AF_BTH, SOCK_STREAM, BTHPROTO_RFCOMM));
  const unsigned long enabled = 1;
  setOption(listener.fd, SOL_RFCOMM, SO_BTH_AUTHENTICATE, &enabled, sizeof(enabled));
  setOption(listener.fd, SOL_RFCOMM, SO_BTH_ENCRYPT, &enabled, sizeof(enabled));

  SOCKADDR_BTH address{};
  address.addressFamily = AF_BTH;
  address.port = BT_PORT_ANY;
  auto length = static_cast<SocketLength>(sizeof(address));
  if (bind(listener.fd, socketAddress(address), length) || listen(listener.fd, 1))
    throw failure("listen on RFCOMM");
  if (getsockname(listener.fd, reinterpret_cast<sockaddr *>(&address), &length))
    throw failure("get RFCOMM listener channel");
  ServiceRegistration service(address);
  std::cout << "RFCOMM ready on channel " << address.port << std::endl;

  while (acceptReady(listener.fd)) {
    try {
      SOCKADDR_BTH remote{};
      auto remoteLength = static_cast<SocketLength>(sizeof(remote));
      Socket bt(accept(listener.fd, reinterpret_cast<sockaddr *>(&remote), &remoteLength));
      if (remote.btAddr != allowed) {
        std::cerr << "Rejected unexpected Bluetooth peer\n";
        continue;
      }
      Socket tcp(socket(AF_INET, SOCK_STREAM, IPPROTO_TCP));
      auto source = loopback(0);
      source.sin_addr.s_addr = htonl(INADDR_LOOPBACK + 1);
      // Identify this locally forwarded connection so Deskflow can pace mouse motion before TLS.
      if (bind(tcp.fd, socketAddress(source), sizeof(source)))
        std::cout << "RFCOMM pacing address unavailable; using the default loopback address" << std::endl;
      const auto target = loopback(port);
      if (connect(tcp.fd, socketAddress(target), sizeof(target)))
        throw failure("connect to local Deskflow");
      noDelay(tcp.fd);
      std::cout << "Accepted permitted RFCOMM peer and connected to local Deskflow" << std::endl;
      relay(bt.fd, tcp.fd);
    } catch (const std::runtime_error &error) {
      std::cerr << error.what() << '\n';
    }
  }
}

#else

int lookupChannel(const bdaddr_t &peer)
{
  bdaddr_t local{};
  sdp_session_t *session = sdp_connect(&local, &peer, 0);
  if (!session)
    throw failure("connect to SDP");

  const unsigned char serviceId[] = {0x2e, 0xfd, 0x28, 0x65, 0x5a, 0x4b, 0x43, 0xa3,
                                     0x85, 0xd7, 0x61, 0xcb, 0xfc, 0xd7, 0xbe, 0x45};
  uuid_t uuid;
  sdp_uuid128_create(&uuid, serviceId);
  std::uint16_t protocolList = SDP_ATTR_PROTO_DESC_LIST;
  sdp_list_t search{nullptr, &uuid};
  sdp_list_t attributes{nullptr, &protocolList};
  sdp_list_t *records = nullptr;
  const int status = sdp_service_search_attr_req(session, &search, SDP_ATTR_REQ_INDIVIDUAL, &attributes, &records);
  const int error = errno;
  sdp_close(session);

  int channel = 0;
  bool ambiguous = false;
  for (auto *entry = records; entry; entry = entry->next) {
    auto *record = static_cast<sdp_record_t *>(entry->data);
    sdp_list_t *protocols = nullptr;
    if (!sdp_get_access_protos(record, &protocols)) {
      const int found = sdp_get_proto_port(protocols, RFCOMM_UUID);
      if (channel && found > 0 && channel != found)
        ambiguous = true;
      if (found > 0)
        channel = found;
      for (auto *item = protocols; item; item = item->next)
        sdp_list_free(static_cast<sdp_list_t *>(item->data), nullptr);
      sdp_list_free(protocols, nullptr);
    }
    sdp_record_free(record);
  }
  sdp_list_free(records, nullptr);
  if (status) {
    errno = error;
    throw failure("query Deskflow SDP service");
  }
  if (ambiguous || channel < 1 || channel > 30)
    throw std::runtime_error("No unique Deskflow RFCOMM channel found");
  return channel;
}

void serve(const std::array<unsigned char, 6> &peer, unsigned short port)
{
  sockaddr_rc target{};
  target.rc_family = AF_BLUETOOTH;
  for (std::size_t i = 0; i < peer.size(); ++i)
    target.rc_bdaddr.b[i] = peer[peer.size() - i - 1];

  Socket listener(socket(AF_INET, SOCK_STREAM, IPPROTO_TCP));
  const int enabled = 1;
  setOption(listener.fd, SOL_SOCKET, SO_REUSEADDR, &enabled, sizeof(enabled));
  const auto address = loopback(port);
  if (bind(listener.fd, socketAddress(address), sizeof(address)) || listen(listener.fd, 1))
    throw failure("listen on client loopback");
  std::cout << "Loopback ready on 127.0.0.1:" << port << std::endl;

  while (acceptReady(listener.fd)) {
    try {
      Socket tcp(accept(listener.fd, nullptr, nullptr));
      noDelay(tcp.fd);
      target.rc_channel = static_cast<std::uint8_t>(lookupChannel(target.rc_bdaddr));
      Socket bt(socket(AF_BLUETOOTH, SOCK_STREAM, BTPROTO_RFCOMM));
      const bt_security security{BT_SECURITY_HIGH, 0};
      setOption(bt.fd, SOL_BLUETOOTH, BT_SECURITY, &security, sizeof(security));
      if (connect(bt.fd, socketAddress(target), sizeof(target)))
        throw failure("connect to RFCOMM");
      std::cout << "Connected to RFCOMM service on channel " << static_cast<int>(target.rc_channel) << std::endl;
      relay(tcp.fd, bt.fd);
    } catch (const std::runtime_error &error) {
      std::cerr << error.what() << '\n';
    }
  }
}
#endif

} // namespace

int main(int argc, char **argv)
{
  if (argc == 2 && std::strcmp(argv[1], "--help") == 0) {
    std::cout << "Usage: deskflow-rfcomm PEER_BT_ADDRESS [--port PORT] [--lifetime SECONDS]\n";
    return 0;
  }
  try {
#ifdef _WIN32
    if (argc == 2 && std::strcmp(argv[1], "--scan") == 0) {
      scanBluetoothDevices();
      return 0;
    }
    if (argc == 3 && std::strcmp(argv[1], "--pair") == 0) {
      pairBluetoothDevice(peerAddress(argv[2]));
      return 0;
    }
#endif
    if (argc < 2 || argc % 2 != 0)
      throw std::runtime_error("Use --help for usage");
    const auto peer = peerAddress(argv[1]);
#ifdef _WIN32
    unsigned short port = serverPort;
#else
    unsigned short port = clientPort;
    std::signal(SIGPIPE, SIG_IGN);
#endif
    for (int i = 2; i < argc; i += 2) {
      const std::string option = argv[i];
      if (option == "--port")
        port = static_cast<unsigned short>(number(argv[i + 1], 65535));
      else if (option == "--lifetime")
        deadline = Clock::now() + std::chrono::seconds(number(argv[i + 1], 86400));
#ifdef _WIN32
      else if (option == "--control" && std::strcmp(argv[i + 1], "stdin") == 0) {
        std::thread([] {
          std::string command;
          std::getline(std::cin, command);
          controlStopped = true;
        }).detach();
      }
#endif
      else
        throw std::runtime_error("Unknown option: " + option);
    }
    const auto stop = [](int) { stopping = 1; };
    std::signal(SIGINT, stop);
    std::signal(SIGTERM, stop);
    serve(peer, port);
  } catch (const std::runtime_error &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
  return 0;
}
