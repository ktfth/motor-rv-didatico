# Relatório do laboratório de renda variável

Rodada local no WSL2, Intel i7-1165G7, 8 CPUs lógicas, GCC 13.3.0, Release sem LTO. Origem do projeto `66b8ef3725833828f41189fde37e9e3f1bbb0ce9`. O código quantitativo tem SHA-256 próprio no [manifesto da pesquisa](combined.txt). Veja [metodologia, instalação e artigos](../../../docs/quant.md) e [todas as tabelas](tabelas.md).

## O que foi medido

Todas as observações de preços, volumes e fatores desta entrega são **sintéticas**. O gerador compartilha um choque diário e adiciona componente idiossincrático e tendência por blocos. A pesquisa usou seed 42, 10 ativos, 505 datas, formação de 63 pregões e rebalanceamento a cada 21. Patrimônio inicial R$ 100.000. Taxas experimentais de 10, 20, 10, 100, 50, 100 e 0 ppm na ordem documentada. Sem tributação ou taxa livre de risco. Os 441 retornos líquidos começam após a primeira decisão. O backtest só executa no próximo fechamento, inclusive nos benchmarks.

| Componente | Antes | Depois | Evidência |
|---|---|---|---|
| Suítes CTest Release | 18/18 | 20/20 | [Antes](qbefore.tests.txt) e [depois](qtests.log.txt) |
| Pesquisa quantitativa | Sem CLI correspondente | 22 variantes no mesmo experimento | [Métricas](combined.csv) |
| Planejamento com custos | 22 limites em 2.000 iterações | 22 convergências em até 5.287, teto 20.000 | [Tentativa inicial](solver-2000.csv) e [final](solver.csv) |
| Grade 1.000 × 2.520 | 8,987 s, 598.460 KiB | 3,821 s, 606.396 KiB | [Inicial](qgrid.csv), [otimizada](qfinal.csv), [repetição](qrepeat.csv) |
| Backtest de momentum nessa célula | 0,231/s | 3,003/s | Recíproco da duração da simulação isolada |
| Núcleo original, sem afinidade | 3.524.772 eventos/s/core | 3.338.027 eventos/s/core | [Base](baseline-tree.json) e [nova árvore](tree.json), ambas instáveis |
| Ingresso original, sem afinidade | 29.715.939 eventos/s | 28.920.898 eventos/s | Mesmos relatórios |

### Testes e desempenho

* Release e [ASan/UBSan](qasan.log.txt) aprovaram 20/20 cada. A nova suíte C++ tem 15 casos e a integração Python usa subprocessos e arquivos temporários. A integração recalcula caixa e patrimônio, verifica δ de correlação constante por outro algoritmo, altera o futuro depois do corte, compara carteiras isoladas e em conjunto, rejeita duplicata e saída existente e testa replay. [TSan com Clang 18](qclang.log.txt) aprovou 2/2 quantitativas. [TSan com GCC](tsan-gcc.txt) falhou em iniciar as duas por mapeamento de memória no WSL. Nenhum teste foi desabilitado.
* Os perfis rápidos [inicial](qbefore.json) e [final](qafter.json) estavam com assertions e não valem como baseline oficial. Foram compiladas duas árvores em separado com assertions de invariante desligadas apenas para medição. O loop caiu 5,30% na primeira comparação, CV 11,65% e 7,07%. Com ordem invertida e afinidade na CPU 2, passou de 3.597.492 a 3.388.102, CV 8,53% e 5,70%. Ingresso de 28.725.382 para 27.259.946 nessa segunda rodada. Consulte [CPU 2 antes](cpu2-baseline-tree.json) e [depois](cpu2-tree.json). A queda merece investigação em máquina isolada. Não há evidência de aceleração do motor original. Seus fontes de execução e baseline oficial foram preservados.
* A comparação quantitativa começa na primeira versão funcional dessa extensão. [gprof](profile.txt) em 500 × 1.260 apontou 36% de tempo próprio na covariância e 9.229.706 chamadas de avaliação monetária. A mudança evitou recalcular toda a carteira em cada tentativa de fill e construir mensagens dinâmicas em verificações simples. A reconciliação integral diária foi mantida. Na maior célula, vazão total de 280.420 para 659.484 observações/s, sinal médio de 820 para 613 µs, solver de 215 para 186 ms e covariância de 3,221 para 2,752 s. O aumento de memória foi de 7,75 MiB. A repetição deu 4,165 s e 606.340 KiB.
* A grade gera T+1 preços, calcula T retornos e ambas as covariâncias, resolve um problema de 100 iterações e simula momentum. RSS de pico cumulativo do processo, latências de parede, sem inferência estatística sobre speedup. Nos 15 pares de 10, 50, 100, 500, 1.000 ativos e 252, 1.260, 2.520 retornos coincidiram patrimônio final em inteiros, δ, status e resíduo na precisão exportada. As carteiras e métricas da pesquisa de dez variantes sem taxas coincidiram byte a byte antes e após a mudança de marcação. O teste de carga convergiu apenas nos três tamanhos com dez ativos. Os 12 demais terminaram em iteration_limit, sem uso dessas soluções no backtest.
* [Tempos por método](methods.csv) incluem inicialização e arquivos. O pico de 14.352 KiB comum aos dois estimadores inclui custo de lançamento do Python. As duas estratégias calculam as duas matrizes no mesmo caminho, de modo que os tempos de 29,0 ms e 17,3 ms não isolam os estimadores. No painel completo, δ=1 e a razão de pivôs passou de 0,8514 a 0,8659. No replay com janelas passadas, a volatilidade anualizada realizada foi 9,81% para variância mínima e 9,25% para shrinkage.

### Resultados e limites científicos

* [Pesquisa conjunta](combined.csv) com 22 estratégias e retorno médio líquido como critério. Oito blocos de 55 dias, um dia final descartado apenas na CSCV. [70 divisões exatas](cscv.csv), PBO de 27,14%. Menor p ajustado BH de 0,35356. Na [família clássica](research.csv) de dez estratégias a PBO foi 31,43%. Em um teste distinto de 20 blocos com [100 divisões amostradas](sampled.txt) foi 49%. Diferentes blocos e famílias mudam o experimento. Há sinais redundantes, por exemplo absolute e momentum produziram o mesmo desempenho nesta amostra.
* Os [resultados por janela](models.csv) mostram R² médio negativo contra previsão zero nos seis modelos. O CAGR sintético de 23,29% da rede compacta não demonstra superioridade. A combinação defasada dos especialistas teve CAGR de 1,24%, ante 3,17% de 1/N. Não há amostra histórica independente, nem teste final imune a todas as escolhas de hiperparâmetros.
* [Monte Carlo](monte-carlo.csv) com 10.000 caminhos de 252 dias para momentum, bootstrap circular em blocos de dez. Perda em 69,95% dos caminhos, PL mediano de R$ 92.464,08 e faixa p05–p95 de R$ 72.036,07 a R$ 118.528,52. DD p95 de 32,30%, perda média nos 5% piores de 32,68%. Houve recuperação do pior drawdown em 1.855 caminhos, média condicional de 60,80 dias. No [estresse](stress-test.csv) a frequência de perda subiu para 98,91%. Cada hipótese adicional também usou 10.000 caminhos. Resultados condicionais a uma série artificial.
* Pendências prioritárias são validar carteiras com dados históricos point-in-time licenciados, comparar planos com soluções independentes, investigar o tempo do núcleo em host isolado e medir custo marginal de covariância com buffers separados. Ainda faltam calibração brasileira de execução, cadeia completa de fundamentos, coortes sobrepostas e confirmação empírica dos efeitos estudados.

## Comandos adicionais

Partindo do [guia](../../../docs/quant.md), com q e fees definidos e saídas novas

```bash
"$q" research --strategies equal-weight,buy-hold,minimum-variance,mean-variance,shrinkage,momentum,losers,absolute,downside,multi,linear,ridge,elastic,tree,boost,neural,defensive,liquidity,uniform,risk,lagged,regime --fees "$fees" --out combined
python3 scripts/repetir-quant.py "$q" combined copy-all
"$q" research --blocks 20 --limit 100 --fees "$fees" --out sampled
cmake -S . -B build-san -G Ninja -DCMAKE_BUILD_TYPE=Debug -DMOTOR_RV_LTO=OFF -DMOTOR_RV_SANITIZER=address,undefined
cmake --build build-san -j 3
UBSAN_OPTIONS=halt_on_error=1 ctest --test-dir build-san --output-on-failure
cmake -S . -B build-tsan -G Ninja -DCMAKE_CXX_COMPILER=clang++-18 -DCMAKE_BUILD_TYPE=Debug -DMOTOR_RV_LTO=OFF -DMOTOR_RV_SANITIZER=thread
cmake --build build-tsan --target test_quant motor-rv-quant -j 3
ctest --test-dir build-tsan -R quant --output-on-failure
cmake -S . -B build-perf -G Ninja -DCMAKE_BUILD_TYPE=Release -DMOTOR_RV_LTO=OFF -DMOTOR_RV_INVARIANT_ASSERTS=OFF
cmake --build build-perf --target motor-rv-bench -j 3
build-perf/bench/motor-rv-bench --suites nucleo,ingress --out medicao.json
taskset -c 2 build-perf/bench/motor-rv-bench --suites nucleo,ingress --out medicao-cpu2.json
```

Repita os comandos de build-perf em uma cópia do commit original para o controle. Os manifestos arquivados aqui são resumos. Para repetir pelo script use a pasta completa gerada pela CLI, incluindo os ledgers e modelos.
