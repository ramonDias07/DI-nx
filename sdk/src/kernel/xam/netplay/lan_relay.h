/**
 * lp2-nx t91 (2026-12-26): System Link over the internet with no PC. The console itself speaks the protocol of the public
 * switch-lan-play relay servers (UDP; one type byte, then an IPv4 packet), so a room made here is seen by every player on
 * the same relay: this port with the option on, or a console behind a PC that runs switch-lan-play.
 * Only the game's own sockets go through it; the console's network settings stay as they are.
 */
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace rex::kernel::xam::netplay {

bool RelayWanted();              // a relay server is chosen (cvar netplay_lan_relay, or the menu since) and netplay is on
void RelaySet(const std::string& address);  // t93: another server, or none (empty), from now on
bool RelayConnected();           // the chosen server answers
void ApplyRelay(const std::string& address);  // t93, the menu: RelaySet and all that hangs on it (xlive_api.cpp)
void RelayStart(uint64_t mac);   // once: takes this console's 10.13.x.y from the MAC and starts the thread
uint32_t RelayIp();              // host-order number, 0 before RelayStart
uint32_t RelayBroadcast();       // 10.13.255.255
void RelayOpen(uint16_t port);   // packets for this UDP port are kept for RelayReceive
void RelayClose(uint16_t port);
// Host byte order. False: not sent (no server yet, too long, no source port).
bool RelaySend(uint16_t src_port, uint32_t dst_ip, uint16_t dst_port, const uint8_t* data, size_t size);
// The next packet of the port, cut to size; -1: none.
int RelayReceive(uint16_t port, uint8_t* out, size_t size, uint32_t* src_ip, uint16_t* src_port);

// lp2-nx t93: what the menu's server screen shows, for each of kRelayServers (lan_relay_servers.h).
struct RelayStatus {
  int ping = kNotAsked;  // ms
  int online = -1;       // everyone on the server, any game (its /info page); -1: it does not say
  int same_game = 0;           // consoles with this port that answered
  static constexpr int kNotAsked = -2, kNoAnswer = -1;
};
void RelayScan();  // asks every server again, on threads of its own; nothing if a scan is running
bool RelayScanning();
RelayStatus RelayStatusOf(int server);

}  // namespace rex::kernel::xam::netplay
