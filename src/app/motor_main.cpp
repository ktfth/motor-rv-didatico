// motor_main.cpp — processo principal do motor de renda variável.
//
// Integra:
//   - Pipeline de ingress de rede (framing SBE, decodificação e roteamento por CPF/CNPJ)
//   - N partições com um único escritor no loop atual
//   - Persistência nativa de WAL com io_uring (IORING_SETUP_SINGLE_ISSUER |
//   IORING_SETUP_DEFER_TASKRUN)
//   - Fechamento determinístico e validação contábil de integridade (I1..I13)

#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <cinttypes>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "base/arena.hpp"
#include "base/metrics.hpp"
#include "codec/template_ids.hpp"
#include "core/partition.hpp"
#include "core/state_image.hpp"
#include "edge/metrics_server.hpp"
#include "edge/observability.hpp"
#include "ingress/ingress_pipeline.hpp"
#include "ingress/simulator.hpp"
#include "ingress/tcp_server.hpp"
#include "wal/io_uring_backend.hpp"
#include "wal/recovery.hpp"
#include "wal/wal.hpp"

namespace {

std::atomic<bool> g_rodando{true};

void trata_sinal(int) {
  g_rodando.store(false, std::memory_order_relaxed);
}

uint64_t agora_ns() {
  return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
      std::chrono::steady_clock::now().time_since_epoch()).count());
}

struct ParticaoServidor {
  uint16_t id = 0;
  static constexpr size_t kMemBytes = 256u << 20;  // 256 MiB por partição
  std::unique_ptr<std::byte[]> memoria{new std::byte[kMemBytes]};
  rv::Arena arena{memoria.get(), kMemBytes};

  rv::core::PartitionState estado;
  rv::core::Outbox outbox;
  rv::Metrics metricas;
  rv::core::Inbox* inbox = nullptr;

  rv::wal::UringBackend backend;
  std::unique_ptr<rv::wal::UringWal> wal;
  std::unique_ptr<rv::core::Partition<rv::wal::UringWal>> loop;

  bool monta(uint16_t part_id, const std::string& dir_wal, bool retomar) {
    id = part_id;
    rv::core::PartitionCapacity c{};
    if (!estado.init(arena, rv::PartitionId{id}, c)) return false;
    if (!outbox.init(arena, c.outbox_slots, c.outbox_payload_bytes)) return false;
    inbox = arena.emplace<rv::core::Inbox>();
    if (inbox == nullptr) return false;

    // Abrir backend io_uring nativo
    auto st_backend = backend.open(8);
    if (!st_backend.is_ok()) {
      std::fprintf(stderr, "ERRO: falha ao inicializar io_uring na partição %u: código=%d\n", id,
                   static_cast<int>(st_backend.code()));
      return false;
    }

    rv::wal::WalOptions opts{};
    opts.partition = rv::PartitionId{id};
    opts.dir = dir_wal.c_str();
    opts.window_ns = 100'000;  // 100 µs
    opts.segment_bytes = 64u << 20;

    wal = std::make_unique<rv::wal::UringWal>(backend);
    rv::wal::WalTail tail{};
    if (retomar) {
      auto rep = rv::wal::recover(estado, arena, metricas, opts.dir, opts.partition, tail);
      if (!rep || rep->fatal_err != rv::Err::Ok ||
          rep->stop_reason != rv::wal::ReplayStopReason::Clean || tail.epoch == 0 ||
          !tail.clean || tail.next_lsn.v != estado.applied_lsn.v + 1) {
        std::fprintf(stderr, "ERRO: recuperação incompleta na partição %u. WAL preservado.\n", id);
        return false;
      }
    }
    auto st_wal = wal->open(opts, retomar ? &tail : nullptr);
    if (!st_wal.is_ok()) {
      std::fprintf(stderr, "ERRO: falha ao abrir WAL na partição %u: código=%d\n", id,
                   static_cast<int>(st_wal.code()));
      return false;
    }

    // Selar arena após warm-up (CODING_RULES §1)
    arena.seal();

    loop = std::make_unique<rv::core::Partition<rv::wal::UringWal>>(estado, *wal, *inbox, outbox,
                                                                    metricas);
    return true;
  }
};

void print_usage(const char* prog) {
  std::printf("uso: %s [opções]\n", prog);
  std::printf("  --particoes N      número de partições (potência de 2, padrão: 4)\n");
  std::printf("  --dir-wal DIR      diretório base dos arquivos WAL (padrão: /tmp/motor-rv-wal)\n");
  std::printf("  --retomar          recupera um WAL existente sem repetir a simulação\n");
  std::printf("  --metrics-port P   porta HTTP de métricas e healthz (padrão: 9100, 0=desativa)\n");
  std::printf("  --ingress-port P   porta TCP SBE em loopback (padrão: 0=desativa)\n");
  std::printf(
      "  --servir, -s       mantém o servidor HTTP ativo após a carga até receber "
      "SIGINT/SIGTERM\n");
  std::printf("  --dias N           pregões simulados no lote (padrão: 1)\n");
  std::printf("  --negocios N       negócios por pregão (padrão: 5000)\n");
  std::printf("  --investidores N   número de investidores (padrão: 500)\n");
  std::printf("  --semente N        semente determinística do simulador (padrão: 20260902)\n");
  std::printf("  --ajuda, -h        exibe esta mensagem\n");
}

}  // namespace

int main(int argc, char** argv) {
  uint32_t num_particoes = 4;
  std::string dir_wal = "/tmp/motor-rv-wal";
  uint16_t metrics_port = 9100;
  uint16_t ingress_port = 0;
  bool modo_servidor = false;
  bool retomar = false;
  uint32_t dias = 1;
  uint32_t negocios_por_dia = 5000;
  uint32_t investidores = 500;
  uint64_t semente = 20260902;
  std::string dados = "data";

  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    const bool tem = i + 1 < argc;
    if (a == "--particoes" && tem) {
      num_particoes = static_cast<uint32_t>(std::stoul(argv[++i]));
    } else if (a == "--dir-wal" && tem) {
      dir_wal = argv[++i];
    } else if (a == "--retomar") {
      retomar = true;
    } else if (a == "--metrics-port" && tem) {
      metrics_port = static_cast<uint16_t>(std::stoul(argv[++i]));
    } else if (a == "--ingress-port" && tem) {
      ingress_port = static_cast<uint16_t>(std::stoul(argv[++i]));
    } else if (a == "--servir" || a == "-s") {
      modo_servidor = true;
    } else if (a == "--dias" && tem) {
      dias = static_cast<uint32_t>(std::stoul(argv[++i]));
    } else if (a == "--negocios" && tem) {
      negocios_por_dia = static_cast<uint32_t>(std::stoul(argv[++i]));
    } else if (a == "--investidores" && tem) {
      investidores = static_cast<uint32_t>(std::stoul(argv[++i]));
    } else if (a == "--semente" && tem) {
      semente = std::stoull(argv[++i]);
    } else if (a == "--ajuda" || a == "-h") {
      print_usage(argv[0]);
      return 0;
    }
  }

  if (!rv::ingress::Partitioner::is_valid_count(num_particoes)) {
    std::fprintf(stderr, "ERRO: número de partições deve ser potência de 2 entre 1 e 64.\n");
    return 1;
  }

  std::signal(SIGINT, trata_sinal);
  std::signal(SIGTERM, trata_sinal);

  if (!retomar) std::filesystem::create_directories(dir_wal);
  // A trava cobre a leitura e toda a vida do escritor, inclusive o intervalo antes de open().
  struct DirectoryLock {
    int fd;
    ~DirectoryLock() { if (fd >= 0) ::close(fd); }
  } lock{::open(dir_wal.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC)};
  if (lock.fd < 0 || ::flock(lock.fd, LOCK_EX | LOCK_NB) != 0) {
    std::fprintf(stderr, "ERRO: diretório WAL ausente ou em uso.\n");
    return 2;
  }
  uint32_t segmentos = 0;
  for (const auto& entry : std::filesystem::directory_iterator(dir_wal)) {
    if (entry.path().extension() == ".wal") ++segmentos;
  }
  // O escritor atual usa exatamente um segmento por partição.
  if (segmentos != (retomar ? num_particoes : 0u)) {
    std::fprintf(stderr, "ERRO: encontrados %u segmentos para %u partições. "
                         "Confira --retomar e --particoes ou use um novo --dir-wal.\n",
                 segmentos, num_particoes);
    return 2;
  }

  std::printf("==================================================================\n");
  std::printf("  motor-rv: Servidor de Renda Variável (Marco M3)\n");
  std::printf("  Partições     : %u\n", num_particoes);
  std::printf("  Diretório WAL : %s\n", dir_wal.c_str());
  std::printf("  Backend WAL   : io_uring nativo (SINGLE_ISSUER + DEFER_TASKRUN)\n");
  std::printf("==================================================================\n");

  // 1. Inicializar partições
  std::vector<std::unique_ptr<ParticaoServidor>> particoes;
  std::vector<rv::core::Inbox*> inboxes;
  particoes.reserve(num_particoes);
  inboxes.reserve(num_particoes);

  for (uint16_t i = 0; i < num_particoes; ++i) {
    auto p = std::make_unique<ParticaoServidor>();
    if (!p->monta(i, dir_wal, retomar)) {
      std::fprintf(stderr, "ERRO: falha ao inicializar partição %u\n", i);
      return 2;
    }
    inboxes.push_back(p->inbox);
    particoes.push_back(std::move(p));
  }

  std::printf("[Partições Inicializadas]\n");
  for (const auto& p : particoes) {
    std::printf(
        "  Partição %u: arena selada, io_uring aberto (single_issuer=%d defer_taskrun=%d)\n", p->id,
        p->backend.single_issuer(), p->backend.defer_taskrun());
  }

  // 2. Conectar IngressPipeline e Borda de Observabilidade
  rv::ingress::IngressPipeline pipeline(inboxes);
  rv::ingress::TcpIngressServer tcp_ingress;
  if (ingress_port > 0) {
    if (!tcp_ingress.start(ingress_port, inboxes)) {
      std::fprintf(stderr, "ERRO: falha ao iniciar ingress TCP na porta %u\n", ingress_port);
      return 3;
    }
    std::printf("  Ingress TCP SBE: ativo em 127.0.0.1:%u\n", tcp_ingress.bound_port());
  }

  rv::edge::ObservabilityCollector coletor;
  coletor.set_partition_count(num_particoes);

  auto atualiza_metricas_coletor = [&]() {
    for (const auto& p : particoes) {
      rv::edge::PartitionMetricsSnapshot snap{};
      snap.partition_id = p->id;
      snap.last_lsn = p->wal->last_lsn().v;
      snap.durable_lsn = p->wal->durable_lsn().v;
      snap.custody_checksum = p->estado.custody_checksum();
      snap.halted = p->loop->halted() || (p->estado.flags & rv::core::PartitionState::kFlagReconDivergence) != 0;
      snap.active_accounts = p->estado.account_index.size();
      snap.active_positions = p->estado.position_index.size();
      snap.apply_accepted = p->metricas.apply_accepted;
      snap.apply_rejected = p->metricas.apply_rejected;
      snap.apply_fatal = p->metricas.apply_fatal;
      snap.trades_closed = p->metricas.trades_closed;
      std::memcpy(snap.rejected_by_code, p->metricas.rejected_by_code,
                  sizeof(snap.rejected_by_code));
      snap.wal_appends = p->metricas.wal_appends;
      snap.wal_groups = p->metricas.wal_groups;
      snap.wal_bytes = p->metricas.wal_bytes;
      snap.wal_full = p->metricas.wal_full;
      snap.wal_lat_p50_ns = p->metricas.durable_latency_ns.quantile(0.5);
      snap.wal_lat_p90_ns = p->metricas.durable_latency_ns.quantile(0.9);
      snap.wal_lat_p99_ns = p->metricas.durable_latency_ns.quantile(0.99);
      snap.wal_lat_p999_ns = p->metricas.durable_latency_ns.quantile(0.999);
      snap.wal_lat_max_ns = p->metricas.durable_latency_ns.max();
      snap.wal_lat_sum_ns = p->metricas.durable_latency_ns.sum();
      snap.wal_lat_count = p->metricas.durable_latency_ns.count();
      snap.outbox_staged = p->metricas.outbox_staged;
      snap.outbox_released = p->metricas.outbox_released;
      snap.outbox_full = p->metricas.outbox_full;
      coletor.update_partition(snap);
    }
    const auto& istats = pipeline.stats();
    const auto tcp_stats = tcp_ingress.stats();
    rv::edge::IngressMetricsSnapshot is{};
    is.bytes_received = istats.bytes_received + tcp_stats.ingress.bytes_received;
    is.events_received = istats.events_received + tcp_stats.ingress.events_received;
    is.events_routed = istats.events_routed + tcp_stats.ingress.events_routed;
    is.events_broadcast = istats.events_broadcast + tcp_stats.ingress.events_broadcast;
    is.backpressure_stalls = istats.backpressure_stalls + tcp_stats.ingress.backpressure_stalls;
    is.parse_errors = istats.parse_errors + tcp_stats.ingress.parse_errors;
    coletor.update_ingress(is);
  };

  rv::edge::MetricsServer metrics_server;
  if (metrics_port > 0) {
    if (metrics_server.start(metrics_port, coletor)) {
      std::printf("  Borda Observabilidade: ativa na porta %u\n", metrics_server.bound_port());
      std::printf("    - Métricas Prometheus : http://localhost:%u/metrics\n",
                  metrics_server.bound_port());
      std::printf("    - Healthcheck Liveness: http://localhost:%u/healthz\n",
                  metrics_server.bound_port());
      std::printf("    - Readiness Probe     : http://localhost:%u/ready\n",
                  metrics_server.bound_port());
      std::printf("    - Status Consolidado  : http://localhost:%u/status\n",
                  metrics_server.bound_port());
    } else {
      std::fprintf(stderr, "AVISO: falha ao iniciar servidor de métricas na porta %u\n",
                   metrics_port);
    }
  }
  coletor.set_ready(true);
  atualiza_metricas_coletor();

  // 3. Gerar sessão de eventos determinísticos
  rv::ingress::ConfigSimulacao cfg_sim{};
  cfg_sim.dias = dias;
  cfg_sim.negocios_por_dia = negocios_por_dia;
  cfg_sim.investidores = investidores;
  cfg_sim.particoes = num_particoes;
  cfg_sim.semente = semente;

  std::vector<rv::ingress::Instrumento> instrumentos;
  std::vector<rv::ingress::DiaDePregao> calendario;
  std::string erro;
  if (!retomar && (!rv::ingress::carrega_instrumentos(dados + "/instrumentos.csv", instrumentos, erro) ||
      !rv::ingress::carrega_calendario(dados + "/calendario-b3-2026.csv", 20260902, dias,
                                       calendario, erro))) {
    std::fprintf(stderr, "ERRO: falha ao carregar dados de mercado: %s\n", erro.c_str());
    return 1;
  }

  std::vector<rv::ingress::EventoRoteado> eventos;
  if (!retomar) rv::ingress::gera(cfg_sim, instrumentos, calendario, eventos);
  std::printf("\n==> Gerando carga determinística de ingress (%u pregões, %u negócios/dia)...\n",
              dias, negocios_por_dia);
  std::printf("  Total de eventos gerados: %zu\n", eventos.size());

  // 4. Ingestão via pipeline em stream SBE
  std::printf("==> Processando eventos pelo IngressPipeline e gravando via io_uring...\n");
  const auto inicio = std::chrono::steady_clock::now();

  std::vector<std::byte> wire_buffer;
  wire_buffer.reserve(512);

  uint64_t ts_simulado = 1'000'000'000ULL;  // 1 segundo base
  uint64_t eventos_processados = 0;

  auto avancar = [&](uint64_t now) {
    for (auto& p : particoes) {
      p->loop->poll(now);
      if (p->loop->halted()) {
        coletor.set_ready(false);
        atualiza_metricas_coletor();
        std::fprintf(stderr, "ERRO: partição %u parada.\n", p->id);
        return false;
      }
    }
    return true;
  };
  auto drenar = [&]() {
    const uint64_t prazo = agora_ns() + 5'000'000'000ULL;
    for (auto& p : particoes) {
      while (p->inbox->peek() != nullptr) {
        if (p->loop->halted() || agora_ns() >= prazo) return false;
        p->loop->poll(agora_ns());
      }
      if (!p->loop->force_commit(agora_ns()).is_ok() ||
          !p->wal->await_durable(p->wal->last_lsn(), prazo).is_ok()) return false;
      p->loop->poll(agora_ns());  // publica o prefixo confirmado durante a espera
      if (p->loop->halted()) return false;
    }
    return true;
  };

  for (const auto& ev : eventos) {
    if (!g_rodando.load(std::memory_order_relaxed)) break;

    // Monta o frame SBE canônico de rede com SbeMessageHeader
    rv::ingress::SbeMessageHeader hdr{};
    hdr.block_length = ev.len;
    hdr.template_id = ev.tmpl;
    hdr.schema_id = rv::codec::kSchemaId;
    hdr.version = rv::codec::kSchemaVersion;

    wire_buffer.resize(sizeof(hdr) + ev.len);
    std::memcpy(wire_buffer.data(), &hdr, sizeof(hdr));
    std::memcpy(wire_buffer.data() + sizeof(hdr), ev.bytes, ev.len);

    // Alimenta o pipeline de ingress com timestamp avançando
    ts_simulado += 25'000;  // avança 25 microssegundos por evento
    auto st = pipeline.feed(rv::ByteSpan{wire_buffer.data(), wire_buffer.size()}, ts_simulado);
    if (st.code() == rv::Err::WouldBlock) {
      const auto prazo = agora_ns() + 5'000'000'000ULL;
      do {
        if (agora_ns() >= prazo || !avancar(ts_simulado + 100'000)) return 4;
        st = pipeline.feed({}, ts_simulado);
      } while (st.code() == rv::Err::WouldBlock);
    }
    if (st.is_error()) return 4;
    tcp_ingress.poll_once(0, ts_simulado);
    if (!avancar(ts_simulado)) return 4;
    eventos_processados++;

    if ((eventos_processados % 1000) == 0) {
      atualiza_metricas_coletor();
    }
  }

  // 5. Drenagem e sincronização final de commits de WAL
  if (!drenar()) {
    std::fprintf(stderr, "ERRO: WAL pendente ou com falha na drenagem.\n");
    return 4;
  }

  atualiza_metricas_coletor();

  const auto fim = std::chrono::steady_clock::now();
  const double duracao_s = std::chrono::duration<double>(fim - inicio).count();

  std::printf("==================================================================\n");
  std::printf("  Relatório de Execução do Servidor\n");
  std::printf("==================================================================\n");
  std::printf("  Duração total          : %.3f s\n", duracao_s);
  std::printf("  Eventos de ingress     : %lu\n", pipeline.stats().events_received);
  std::printf("  Eventos roteados       : %lu\n", pipeline.stats().events_routed);
  std::printf("  Eventos de broadcast   : %lu\n", pipeline.stats().events_broadcast);
  std::printf("  Backpressure stalls    : %lu\n", pipeline.stats().backpressure_stalls);
  std::printf("  Bytes processados      : %lu (%.2f MiB)\n", pipeline.stats().bytes_received,
              static_cast<double>(pipeline.stats().bytes_received) / (1024.0 * 1024.0));
  std::printf("  Vazão efetiva          : %.1f eventos/s\n\n",
              static_cast<double>(eventos_processados) / (duracao_s > 0 ? duracao_s : 1e-6));

  std::printf("[Status das Partições e WAL]\n");
  uint64_t total_rejeicoes = 0;
  for (const auto& p : particoes) {
    const rv::Lsn dur_lsn = p->wal->durable_lsn();
    const rv::Lsn last_lsn = p->wal->last_lsn();
    total_rejeicoes += p->metricas.apply_rejected;
    std::printf(
        "  Partição %u: last_lsn=%lu durable_lsn=%lu aceitos=%lu rejeições=%lu custódia=%016" PRIx64
        "\n",
        p->id, last_lsn.v, dur_lsn.v, p->metricas.apply_accepted, p->metricas.apply_rejected,
        p->estado.custody_checksum());
  }
  std::printf("  Total agregado de rejeições: %lu\n", total_rejeicoes);

  if (metrics_server.is_running()) {
    std::printf("\n[Borda de Observabilidade]\n");
    std::printf("  Saúde do nó (is_healthy): %s\n", coletor.is_healthy() ? "OK" : "DEGRADED");
    std::printf("  Prontidão (is_ready)    : %s\n", coletor.is_ready() ? "READY" : "NOT READY");
  }
  if (modo_servidor) {
    std::printf("==> Servidores ativos. Pressione Ctrl+C para encerrar...\n");
    uint64_t proxima_coleta = 0;
    while (g_rodando.load(std::memory_order_relaxed)) {
      bool pendente = false;
      for (const auto& p : particoes) {
        if (p->inbox->peek() || p->wal->last_lsn().v != p->wal->durable_lsn().v) pendente = true;
      }
      tcp_ingress.poll_once(pendente ? 0 : 10, agora_ns());
      const uint64_t now_ns = agora_ns();
      if (!avancar(now_ns)) return 4;
      if (now_ns >= proxima_coleta) {
        atualiza_metricas_coletor();
        proxima_coleta = now_ns + 100'000'000;
      }
      if (!tcp_ingress.is_running()) std::this_thread::sleep_for(std::chrono::milliseconds(40));
    }
    std::printf("\n==> Sinal de parada recebido. Encerrando servidores...\n");
  }
  coletor.set_ready(false);
  const auto prazo_tcp = agora_ns() + 5'000'000'000ULL;
  auto tcp_status = tcp_ingress.drain_pending(agora_ns());
  while (tcp_status.code() == rv::Err::WouldBlock && agora_ns() < prazo_tcp) {
    if (!avancar(agora_ns())) return 4;
    tcp_status = tcp_ingress.drain_pending(agora_ns());
  }
  if (!drenar() || tcp_status.is_error()) {
    std::fprintf(stderr, "ERRO: falha na drenagem final.\n");
    return 4;
  }
  metrics_server.stop();
  tcp_ingress.stop();
  std::printf("==================================================================\n");
  std::printf("✓ Servidor motor-rv finalizado com sucesso.\n");

  return 0;
}
