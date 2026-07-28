# COMPONENT: Elixir Hybrid Resolver — Implementation Tracker

| Field | Value |
|---|---|
| Owner | AEGIS Engineering |
| Audience | codebase-memory maintainers; AEGIS coding agents |
| Last reviewed | 2026-07-28 |
| Review cadence | At each implementation slice and before merge |
| Canon status | active |
| Related pointers | [semantic design](COMPONENT-elixir-hybrid-resolver.md); `internal/cbm/cbm.h`; `src/pipeline/pass_parallel.c`; `src/pipeline/pass_calls.c`; `src/pipeline/pass_lsp_cross.c` |

## Decision

Implement a native, fail-closed Elixir resolver. First repair lexical module-plus-arity identity; then resolve only calls proved by that identity and lexical directives. Elixir calls with no proof must bypass CBM's generic short-name/suffix fallback, which caused the AEGIS production path to resolve to an unrelated test helper.

This tracker is the implementation companion to [the semantic design](COMPONENT-elixir-hybrid-resolver.md). It records concrete change seams, ordering, and acceptance gates; it is not a second language design.

## Grounded change map

| ID | Surface | Required change | Dependency | Status | Exit gate |
|---|---|---|---|---|---|
| ELX-01 | `tests/`; Elixir fixture corpus | Add minimal AST/extraction fixtures before changing behavior: nested modules, multi-clause functions, private functions, aliases, imports, `require`, `defdelegate`, literal and dynamic `apply/3`. Include duplicate production/test helper names. | None | In progress — direct local/dynamic fixture | Fixtures state the exact node QNs, `CALLS` edges, and explicit no-edge cases. |
| ELX-02 | `internal/cbm/cbm.h`, `extract_defs.c`, `extract_unified.c`, `src/pipeline/pass_definitions.c` | Replace file-derived Elixir function identity with lexical `Project.Module.function/arity`. Derive arity from the function head; preserve it as a node property. Coalesce multi-clause definitions into one logical identity. Keep visibility and source spans as properties. | ELX-01 | Implemented — per-file identity | `Dispatch.resume_session_with_response/2` has one production identity; a same-named test helper is a distinct identity. |
| ELX-03 | `internal/cbm/cbm.h`, `extract_imports.c` | Add an Elixir-specific lexical-directive record. It must carry enclosing module, directive kind (`alias`, `import`, `require`), target module, and local alias/import name. Do not overload generic `CBMImport`: it cannot represent directive kind, rename, or scope. | ELX-02 | Planned | Nested-module aliases do not leak; `alias X, as: Y` and imported names retain their lexical owner. |
| ELX-04 | `extract_calls.c`, `extract_unified.c` | Extract Elixir call shape sufficient for resolution: caller QN, local versus qualified form, receiver/module text, argument count, and literal `apply/3` operands. Do not treat declaration/directive macros as ordinary runtime calls. | ELX-02, ELX-03 | Partial — direct calls only | The resolver receives enough information to distinguish `run/1`, `Worker.run/1`, and `apply(Worker, :run, [x])`. |
| ELX-05 | `internal/cbm/lsp/elixir_lsp.[ch]`, `lsp_all.c`, `cbm.c` | Add the in-process per-file resolver and `CBM_LANG_ELIXIR` dispatch. Emit `CBMResolvedCall` only for exact same-module, qualified, alias, unique import/require, delegate, and literal-`apply` targets. | ELX-02–04 | Partial — direct same-file | Every emitted resolution has a module, function, arity, strategy, and confidence at or above the existing pipeline floor. |
| ELX-06 | `src/pipeline/pass_lsp_cross.[ch]`, `pass_parallel.c` | Add Elixir to the project-wide definition registry and cross-file resolver dispatch. Filter definitions by lexical module/directive evidence; retain parallel and sequential pipeline parity. | ELX-05 | Planned | An alias or import targeting another file resolves identically in sequential and parallel indexes. |
| ELX-07 | `src/pipeline/pass_calls.c`, `pass_parallel.c`, shared call model in `cbm.h` | Introduce a resolver-only policy for Elixir calls. A resolver miss must not fall through to generic `unique_name` or suffix matching. The policy signal belongs on the extracted call, not in a global language heuristic, so non-Elixir behavior remains unchanged. | ELX-04, ELX-05 | Implemented | A variable-selected `apply/3`, ambiguous local call, and bare helper name produce no `CALLS` edge. |
| ELX-08 | `cbm.h`, extraction/resolution output, MCP/query serialization | Preserve an observable unresolved-call record for dynamic dispatch: source location, caller identity, reason, and safe literal hints. Current `CBMResolvedCall` entries without a callee are discarded by pipeline merge/indexing, so a distinct record or explicit diagnostics path is required. | ELX-04, ELX-07 | Planned | `apply(dispatch_mod, :resume, args)` is queryable as unresolved evidence and cannot be confused with a resolved edge. |
| ELX-09 | `extract_defs.c`, resolver; Phoenix fixtures | Add construct-specific facts only after core call resolution: routes, Channels, PubSub, Oban, and selected `use`/macro forms. These are facts/dependencies, not synthetic handler `CALLS` edges. | ELX-05–08 | Planned | Macro fixtures emit only documented facts; unsupported expansion remains explicit unresolved evidence. |
| ELX-10 | artifact/incremental pipeline; `artifact.[ch]`; integration tests | Prove identity migration is safe for full and incremental reindexing. A QN format change can leave stale file-derived nodes if cleanup is insufficient. If the probe finds stale identities, add extraction-generation metadata and force/recommend a safe full reindex; do not bump artifact schema without a format incompatibility. | ELX-02 | Planned | Reindexing after an Elixir source edit leaves no old QN/edge and artifact import behavior is deterministic. |
| ELX-11 | `Makefile.cbm`, `tests/test_elixir_lsp.c`, pipeline/integration tests | Register the Elixir resolver suite and add corpus tests for AEGIS approval/resume and an ignore profile for generated browser assets. | ELX-01–10 | Planned | Test target includes Elixir; the AEGIS probe has zero false edges and recorded precision/recall by construct. |

## Required data contracts

| Contract | Current limitation | Required contract |
|---|---|---|
| Definition identity | `CBMDefinition` has `param_count`, but Elixir QNs are file-derived and no arity property is persisted. | Use lexical module plus function plus arity as the stable Elixir QN; persist arity for inspection and joins. |
| Lexical directives | `CBMImport` stores only local name and module path. | New Elixir-only directive data retains kind, target, local spelling, and module scope. |
| Call resolution policy | Generic pipeline resolution runs after an LSP miss. | `CBMCall` carries a resolver-only/no-weak-fallback policy for Elixir forms. |
| Dynamic evidence | Resolver outputs without both caller and callee are ignored during pipeline merge. | Separate unresolved-call collection or diagnostics contract with location and reason. |
| Cross-file lookup | Existing cross-LSP registry has no Elixir route. | Elixir registry indexes exact module/function/arity definitions, not bare final names. |

## Integration order

1. Establish ELX-01 fixtures and snapshot the current incorrect behavior.
2. Deliver ELX-02 identity and ELX-10 full/incremental cleanup probe together. No call resolver precedes stable identity.
3. Deliver ELX-03 and ELX-04 AST records, including resolver-only call policy.
4. Deliver ELX-05 direct resolver and ELX-07 no-fallback guard in the same change set. A resolver without the guard would retain false edges.
5. Deliver ELX-06 cross-file registry, then ELX-08 dynamic evidence.
6. Add Phoenix facts (ELX-09) only when each construct has a non-fabricated fact contract.
7. Complete ELX-11 corpus/benchmark evidence and publish the generated-asset ignore profile.

## Validation ledger

| Scenario | Expected result | Required layer |
|---|---|---|
| `defmodule A; def run(x)` and `A.run(x)` | One exact `CALLS` edge to `A.run/1`. | Per-file resolver |
| `alias A.B, as: B`; `B.run(x)` | Exact edge to `A.B.run/1`. | Directive scope + cross-file |
| `import A.B`; `run(x)` with one imported target | Exact edge. | Directive scope + cross-file |
| Two imported/local `run/1` candidates | No edge; ambiguity evidence. | Resolver-only guard |
| `apply(A.B, :run, [x])` | Exact literal-apply edge. | Per-file resolver |
| `apply(module, :run, args)` or `Application.get_env` dispatch | No edge; unresolved evidence with source location. | Resolver-only guard + diagnostics |
| Production and test both define `resume/2` | No cross-file short-name match. | Identity + integration |
| Multi-clause `run/1` | One logical target, stable after reindex. | Definitions + incremental |
| Router/Channel/Oban macro | Explicit supported fact or unresolved macro record; never a fabricated handler edge. | Phoenix extraction |
| AEGIS with generated static assets ignored | Approval-resume trace has no asset contamination or test-helper target. | Corpus benchmark |

## Risk controls

| Risk | Control |
|---|---|
| Generic registry hides resolver mistakes with plausible bare-name edges. | ELX-07 is merge-coupled to ELX-05; its negative fixtures are blocking. |
| Lexical aliases/imports are modeled as file-global. | Directive records carry owning module; fixture nesting is mandatory. |
| Macro/runtime semantics become falsely authoritative. | No `mix`, ElixirLS, macro expansion, or runtime evaluation in the indexer; emit unresolved evidence instead. |
| QN migration leaves stale nodes in artifact or incremental stores. | ELX-10 probes full reindex, edit/reindex, deletion, and artifact import before adopting the new identity. |
| Cross-file implementation diverges under parallel indexing. | Require sequential/parallel edge-set equality in ELX-06 tests. |
| Generated JavaScript overwhelms navigation traces. | Ship an opt-in documented ignore profile and test the AEGIS corpus both with and without it. |

## Definition of done

The component is ready when ELX-01 through ELX-11 are complete, the validation ledger passes in both pipeline modes, and the AEGIS approval-resume probe reports only source-proven targets. ElixirLS remains a separately operated MCP/verifier; it is not a CBM indexing dependency.
