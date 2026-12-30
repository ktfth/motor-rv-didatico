# Painel sintético de pesquisa

Resultados líquidos em 441 pregões. Giro bilateral acumulado em múltiplos do patrimônio. Custos em BRL, imposto ausente. Os comandos compare, walk-forward e experts deram as mesmas métricas que a execução combinada.

| Estratégia | CAGR | Sharpe | Max Drawdown | Turnover | Custos | Vol. anual |
|---|---:|---:|---:|---:|---:|---:|
| equal-weight | 3.17% | 0.387 | 11.35% | 1.768 | 34.18 | 9.14% |
| buy-hold | 2.44% | 0.309 | 11.73% | 0.995 | 19.19 | 9.15% |
| minimum-variance | -0.40% | 0.008 | 13.73% | 9.479 | 179.80 | 9.81% |
| mean-variance | -11.78% | -1.007 | 24.30% | 17.118 | 295.47 | 11.76% |
| shrinkage | 2.10% | 0.271 | 12.44% | 4.091 | 78.78 | 9.25% |
| momentum | -7.49% | -0.439 | 17.63% | 14.567 | 262.52 | 15.14% |
| losers | 1.55% | 0.179 | 15.04% | 15.861 | 307.95 | 14.17% |
| absolute | -7.49% | -0.439 | 17.63% | 14.567 | 262.52 | 15.14% |
| downside | -3.98% | -0.348 | 12.92% | 11.701 | 216.43 | 10.18% |
| multi | -7.86% | -0.664 | 22.77% | 14.822 | 269.07 | 11.35% |
| linear | 16.83% | 1.376 | 11.41% | 17.377 | 373.93 | 11.81% |
| ridge | 16.12% | 1.319 | 11.41% | 17.478 | 373.09 | 11.87% |
| elastic | 6.44% | 0.426 | 22.64% | 4.072 | 80.36 | 18.81% |
| tree | -0.46% | 0.035 | 12.82% | 13.726 | 264.82 | 13.76% |
| boost | -0.53% | 0.002 | 16.48% | 17.959 | 344.14 | 10.52% |
| neural | 23.29% | 1.775 | 5.18% | 18.149 | 416.21 | 12.22% |
| defensive | -9.72% | -0.615 | 28.26% | 15.619 | 290.71 | 14.84% |
| liquidity | 0.57% | 0.108 | 16.51% | 14.476 | 282.04 | 12.82% |
| uniform | -1.58% | -0.109 | 12.94% | 15.675 | 296.30 | 10.01% |
| risk | -1.52% | -0.103 | 12.88% | 13.362 | 251.81 | 9.97% |
| lagged | 1.24% | 0.177 | 12.75% | 13.833 | 272.42 | 9.51% |
| regime | -1.30% | -0.079 | 13.11% | 17.234 | 327.95 | 10.13% |

## Previsão fora da amostra

Médias simples das janelas com métrica definida. R² usa zero como referência. Desvio amostral entre janelas. A última janela não tem rótulo completo. IC indefinido em previsões constantes fica fora da média.

| Modelo | Janelas R² | Média R² | Desvio R² | MAE | RMSE | IC | Rank IC | Janelas IC |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| linear | 21 | -0.008025 | 0.013226 | 0.010408 | 0.012319 | 0.011459 | 0.010574 | 21 |
| ridge | 21 | -0.007874 | 0.013071 | 0.010408 | 0.012318 | 0.011185 | 0.010416 | 21 |
| elastic | 21 | -0.002005 | 0.006533 | 0.010388 | 0.012282 | -0.043096 | -0.043957 | 3 |
| tree | 21 | -0.006584 | 0.011591 | 0.010406 | 0.012310 | 0.026486 | 0.026556 | 21 |
| boost | 21 | -0.003327 | 0.01016 | 0.010386 | 0.012290 | 0.045637 | 0.043546 | 21 |
| neural | 21 | -0.009811 | 0.01499 | 0.010410 | 0.012331 | 0.007612 | 0.005186 | 21 |

## Monte Carlo de momentum

10.000 caminhos por linha. PL final em BRL. ES é a perda média na cauda de 5%. A linha de estresse altera também o cenário de execução.

| Método | P(perda) | PL p05 | PL mediano | PL p95 | DD p95 | ES95 | Pior retorno |
|---|---:|---:|---:|---:|---:|---:|---:|
| monte-carlo | 69.95% | 72036.07 | 92464.08 | 118528.52 | 32.30% | 32.68% | -48.33% |
| bootstrap | 69.44% | 72123.78 | 92520.02 | 118769.54 | 32.12% | 32.26% | -48.45% |
| normal | 69.61% | 72336.92 | 92395.50 | 118897.14 | 32.28% | 32.22% | -46.13% |
| student | 69.85% | 72002.87 | 92638.75 | 118371.59 | 32.28% | 32.61% | -50.46% |
| skew | 68.01% | 71468.19 | 93166.26 | 117813.12 | 33.31% | 33.55% | -53.41% |
| stress-test | 98.91% | 37499.06 | 57465.56 | 85807.96 | 65.27% | 66.28% | -80.06% |
