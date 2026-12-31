// Copyright (c) 2026 QuanuX
// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include <arrow/record_batch.h>
#include <arrow/type.h>
#include <hivedb/records.hpp>

#include <functional>
#include <memory>
#include <span>
#include <vector>

namespace hivedb::columnar {

// Schemas use raw integer nanoseconds. Names, order and types are exact. Input
// nullability declarations can vary, but only a record's exchange_ns may be null.
[[nodiscard]] std::shared_ptr<arrow::Schema> tick_schema();
[[nodiscard]] std::shared_ptr<arrow::Schema> record_schema();
void validate_tick_schema(const arrow::Schema &schema);
void validate_record_schema(const arrow::Schema &schema);

// These conversions own their results. A slice may begin at any nonzero sequence.
// Importers must check continuity across batches and identity across captures.
[[nodiscard]] std::shared_ptr<arrow::RecordBatch> to_arrow(std::span<const Row> rows);
[[nodiscard]] std::vector<Row> from_arrow(const arrow::RecordBatch &batch);

using BatchVisitor = std::function<void(std::shared_ptr<arrow::RecordBatch>)>;

// Emit bounded, independent CPU batches in arrival order. Record byte limits
// include the native batch and record headers. An empty snapshot emits no batch.
void for_each_batch(const Snapshot &snapshot, const BatchVisitor &visit,
                    std::size_t batch_rows = max_batch_rows);
void for_each_batch(const RecordSnapshot &snapshot, const BatchVisitor &visit,
                    std::size_t batch_rows = max_batch_rows,
                    std::size_t batch_bytes = max_record_batch_bytes);

// Validate the whole batch before invoking the visitor. Payloads borrow Arrow
// buffers and must not be used past the lifetime of the unchanged batch.
void for_each_record(const arrow::RecordBatch &batch, const RecordSnapshot::Visitor &visit);

// Single-consumer pull API for Arrow C Stream. The reader retains its source.
[[nodiscard]] std::shared_ptr<arrow::RecordBatchReader>
tick_reader(std::shared_ptr<const Snapshot> snapshot, std::size_t batch_rows = max_batch_rows);

} // namespace hivedb::columnar
