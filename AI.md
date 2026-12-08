# Human engineering, assisted by AI

This project is the result of an experienced software engineer working
iteratively with multiple AI models, not a complete game port produced by a
single prompt. AI-assisted development tools, including GitHub Copilot CLI,
have been used to investigate the original game's behavior, implement host
support, and refine the result.

## Who did what

**The human engineer led the project.** The human supplied the goals,
technical direction, original-game observations, and compatibility
requirements; identified incorrect assumptions; prioritized problems; and
decided which approaches to pursue. That includes insisting on the correct
levels and screens when investigating bugs, questioning possible duplicate
physics work, and directing the move toward the PS3 game's customized Box2D
behavior rather than an independently invented solver.

**AI assistants contributed engineering work under that direction.**
Their work included searching and explaining unfamiliar code, investigating
asset formats and script/native interfaces, drafting and modifying C++ host
bindings, comparing physics behavior, instrumenting performance, proposing
fixes, and running builds and focused checks. They also helped develop the
asset tools, cross-platform build configuration, and documentation.
These contributions required iteration: an assistant could investigate the
wrong level, make an incorrect inference, or produce code that compiled on
Linux but failed against Windows headers. Human correction, source inspection,
measurement, and further changes were part of the process.

**The original developers supplied the game itself.** The retail scripts,
levels, artwork, animation, music, and game design are not AI-generated
contributions of this project. The approach is to run those scripts unchanged
and implement their expected environment on a PC. GameMonkey, Box2D, SDL,
and the other external libraries likewise retain their original authorship
and licenses.

## Multiple models, one engineering process

Different models and sessions have contributed to the same evolving
codebase. Model output was used as something to inspect, challenge, measure,
and improve, rather than as an authority on how the game must work.
GitHub Copilot CLI's recorded session history for this repository begins
on 2026-11-21, so it does not cover earlier work. It shows these models:

| Model | Sessions | Recorded use |
|---|---|---|
| Claude Opus 5.5 | 5 | 2026-11-24 to 2026-12-08; the largest share of model requests |
| GPT-6.1 Terra | 2 | 2026-11-21 to 2026-11-25 |
| GPT-6 Luna | 5 | 2026-11-24 to 2026-12-08 |
| Claude Sonnet 5.5 | 1 | 2026-11-29 |
| GPT-6.1 Sol | 2 | 2026-12-05 to 2026-12-08 |
| Copilot code-search agent | 2 | Code lookup on behalf of the other models |

Work often moved between models within a single task: one drafted a change,
and the human or another model reviewed, corrected, or replaced it.
The history does not provide a complete, reliable mapping from every model
to every change, so this document does not assign percentages of authorship.

Useful evidence includes the original scripts' API expectations, observed
game behavior, native-code comparisons, compiler diagnostics, runtime logs,
and targeted tests. For example, investigating a slow screen involved
correcting the selected level, measuring the physics stage, checking whether
two solvers were running, and tracing the cost to repeated world preparation.
Cross-platform work similarly required checking actual dependency linkage
and fixing platform-specific APIs, not just adding CMake presets.

## What this does and does not establish

AI assistance accelerated exploration and implementation; it did not remove
the need for engineering judgment or make every result correct.
Build success, a passing test, and full gameplay compatibility are different
claims. Cross-target compile checks are not native Windows or macOS gameplay
tests, and the documentation should preserve that distinction.

The human-led project remains responsible for what it ships, including
review, compatibility claims, dependency tracking, and license compliance.
AI involvement grants no rights to redistribute the original game.
See [readme.md](readme.md) for scope and [code-bom.md](code-bom.md) for the
dependency inventory.
