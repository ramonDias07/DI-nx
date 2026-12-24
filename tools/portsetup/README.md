# portsetup

Source of the Windows installer shipped as `di-nx-installer-v1.0.1.zip` (GPL-3.0, see `src/LICENSE`; third-party parts keep
their own licenses in `src/third_party/`). It contains no game data: everything is built from the user's own disc.

- `src/`: the program. `build.ps1` builds it with LLVM-MinGW (set the toolchain path at the top of the script).
- `receitas/di.toml`: the recipe for Dead Island.
- `data/di_variants.txt`: the shader variants to compile (hashes and constants only).
- `data/di_glsl.patch`: a binary diff applied to the shaders translated from the user's disc.

Double-click `portsetup.exe` for the menu: full install from the disc, or only the compiled shaders.
