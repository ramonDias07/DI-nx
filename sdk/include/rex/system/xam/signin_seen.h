// di-nx (2026-12-31, from lp2-nx t103): a notice about the online mode when the player reaches the main menu. Dead
// Island first asks for the sign-in info (XamUserGetSigninInfo) when the player presses START at the title screen
// (checked in three logs). The count of those calls, for the app's overlay (di_overlay.h). Header only: no link
// dependency between the libraries.
#pragma once

#include <atomic>
#include <cstdint>

namespace rex::system::xam {
inline std::atomic<uint32_t> g_signin_info_asked{0};
}  // namespace rex::system::xam
