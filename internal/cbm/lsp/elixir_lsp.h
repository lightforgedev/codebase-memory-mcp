#ifndef CBM_LSP_ELIXIR_LSP_H
#define CBM_LSP_ELIXIR_LSP_H

#include "../cbm.h"

/* Native, source-only Elixir resolver. It consumes the lexical module/arity
 * identities extracted into result->defs and emits only exact per-file calls.
 * Cross-file aliases/imports deliberately remain unresolved until their scoped
 * directive model exists; generic fallback is disabled for Elixir calls. */
void cbm_run_elixir_lsp(CBMArena *arena, CBMFileResult *result, const char *source,
                        int source_len, TSNode root);

#endif /* CBM_LSP_ELIXIR_LSP_H */
