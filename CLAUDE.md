# GT4 Revisited: notes for Claude

- **What this is**: Gran Turismo 4 reimplemented on GT3 Revisited's engine (`engine/gt3r`, a
  submodule of this fork). Engine changes are made here, in `engine/gt3r`, written in terms
  that apply to any game on the engine; the submodule's commit is moved by the user. Read
  `docs/ARCHITECTURE.md` and `docs/ROADMAP.md` first.
- **Rules** (`docs/REVERSE_ENGINEERING.md`): never commit original code in any form
  (disassembly, decompiler output, transcriptions), game files or extracted assets. Record
  facts in `docs/`, implement from them. Values come from the disc's data, never hard-coded
  copies of it.
- **Discs** (the user's own, never committed; `*.iso` is ignored): Gran Turismo 4 US at
  `F:\Games\GT4R\Gran Turismo 4 (NTSC).iso`. There is no Prologue disc.
- **Build**: `cmake -S . -B build -DCMAKE_BUILD_TYPE=RelWithDebInfo && cmake --build build -j 12`
  (on Windows, use the Visual Studio x64 generator and choose the configuration explicitly, for
  example `cmake --build build --config RelWithDebInfo --target gt4r` or
  `cmake --build build --config Release --target gt4r`).
- **Test**: prefer short, focused checks for the code changed. Set `GT4R_DISC="<gt4 iso>"` when
  those checks need disc data, and pass a test-name substring to `build/gt4r_tests` to select them;
  without the variable only no-disc tests can run. Do not routinely run the full disc-backed suite:
  run it only when the user explicitly asks. For broad changes, select a sufficient set of focused
  test-name filters instead.
- **Run the app for a check** without touching the user's settings or making sound:
  `GT4R_DATA_DIR=<scratch dir> SDL_AUDIODRIVER=dummy build/gt4r <iso> --browse <path> --keys "down,cross,wait30" --shot-frame 90 --shot out.png`,
  then look at the picture. Never drive the app with OS-level keystrokes.
- **Writing**: American spelling; say what the player sees; docs and comments state facts and
  behavior, not history. Do not name other games as the model for a feature, and do not justify
  anything on legal grounds.
- **Program analysis**: `engine/gt3r/tools/re` with `~/gt3re-venv/bin/python -I` (see
  `docs/REVERSE_ENGINEERING.md` for this program's segment addresses). Outputs go outside the
  repository.
- The repository is public, and GT3 Revisited's repository may mention it (commits, comments, pull requests).
- **Outside sources**: the Gran Turismo modding hub (nenkai.github.io/gt-modding-hub) and the MIT
  format templates (Nenkai/GT-File-Specifications-Documentation) may be read for facts. Do not
  read or use Nenkai/PDTools or Nenkai/GTPS2ModelTool: their authors forbid AI use of those
  repositories. Never read The Cutting Room Floor. Prefer facts checked on the user's own disc.
