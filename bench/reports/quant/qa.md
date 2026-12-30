# Campanha de regressão quantitativa de 30/12/2026

Base publicada c6096fb. WSL2, Linux, CPU, entradas sintéticas. O [executor](../../../tests/quant/campaign.py) cria um diretório temporário por caso e usa subprocessos reais com prazo de 15 segundos por chamada. Cada caso tem grupo e índice determinísticos. Semente = 42.000.000 + 100.000 × posição do grupo + índice, começando em zero.

## Resultados

| Grupo | Casos em Release | Falhas na base | Falhas após correção | Verificação |
|---|---:|---:|---:|---|
| ledger | 1.000 | 0 | 0 | Reconstrução inteira de caixa, posições, lotes, liquidez, corretagem e PL |
| risk | 1.000 | 0 | 0 | VaR, ES, desvio amostral e retorno por cálculo independente |
| causal | 1.000 | 0 | 0 | Alteração dos dez dias finais em doze estratégias |
| models | 1.000 | 0 | 0 | Causalidade das seis famílias e igualdade do primeiro modelo salvo |
| solver | 1.000 | 0 | 0 | Oito penalidades por fronteira, limites, soma de pesos e convergência |
| paths | 1.000 | 0 | 0 | Cinco distribuições, repetição por seed, probabilidade e ordem dos percentis |
| cscv | 1.000 | 0 | 0 | Enumeração independente, logits e PBO |
| invalid_panel | 1.000 | 62 | 0 | 16 mutações do painel |
| invalid_args | 1.000 | 0 | 0 | 16 classes de opções inválidas |
| benchmark | 1.000 | 500 | 0 | Datas, comprimento, linha duplicada e CRLF |
| cgo | 1.000 | 600 | 0 | Referência de pesos mensais, giro inválido no último mês e CRLF |
| factors | 1.000 | 500 | 0 | Corte temporal, duplicatas, CRLF, resultados finitos e intervalos |
| Total | 12.000 | 1.662 | 0 | 15.000 chamadas por versão |

As contagens incluem rejeições esperadas. Cada índice usa uma semente própria. Vários casos exercitam a mesma regra. As 1.662 ocorrências representam quatro classes principais de falhas de importação. O tempo de execução de 80,64 s na base e 90,30 s após a correção inclui geração de arquivos e subprocessos, com paralelismo e carga distintos. Não é uma comparação de desempenho.

A rodada exploratória inicial apontou 1.912 falhas. O teste FF5 contava como estimativa uma linha separada que indicava a ausência da série CGO. Corrigido o teste, a execução completa na mesma base retirou 250 falsos positivos. A tabela usa o mesmo executor nas duas versões.

Uma campanha adicional, com índices de 1.000 a 1.099 em cada grupo, passou em 1.200/1.200 casos sob ASan/UBSan. São 13.200 pares distintos de grupo e índice e 16.500 processos na versão corrigida. Veja [resumos e hashes](qa-summary.json).

Na máquina da execução, a pasta local `build/quant-local/qa-20261230/` preserva os logs, os CSVs por índice, as falhas JSONL, o binário de controle `motor-rv-quant-c6096fb` e a nova pasta `combined`. O diretório de build é ignorado pelo Git. O executável `build/quant-local/motor-rv-quant` contém as correções. O experimento anterior em `build/quant-local/combined` permanece associado ao binário de controle.

## Reprodução das falhas

O índice i abaixo varia de 0 a 999 inclusive. A divisão modular permite identificar todos os casos que falharam.

| Grupo e condição | Ocorrências | Diagnóstico |
|---|---:|---|
| invalid_panel, i % 16 = 15 | 62 | Campo extra vazio no fim da linha aceito |
| benchmark, i % 4 = 0 | 250 | Arquivo válido em CRLF recusado |
| benchmark, i % 4 = 1 | 250 | Última linha duplicada ignorada |
| cgo, i % 5 = 1 ou 2 | 400 | Giro negativo ou superior a um no mês atual aceito |
| cgo, i % 5 = 3 | 200 | Arquivo válido em CRLF recusado |
| factors, i % 4 = 1 | 250 | Última linha duplicada ignorada |
| factors, i % 4 = 3 | 250 | Arquivo válido em CRLF recusado |

Quatro testes de API adicionais em C++ falharam na base, com 11 verificações violadas. MalformedModel encontrou tipos RVQ1 desconhecidos ou incompatíveis com os parâmetros. NonfiniteFeatures detectou que a árvore conseguia emitir um valor com NaN ou escala zero. InvalidHistory detectou aceitação de retornos menores que −100%, multiplicador de volatilidade infinito e giro mensal negativo. InvalidFactors expôs saídas inválidas ao receber taxa ou retorno não finito. Todos passaram após as correções. A integração também exige erro explícito quando não há 21 retornos para extrair features.

## Verificação e reprodução

Release e ASan/UBSan passaram 20/20 suítes cada. TSan Clang 18 passou nas duas suítes quantitativas. Os quatro novos testes C++ integram os 19 casos da suíte test_quant. Em novo experimento com 22 estratégias, 157 arquivos de modelo e CSV coincidiram byte a byte com a versão publicada, excluindo manifesto e CSVs com tempos de execução. O replay da versão corrigida também passou. O hash do código mudou. Use o executável correspondente ao manifesto para repetir experimentos anteriores.

Com os builds descritos no [guia](../../../docs/quant.md), a partir da raiz do repositório, use pastas novas para preservar as evidências.

```bash
q=build-q/src/quant/motor-rv-quant
python3 tests/quant/campaign.py "$q" build/qa-release --workers 5
python3 tests/quant/campaign.py "$q" build/qa-caso --group invalid_panel --start 15 --count 1
UBSAN_OPTIONS=halt_on_error=1 python3 tests/quant/campaign.py build-san/src/quant/motor-rv-quant build/qa-san --start 1000 --count 100 --workers 3
```

Para obter o controle, use o mesmo arquivo campaign.py apontando para o binário compilado a partir de c6096fb. A saída cases.csv lista cada índice, resultado e quantidade de processos. failures.jsonl registra comandos e sintomas para repetir cada falha, e summary.json inclui o SHA-256 do binário. O executor retorna código 1 se houver falhas.

## Limites

A campanha investiga um conjunto finito de condições. Não comprova a correção de toda entrada possível, a adequação econômica com dados reais ou a otimalidade do solver em alta dimensão. A [CI de c6096fb](https://github.com/ktfth/motor-rv-didatico/actions/runs/52762858430) passou nos builds e testes, mas falhou no clang-tidy 20. Os seis diagnósticos registrados ficam fora do laboratório em arquivos já existentes. Permanecem pendentes a conversão de tamanho em metrics_server.cpp:233, os ramos repetidos em ingress_pipeline.cpp:145, a conversão em ingress_pipeline.hpp:33 e os avisos de padding e conversões em tcp_server.cpp:33,144,156. A análise interrompida não permite concluir que outros arquivos estejam livres de avisos.
