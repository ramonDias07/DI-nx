// portsetup - DKSH variant cache (deko3d_shaders.bin): the variants named by a list, compiled by uam from the GLSL after glsl_opt.
// Copyright (C) 2026 portsetup contributors. GPL-3.0-or-later (see LICENSE).
#pragma once
#include <filesystem>
#include <string>
#include <vector>

namespace ps {
// list: "<KEY hex16> <stem> <id>=<value>,..." per line. glsl_dirs: folders with <stem>.glsl or deko3d_glsl.bin packages. Writes `out` (BDKC, version 1, `tag`,
// records sorted by key) and, with_index, `out`.idx. A run that stops continues from `tmp`.
// uam_flags: UAM_BANJO_FLAGS for uam (empty: not set). skip_changed: a variant whose shader text differs from the list's is left out
// with a warning (at most 1% of the list) instead of failing: an installed deko3d_glsl.bin of an older release. Throws pc::Falha on a variant that does not give its key or that uam cannot compile.
void BuildDkshCache(const std::filesystem::path& list, const std::vector<std::filesystem::path>& glsl_dirs, const std::filesystem::path& uam,
                    const std::string& tag, const std::filesystem::path& out, const std::filesystem::path& tmp, int jobs, bool with_index = false,
                    const std::string& uam_flags = {}, bool skip_changed = false);
// Checks a deko3d_glsl.bin against the list before the long run (some seconds): whole, readable, and of this game and version (up to 1%
// of the variants may be of changed shaders). Throws pc::Falha with a message for the user.
void CheckGlslPackage(const std::filesystem::path& list, const std::filesystem::path& package, int jobs);
}  // namespace ps
