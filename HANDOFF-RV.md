# Handoff RV-01 a RV-08 • 30/12/2026

Etapa 0, inspeção e medição do HEAD 34aac540e22f02f96efa0be82ab6a1176c5c4320.
Origem ktfth/motor-rv-didatico, master limpa na entrada. Conferidos
`git status --short --branch`, `git rev-parse HEAD`, `git remote -v` e `git ls-files`.
Sem desenvolvimento enquanto o estado exigido por AGENTS.md não estiver confirmado.
O executável focus-contract falta no Windows e no WSL OpenClawGateway.
O script quick-handoff.sh também falhou por esse motivo. Registro local pendente
de sincronização com o Omarchy.
Próxima ação administrativa — `focus-contract agent status --human` no Omarchy.
Depois de confirmar o foco, conferir `git diff`, repetir CTest e iniciar RV-01
com o teste de revisão tardia em tests/quant. Nenhum marco concluído.

## Repetição ampliada do HEAD, 30/12/2026

CTest repetido com 20/20. Em [bench/reports/quant/qa-34aac54](bench/reports/quant/qa-34aac54),
cases.csv e summary.json registram 12000 aprovações em 15000 processos
(69,18 s). Conferidos 1000 índices distintos por grupo, 2000 a 2999, em
12 grupos. O arquivo local failures.jsonl ficou vazio. A campanha inclui rejeições esperadas.
Em paralelo, check1000.py verificou a CLI existente em mais 1000 execuções
(41,96 s), sementes 780000 a 780999, 505 dias sintéticos, 10 ativos, taxa
de 10 pb. Conferidos manifesto, datas, pesos, caixa não negativo e
reconciliação de retornos com o patrimônio e a corretagem. Sem falhas.

regime1000.csv contém médias líquidas diárias em pb. Regime menos 1/N
teve média −0,3991 e 409 vitórias. Regime menos uniforme teve média
−0,0846 e 474 vitórias. ICs normais aproximados de 95% sobre diferenças
pareadas entre sementes (média ± 1,96 s/√1000) de [−0,5040, −0,2943] e
[−0,1468, −0,0224]. Não medem incerteza sobre o mercado real.
São testes adicionais da versão anterior, sem implementar RV-01 a RV-08.

Reprodução no mesmo ambiente WSL com d e bibliotecas definidos abaixo,
usando diretório novo para os resultados. O script das sementes registra falhas como FAIL no CSV.

```bash
dest=$(mktemp -d)
q=$d/src/quant/motor-rv-quant
ctest --test-dir "$d" --output-on-failure
python3 tests/quant/campaign.py "$q" "$dest/qa1000" --start 2000 --count 1000 --workers 4
python3 tests/quant/check1000.py "$q" "$dest/regime1000.csv"
```

## Evidência anterior a mudanças

WSL2, i7-1165G7, 8 CPUs lógicas, Ninja -j 3, benchmark de uma thread.
GCC 13.3, CMake 3.28.3, Release de docs/quant.md, -O3 -DNDEBUG -std=gnu++23
-Werror, sem LTO, invariantes habilitados. Primeiro configure parou por falta
de liburing. Pacotes Ubuntu extraídos no diretório temporário, sem instalação global.
Valores de tempo de parede e RSS máximo de /usr/bin/time -v, sem somar processos.

| Build | Compilação s / KiB | CTest s / KiB | Resultado |
|---|---:|---:|---|
| GCC Release | 73,35 / 334136 | 2,39 / 69768 | 20/20 |
| GCC preset release LTO (-j 2) | 102,34 / 294456 | 2,26 / 69820 | 20/20 |
| GCC debug | 56,23 / 335508 | 4,08 / 69792 | 20/20 |
| Clang 18.1.3 Release LTO | 63,90 / 223084 | 2,04 / 69756 | 20/20 |
| Clang ASan + UBSan | 110,41 / 338912 | 4,89 / 306148 | 20/20 |
| Clang TSan | 130,85 / 262488 | 0,21 / 23628 no filtro concorrencia | 1/1 e 20/20 na suíte completa em 20,46 s |

Diretório desta medição em /tmp/rvbase.oEiNlG. Para reproduzir em outro
diretório vazio no WSL, a partir da raiz, com os pacotes disponíveis

```bash
d=$(mktemp -d /tmp/rvbase.XXXXXX)
(cd "$d" && apt-get download liburing-dev liburing2 libgmock-dev libgtest-dev &&
 for f in *.deb; do dpkg-deb -x "$f" deps; done)
export CMAKE_PREFIX_PATH=$d/deps/usr LD_LIBRARY_PATH=$d/deps/usr/lib/x86_64-linux-gnu
export PKG_CONFIG_PATH=$LD_LIBRARY_PATH/pkgconfig
sed -i "s|=/usr|=$d/deps/usr|g" "$PKG_CONFIG_PATH/liburing.pc"
cmake -S . -B "$d" -G Ninja -DCMAKE_BUILD_TYPE=Release -DMOTOR_RV_LTO=OFF
cmake --build "$d" -j 3
ctest --test-dir "$d" --output-on-failure
cmake --preset debug -B "$d/debug"
cmake --build "$d/debug" -j 3
ctest --test-dir "$d/debug" --output-on-failure
python3 scripts/check_invariants.py "$d/debug"
q=$d/src/quant/motor-rv-quant
"$q" backtest --days 32 --assets 2 --lookback 21 --skip 0 --strategies equal-weight --fees 1000,0,0,0,0,0,0 --out "$d/trace"
"$q" compare --strategies equal-weight,buy-hold,minimum-variance,mean-variance,shrinkage,momentum,losers,absolute,downside,multi,linear,ridge,elastic,tree,boost,neural,uniform,regime,lagged,risk,defensive,liquidity --fees 1000,0,0,0,0,0,0 --out "$d/all"
python3 scripts/repetir-quant.py "$q" "$d/all" "$d/repeat"
python3 tests/quant/campaign.py "$q" "$d/qa" --count 25 --workers 2
for i in warm 1 2 3 4 5; do "$d/bench/motor-rv-quant-bench" --full > "$d/grid$i.csv"; done
names=$(sed -n 's/^strategies=//p' "$d/all/manifest.txt")
"$q" research --strategies "$names" --fees 1000,0,0,0,0,0,0 --out "$d/research"
for fee in 0 500 1000 2000 4000; do
  "$q" compare --strategies equal-weight,uniform,regime --fees "$fee,0,0,0,0,0,0" --out "$d/cost$fee"
  for name in equal-weight uniform regime; do
    awk -F, 'NR>2{s+=$23}END{print FILENAME,10000*s/(NR-2)}' "$d/cost$fee/$name.csv"
  done
done
"$q" monte-carlo --strategies equal-weight,uniform,regime --fees 1000,0,0,0,0,0,0 --paths 10000 --horizon 252 --block 10 --method block --out "$d/mc"
for preset in clang-release asan tsan; do
  b=$d/$preset
  cmake --preset "$preset" -B "$b" -DCMAKE_CXX_COMPILER=clang++-18 -DCMAKE_C_COMPILER=clang-18
  if [ "$preset" = tsan ]; then
    cmake --build "$b" -j 2
    ctest --test-dir "$b" -L concorrencia --output-on-failure
    ctest --test-dir "$b" --output-on-failure
  else
    cmake --build "$b" -j 3
    ctest --test-dir "$b" --output-on-failure
  fi
done
cmake --preset release -B "$d/release"
cmake --build "$d/release" -j 2
ctest --test-dir "$d/release" --output-on-failure
```

Lint anterior a qualquer edição C++. O preset tidy com Clang 20.1.2
interrompeu em src/ingress/ingress_pipeline.cpp linha 145 por quatro
ramificações iguais e src/wal/recovery.cpp linhas 39, 65 e 105 por
readdir e retornos ignorados de snprintf. O diagnóstico adicional com
clang-tidy-18 na base de compilação clang-release também apontou
experts.cpp linhas 32 e 39 e models.hpp linha 34. Não houve supressões.

```bash
mkdir "$d/llvm"
(cd "$d/llvm" && apt-get download clang-20 libclang-cpp20 libclang-common-20-dev clang-tidy-20 &&
 for f in *.deb; do dpkg-deb -x "$f" "$d/deps"; done)
export PATH=$d/deps/usr/bin:$PATH
cmake --preset tidy -B "$d/tidy" -DCMAKE_C_COMPILER=clang-20 -DCMAKE_CXX_COMPILER=clang++-20 -DCLANG_TIDY_EXE="$d/deps/usr/bin/clang-tidy-20"
cmake --build "$d/tidy" -j 3
```

I1 a I13 com referência em teste. Campanha sintética com 300 casos e 375
processos sem falhas. Reprodução das 22 alternativas confirmada, incluindo 1/N.
Nos 505 dias sintéticos com 10 ativos e seed 42, custo de 10 pb, CAGR de
3,0881% para 1/N, −2,3066% para uniform e −2,0994% para regime.
Essa comparação exploratória não usa reserva final nem corrige seleção.
data/ contém calendário e instrumentos, sem painel histórico de preços B3.

Média diária líquida em pb nos mesmos 441 retornos, com o roteador
heurístico legado. A taxa em ppm incide sobre compras e vendas.

| Custo em pb | 1/N | uniform | regime | regime menos 1/N |
|---:|---:|---:|---:|---:|
| 0 | 1,4122 | −0,3638 | −0,2406 | −1,6528 |
| 5 | 1,3912 | −0,5443 | −0,4406 | −1,8318 |
| 10 | 1,3723 | −0,7278 | −0,6393 | −2,0116 |
| 20 | 1,3332 | −1,0936 | −1,0371 | −2,3703 |
| 40 | 1,2540 | −1,8269 | −1,8320 | −3,0860 |

O diagnóstico CSCV legado a 10 pb deu PBO de 20/70 nas 22 alternativas,
8 blocos, um retorno final removido e logit zero incluído no numerador.
O teste HAC existente usa rf, sem subtrair o controle. Em experimento
separado, o Monte Carlo por blocos de 10 dias com 10000 trajetórias de
252 dias deu ES95 terminal de 13,66% para 1/N, 19,75% para uniform e
19,09% para regime. Essas trajetórias não medem incerteza da diferença pareada.

Em trace/equal-weight.csv, main.cpp chama simulate e grava o ledger.
O sinal do dia 22 divide o alvo igualmente. No fechamento de 23, simulation.cpp
executa 5124 e 3209 ações. Em unidades de 0,0001 BRL, o caixa fica em
1000000000 − 816600523 − 816601 = 182582876. O patrimônio é 999183399.

Na grade de bench/quant.cpp, 1000 ativos × 2520 retornos sintéticos, seed 42,
aquecimento 4,169 s e cinco tempos de 4,175 / 4,219 / 4,980 / 5,747 / 4,706 s.
Mediana 4,706 s, amplitude 1,572 s, pico 606440 KiB. Houve concorrência
com outro build em parte da medição. Patrimônio final 1729620956 em todas.
O solver separado chegou a iteration_limit com resíduo 0,003417254716.
Sem medição posterior ou alegação de ganho.

## Inventário para retomada

| Capacidade | Arquivo e símbolo existentes | Evidência no HEAD | Lacuna e ação |
|---|---|---|---|
| RV-01 | quant/simulation.cpp, research.cpp cscv | Causal, Selection | disponibilidade igual à data, aceitar revisões por consulta temporal e ampliar inferência |
| RV-02 | quant/stats.cpp tail e covariance, portfolio.cpp optimize | Risk, Frontier | preservar ES fracionário e comparar objetivos CVaR e filtros |
| RV-03 | quant/experts.cpp ensemble | Experts | substituir classificação heurística em modo opcional por filtro HMM |
| RV-04 | quant/models.cpp walk_forward, experts.cpp ensemble | Models, Experts | separar previsão de variância, medir QLIKE |
| RV-05 | quant/simulation.cpp simulate | FeesAndTax, CashAndActions | incluir abertura e fila de eventos |
| RV-06 | core/apply.cpp apply | tests/domain/golden, replay | conectar fills por eventos e manter contágio fora do núcleo |
| RV-07 | quant/simulation.cpp synthetic | Paths cobre cenários, sem agentes | criar agentes sobre o livro de RV-05 |
| RV-08 | quant/main.cpp stress-test | tests/quant/integration.py | comparar intervenções pareadas a partir do mesmo estado |

Consultas parciais para retomada, sem validação integral do catálogo nem
implementações novas. [004, p. 12, eq. 2.4](https://www.davidhbailey.com/dhbpapers/backtest-prob.pdf)
para logits CSCV, [005, pp. 8–9](https://www.davidhbailey.com/dhbpapers/deflated-sharpe.pdf)
para multiplicidade no DSR, [016, definição 1](https://ms.mcmaster.ca/tom/Research%20Papers/EiseNoe01.pdf)
para responsabilidade limitada e prioridade, [064, resumo](https://arxiv.org/pdf/2006.08307)
para transições condicionais e [082, p. 1](https://arxiv.org/pdf/1811.05230)
para impacto de metaordens. Falhou o acesso ao PDF 061.
