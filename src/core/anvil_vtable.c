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
 * anvil_vtable.c - Public ABI implementation: vtable convenience layer   *
 * ---------------------------------------------------------------------- *
 * Description:                                                          *
 * Every field points directly at its anvil_flat.c counterpart — verified *
 * by pointer identity in test/unit/test_anvil_vtable.c, not just         *
 * matching behavior. See notes/public-api.md.                           *
 * ********************************************************************** */

#include "anvil_flat.h"
#include "anvil_vtable.h"

const anvil_i Anvil = {
   .load = anvil_load,
   .load_buffer = anvil_load_buffer,
   .dispose = anvil_dispose,
   .has_errors = anvil_has_errors,
   .get_error = anvil_get_error,
   .get_version = anvil_get_version,
   .parse_value_fragment = anvil_parse_value_fragment,
   .is_script_enabled = anvil_is_script_enabled,
   .load_ex = anvil_load_ex,
   .load_buffer_ex = anvil_load_buffer_ex,
   .get_abi_level = anvil_get_abi_level,
   .get_abi_level_min = anvil_get_abi_level_min,
   .folder_reader_new = anvil_folder_reader_new,
   .folder_reader_read = anvil_folder_reader_read,
   .folder_reader_dispose = anvil_folder_reader_dispose,
};

const anvil_statement_i Statement = {
   .get_value = anvil_statement_get_value,
   .get_name = anvil_statement_get_name,
   .get_attribute_count = anvil_statement_get_attribute_count,
   .get_attribute = anvil_statement_get_attribute,
   .find_attribute = anvil_statement_find_attribute,
   .get_span = anvil_statement_get_span,
   .get_position = anvil_statement_get_position,
   .get_source = anvil_statement_get_source,
   .get_attribute_from = anvil_statement_get_attribute_from,
   .get_form = anvil_statement_get_form,
   .get_base = anvil_statement_get_base,
   .get_base_span = anvil_statement_get_base_span,
   .get_base_position = anvil_statement_get_base_position,
};

const anvil_document_i Document = {
   .get_attribute_count = anvil_document_get_attribute_count,
   .get_attribute = anvil_document_get_attribute,
   .find_attribute = anvil_document_find_attribute,
   .find_statement = anvil_document_find_statement,
   .get_fragment_value = anvil_document_get_fragment_value,
   .get_statements = anvil_document_get_statements,
   .get_includes = anvil_document_get_includes,
   .get_error = anvil_document_get_error,
   .get_path = anvil_document_get_path,
};

const anvil_statement_iterator_i StatementIterator = {
   .next = anvil_statement_iterator_next,
   .dispose = anvil_statement_iterator_dispose,
};

const anvil_document_iterator_i DocumentIterator = {
   .next = anvil_document_iterator_next,
   .dispose = anvil_document_iterator_dispose,
};

const anvil_attribute_i Attribute = {
   .get_key = anvil_attribute_get_key,
   .get_value = anvil_attribute_get_value,
   .get_value_handle = anvil_attribute_get_value_handle,
   .get_span = anvil_attribute_get_span,
   .get_position = anvil_attribute_get_position,
   .get_source = anvil_attribute_get_source,
};

const anvil_error_i Error = {
   .get_category = anvil_error_get_category,
   .get_message = anvil_error_get_message,
   .get_line = anvil_error_get_line,
   .get_column = anvil_error_get_column,
   .get_source = anvil_error_get_source,
   .get_code = anvil_error_get_code,
   .get_name = anvil_error_get_name,
};

const anvil_value_i Value = {
   .get_type = anvil_value_get_type,
   .get_text = anvil_value_get_text,
   .get_count = anvil_value_get_count,
   .get_element = anvil_value_get_element,
   .get_statement = anvil_value_get_statement,
   .find_statement = anvil_value_find_statement,
   .get_numeric = anvil_value_get_numeric,
   .get_bytes = anvil_value_get_bytes,
   .get_blob_tag = anvil_value_get_blob_tag,
   .same_as = anvil_value_same_as,
   .get_id = anvil_value_get_id,
   .get_span = anvil_value_get_span,
   .get_position = anvil_value_get_position,
   .get_source = anvil_value_get_source,
   .get_target_position = anvil_value_get_target_position,
   .get_target_source = anvil_value_get_target_source,
};
