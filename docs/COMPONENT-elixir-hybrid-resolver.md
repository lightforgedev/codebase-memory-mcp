# COMPONENT: Elixir Hybrid Resolver — Conservative Static Semantics

| Field | Value |
|---|---|
| Owner | AEGIS Engineering |
| Audience | codebase-memory maintainers; AEGIS coding agents |
| Last reviewed | 2026-07-28 |
| Review cadence | Before implementation; after each supported Elixir construct |
| Canon status | draft |
| Related pointers | `internal/cbm/extract_defs.c`; `internal/cbm/cbm.c`; `internal/cbm/lsp_all.c`; `src/pipeline/lsp_resolve.h`; [ElixirLS](https://github.com/elixir-lsp/elixir-ls) |

CBM should add an in-process Elixir Hybrid Resolver for statically provable calls. It must not start ElixirLS, compile a target project, evaluate macros, or turn dynamic dispatch into authoritative `CALLS` edges.

## Product gate

| Field | Decision |
|---|---|
| Requirement | Resolve Elixir module/function identities and direct calls precisely enough for agent navigation and bounded impact discovery. |
| Intent | Extend CBM's existing tree-sitter graph with confidence-tagged Elixir call resolution. |
| Why | Bare-name resolution produced unrelated edges in the AEGIS approval-resume path and selected a test helper over the production function. |
| User / buyer | Coding agents and engineers navigating Phoenix/OTP systems. |
| Trust boundary | Static source analysis may report only facts proven from source. Runtime configuration, macro expansion, and process state remain unresolved evidence. |
| Acceptance bar | Production-safe navigation: no false `CALLS` edge in the fixture suite; unresolved dynamic paths are explicit; no new runtime dependency. |

## Grounding

| Existing seam | Evidence | Consequence |
|---|---|---|
| Elixir parsing | `.ex` and `.exs` map to `CBM_LANG_ELIXIR`. | No grammar dependency is needed. |
| Structural extraction | `extract_elixir_func_def` handles `def`, `defp`, and `defmacro`. | Repair identity before resolving calls. |
| Resolver extension point | `cbm.c` invokes per-language `cbm_run_*_lsp` functions after extraction. | Add `cbm_run_elixir_lsp`. |
| Build inclusion | `lsp_all.c` includes all resolver C sources. | Add `lsp/elixir_lsp.c`; preserve the static binary. |
| Edge contract | `CBMResolvedCall` is admitted by `src/pipeline/lsp_resolve.h` only above its confidence floor. | Resolver output can override weak textual matching without a pipeline rewrite. |

Current Elixir function identities are file-derived and omit arity. That cannot distinguish `foo/1` from `foo/2` or safely join calls in nested modules. This repair is a prerequisite, not resolver polish.

## Decision

| Area | Rule |
|---|---|
| Default substrate | Native C resolver using the existing tree-sitter AST and `CBMResolvedCall` contract. |
| Function identity | `Project.Module.function/arity`; preserve source file and visibility as properties. |
| Module scope | Track lexical `defmodule` nesting and per-scope `alias`, `import`, and `require`. |
| Direct calls | Emit `CALLS` only when the target module, function, and arity resolve uniquely. |
| Dynamic calls | Do not emit `CALLS`; preserve a typed unresolved record with source location and reason. |
| Macro calls | Treat `use`, arbitrary macros, and generated functions as unresolved unless a construct-specific rule proves a target. |
| External ElixirLS | Optional verifier/adapter only; never auto-started by CBM indexing. |

## Resolver contract

| Source form | Result | Strategy | Confidence |
|---|---|---|---|
| `local(arg)` | Same lexical module `local/1` | `elixir_same_module` | 0.95 |
| `Accounts.get_user(id)` | Exact module-qualified target | `elixir_qualified` | 0.98 |
| `alias Aegis.Accounts, as: Accounts` then `Accounts.get_user(id)` | Alias target | `elixir_alias` | 0.98 |
| `import Aegis.Helpers` then `slug(value)` | Unique imported target | `elixir_import` | 0.95 |
| `defdelegate run(x), to: Worker` | Delegated target | `elixir_delegate` | 0.98 |
| `apply(Aegis.Dispatch, :resume, [id])` | Literal module/function/arity target | `elixir_literal_apply` | 0.98 |
| `apply(dispatch_mod, :resume, args)` | `UNRESOLVED_DYNAMIC_CALL`; include literals/defaults as hints only | `elixir_dynamic_apply` | 0.00 |
| `use Phoenix.Router` / route macros | Module dependency or route fact; no fabricated handler call | `elixir_macro` | 0.00 |

`Application.get_env/3` defaults are runtime fallback values, not proof that a configured module will receive a call. They may appear in an unresolved-call hint but must not create a `CALLS` edge.

## Module shape

```text
internal/cbm/lsp/elixir_lsp.h       cbm_run_elixir_lsp declaration
internal/cbm/lsp/elixir_lsp.c       scope table, alias/import map, direct-call resolver
internal/cbm/lsp_all.c              compilation-unit include
internal/cbm/cbm.c                  CBM_LANG_ELIXIR dispatch
internal/cbm/extract_defs.c         module-aware function identity + arity
internal/cbm/extract_unified.c      enclosing Module.function/arity scope
tests/test_elixir_lsp.c             positive, ambiguity, and no-false-edge fixtures
```

The resolver must consume the AST and extracted declarations only. It must not call `mix`, `elixir`, `Code.eval_*`, `Macro.expand`, or network tooling.

## Delivery slices

| Slice | Deliverable | Exit gate |
|---|---|---|
| E0: identity | Module nesting, `name/arity`, multi-clause definitions, `defp`, and `defmacro` fixtures. | Production `Dispatch.resume_session_with_response/2` is indexed as exactly one node; same-named test helper is distinct. |
| E1: direct resolution | Local, qualified, alias, import, require, and delegate resolution. | Every asserted `CALLS` edge has an exact expected target; ambiguity emits no edge. |
| E2: dynamic evidence | Literal `apply/3` resolution; unresolved dynamic-call records. | Config-selected module and arbitrary `apply/3` create no authoritative call edge. |
| E3: Phoenix facts | Route, Channel, PubSub, and Oban construct-specific extraction. | Macro fixtures return explicit facts without inferring an unsupported handler/call path. |
| E4: corpus evidence | AEGIS fixture corpus plus generated-asset ignore profile. | Zero false edges in the approval-resume probe; direct-call precision and recall are recorded by construct. |

## External ElixirLS boundary

| Option | Fit | Decision |
|---|---|---|
| Native resolver | Fast, static, zero-runtime-dependency, usable on untrusted repositories. | Default. |
| ElixirLS as a direct MCP server | Rich environment, definition, implementation, and dependency queries. | AEGIS may opt in separately. |
| ElixirLS spawned by CBM | Requires compatible Elixir/OTP and project compilation; writes project analysis state. | Reject as default indexing behavior. |

ElixirLS documents `mix compile`-based analysis and optional Dialyzer state. Its MCP server is separately enabled and has its own lifecycle. See [ElixirLS MCP and build documentation](https://github.com/elixir-lsp/elixir-ls#automatic-builds-and-error-reporting).

## Validation matrix

| Case | Required assertion |
|---|---|
| Duplicate function names in production and test files | Qualified target is selected only with module/arity proof. |
| Multiple clauses of one function | One logical `Module.function/arity` identity; all call sites join it. |
| Nested modules and aliases | Resolution stays within lexical scope. |
| `apply/3` literal versus variable module | Literal resolves; variable emits unresolved evidence only. |
| `Application.get_env/3` module override | No authoritative edge to the fallback module. |
| Phoenix `use` and route macros | Route/module facts exist; unsupported macro expansion is explicit. |
| Generated browser assets | Ignore profile prevents asset calls from contaminating Elixir traces. |
