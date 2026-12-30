# Laboratório quantitativo local
Base 66b8ef3. O motor de pós-negociação mantém o SBE, o WAL e o snapshot originais. O laboratório usa C++23 e os tipos e arredondamentos de base em uma biblioteca independente de acesso à rede.

A [campanha de regressão](../bench/reports/quant/qa.md) cobre 13.200 casos distintos, falhas reproduzíveis e correções de validação.

## Registro de fases
0. Árvore limpa. 18/18 suítes originais. WSL Release sem LTO, perfil rápido, 3.905.184 eventos/s/core no loop e 28.067.400 eventos/s no ingresso. Cadastro e calendário locais, sem preços históricos.
1. Estatística e risco em stats.cpp. A matriz amostral usa T−1. O estimador de correlação constante trabalha com T, inclusive no alvo.
2. Painel de fechamentos sem ajuste e ledger em BRL. Eventos precedem fills. Decisões em t geram quantidades para t+1. Valores monetários ficam em unidades de 0,0001 BRL e quantidades inteiras.
3. Otimização por gradiente e projeção no simplex com tetos. A variante de vários períodos usa projeções sequenciais aproximadas. O resíduo mede deslocamento e não certifica otimalidade global. Status diferente de converged aciona alvo de caixa.
4. CSCV por retorno médio em blocos contíguos iguais, com rankings médios em empates e primeira coluna na seleção empatada. Bootstrap circular e choques condicionais, inferência HAC e ajustes múltiplos em research.cpp.
5. Regressões, fatores, CGO mensal, modelos persistidos e previsão cronológica em models.cpp. O alvo cobre t+1 até t+2. Os cortes de treino e validação só usam alvos completos.
6. A mistura experimental é separada dos artigos. Cinco especialistas técnicos, mais valor e qualidade apenas com fundamentos conhecidos. Interface de anotações desligada por padrão, sem acesso ao simulador.

7. Perfil de CPU, grade de 15 tamanhos e [resultados e evidências](../bench/reports/quant/resultados.md). O código em `src/quant` fica fora da partição de pós-negociação. Os artefatos de pesquisa não alimentam contas ou ordens reais.

## Instalação e execução

No Linux ou WSL2, com toolchain C++23 do projeto, CMake, Ninja, pkg-config, Python 3, liburing, OpenSSL 3 e GTest/GMock de desenvolvimento. Para instalar em Ubuntu 24.04 e reproduzir a partir da raiz, use um diretório de saída novo a cada execução.

```bash
sudo apt install build-essential cmake ninja-build pkg-config python3 liburing-dev libssl-dev libgtest-dev libgmock-dev
cmake -S . -B build-q -G Ninja -DCMAKE_BUILD_TYPE=Release -DMOTOR_RV_LTO=OFF
cmake --build build-q -j 3
ctest --test-dir build-q --output-on-failure
q=$PWD/build-q/src/quant/motor-rv-quant
fees=10,20,10,100,50,100,0
for cmd in compare walk-forward research monte-carlo stress-test experts optimize; do
  "$q" "$cmd" --fees "$fees" --out "$cmd"
done
for method in normal student skew bootstrap; do
  "$q" monte-carlo --fees "$fees" --method "$method" --out "$method"
done
python3 scripts/repetir-quant.py "$q" research replica
build-q/bench/motor-rv-quant-bench --full > grade.csv
python3 bench/quant_methods.py "$q" > metodos.csv
```

O replay requer os arquivos de entrada originais, no mesmo caminho relativo ou absoluto. Verifica o hash do código quantitativo e das entradas, compara CSVs e modelos, omitindo apenas campos de tempo do solver e dos modelos. O hash de código cobre os .hpp e .cpp de src/quant no configure do CMake. Para auditar mudanças em dependências, guarde também o commit da árvore, flags e toolchain. Distribuições da biblioteca padrão podem variar entre plataformas.

Cada comando cria uma pasta exclusiva (`--out`, ou identificador por tempo e PID). O manifesto registra parâmetros, origem, CPU, período, universo, tentativas, falhas na execução e duração no sucesso. Erros de sintaxe anteriores à criação da pasta vão para stderr. O registro é por execução. Para múltiplas comparações, inclua na mesma chamada a família inteira, inclusive variantes decepcionantes. Não há catálogo global de tentativas entre diretórios.

| Comando | Conteúdo e opções |
|---|---|
| validate-data | Lê e valida painel. Sem arquivo gera 505 datas ordinais, 10 ativos e seed 42, configuráveis por `--days --assets --seed`. |
| features | Retornos de 1, 5, 21 dias, volatilidade, log(1+volume) e drawdown em janela de 21. Requer pelo menos 21 dias de formação. |
| analyze | FF5 ex post do retorno médio transversal e série mensal de CGO. Dados ausentes geram diagnóstico. |
| backtest, risk, compare | Geram metrics.csv e um ledger por estratégia. Exemplo `"$q" backtest --strategies momentum --benchmark buy-hold --capital 100000 --lookback 126 --skip 5 --hold 63 --seed 42`. |
| optimize | Fronteira por grade de oito penalidades em todo o painel, uso descritivo. Apenas soluções convergidas entram na fronteira. |
| research | Testes de médias acima de `--rf` e CSCV em retornos líquidos. `--blocks 8 --limit 10000`. |
| monte-carlo, stress-test | `--paths 10000 --horizon 252 --method block --block 10`. Métodos bootstrap, block, normal, student e skew. Controles `--vol 1 --crash 0 --bear 0 --extra-cost 0`. |
| walk-forward | Compara 1/N, buy-hold, linear, ridge, elastic, tree, boost e neural. Exige formação mínima de 50. Grava models.csv e parâmetros RVQ1 por corte. |
| experts | Compara os especialistas técnicos a uniform, risk, lagged e regime. experts.csv contém pesos, scores, regime, razão, risco, exposição e horizonte. |

Use pares de opção e valor, vírgulas sem espaços para listas e ponto decimal. `--strategies` aceita equal-weight, buy-hold, momentum, losers, absolute, minimum-variance, mean-variance, shrinkage, downside, multi, modelos e misturas acima, defensive e liquidity. `--confidence` entre zero e um, por exemplo 0.90, 0.95 ou 0.99. Padrões `--cap 1 --exposure 1 --turnover 1 --sector-cap 1 --lambda 10 --planning 3 --fallback cash`. O modo error interrompe se a estratégia otimizada falhar. O teto setorial se aplica aos planos das estratégias otimizadas. As opções são comuns à CLI, só têm efeito nos métodos pertinentes.

## Contrato de dados e fluxo contábil

```bash
"$q" validate-data --data painel.csv --source fixture
"$q" analyze --data painel.csv --source historico --factors fatores.csv --monthly mensal.csv
"$q" compare --data painel.csv --source historico --calendar calendario.csv --benchmark indice.csv
```

CSV simples UTF-8, sem aspas ou separadores internos, com cabeçalhos exatos. Exemplos sintéticos gerados em [integration.py](../tests/quant/integration.py). Cabeçalho de painel

```text
event_time,available_time,ingestion_time,id,ticker,sector,close_raw,volume,lot,income_raw,split,group,state,member
```

* Uma linha por ID estável em cada data, na mesma ordem. Cadastro completo inclui deslistados. O ticker pode mudar. Datas inteiras crescentes, AAAAMMDD com calendário local do leitor de ingresso. Use o recorte exato de pregões e feriados. Sem calendário a validação é ordinal. Fechamento disponível no próprio dia, ingestão posterior ou igual para proveniência. Atrasos de preço são rejeitados. Não há reconstrução de revisões, o fornecedor deve preservar versões point-in-time e a composição histórica (`member` 0/1).
* Ações ON/PN, units, ETFs e FIIs podem ser representados como instrumentos à vista com preço e distribuição. Sem regras específicas de cada classe. Índices e CDI entram como retornos decimais em `date,return`, a partir do primeiro dia após a formação. Não embutimos séries do Ibovespa, IBrX ou CDI.
* Preços e caixa em décimos de milésimo de real. Use fechamento bruto. Renda por unidade anterior para dividendo ou JCP na data de caixa, uma vez. Fator racional split/group para bonificação, desdobramento e grupamento, normalmente 1/1. Fração residual causa erro. O modelo não separa data ex e pagamento. Proventos em série já ajustada gerariam duplicidade.
* Estados live, halt (valor marcado sem execução), exit (liquidação explícita inclusive zero) e absent (antes de listar ou após sair). Volume em unidades, lote inteiro, 1 para fracionário. Sem preço anterior positivo, o painel de retornos usa zero. Estratégias clássicas excluem ausências na formação. Nos demais modelos e estatísticas agregadas, esses zeros podem distorcer a amostra. A cobertura do fornecedor continua determinante para evitar viés de sobrevivência.
* No dia t o motor recebe renda, ajusta quantidades, cancela pendências afetadas por split e processa saídas. Executa vendas e depois compras originadas no fechamento anterior, por ordem do painel. Aplica lotes, caixa, limites de compra, giro e volume. O saldo não executado expira. Variações de preço e custos podem levar pesos existentes acima do teto. Não há liquidação forçada automática. A estratégia lê o fechamento só após a execução e gera a quantidade para t+1.
* `--participation 100000` limita a 10% do volume observado. `--fees` recebe sete inteiros em ppm, todos zero por padrão, na ordem corretagem, negociação, emolumentos, meio spread, slippage, impacto e manutenção diária. Impacto proporcional à fração executada do volume. Os custos são lançamentos explícitos, sem ajuste adicional no preço. Custos experimentais não representam tabelas da bolsa. `--tax-ppm 0` desliga tributação. O módulo positive-realized-v1 incide sobre ganho realizado positivo por venda, sem compensação ou enquadramento fiscal. Sem aluguel ou alavancagem.
* Caixa de liquidação imediata, custo médio e arredondamento de base. O simulador confere a marca incremental com todas as posições e verifica PL = caixa + posições = capital + renda acumulada + resultado realizado + não realizado − despesas acumuladas. As receitas do dia e os resultados acumulados têm colunas distintas. Valores de custos no ledger também são inteiros raw. Séries de unidades, fills e alvos usam | na ordem do manifesto. Patrimônio zero encerra o ledger. Séries desalinhadas são rejeitadas.

## Referência de métricas

No mínimo dois retornos diários para o relatório. Com P = 252, n retornos, m média, s desvio amostral e f taxa diária constante (`--rf 0`), resultados em frações salvo indicação. Valores ausentes ou razões com denominador zero ficam NA. Valores não finitos e violações contábeis causam erro.

| Medida | Definição |
|---|---|
| Líquido e bruto | r = PL(t)/PL(t−1) − 1. Bruto diário soma despesas do dia/PL(t−1) a r, sobre as mesmas posições. Total = produto(1+r) − 1. |
| Ano | Média aritmética Pm, CAGR = (1+total)^(P/n) − 1, vol = s√P. |
| Risco ajustado | Sharpe = (m−f)√P/s. Sortino troca s por √LPM(2,f). Calmar = CAGR/DD máximo. |
| Drawdown | Máximo de 1−PL/pico, positivo. Maior duração abaixo do pico e pregões do fundo máximo à recuperação. Sem recuperação fica NA. |
| Perdas | LPM(p,a) = média de max(0,a−r)^p. VaR = quantil empírico da perda −r na confiança c. ES/CVaR = média dos piores n(1−c) retornos com sinal invertido e fração de fronteira. Ganhos podem dar VaR negativo. |
| Benchmark b | Beta = cov(r,b)/var(b), alfa diário = m−f−beta(média(b)−f). Tracking error = sd(r−b)√P, IR = P média(r−b)/tracking error. |
| Frequência e payoff | Hit rate = fração r>0, fator de lucro = soma dos ganhos/módulo da soma das perdas, expectativa = m. Unidade de observação é o pregão. |
| Alocações | Giro acumulado = soma de (compras+vendas)/PL pré-execução. Exposição e concentração médias incluem o saldo inicial e usam soma de pesos e soma dos quadrados. Custos e imposto do relatório em BRL separados. |


## Rastreabilidade científica

Todos os métodos são implementações de engenharia para pesquisa local. Nenhum resultado abaixo reproduz os resultados econômicos dos autores. Código em [src/quant](../src/quant), casos GoogleTest em [test_quant.cpp](../tests/quant/test_quant.cpp) e custos de ponta a ponta em [methods.csv](../bench/reports/quant/methods.csv). IMPLEMENTED indica que o método da linha está disponível. A avaliação com séries brasileiras reais permanece BLOCKED_BY_DATA.

| Paper | Método | Implementação | Testes | Benchmark | Status |
|---|---|---|---|---|---|
| [01 Markowitz](https://doi.org/10.1111/j.1540-6261.1952.tb01525.x) | μ, Σ, fronteira e tetos | stats, portfolio | Moments, Frontier, AllocationProperties | optimize | IMPLEMENTED |
| [02 Ledoit e Wolf](https://ledoit.net/Honey_2004.pdf) | Correlação constante | stats | Moments, integration.py | shrinkage | IMPLEMENTED |
| [03 DeMiguel et al.](https://doi.org/10.1093/rfs/hhm075) | 1/N e manutenção | portfolio, simulation | Causal, integration.py | compare | IMPLEMENTED |
| [04 Jegadeesh e Titman](https://doi.org/10.1111/j.1540-6261.1993.tb04702.x) | Formação, ranking, skip, manutenção | portfolio | Causal | momentum, losers | PARTIAL |
| [05 Fama e French](https://www.sciencedirect.com/science/article/pii/S0304405X14002323) | 2×3, importação, OLS | models, main | Factors, integration.py | analyze FF5 | PARTIAL |
| [06 Gu, Kelly e Xiu](https://doi.org/10.1093/rfs/hhaa009) | Previsão cronológica | models | Models, integration.py | walk-forward | EXPERIMENTAL |
| [07 Novy-Marx e Velikov](https://www.nber.org/papers/w20721) | Custos e bandas de seleção | simulation, portfolio, tax | CostMonotone, FeesAndTax | compare | PARTIAL |
| [08 Boyd et al.](https://stanford.edu/~boyd/papers/cvx_portfolio.html) | Planejamento convexo aproximado | portfolio | Frontier, AllocationProperties | multi | EXPERIMENTAL |
| [09 Bailey et al.](https://www.davidhbailey.com/dhbpapers/backtest-prob.pdf) | CSCV e PBO | research | Selection | research | IMPLEMENTED |
| [10 Harvey et al.](https://www.nber.org/papers/w20592) | Inferência e multiplicidade | research | Selection | research | PARTIAL |
| [11 Araújo e Montini](https://revistas.usp.br/rausp/pt_BR/article/view/102887) | LPM, VaR, ES e otimização | stats, portfolio | Risk, TailLevelsAndLimits, Paths | risk | PARTIAL |
| [12 Silva et al.](https://doi.org/10.1590/1808-057x20241894.pt) | CGO, quantis e Fama–MacBeth | models | Factors, integration.py | analyze mensal | EXPERIMENTAL |

### Escolhas e limites da leitura

O acesso foi parcial para 01, 03, 04, 05, 07, 10 e 11, com metadados, resumos ou trechos indexados. O DOI de 03 não forneceu o texto integral. Para 02 usamos o [apêndice indexado do autor](https://ledoit.net/honey.pdf#page=13), para 05 a [definição 2×3 da biblioteca de French](https://mba.tuck.dartmouth.edu/pages/faculty/ken.French/Data_Library/f-f_5_factors_2x3.html), para 07 o [working paper](https://www.nber.org/system/files/working_papers/w20721/w20721.pdf) e para 12 as [equações da versão em inglês, página 5](https://revistas.usp.br/rcf/es/article/download/232377/210618/735025#page=5). Os parâmetros locais não foram calibrados nas bases desses autores.

1. A média é incremental. Para retornos centrados y, Σ = yᵀy/(T−1) e correlação = cov/(sᵢsⱼ). O problema maximiza wᵀμ − λwᵀΣw. Projeção por bisseção de w no simplex com teto individual, orçamento total por padrão. Variância mínima usa μ=0. Não inverte Σ. A grade de λ aproxima a fronteira e pode omitir soluções sem convergência.
2. Variante de correlação constante, com S = yᵀy/T. Na diagonal Fᵢᵢ=Sᵢᵢ. Fora dela Fᵢⱼ=ρ√(SᵢᵢSⱼⱼ), onde ρ é a média das correlações definidas. Para pares ordenados distintos defina A=yᵢyⱼ−Sᵢⱼ e B=yᵢ²−Sᵢᵢ. O numerador é Σ E[A²−ρ√(Sⱼⱼ/Sᵢᵢ)BA]. Divida por T‖S−F‖² e limite a [0,1]. Se S=F, δ=0. Pares com variância zero ficam fora da estimação. Resultado δF+(1−δ)S. O teste diferencial independente compara δ não trivial com tolerância relativa 1e−10. Razão mínimo/máximo dos pivôs de Cholesky é um diagnóstico, sem garantia de condicionamento espectral.
3. 1/N entre elegíveis, limitado pelos tetos. Buy-hold compra no primeiro sinal e conserva o saldo. Restrições podem deixar caixa residual. Custos incidem inclusive na formação inicial.
4. Momentum = produto de (1+r) na formação −1, equivalente à razão de preços sem eventos. Experimente 21, 63, 126, 189 ou 252 pregões, com manutenção independente. Formação termina em t−skip. Absolute exige retorno positivo. Losers inverte ranking. Carteiras long-only sem coortes sobrepostas e sem perna vendida.
5. CSV `date,available,rf,MKT,SMB,HML,RMW,CMA` em frações para cada dia a partir do segundo. Uso apenas ex post com divulgação até o corte final. OLS de r−rf em intercepto e cinco fatores por QR, resíduos, razão de pivôs e IC normal ±1,96 erros clássicos, com mais linhas que parâmetros. A API five_factors requer size, book_market, profit, investment divulgados até a decisão e retornos seguintes para mensurar os fatores. Usa mediana de tamanho, percentis 30/70 do próprio universo e pesos de capitalização. SMB é a média dos três spreads de tamanho. HML e RMW usam alto menos baixo e CMA inverte. Rejeita células vazias. Não há importador de balanços, regras NYSE ou vintage automático.
6. Para cada corte, treino expansivo desde o índice 21, último quarto aproximado reservado à validação e teste nos próximos hold pregões. O sinal t prevê o retorno entre t+1 e t+2. Só entram rótulos já encerrados no corte de cada etapa. Normalização por treino. Penalidades candidatas 0,001 e 0,01 onde cabíveis, escolhidas por soma dos erros quadráticos. Linear usa QR. Ridge e elastic usam descida coordenada. Tree é uma árvore de profundidade um, boost agrega árvores rasas e neural usa camada tanh aleatória fixa e ajusta a saída. Importância é heurística. R² contra zero = 1−Σerro²/Σreal², MAE = média absoluta do erro, RMSE = raiz da média quadrática, IC = correlação previsão/real e rank IC usa postos médios, agrupando ativos e dias por janela. O horizonte da posição pode exceder o do rótulo. Sem seleção automática por retorno. Histórico com lacunas e liquidez futura condicionam a amostra avaliável.
7. Entrada nos primeiros 10% e manutenção nos primeiros 20% por padrão, via `--entry --keep`. São hipóteses. Efeito econômico é calculado pelo ledger, sem inferir significância pela rentabilidade.
8. Plano com previsões constantes por horizonte, risco quadrático, manutenção linear e custo de mudança proporcional a √(Δw²+0,001²). Usa cinco taxas lineares, impacto efetivo só no ledger. Limites de negociação estimados pelo volume conhecido e capital inicial. Executa apenas o primeiro vetor, recalcula a cada rebalanceamento. Projeções sequenciais com até 80 passagens, tolerâncias 1e−8 para deslocamento L1 e violação. Até 2.000 iterações simples e 20.000 multi. Infeasible_projection registra falha de projeção, sem prova de inviabilidade matemática. Sem certificado KKT.
9. CSCV divide a série em blocos pares (2 a 60), pelo menos duas datas por bloco, corta a sobra final e enumera metades complementares. Logit = ln(w/(1−w)), w = posto OOS crescente do vencedor IS/(N+1). PBO = fração de logits ≤0. Degradação = média IS − média OOS. Acima de limit sorteia subconjuntos com reposição entre sorteios. A validação preditiva continua cronológica.
10. Média do excesso, erro HAC por autocovariâncias com pesos Bartlett até cinco defasagens. t = média/erro, p bilateral e IC95 assintóticos normais. Bonferroni multiplica por N, Holm usa máximo cumulativo de (N−i+1)pᵢ, BH mínimo reverso de Npᵢ/i, postos crescentes e limite 1. Hipótese sem erro estimável permanece NA e conta na família. BH pressupõe condições de dependência, estratégias correlacionadas exigem cautela. Não se reproduz o inventário de fatores publicado.
11. A estratégia downside minimiza LPM(2,0) nos cenários da janela. Parametrização normal ou Student com 5 graus de liberdade padronizada, assimetria (1−Z²)/√2, bootstrap simples e blocos circulares. Simula a série líquida univariada. Stress divide volumes por quatro antes do replay, dobra volatilidade, impõe queda de pelo menos 25% no meio, adiciona 0,0003 de baixa e 0,0005 de custo diário, com piso −100%. O choque de correlação mistura Σ e σσᵀ em partes iguais para a variância de 1/N, separado das trajetórias. Percentis por interpolação linear. Recuperação média condicional aos caminhos recuperados. Probabilidades condicionadas às hipóteses, sem garantia de retorno.
12. CSV `month,price_raw,volume,shares` em AAAAMM consecutivos, preço positivo, volume e ações em unidades compatíveis. Para V=volume/shares entre 0 e 1, peso de n meses atrás = V(t−n) vezes produto de 1−V nas datas seguintes até t−1. RP = média dos preços dos 36 meses anteriores ponderada por esses pesos normalizados. CGO = (P−RP)/P, exige 37 meses e massa positiva. A linha quantílica minimiza a perda u(q−1[u<0]) em sete quantis para retorno seguinte versus CGO quando há ao menos dez pares e variância. Fama–MacBeth via API calcula regressões transversais e médias dos coeficientes com HAC. Sem painel real ou identificação causal do efeito disposição.

## Extensão de especialistas e inferência

`experts.cpp` combina tendência, reversão, risco mínimo, defesa e liquidez. Valor e qualidade dependem de fundamentos datados fornecidos à API. Mistura uniforme, inverso de risco, retorno passado defasado ou regras de regime. O regime avalia falta de liquidez em um terço do painel, volatilidade diária acima de 2%, tendência acumulada aproximada fora de ±5%, volatilidade abaixo de 0,3% ou lateralidade, nessa prioridade. Os modos não uniformes penalizam mudança de pesos por 1/(1+giro proposto). O modo defasado fica em caixa se falta histórico e limita o expoente da pontuação a [−1,1]. O cálculo defasado usa especialistas técnicos e retornos brutos como aproximação.

`LocalReader` é uma interface opcional para anotação com validação de esquema, documento, modelo, corte temporal, rótulo e confiança, com registro de auditoria. Sem adaptador de inferência instalado ou acesso a ativos, métricas e ordens. O funcionamento padrão dispensa IA.

## Handoff local

Alterado o laboratório quantitativo, comandos, testes e evidências sintéticas. Próximo passo executável é validar um painel licenciado com composição histórica, deslistagens e datas de divulgação, depois medir o erro de otimização contra um solucionador independente. Não foi declarado marco científico concluído.
