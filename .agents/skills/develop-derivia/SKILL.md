---
name: develop-derivia
description: Extend Derivia planetary mechanisms, fields, history or the Atlas viewer. Use for research-to-code decisions, parameter experiments, scientific documentation, schema changes and replay verification.
---

Work from the repository root. Read AGENTS.md, Docs/Architecture.md and
the relevant sections of Docs/Model.md. Use Docs/Simulation.md as the
configuration and snapshot contract and Docs/Atlas.md for visual checks.
Keep methods for people in Docs. Keep agent procedures here.

## Establish the question

- Identify the observable result, scale, reference frame, units and a
  counterexample. State one parameter change that should remove or
  reverse the effect. Capture a baseline before changing a default.
- Check existing math primitives, operators, data references and viewer
  calculations before adding another implementation. For new scientific
  claims consult primary papers or upstream technical documentation.
  Record the equation borrowed, the game approximation, its failure
  modes and the source link. Retain provenance and license for reusable
  data. Keep import scripts, downloads and experiment-specific inputs
  under Workspace.
- Prefer one reproducible small case with a known invariant, then a
  second seed or a scale change. Change one mechanism at a time.

## Implement the smallest complete path

1. Put geometry and numerical conventions in DeriviaMath. Confirm a known
   solution and at least one degenerate input. Separate a model constant
   from an adjustable parameter. Give controls a unit, accepted range,
   default and explicit zero behavior.
2. Put process rules in DeriviaGeo. Propose requests from immutable Step
   state. Name both endpoints, the time scale, the activation criterion,
   the cap and the tie rule. A new reservoir must participate in both
   budgets. Distinguish bulk provenance from actual differentiated masses.
   A missing reference analysis cannot establish zero concentration.
3. Preserve stable parcel and layer identifiers. The ledger owns mutation,
   ordering, validation and rollback. Distinguish zero-mass geometry events
   from deposits. Trace one real batch from its final layer back to its
   initial source. Verify a rejected request leaves the previous state
   and clock unchanged.
4. Keep host paths, logging sinks and presentation out of the numerical
   kernel. Update Runtime validation, Data/example.json and CLI export
   together. New timing or motion rules need replay metadata. Change the
   format version before changing existing field semantics.
5. For each visible quantity define its aggregation, units, color domain,
   coverage mask and valid epochs in Atlas. Use the exported ledger as
   authority. Test reconstructed frames against actual stopped simulations,
   including an intermediate step with transfers. Confirm unsupported
   historical fields are unavailable. Leave Archive/Atlas-v1 frozen.

## Close the loop

- Update Docs/Model.md for generation order, formulas, assumptions and
  references. Update Docs/Simulation.md for keys and schema. Give a
  reproducible observation or comparison in Docs/Atlas.md. Document
  target and ownership changes in Docs/Architecture.md.
- Run `python .agents/skills/develop-derivia/scripts/check_contract.py`
  after changing controls or documentation. Check Doxygen generation
  using `cmake --build build/world --target DeriviaDocs` and inspect
  the generated handbook links. For kernel, build or data changes use
  the companion verify-derivia skill for native tests, header dependency
  checks, ledger reconciliation and byte-stable replay.
- From DeriviaApps/Atlas use `npm ci` for a fresh install, then
  `npm run build` and `npm test`. The latter requires DeriviaSim.
  Run the browser check from Docs/Atlas.md against a real example and
  the embedded copy. Inspect the screenshot, empty state, missing values,
  projection changes, timeline and parent navigation. Report the tested
  browser and dataset size. Keep generated files out of Git.
- Record the seed, parameter diff, comparison metric, observed deviation
  and limitations. Check formatting and the staged diff before focused
  uppercase-prefixed commits. Report any unverified path explicitly.
