/* elixir_lsp.c — conservative native Elixir call resolver.
 *
 * Elixir's alias/import environment is lexical and macros can generate calls.
 * This first resolver therefore proves only direct same-module and explicit
 * module-qualified calls to definitions already present in the same file.
 * It never evaluates code or guesses through a short-name match. */
#include "elixir_lsp.h"

#include <stdio.h>
#include <string.h>

#define ELIXIR_DIRECT_CONFIDENCE 0.98f

static const char *elixir_caller_module(const char *caller_qn) {
    return caller_qn ? strrchr(caller_qn, '.') : NULL;
}

static bool elixir_qn_has_suffix(const char *qn, const char *suffix) {
    if (!qn || !suffix) {
        return false;
    }
    size_t qn_len = strlen(qn);
    size_t suffix_len = strlen(suffix);
    return qn_len >= suffix_len && strcmp(qn + qn_len - suffix_len, suffix) == 0;
}

static const CBMDefinition *elixir_find_target(const CBMFileResult *result, const CBMCall *call,
                                               const char **out_strategy) {
    if (!result || !call || !call->callee_name || !call->enclosing_func_qn ||
        strcmp(call->callee_name, "apply") == 0) {
        return NULL; /* literal apply needs AST operand inspection; stay fail-closed. */
    }

    const char *last_dot = strrchr(call->callee_name, '.');
    const char *name = last_dot ? last_dot + 1 : call->callee_name;
    const char *caller_dot = elixir_caller_module(call->enclosing_func_qn);
    size_t caller_module_len = caller_dot ? (size_t)(caller_dot - call->enclosing_func_qn) : 0;
    const CBMDefinition *candidate = NULL;

    for (int i = 0; i < result->defs.count; i++) {
        const CBMDefinition *def = &result->defs.items[i];
        if (!def->label || strcmp(def->label, "Function") != 0 || !def->name ||
            !def->qualified_name || strcmp(def->name, name) != 0 ||
            def->param_count != call->arg_count) {
            continue;
        }

        bool proven = false;
        const char *strategy = NULL;
        if (!last_dot) {
            proven = caller_dot && def->parent_class && strlen(def->parent_class) == caller_module_len &&
                     strncmp(def->parent_class, call->enclosing_func_qn, caller_module_len) == 0;
            strategy = "elixir_same_module";
        } else {
            char expected_suffix[512];
            int sn = snprintf(expected_suffix, sizeof(expected_suffix), ".%s/%d", call->callee_name,
                              call->arg_count);
            proven = sn > 0 && sn < (int)sizeof(expected_suffix) &&
                     elixir_qn_has_suffix(def->qualified_name, expected_suffix);
            strategy = "elixir_qualified";
        }
        if (!proven) {
            continue;
        }
        if (candidate) {
            return NULL; /* never select a target from an ambiguous source form */
        }
        candidate = def;
        if (out_strategy) {
            *out_strategy = strategy;
        }
    }
    return candidate;
}

void cbm_run_elixir_lsp(CBMArena *arena, CBMFileResult *result, const char *source,
                        int source_len, TSNode root) {
    (void)source;
    (void)source_len;
    (void)root;
    if (!arena || !result) {
        return;
    }
    for (int i = 0; i < result->calls.count; i++) {
        const CBMCall *call = &result->calls.items[i];
        if (!call->resolver_only || !call->enclosing_func_qn) {
            continue;
        }
        const char *strategy = NULL;
        const CBMDefinition *target = elixir_find_target(result, call, &strategy);
        if (!target) {
            continue;
        }
        CBMResolvedCall rc = {
            .caller_qn = call->enclosing_func_qn,
            .callee_qn = target->qualified_name,
            .strategy = strategy,
            .confidence = ELIXIR_DIRECT_CONFIDENCE,
        };
        cbm_resolvedcall_push(&result->resolved_calls, arena, rc);
    }
}
