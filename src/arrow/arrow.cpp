// Copyright (c) 2026 QuanuX
// SPDX-License-Identifier: AGPL-3.0-only
#include <hivedb/arrow.hpp>
#include <hivedb/fix.hpp>

#include <arrow/array.h>
#include <arrow/builder.h>

#include <algorithm>
#include <utility>

namespace hivedb::columnar {
namespace {
using Batch = std::shared_ptr<arrow::RecordBatch>;

void require(bool ok, const char *message) {
  if (!ok)
    throw Error(Errc::invalid_input, message);
}

void check(const arrow::Status &status) {
  if (!status.ok()) {
    const auto code =
        status.IsOutOfMemory() || status.IsCapacityError() ? Errc::capacity : Errc::invalid_input;
    throw Error(code, status.ToString());
  }
}

std::shared_ptr<arrow::Array> finish(arrow::ArrayBuilder &builder) {
  std::shared_ptr<arrow::Array> result;
  check(builder.Finish(&result));
  return result;
}

void check_sequence(std::uint64_t previous, std::uint64_t current) {
  require(current && (!previous || current == previous + 1),
          "arrival_seq must be positive and contiguous");
}

void validate_schema(const arrow::Schema &schema, const arrow::Schema &expected) {
  require(schema.is_native_endian(), "expected native-endian Arrow arrays");
  require(schema.num_fields() == expected.num_fields(), "unexpected Arrow column count");
  for (int i = 0; i < expected.num_fields(); ++i) {
    const auto &field = schema.field(i);
    const auto &wanted = expected.field(i);
    if (!field || field->name() != wanted->name() || !field->type() ||
        !field->type()->Equals(*wanted->type()))
      throw Error(Errc::invalid_input, "expected Arrow column " + wanted->ToString());
  }
}

void validate(const arrow::RecordBatch &batch, const arrow::Schema &expected) {
  require(batch.schema() && batch.num_rows() >= 0, "invalid Arrow record batch");
  validate_schema(*batch.schema(), expected);
  require(batch.columns().size() == static_cast<std::size_t>(expected.num_fields()),
          "unexpected Arrow array count");
  for (const auto &column : batch.columns()) {
    require(column && column->data(), "missing Arrow array");
    for (const auto &buffer : column->data()->buffers)
      if (buffer && !buffer->is_cpu())
        throw Error(Errc::unsupported_feature, "expected CPU-accessible Arrow buffers");
  }
  check(batch.ValidateFull());
  for (int i = 0; i < expected.num_fields(); ++i)
    if (!expected.field(i)->nullable() && batch.column(i)->null_count())
      throw Error(Errc::invalid_input, "unexpected null in " + expected.field(i)->name());
}

void validate_export(const Snapshot &snapshot, std::size_t batch_rows) {
  require(batch_rows && batch_rows <= max_batch_rows, "invalid Arrow export batch size");
  if (snapshot.degraded())
    throw Error(Errc::corrupt, "cannot export a degraded snapshot");
}

// The reader owns its source until release. Each emitted batch owns its buffers
// independently, including when a C Stream consumer retains one after Close().
class TickReader final : public arrow::RecordBatchReader {
public:
  TickReader(std::shared_ptr<const Snapshot> snapshot, std::size_t batch_rows)
      : snapshot_(std::move(snapshot)), batch_rows_(batch_rows) {}
  std::shared_ptr<arrow::Schema> schema() const override { return tick_schema(); }

  arrow::Status ReadNext(Batch *out) override {
    if (!out)
      return arrow::Status::Invalid("missing Arrow output");
    out->reset();
    if (!snapshot_ || offset_ == snapshot_->rows().size())
      return arrow::Status::OK();
    const auto tail = snapshot_->rows().subspan(offset_);
    const auto count = std::min(batch_rows_, tail.size());
    try {
      *out = to_arrow(tail.first(count));
      offset_ += count;
      return arrow::Status::OK();
    } catch (const Error &error) {
      if (error.code() == Errc::capacity)
        return arrow::Status::CapacityError(error.what());
      return arrow::Status::Invalid(error.what());
    } catch (const std::bad_alloc &) {
      return arrow::Status::OutOfMemory("HiveDB Arrow batch allocation failed");
    } catch (const std::exception &error) {
      return arrow::Status::UnknownError(error.what());
    }
  }
  arrow::Status Close() override {
    snapshot_.reset();
    return arrow::Status::OK();
  }

private:
  std::shared_ptr<const Snapshot> snapshot_;
  std::size_t batch_rows_;
  std::size_t offset_{};
};
} // namespace

std::shared_ptr<arrow::Schema> tick_schema() {
  static const auto schema = arrow::schema({arrow::field("arrival_seq", arrow::uint64(), false),
                                            arrow::field("ingress_ns", arrow::int64(), false),
                                            arrow::field("exchange_ns", arrow::int64(), false),
                                            arrow::field("value", arrow::int64(), false)});
  return schema;
}

std::shared_ptr<arrow::Schema> record_schema() {
  static const auto schema = arrow::schema({arrow::field("arrival_seq", arrow::uint64(), false),
                                            arrow::field("kind", arrow::uint8(), false),
                                            arrow::field("ingress_ns", arrow::int64(), false),
                                            arrow::field("exchange_ns", arrow::int64(), true),
                                            arrow::field("payload", arrow::binary(), false)});
  return schema;
}

void validate_tick_schema(const arrow::Schema &schema) { validate_schema(schema, *tick_schema()); }

void validate_record_schema(const arrow::Schema &schema) {
  validate_schema(schema, *record_schema());
}

Batch to_arrow(std::span<const Row> rows) {
  arrow::UInt64Builder seq;
  arrow::Int64Builder ingress, exchange, value;
  const auto size = static_cast<std::int64_t>(rows.size());
  check(seq.Reserve(size));
  check(ingress.Reserve(size));
  check(exchange.Reserve(size));
  check(value.Reserve(size));
  std::uint64_t previous = 0;
  for (const auto &row : rows) {
    check_sequence(previous, row.arrival_seq);
    previous = row.arrival_seq;
    // Exactly size slots were reserved in each builder above.
    seq.UnsafeAppend(row.arrival_seq);
    ingress.UnsafeAppend(row.ingress_ns);
    exchange.UnsafeAppend(row.exchange_ns);
    value.UnsafeAppend(row.value);
  }
  return arrow::RecordBatch::Make(tick_schema(), size,
                                  {finish(seq), finish(ingress), finish(exchange), finish(value)});
}

std::vector<Row> from_arrow(const arrow::RecordBatch &batch) {
  validate(batch, *tick_schema());
  const auto &seq = static_cast<const arrow::UInt64Array &>(*batch.column(0));
  const auto &ingress = static_cast<const arrow::Int64Array &>(*batch.column(1));
  const auto &exchange = static_cast<const arrow::Int64Array &>(*batch.column(2));
  const auto &value = static_cast<const arrow::Int64Array &>(*batch.column(3));
  std::vector<Row> rows;
  rows.reserve(static_cast<std::size_t>(batch.num_rows()));
  for (std::int64_t i = 0; i < batch.num_rows(); ++i) {
    check_sequence(i ? seq.Value(i - 1) : 0, seq.Value(i));
    rows.push_back({seq.Value(i), ingress.Value(i), exchange.Value(i), value.Value(i)});
  }
  return rows;
}

void for_each_batch(const Snapshot &snapshot, const BatchVisitor &visit, std::size_t batch_rows) {
  require(bool(visit), "missing Arrow batch visitor");
  validate_export(snapshot, batch_rows);
  auto rows = snapshot.rows();
  while (!rows.empty()) {
    const auto count = std::min(batch_rows, rows.size());
    visit(to_arrow(rows.first(count)));
    rows = rows.subspan(count);
  }
}

std::shared_ptr<arrow::RecordBatchReader> tick_reader(std::shared_ptr<const Snapshot> snapshot,
                                                      std::size_t batch_rows) {
  require(bool(snapshot), "missing tick snapshot");
  validate_export(*snapshot, batch_rows);
  return std::make_shared<TickReader>(std::move(snapshot), batch_rows);
}

void for_each_batch(const RecordSnapshot &snapshot, const BatchVisitor &visit,
                    std::size_t batch_rows, std::size_t batch_bytes) {
  constexpr std::size_t header = 24, record_header = 32;
  static_assert(max_record_payload_bytes + header + record_header == max_record_batch_bytes);
  require(bool(visit), "missing Arrow batch visitor");
  validate_export(snapshot.manifest(), batch_rows);
  require(batch_bytes >= header + record_header && batch_bytes <= max_record_batch_bytes,
          "invalid Arrow record byte limit");

  arrow::UInt64Builder seq;
  arrow::UInt8Builder kind;
  arrow::Int64Builder ingress, exchange;
  arrow::BinaryBuilder payload;
  std::size_t bytes = header;
  auto flush = [&] {
    const auto size = seq.length();
    if (size)
      visit(arrow::RecordBatch::Make(
          record_schema(), size,
          {finish(seq), finish(kind), finish(ingress), finish(exchange), finish(payload)}));
    bytes = header;
  };
  snapshot.scan([&](std::uint64_t id, const Record &record) {
    const auto needed = record_header + record.payload.size();
    if (needed > batch_bytes - header)
      throw Error(Errc::capacity, "record exceeds export byte limit");
    if (static_cast<std::size_t>(seq.length()) == batch_rows || needed > batch_bytes - bytes)
      flush();
    check(seq.Append(id));
    check(kind.Append(static_cast<std::uint8_t>(record.kind)));
    check(ingress.Append(record.ingress_ns));
    check(record.exchange_ns ? exchange.Append(*record.exchange_ns) : exchange.AppendNull());
    check(payload.Append(record.payload));
    bytes += needed;
  });
  flush();
}

void for_each_record(const arrow::RecordBatch &batch, const RecordSnapshot::Visitor &visit) {
  require(bool(visit), "missing Arrow record visitor");
  validate(batch, *record_schema());
  const auto &seq = static_cast<const arrow::UInt64Array &>(*batch.column(0));
  const auto &kind = static_cast<const arrow::UInt8Array &>(*batch.column(1));
  const auto &ingress = static_cast<const arrow::Int64Array &>(*batch.column(2));
  const auto &exchange = static_cast<const arrow::Int64Array &>(*batch.column(3));
  const auto &payload = static_cast<const arrow::BinaryArray &>(*batch.column(4));
  std::vector<Record> records;
  records.reserve(static_cast<std::size_t>(batch.num_rows()));
  for (std::int64_t i = 0; i < batch.num_rows(); ++i) {
    check_sequence(i ? seq.Value(i - 1) : 0, seq.Value(i));
    Record record{static_cast<RecordKind>(kind.Value(i)), ingress.Value(i), std::nullopt,
                  payload.GetView(i)};
    if (exchange.IsValid(i))
      record.exchange_ns = exchange.Value(i);
    if (record.payload.size() > max_record_payload_bytes)
      throw Error(Errc::capacity, "record exceeds native payload limit");
    switch (record.kind) {
    case RecordKind::fix:
      (void)parse_fix(record.payload);
      break;
    case RecordKind::wide:
      (void)decode_wide(record.payload);
      break;
    default:
      throw Error(Errc::invalid_input, "unknown record kind");
    }
    records.push_back(record);
  }
  for (std::int64_t i = 0; i < batch.num_rows(); ++i)
    visit(seq.Value(i), records[static_cast<std::size_t>(i)]);
}
} // namespace hivedb::columnar
