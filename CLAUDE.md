# CLAUDE.md

How to work on this repository. `README.md` says what it is,
`ARCHITECTURE.md` what the code is and why, and this file the things
that are easy to get wrong while changing it. The rules are
defeatist-music-player-for-m5tab5's, cut down to what applies here; when
in doubt, that repository's CLAUDE.md is the longer version.

**Read this file before writing a patch, not after.**

**The firmware is in `m5tab5/`** (0044), as in Avoidant: its
CMakeLists.txt, `main/`, `elf/`, `cmake/`, `test/`, the lock, the
partition table and sdkconfig.defaults. Paths below are relative to it,
and so is `idf.py`. `original/` and `docs/` stay at the top.

Claude creates `git am`-able patches authored as
`Claude <noreply@anthropic.com>`, and presents each as soon as it
exists, since a session can end before the next one does.

Claude must not commit to, push to, branch on or open a pull request
against the repository it was given. Local commits made only to run
`git format-patch` stay local; a hook that asks for them to be pushed
is answered by handing over the patches.

**A patch has one number, and it is written down once.** The number
comes from `--start-number`, counted from this repository's last patch
(`git log`, and the last heading in `ARCHITECTURE.md`); the subject line
does not repeat it.

    git format-patch --start-number 3 -1 -o out/

**Patches are cumulative.** Each applies on top of what is here. Never a
rewritten copy of a file, never a corrected reissue of a patch already
applied -- a follow-up instead.

Within a patch, change the lines that must change and no others.

**Any change to `main/idf_component.yml` re-resolves
`dependencies.lock` on the next build**, and Claude cannot do that here.
A patch that touches the manifest says so, and the lock that comes out
of the next build has its diff read before it is committed.

**The `umode` branch is in main.** Its patches, `u-lothesome-0001` to
`0013` -- the analyzer in a box -- are on main, and their
`ARCHITECTURE.md` entries stay where they were, under "The `umode`
branch" at the end of the file. There is no `umode` branch any more:
every new patch takes main's next number, and its entry goes before
that heading, after the last numbered one.

**Any change to `sdkconfig.defaults` needs `rm sdkconfig` before the next
build.** The defaults only fill keys an existing sdkconfig lacks.

**The board, the microphones and the panel are not in this
repository.** They are `feckless_drivers` and `feckless_graphics_handler`
in feckless-libs-for-m5tab5. A change to them is a patch against that
repository, under its rules. This one picks a change up by moving the
tag in `main/idf_component.yml` -- the same tag for all three feckless
components, which feckless_abi checks.

**The analyzer is an ELF built against the feckless ABI** (0037, 0039),
which is feckless_abi's `exports.txt` in feckless-libs-for-m5tab5. A call from
analyzer.c to anything outside it fails the build: link it into the ELF
(`ELF_COMPONENTS` in `elf/CMakeLists.txt`, as esp-dsp is), or it is a
patch against that repository first. analyzer.c is built in `elf/`;
`main/standalone.c` is the .bin's app_main and only loads it.

**Nothing over a few hundred bytes goes on a task stack.** The capture
and FFT buffers are statics in `analyzer.c` for that reason; keep any
new one the same way.

**The arithmetic lives in `main/spectrum.h` and is host-tested.** A
change to how a level, a band or a bar height is computed goes there,
with a check in `test/spectrumtest.c`, not into `analyzer.c`.

**`cardputerzero/` is the CardputerZero app** (0054), on
CardputerZero/template, by way of Errant Moving Map's. It builds
`main/spectrum.h`, `main/monoring.h`, `main/i18n.c` and `main/inflate.c`
from here, unchanged: a change to the arithmetic is still a change to
`main/spectrum.h` with a check in `test/spectrumtest.c`, and the app
follows. Its own checks are `ctest` in `cardputerzero/` (README,
Building); its strings go through `tools/i18n.py --src ../cardputerzero/src
--yml ../cardputerzero/i18n --out ../cardputerzero/src/i18n/i18n_tab.c`.
Code that needs the board says in its commit message that it was not
run on one, and its `ARCHITECTURE.md` entry ends with what was checked
and what was not. A change to the screen makes its pictures again
(`cardputerzero/tools/screenshots.sh`) and commits only those that
changed for a reason: the title line's clock changes every one. A
change to the capture runs `cardputerzero/tools/unplug-test.sh` too.
The board's audio -- the ES8389, its two microphones, the jack's
detection -- is from the schematic, V0.6.1, and a board's `amixer -c 1`,
as 0061 has it.

**`original/` is the reference, not source.** It is never built and
never edited.

Do not suggest updates to the Tab5's ESP32-C6 or esp_hosted. They can
not be updated.
