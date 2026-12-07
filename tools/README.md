# Tools

Development tooling for the Calligraphy watchface. This lives on the `tools`
branch only; `main` carries the watchface itself. The branch is `main` plus
this directory and `docs/`, so the tools always see the watchface source they
measure: bring `main` in with a merge when it moves.

- `preview/` -- host-side renderer using the firmware's own rasterizer, and the
  checks that hold `src/c/main.c` to its design. See `preview/README.md`.
- `../docs/pivot-design.md` -- the design record for the stroke: the pivot, the
  connector, the width profile, and the decisions taken on them.
