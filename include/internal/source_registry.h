/* ********************************************************************** *
 * Copyright (c) 2026 Quantum Override. All rights reserved.              *
 *                                                                        *
 * This software is proprietary and confidential. Unauthorized copying,   *
 * distribution, modification, or use of this software, via any medium,   *
 * is strictly prohibited without express written permission from the     *
 * copyright holder.                                                      *
 *                                                                        *
 * SPDX-License-Identifier: Proprietary                                   *
 * ---------------------------------------------------------------------- *
 * internal/source_registry.h - Per-context identity -> document registry  *
 * ---------------------------------------------------------------------- *
 * Author: BadKraft                                                       *
 * Created: 2026-08-14                                                    *
 * File: include/internal/source_registry.h                               *
 * ---------------------------------------------------------------------- *
 * Description:                                                           *
 * This header defines the per-context registry mapping a document's      *
 * identity (its file's st_dev/st_ino, or its own address for a buffer)   *
 * to the module_document, and setting each source's owner back-pointer,  *
 * so any code with a source can recover its document and context.        *
 * ********************************************************************** */
#pragma once

#include "types.h"
#include "errors.h"
// ----------------
#include <sigma/types.h>

/* ---------------------------------------------------------------------- *
 * Source registry interface
 * ----------------------------------------------------------------------
 * Context-scoped (BR-2610-anvl-registry-001). Each module_context owns an identity -> document map
 * (ctx->sources) that shares a document reached twice within ONE load's include graph; independent
 * loads have independent contexts and never see each other. A document's identity is the file it was
 * read from, (st_dev, st_ino), or its own address when it has no file (a buffer); equal bytes are
 * never identity (BR-2611-anvl-include-002). There is no process-global state: a source
 * reaches its document through anvl_source_t::owner, which `add` sets and `remove` clears.
 * ---------------------------------------------------------------------- */
typedef struct anvl_source_registry_i {
   /**
    * @brief Register a document in `ctx` under its identity and make it its source's owner.
    * @param ctx The context whose include graph the document belongs to.
    * @param doc The document to register. Must have a loaded source with a non-zero hash.
    * @param[out] out_err_code ANVL_ERR_SOURCE_ALREADY_LOADED if `ctx` already holds a document
    * for the same file, or this very document, or another code.
    * @return `ANVL_RES_OK` on success; otherwise `ANVL_RES_ERR`.
    */
   anvl_result (*add)(module_context ctx, module_document doc, anvl_err_code *out_err_code);
   /**
    * @brief Unregister `doc` from `ctx` and clear its source's owner.
    * @details Silently no-ops if `doc` is not the document registered under its identity.
    */
   void (*remove)(module_context ctx, module_document doc);
   /**
    * @brief Look up the document of `ctx` that was read from the file (st_dev, st_ino). NULL if none, or if
    * `ino` is 0 (no file identity).
    */
   module_document (*find)(module_context ctx, uint64_t dev, uint64_t ino);
   /**
    * @brief The number of documents registered in `ctx`.
    */
   usize (*count)(module_context ctx);
   /**
    * @brief Unregister every document of `ctx` (does not dispose them) and clear their owners.
    */
   void (*clear)(module_context ctx);
   /**
    * @brief Create (`init`) or dispose (`release`) ctx's map. Called by the context's own
    * lifecycle; `release` runs after the context's documents are disposed and touches nothing
    * else.
    */
   bool (*init)(module_context ctx);
   void (*release)(module_context ctx);
} anvl_source_registry_i;
extern const anvl_source_registry_i Registry;
