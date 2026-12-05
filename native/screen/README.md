# Native screen foundation

The authoring contract and examples live in [framework/screens](../../framework/screens/README.md).
`screen.h` defines the source-level native integration contract. `screen.c` owns
bounded validation, binding snapshots, layout, global layer painting, focus and
named actions. Generated metadata comes exclusively from `components.json`.

This module reuses the existing native Monogram, scene/flex and BoxStyle code.
It adds no JSON parser, filesystem loader, service, or automatic initialization.
The current launcher and `.app` session SDK retain their existing paths.

Run `check.sh` from the project root to compile fixtures and execute sanitizer
checks. The caller chooses the output directory. The Makefile builds an optional
framework archive and accepts `CC`, `AR`, `CFLAGS`, `OUT`, and `REGISTRY` overrides.
The static archive is a portable integration/qualification artifact, not another
application session SDK or a promise of a stable struct-based binary ABI.
