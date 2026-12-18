# Derivia development

Use the project skill [verify-derivia](.agents/skills/verify-derivia/SKILL.md)
when changing the kernel, reference data or build graph.

Keep public documentation in Docs and workflow instructions in .agents.
Treat Archive/Atlas-v1 as frozen. Keep one-off imports, generated runs
and scratch clients in Workspace. Do not commit those artifacts.
Read Docs/Architecture.md before adding a dependency across target boundaries.
Keep files and diagnostics in English.

Run clang-format --style=file on all modified C++ files. Check the complete
C++ tree with --dry-run --Werror. Use focused commits with an uppercase type,
a colon and a short imperative summary, for example `FIX: Track crust mass`.
Never stage generated snapshots, downloads or machine-specific build caches.
