// di-nx (2026-12-11): the on-demand clock boost's API, from lp3-nx app/src/lp3_bench.h (namespace lp3::clock, commits
// 3d586d7b / f9734143 / 91873ab7; the XMOW 0.1.35d design). The engine is di_clock_impl.h, included once at the end of
// renut_engine/gpu/banjo_renut_tuning.cpp (no new .cpp, no CMake change). Its options: di_factory_boost (OFFICIAL GPU
// BOOST), di_factory_ram1600 (BOOST WITH RAM 1600), di_cpu_boost_mhz (CPU BOOST), di_gpu_boost_mhz (GPU BOOST); the game
// menu's rows (game_menu.cpp).
#pragma once

namespace di::clock {
void OnSwap();    // game thread, every Swap: the demand average every frame; OFFICIAL GPU BOOST and the worker every 30
void Shutdown();  // OnShutdown / the window's closing: the base CPU and GPU rates back, the worker stopped
void Release();   // focus lost (HOME): the base rates back; the worker sets nothing until Resume
void Resume();    // focus back
bool CpuActive();  // the CPU is held at its boost ceiling now (the menu shows "(ACTIVE)")
bool CpuPaused();  // another clock tool sets the CPU: CPU BOOST paused until its row changes
bool GpuActive();
bool GpuPaused();
}  // namespace di::clock
