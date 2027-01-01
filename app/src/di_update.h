// di-nx (2026-12-30): from lp2-nx v1.2.2 (commit 30b17132), names changed; the comments below are its history.
// lp2-nx (2026-12-24): the update at the start, as Budokai-NX's launcher: see di_update.cpp.
#pragma once

namespace di::update {

// Writes to the log what the update step did: it runs before there is a log.
void LogStart();
// The game's first frames are on the screen: a version just installed is kept (see Recover).
void Confirm();

}  // namespace di::update
