/** lp2-nx t91 (2026-12-26): see lan_relay.h. */
#include "lan_relay.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/net/socket.h>

#include "lan_relay_servers.h"
#include "xlive_api.h"

#if defined(__SWITCH__)
#include <arpa/inet.h>
#include <cerrno>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

REXCVAR_DEFINE_STRING(netplay_lan_relay, "", "Kernel",
                      "lp2-nx: System Link over the internet through this switch-lan-play relay server (host:port). "
                      "Empty: the local network");

namespace rex::kernel::xam::netplay {

namespace {
constexpr uint8_t kKeepAlive = 0, kIpv4 = 1, kPing = 2;  // the relay's packet types
constexpr uint32_t kNet = 0x0A0D0000, kMask = 0xFFFF0000;  // 10.13.0.0/16, switch-lan-play's network
constexpr uint16_t kWhoPort = 37090;  // t93: "who plays this game here?" (di-nx: its own marks, so LP2 consoles are not counted), asked by the server screen
constexpr char kWho[] = "DINwho?1", kYes[] = "DINyes!1";
constexpr size_t kWhoSize = sizeof(kWho) - 1;
constexpr size_t kIpHead = 20, kUdpHead = 8, kMaxData = 1400, kMaxWaiting = 256;

struct Packet {
  uint32_t ip;
  uint16_t port;
  std::vector<uint8_t> data;
};
std::mutex g_mutex;  // g_ports, g_server
std::map<uint16_t, std::deque<Packet>> g_ports;
std::atomic<uint32_t> g_ip{0};
std::atomic<uint16_t> g_ident{1};
std::atomic<uint32_t> g_sent{0}, g_received{0};
std::map<uint64_t, uint32_t> g_flows;  // under g_mutex: packets by way, player and port, for the log
std::mutex g_choice_mutex;  // g_address
std::string g_address;      // the chosen server; t93: the menu changes it while the game runs
std::atomic<uint32_t> g_choice{0};  // counts the changes
std::atomic<bool> g_wanted{false}, g_connected{false};
std::once_flag g_from_cvar;
void ReadCvar() {
  std::call_once(g_from_cvar, [] {
    std::lock_guard lock(g_choice_mutex);
    g_address = REXCVAR_GET(netplay_lan_relay);
    g_wanted = !g_address.empty();
  });
}

uint16_t Be16(const uint8_t* p) { return uint16_t(p[0] << 8 | p[1]); }
uint32_t Be32(const uint8_t* p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }
void Put16(uint8_t* p, uint32_t v) {
  p[0] = uint8_t(v >> 8);
  p[1] = uint8_t(v);
}
void Put32(uint8_t* p, uint32_t v) {
  Put16(p, v >> 16);
  Put16(p + 2, v & 0xFFFF);
}
uint32_t Sum(const uint8_t* p, size_t n, uint32_t s = 0) {
  for (; n > 1; p += 2, n -= 2) s += Be16(p);
  if (n) s += uint32_t(p[0]) << 8;
  return s;
}
uint16_t Fold(uint32_t s) {
  while (s >> 16) s = (s & 0xFFFF) + (s >> 16);
  return uint16_t(~s);
}

// t96: the log of a join that fails. The search alone used up "the first 8 packets", so each player and port now has its
// own count: the first 6 packets are said, then the 8th, 16th, 32nd... The caller holds g_mutex.
void LogFlow(int way, uint32_t ip, uint16_t port, size_t size) {
  static constexpr const char* kWays[] = {"from", "to", "NOT sent to", "dropped (port not open) from"};
  if (!LogEnabled()) return;
  const uint64_t key = uint64_t(way) << 48 | uint64_t(ip) << 16 | port;
  auto it = g_flows.find(key);
  if (it == g_flows.end()) {
    if (g_flows.size() >= 128) return;
    it = g_flows.emplace(key, 0).first;
  }
  const uint32_t n = ++it->second;
  if (n <= 6 || !(n & (n - 1)))
    REXKRNL_INFO("[NET] relay: packet {} {} {}, port {}, {} bytes", n, kWays[way], IpToString(ip), port, size);
}

// type byte + IPv4 + UDP + data
std::vector<uint8_t> Wrap(uint32_t src, uint16_t sport, uint32_t dst, uint16_t dport, const uint8_t* data, size_t size) {
  std::vector<uint8_t> out(1 + kIpHead + kUdpHead + size);
  out[0] = kIpv4;
  uint8_t* ip = out.data() + 1;
  ip[0] = 0x45;
  Put16(ip + 2, uint32_t(kIpHead + kUdpHead + size));
  Put16(ip + 4, g_ident.fetch_add(1));
  ip[8] = 64;
  ip[9] = 17;
  Put32(ip + 12, src);
  Put32(ip + 16, dst);
  Put16(ip + 10, Fold(Sum(ip, kIpHead)));
  uint8_t* udp = ip + kIpHead;
  Put16(udp, sport);
  Put16(udp + 2, dport);
  Put16(udp + 4, uint32_t(kUdpHead + size));
  if (size) std::memcpy(udp + kUdpHead, data, size);
  const uint16_t sum = Fold(Sum(udp, kUdpHead + size, Sum(ip + 12, 8) + 17 + uint32_t(kUdpHead + size)));
  Put16(udp + 6, sum ? sum : 0xFFFF);
  return out;
}

// A packet from the relay: everything in it comes from strangers, so each length is checked against what arrived.
void Take(const uint8_t* ip, size_t n) {
  if (n < kIpHead || ip[0] >> 4 != 4) return;
  const size_t head = size_t(ip[0] & 15) * 4, total = Be16(ip + 2);
  if (head < kIpHead || total > n || total < head + kUdpHead) return;
  if (ip[9] != 17 || (Be16(ip + 6) & 0x3FFF)) return;  // UDP, not a fragment
  const uint32_t src = Be32(ip + 12), dst = Be32(ip + 16), me = g_ip.load();
  if (src == me || (src & kMask) != kNet || (dst != me && dst != (kNet | 0xFFFF) && dst != 0xFFFFFFFF)) return;
  const uint8_t* udp = ip + head;
  const size_t length = Be16(udp + 4);
  if (length < kUdpHead || length > total - head) return;
  if (Be16(udp + 2) == kWhoPort) {  // t93: the answer is no longer than the question, and goes to the asker alone
    if (length == kUdpHead + kWhoSize && !std::memcmp(udp + kUdpHead, kWho, kWhoSize))
      RelaySend(kWhoPort, src, Be16(udp), reinterpret_cast<const uint8_t*>(kYes), kWhoSize);
    return;
  }
  std::lock_guard lock(g_mutex);
  auto it = g_ports.find(Be16(udp + 2));
  if (it == g_ports.end()) {  // another game's packet, or one before this game opened the port
    LogFlow(3, src, Be16(udp + 2), length - kUdpHead);
    return;
  }
  if (it->second.size() >= kMaxWaiting) it->second.pop_front();
  it->second.push_back({src, Be16(udp), std::vector<uint8_t>(udp + kUdpHead, udp + length)});
  g_received.fetch_add(1);
  LogFlow(0, src, Be16(udp + 2), length - kUdpHead);
}

#if defined(__SWITCH__)
int g_fd = -1;  // under g_mutex with g_server
sockaddr_in g_server{};

bool Resolve(const std::string& address, sockaddr_in* out) {
  const size_t colon = address.rfind(':');
  const std::string host = address.substr(0, colon);
  const int port = colon == std::string::npos ? 11451 : std::atoi(address.c_str() + colon + 1);
  if (host.empty() || port < 1 || port > 65535) return false;
  addrinfo hints{}, *found = nullptr;
  hints.ai_family = AF_INET;
  hints.ai_socktype = SOCK_DGRAM;
  if (getaddrinfo(host.c_str(), nullptr, &hints, &found) != 0 || !found) return false;
  std::memcpy(out, found->ai_addr, std::min<size_t>(sizeof(*out), found->ai_addrlen));
  freeaddrinfo(found);
  out->sin_port = htons(uint16_t(port));
  return true;
}

// ---- t93: the server screen's scan ----
constexpr int kScanThreads = 3;  // the socket service has few sessions and the game needs them too: no call here blocks
std::mutex g_scan_mutex;         // g_status
RelayStatus g_status[kRelayServerCount];
std::atomic<int> g_scan_next{0}, g_scan_left{0};
// The threads stay and wait for the next scan: Horizon has no pthread_detach, and std::thread::detach ends the program.
std::mutex g_scan_wake_mutex;  // g_scan_round, g_scan_threads
std::condition_variable g_scan_wake;
uint32_t g_scan_round = 0;
int g_scan_threads = 0;

using ScanClock = std::chrono::steady_clock;
int MsSince(ScanClock::time_point t) {
  return int(std::chrono::duration_cast<std::chrono::milliseconds>(ScanClock::now() - t).count());
}

// "online" of http://server/info; -1: none. Plain HTTP with a hard limit of time and size.
int AskOnline(const sockaddr_in& server, const std::string& host) {
  const int fd = socket(AF_INET, SOCK_STREAM, 0);
  if (fd < 0) return -1;
  fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
  const std::string ask = "GET /info HTTP/1.0\r\nHost: " + host + "\r\nConnection: close\r\n\r\n";
  std::string in;
  bool asked = false;
  const auto start = ScanClock::now();
  connect(fd, reinterpret_cast<const sockaddr*>(&server), sizeof(server));
  while (MsSince(start) < 2500 && in.size() < 4096) {
    if (!asked) {
      const ssize_t n = send(fd, ask.data(), ask.size(), MSG_DONTWAIT);
      asked = n == ssize_t(ask.size());
      if (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != ENOTCONN && errno != EINPROGRESS) break;
    } else {
      char part[512];
      const ssize_t n = recv(fd, part, sizeof(part), MSG_DONTWAIT);
      if (n > 0) {
        in.append(part, size_t(n));
        continue;
      }
      if (n == 0 || (errno != EAGAIN && errno != EWOULDBLOCK)) break;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }
  close(fd);
  const size_t at = in.find("\"online\":");
  if (at == std::string::npos || at + 9 >= in.size() || in[at + 9] < '0' || in[at + 9] > '9') return -1;
  return std::clamp(std::atoi(in.c_str() + at + 9), 0, 99999);
}

RelayStatus AskServer(int index) {
  RelayStatus out;
  out.ping = RelayStatus::kNoAnswer;
  const std::string address = kRelayServers[index].address;
  sockaddr_in server{};
  if (!Resolve(address, &server)) return out;
  const int fd = socket(AF_INET, SOCK_DGRAM, 0);
  if (fd < 0) return out;
  // An address of its own for this question (10.13.254.x): the game's connection may be on the same server.
  static std::atomic<uint32_t> turn{0};
  const uint32_t seed = uint32_t(ScanClock::now().time_since_epoch().count() >> 10);
  const uint32_t me = kNet | 254u << 8 | (1 + (seed + turn.fetch_add(1) * 85) % 254);
  const std::vector<uint8_t> who =
      Wrap(me, kWhoPort, kNet | 0xFFFF, kWhoPort, reinterpret_cast<const uint8_t*>(kWho), kWhoSize);
  auto to_server = [&](const uint8_t* data, size_t size) {
    sendto(fd, data, size, MSG_DONTWAIT, reinterpret_cast<sockaddr*>(&server), sizeof(server));
  };
  constexpr int kTries = 4, kEvery = 350;
  ScanClock::time_point sent[kTries];
  std::set<uint32_t> players;
  uint8_t in[2048];
  int tries = 0;
  const auto start = ScanClock::now();
  // Four pings; the players are asked twice. No answer 1 s after the last ping: the server is not there.
  while (MsSince(start) < (kTries - 1) * kEvery + 1000) {
    if (tries < kTries && MsSince(start) >= tries * kEvery) {
      const uint8_t ping[5] = {kPing, uint8_t(tries), 'L', 'P', '2'};  // some servers send only 4 bytes back
      sent[tries] = ScanClock::now();
      to_server(ping, sizeof(ping));
      if (tries++ < 2) to_server(who.data(), who.size());
    }
    sockaddr_in from{};
    socklen_t from_size = sizeof(from);
    const ssize_t n = recvfrom(fd, in, sizeof(in), MSG_DONTWAIT, reinterpret_cast<sockaddr*>(&from), &from_size);
    if (n <= 0) {
      std::this_thread::sleep_for(std::chrono::milliseconds(2));
      continue;
    }
    if (from.sin_addr.s_addr != server.sin_addr.s_addr) continue;
    if (n >= 4 && n <= 5 && in[0] == kPing && in[1] < tries) {
      const int ms = std::max(1, MsSince(sent[in[1]]));
      out.ping = out.ping < 0 ? ms : std::min(out.ping, ms);
    } else if (size_t(n) == 1 + kIpHead + kUdpHead + kWhoSize && in[0] == kIpv4 && in[1] == 0x45 && in[10] == 17 &&
               Be32(in + 17) == me && Be16(in + 23) == kWhoPort &&
               !std::memcmp(in + 1 + kIpHead + kUdpHead, kYes, kWhoSize) && players.size() < 999) {
      players.insert(Be32(in + 13));
    }
  }
  out.same_game = int(players.size());
  if (out.ping >= 0) {
    out.online = AskOnline(server, address);
    if (out.online > 0) --out.online;  // this question itself is one of them
    out.online = out.online < 0 ? -1 : std::max(out.online, out.same_game);
  }
  close(fd);
  return out;
}

void ScanOnce() {
  for (int i; (i = g_scan_next.fetch_add(1)) < kRelayServerCount;) {
    const RelayStatus s = AskServer(i);
    if (s.ping >= 0 && LogEnabled())
      REXKRNL_INFO("[NET] relay list: {}: {} ms, {} online, {} Dead Island", kRelayServers[i].address, s.ping, s.online, s.same_game);
    std::lock_guard lock(g_scan_mutex);
    g_status[i] = s;
  }
  g_scan_left.fetch_sub(1);
}

void ScanLoop(uint32_t seen) {
  for (;;) {
    {
      std::unique_lock lock(g_scan_wake_mutex);
      g_scan_wake.wait(lock, [&] { return g_scan_round != seen; });
      seen = g_scan_round;
    }
    ScanOnce();
  }
}

void Loop() {
  using Clock = std::chrono::steady_clock;
  std::string address;
  uint32_t choice = ~0u;
  std::vector<uint8_t> in(2048);
  int fd = -1;
  bool answered = false;
  uint32_t failures = 0;
  uint32_t said_sent = 0, said_received = 0;  // t96
  Clock::time_point next{}, busy{}, asked{}, heard{};
  for (;;) {
    if (choice != g_choice.load()) {  // the first time, or the menu's new choice: leave the old server
      {
        std::lock_guard lock(g_choice_mutex);
        choice = g_choice.load();
        address = g_address;
      }
      {
        std::lock_guard lock(g_mutex);
        g_fd = -1;
        for (auto& port : g_ports) port.second.clear();
      }
      if (fd >= 0) close(fd);
      fd = -1;
      answered = false;
      g_connected = false;
      failures = 0;
      REXKRNL_INFO("[NET] relay: server \"{}\"", address);
    }
    if (address.empty()) {
      std::this_thread::sleep_for(std::chrono::milliseconds(200));
      continue;
    }
    if (fd < 0) {
      sockaddr_in server{};
      const bool resolved = Resolve(address, &server);
      fd = resolved ? socket(AF_INET, SOCK_DGRAM, 0) : -1;
      if (fd < 0) {
        if (failures++ < 4)
          REXKRNL_WARN("[NET] relay: {}: {}", address, resolved ? "no socket" : "address not found (no internet?)");
        for (int i = 0; i < 25 && choice == g_choice.load(); ++i)
          std::this_thread::sleep_for(std::chrono::milliseconds(200));
        continue;
      }
      std::lock_guard lock(g_mutex);
      g_server = server;
      g_fd = fd;
      next = {};
      heard = Clock::now();
    }
    auto now = Clock::now();
    if (now >= next) {  // the server forgets a silent client; the ping comes back and tells that it is there
      next = now + std::chrono::seconds(5);
      const uint32_t sent = g_sent.load(), received = g_received.load();
      if ((sent != said_sent || received != said_received) && LogEnabled())
        REXKRNL_INFO("[NET] relay: last 5 s: {} sent, {} received", sent - said_sent, received - said_received);
      said_sent = sent;
      said_received = received;
      asked = now;
      const uint8_t alive = kKeepAlive;
      const uint8_t ping[5] = {kPing, 'L', 'P', '2', '1'};
      sendto(fd, &alive, 1, 0, reinterpret_cast<sockaddr*>(&g_server), sizeof(g_server));
      sendto(fd, ping, sizeof(ping), 0, reinterpret_cast<sockaddr*>(&g_server), sizeof(g_server));
    }
    sockaddr_in from{};
    socklen_t from_size = sizeof(from);
    const ssize_t n =
        recvfrom(fd, in.data(), in.size(), MSG_DONTWAIT, reinterpret_cast<sockaddr*>(&from), &from_size);
    if (n > 0) {
      if (from.sin_addr.s_addr != g_server.sin_addr.s_addr || from.sin_port != g_server.sin_port) continue;
      heard = now;
      if (!answered) {
        answered = true;
        g_connected = true;
        REXKRNL_INFO("[NET] relay: {} answered in {} ms; this console is {}", address,
                     std::chrono::duration_cast<std::chrono::milliseconds>(now - asked).count(), IpToString(g_ip));
      }
      if (in[0] == kIpv4) {
        busy = now;
        Take(in.data() + 1, size_t(n) - 1);
      }
      continue;
    }
    const bool broken = n < 0 && errno != EAGAIN && errno != EWOULDBLOCK;
    if (broken || now - heard > std::chrono::seconds(20)) {  // slept, another network, or the server went away
      if (failures++ < 8)
        REXKRNL_WARN("[NET] relay: {} (errno {}), sent {}, received {}; again", broken ? "socket lost" : "no answer",
                     broken ? errno : 0, g_sent.load(), g_received.load());
      {
        std::lock_guard lock(g_mutex);
        g_fd = -1;
      }
      close(fd);
      fd = -1;
      answered = false;
      g_connected = false;
      std::this_thread::sleep_for(std::chrono::seconds(2));
      continue;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(now - busy < std::chrono::seconds(3) ? 2 : 10));
  }
}
#endif
}  // namespace

bool RelayWanted() {
#if defined(__SWITCH__)
  ReadCvar();
  return g_wanted.load() && Enabled();
#else
  return false;
#endif
}

void RelaySet(const std::string& address) {
#if defined(__SWITCH__)
  ReadCvar();
  std::lock_guard lock(g_choice_mutex);
  if (address == g_address) return;
  g_address = address;
  g_wanted = !address.empty();
  g_choice.fetch_add(1);
#else
  (void)address;
#endif
}

bool RelayConnected() {
#if defined(__SWITCH__)
  return g_connected.load();
#else
  return false;
#endif
}

void RelayStart(uint64_t mac) {
#if defined(__SWITCH__)
  static std::once_flag once;
  std::call_once(once, [mac] {
    const uint64_t h = (mac ^ (mac >> 23)) * 0x9E3779B97F4A7C15ull;
    // 10.13.64-253.1-254: away from 10.13.37.1, the gateway of the PC program
    g_ip = kNet | uint32_t(64 + (h >> 40) % 190) << 8 | uint32_t(1 + (h >> 20) % 254);
    static std::thread* thread = new std::thread(Loop);  // kept for the life of the process
    (void)thread;
  });
#else
  (void)mac;
#endif
}

uint32_t RelayIp() { return g_ip.load(); }
uint32_t RelayBroadcast() { return kNet | 0xFFFF; }

void RelayOpen(uint16_t port) {
  std::lock_guard lock(g_mutex);
  g_ports[port].clear();
}
void RelayClose(uint16_t port) {
  std::lock_guard lock(g_mutex);
  g_ports.erase(port);
}

bool RelaySend(uint16_t src_port, uint32_t dst_ip, uint16_t dst_port, const uint8_t* data, size_t size) {
#if defined(__SWITCH__)
  const uint32_t me = g_ip.load();
  if (!me || !src_port || size > kMaxData) {
    static std::atomic<int> said{0};
    if (said.fetch_add(1) < 4) REXKRNL_WARN("[NET] relay: {} bytes from port {} not sent", size, src_port);
    return false;
  }
  const std::vector<uint8_t> out = Wrap(me, src_port, dst_ip, dst_port, data, size);
  std::lock_guard lock(g_mutex);  // the thread closes the socket only after taking it from here
  if (g_fd < 0) return false;
  const bool ok = sendto(g_fd, out.data(), out.size(), MSG_DONTWAIT, reinterpret_cast<sockaddr*>(&g_server),
                         sizeof(g_server)) == ssize_t(out.size());
  g_sent.fetch_add(1);
  LogFlow(ok ? 1 : 2, dst_ip, dst_port, size);
  return ok;
#else
  (void)src_port, (void)dst_ip, (void)dst_port, (void)data, (void)size;
  return false;
#endif
}

void RelayScan() {
#if defined(__SWITCH__)
  if (!rex::net::socket_service_init()) return;  // ONLINE off: nothing opened it yet
  std::lock_guard wake(g_scan_wake_mutex);
  if (g_scan_left.load() > 0) return;
  while (g_scan_threads < kScanThreads) {
    try {
      new std::thread(ScanLoop, g_scan_round);  // kept for the life of the process
      ++g_scan_threads;
    } catch (const std::system_error& e) {
      REXKRNL_WARN("[NET] relay list: thread {} not made: {}", g_scan_threads, e.what());
      break;
    }
  }
  if (!g_scan_threads) return;
  {
    std::lock_guard lock(g_scan_mutex);
    for (RelayStatus& s : g_status) s = {};
  }
  g_scan_next = 0;
  g_scan_left = g_scan_threads;
  ++g_scan_round;
  g_scan_wake.notify_all();
#endif
}

bool RelayScanning() {
#if defined(__SWITCH__)
  return g_scan_left.load() > 0;
#else
  return false;
#endif
}

RelayStatus RelayStatusOf(int server) {
#if defined(__SWITCH__)
  std::lock_guard lock(g_scan_mutex);
  if (server >= 0 && server < kRelayServerCount) return g_status[server];
#else
  (void)server;
#endif
  return {};
}

int RelayReceive(uint16_t port, uint8_t* out, size_t size, uint32_t* src_ip, uint16_t* src_port) {
  std::lock_guard lock(g_mutex);
  auto it = g_ports.find(port);
  if (it == g_ports.end() || it->second.empty()) return -1;
  const Packet p = std::move(it->second.front());
  it->second.pop_front();
  const size_t n = std::min(size, p.data.size());
  if (n) std::memcpy(out, p.data.data(), n);
  *src_ip = p.ip;
  *src_port = p.port;
  return int(n);
}

}  // namespace rex::kernel::xam::netplay
