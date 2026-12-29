#include "ingress/ingress_pipeline.hpp"

#include <cstring>

#include "codec/events_decode.hpp"
#include "codec/template_ids.hpp"

namespace rv::ingress {

IngressPipeline::IngressPipeline(std::span<core::Inbox*> inboxes) noexcept
    : partitioner_(static_cast<uint32_t>(inboxes.size())) {
  num_inboxes_ = static_cast<uint32_t>(inboxes.size());
  for (uint32_t i = 0; i < num_inboxes_ && i < kMaxPartitions; ++i) {
    inboxes_[i] = inboxes[i];
  }
}

void IngressPipeline::reset() noexcept {
  buffered_ = 0;
  stats_ = IngressStats{};
}

Status IngressPipeline::feed(ByteSpan chunk, uint64_t now_ns) noexcept {
  stats_.bytes_received += chunk.size();

  if (chunk.size() > kBufferSize - buffered_) {
    stats_.parse_errors++;
    return Status::fail(Err::OutOfRange);
  }

  // O chunk vive até o retorno. Só juntamos bytes se uma chamada anterior deixou cauda.
  if (buffered_ != 0) {
    if (!chunk.empty()) std::memcpy(buffer_ + buffered_, chunk.data(), chunk.size());
    chunk = ByteSpan{buffer_, buffered_ + chunk.size()};
  }
  buffered_ = 0;

  Status last_status = kOk;

  while (chunk.size() >= sizeof(SbeMessageHeader)) {
    SbeMessageHeader hdr{};
    std::memcpy(&hdr, chunk.data(), sizeof(SbeMessageHeader));

    // Validação de schema do SBE
    if (hdr.schema_id != codec::kSchemaId || hdr.version != codec::kSchemaVersion) {
      stats_.parse_errors++;
      buffered_ = 0;  // Descarta fluxo desordenado/inválido
      return Status::fail(Err::UnknownTemplate, hdr.template_id);
    }

    if (hdr.block_length > core::kMaxIngressPayload) {
      stats_.parse_errors++;
      buffered_ = 0;
      return Status::fail(Err::ShortPayload, hdr.block_length);
    }

    const size_t total_msg_bytes = sizeof(SbeMessageHeader) + hdr.block_length;
    if (chunk.size() < total_msg_bytes) {
      // Mensagem fragmentada na camada TCP; aguardar mais bytes
      break;
    }

    const std::byte* payload = chunk.data() + sizeof(SbeMessageHeader);
    Status st = route_and_dispatch(hdr, payload, now_ns);
    if (st.code() == Err::WouldBlock) {
      // O frame permanece no buffer. O produtor tenta novamente depois que a partição drenar;
      // consumir aqui transformaria contrapressão em perda silenciosa.
      last_status = st;
      break;
    }
    if (st.is_error()) last_status = st;

    stats_.events_received++;

    chunk = chunk.subspan(total_msg_bytes);
  }
  buffered_ = chunk.size();
  if (buffered_ != 0 && chunk.data() != buffer_) {
    std::memmove(buffer_, chunk.data(), buffered_);
  }

  return last_status;
}

Status IngressPipeline::finish() noexcept {
  if (buffered_ == 0) return kOk;
  const uint32_t pending = static_cast<uint32_t>(buffered_);
  buffered_ = 0;
  ++stats_.parse_errors;
  return Status::fail(Err::ShortPayload, pending);
}

Status IngressPipeline::route_and_dispatch(const SbeMessageHeader& hdr, const std::byte* payload,
                                           uint64_t now_ns) noexcept {
  if (!codec::is_known_template(hdr.template_id)) {
    stats_.parse_errors++;
    return Status::fail(Err::UnknownTemplate, hdr.template_id);
  }

  // Os offsets de roteamento só são válidos dentro do bloco fixo do template.
  if (hdr.block_length < codec::block_length_of(hdr.template_id)) {
    ++stats_.parse_errors;
    return Status::fail(Err::ShortPayload, hdr.block_length);
  }
  const auto tmpl = static_cast<codec::Tmpl>(hdr.template_id);

  // 1. Mensagens de Broadcast (enviadas para todas as partições)
  // DayOpened (1), ClosingPriceSet (8), CustodyReconciled (9), EodMarked (10)
  if (tmpl == codec::Tmpl::DayOpened || tmpl == codec::Tmpl::ClosingPriceSet ||
      tmpl == codec::Tmpl::CustodyReconciled || tmpl == codec::Tmpl::EodMarked) {
    std::array<core::IngressFrame*, kMaxPartitions> slots{};
    for (uint32_t i = 0; i < num_inboxes_; ++i) {
      if (inboxes_[i] == nullptr) continue;
      slots[i] = inboxes_[i]->claim();
      if (slots[i] == nullptr) {
        stats_.backpressure_stalls++;
        return Status::fail(Err::WouldBlock, i);
      }
    }
    for (uint32_t i = 0; i < num_inboxes_; ++i) {
      core::IngressFrame* slot = slots[i];
      if (slot == nullptr) continue;
      slot->arrival_ts_ns = now_ns;
      slot->tmpl = hdr.template_id;
      slot->len = hdr.block_length;
      slot->reserved = 0;
      std::memcpy(slot->payload, payload, hdr.block_length);
      inboxes_[i]->publish();
    }
    stats_.events_broadcast++;
    return kOk;
  }

  // 2. Mensagens particionadas por DocumentId
  uint64_t doc_raw = 0;
  switch (tmpl) {
    case codec::Tmpl::TradeExecuted:
      // account em offset 16
      doc_raw = load_le<uint64_t>(payload + 16);
      break;
    case codec::Tmpl::TradeAllocated:
      // to_account em offset 24
      doc_raw = load_le<uint64_t>(payload + 24);
      break;
    case codec::Tmpl::BatchNetted:
      // account em offset 8
      doc_raw = load_le<uint64_t>(payload + 8);
      break;
    case codec::Tmpl::TradeSettled:
      // account em offset 8
      doc_raw = load_le<uint64_t>(payload + 8);
      break;
    case codec::Tmpl::CorporateActionApplied:
      // account em offset 8
      doc_raw = load_le<uint64_t>(payload + 8);
      break;
    case codec::Tmpl::DividendPaid:
      // account em offset 8
      doc_raw = load_le<uint64_t>(payload + 8);
      break;
    default:
      doc_raw = 0;
      break;
  }

  const PartitionId p = partitioner_.of(DocumentId{doc_raw});
  if (p.v >= num_inboxes_ || inboxes_[p.v] == nullptr) {
    stats_.parse_errors++;
    return Status::fail(Err::OutOfRange, p.v);
  }

  core::IngressFrame* slot = inboxes_[p.v]->claim();
  if (slot == nullptr) {
    stats_.backpressure_stalls++;
    return Status::fail(Err::WouldBlock, p.v);
  }

  slot->arrival_ts_ns = now_ns;
  slot->tmpl = hdr.template_id;
  slot->len = hdr.block_length;
  slot->reserved = 0;
  std::memcpy(slot->payload, payload, hdr.block_length);
  inboxes_[p.v]->publish();

  stats_.events_routed++;
  return kOk;
}

}  // namespace rv::ingress
