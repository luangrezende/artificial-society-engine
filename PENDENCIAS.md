# Pendências

**PEND-003 · P3 · Validação real das Fases 1–3: falta a suíte de 3 dias (2026-12-04)**
- Feito: proof-of-life real; suíte de 1 dia completa (36 runs, `docs/reports/experiments.md`); the-thousand de 1 dia
  rodou e expôs o defeito do poço único (corrigido).
- O quê falta: suíte de 3 dias pausada pelo dono às 17:46 com 14 de 36 runs prontos em `runs/days-3` (01–04 e
  05a seeds 1–2); faltam 05a seed 3 (pasta parcial, sem summary; o run refaz e põe o histórico de lado), 05b, 05c,
  06–10 e o the-thousand de 3 dias. Depois, seção de 3 dias e do the-thousand no relatório, ROADMAP fases 2–3, README.
- Como retomar: `powershell -ExecutionPolicy Bypass -File build\chain-final.ps1` (usa `build\frozen-3d\ase.exe`
  para 01–10 e `build\frozen-1000\ase.exe`, com a correção do poço, para o the-thousand; pula seeds com `summary.json`).
  ~3 h para 01–10 e ~1,5 h para o the-thousand; GPU e Ollama ficam ocupados.
- Aceite: 36 runs de 3 dias + the-thousand com conservação OK e as seções escritas com os números dos `summary.json`.

**PEND-004 · P3 · Integração nativa com a API C do llama.cpp (2026-12-04) — medida 2026-12-05; adoção com o dono**
- Feito: protótipo de medição `tools/inference_bench/native/` (liga os DLLs b12977 com os headers do mesmo build,
  sem `nvcc`). Mesmos 96 prompts, mesma gramática GBNF e mesmos amostradores, 16 sequências: nativo 1,6–2,5× o
  servidor com `--kv-unified` (Qwen3.5-0.8B 4,16 × 1,91; 4B 3,81 × 2,36; Gemma-4-E2B 7,67 × 3,01 decisões/s),
  validade 100 %. O ganho vem de amostrar as sequências em paralelo e testar a gramática no top 40 antes do
  vocabulário inteiro; com a amostragem igual à do servidor o nativo é só 17–23 % mais rápido. Evidência:
  `benchmarks/results/pend004-native-vs-server-2026-12-05.json`, `docs/reports/inference-benchmark.md`, ADR 0003.
- Decisão do dono (2026-12-05): construir o backend no motor (`docs/DECISIONS.md`). Feito: `inference.backend =
  "native"` (`src/inference/native_backend.cpp`, `native_text.cpp`), suíte 238/238 + `Native*` 9/9 com Qwen3.5-0.8B e
  com o blob do `gemma4:e4b`. A revisão achou e foi corrigido: Gemma sem BOS (tokenização sem `add_special`),
  `llama_get_logits_ith` em paralelo, engine reaproveitado com config diferente, modelo preso na VRAM quando o formato
  de chat falha, DLLs carregados por engine, exceção do schema e espera sem `timeout_ms`.
- Limite do protótipo: `native_bench` também tokenizava sem BOS, então as linhas Gemma-4-E2B do JSON de 2026-12-05
  rodaram sem BOS no nativo (o servidor põe BOS); a validade com gramática não muda, a qualidade daquelas linhas não
  vale. Corrigido no `native_bench.cpp`.
- Por que ficou: falta o A/B no motor (`runs/native-ab/run.ps1`: 05a, 1 dia, servidor `--kv-unified` × nativo, mesmo
  exe `build/native-fix`, depois `ase replay` da rodada nativa).
- Como fechar: aceite = decisões/s ≥ 1,5× o servidor, validade e coerência (mortes, ações) não piores, replay da
  rodada nativa sai 0; registrar em `docs/reports/inference-benchmark.md` e ADR 0003/0007.

**PEND-009 · P3 · Agentes quase não transferem recursos (2026-12-04)**
- O quê: nos 36 runs de 1 dia houve 0 presentes, 0 ajudas dadas e 19 trocas aceitas; no Pure LLM o `gemma4:e4b`
  nunca escolheu `give`, `ask_help`, `propose_trade` nem `share_info` em 5.354 decisões, embora estivessem no menu
  (ex.: agente com fome 82, carregando madeira, ao lado de conhecidos). Sem transferência não há economia nem
  cooperação para medir, que é o centro dos experimentos 02, 08 e 10.
- Por que ficou: separar modelo, prompt e horizonte curto pede experimento próprio; a suíte de 3 dias mostra o
  efeito do horizonte.
- Evidência: `docs/reports/experiments.md` (seção "Behaviour the runs exposed"), `runs/05a-mode-pure-llm/seed-*/export/decisions.jsonl`,
  `ase repl --load runs/05a-mode-pure-llm/seed-1/society.snap` → `inspect prompt 12`.
- Como fechar: A/B no mesmo snapshot (prompt com consequência das ações sociais, ex.: "ask_help: a neighbour may
  give you food"; outro modelo; temperatura) contando ações sociais escolhidas; aceite = causa identificada e, se for
  prompt, taxa de transferência > 0 sem queda de validade.
- Feito 2026-12-05: `cognition.prompt_social_hints` (padrão desligado) diz no menu o que o motor de fato faz: quem
  recebe um presente passa a confiar mais; pedir e trocar, o outro decide e quem confia aceita mais. Teste
  `SocialHintsSayWhatGivingAndAskingDoOnlyWhenAsked`. A/B rodando: `experiments/sweeps/pend009-social-prompt.json`
  (05a, 5 seeds: sem nada, PEND-013, dicas, os dois, temperatura 1,0, `gemma4:12b`), exe `build/prompt`.

**PEND-016 · P4 · Softmax sobre instintos sobrevive mais que o modo só instinto (2026-12-04)**
- O quê: rede congelada (escolha por softmax sobre instintos na temperatura do genoma) supera o `utility_decide`
  (melhor escore + estatística de estratégia + ruído): GENESIS Δ vivos +4,22 ± 1,57, vila +10,1, 120 dias +5,0.
- Por que ficou: muda o comportamento padrão do modo Baseline e de todos os experimentos 01–10; fora do pedido.
- Evidência: `runs/sweeps/pend012-final/report.md`, `pend012-village`, `pend012-generations`.
- Como fechar: medir qual parte explica (softmax × estatística de estratégia × ruído) e decidir com o dono se o
  Baseline passa a amostrar; aceite = varredura pareada com IC e experimentos 01–10 refeitos.
- Feito 2026-12-05: decomposição (`docs/reports/pend016-instinct-choice.md`): a estatística de estratégia é o que mais
  prejudica (vila −11,4 ± 3,1 vivos) e o softmax ajuda sozinho (vila +5,3 ± 2,2). Dono decidiu softmax sem a
  estatística (`docs/DECISIONS.md`); padrão novo em `cognition.utility`, testes em `test_observation.cpp`.
- Falta: terminar de refazer 01–10 em `runs/pend016/` (rodando com gemma4:e4b, ~10 min por rodada; LLM disputado
  com a sessão da psique) e registrar a tabela no relatório.

**PEND-013 · P3 · Prompt do LLM ainda não vê motivos nem sinais de fome dos outros (2026-12-04)**
- O quê: a observação tem `motives` e `looks_hungry/looks_thirsty` (usados pelo instinto e pela rede), mas
  `render_prompt` não os mostra; no Hybrid/Pure LLM o modelo decide sem os valores do próprio agente.
- Por que ficou: mudança de prompt exige A/B no mesmo conjunto (regra de IA do projeto) e GPU livre.
- Como fechar: A/B no mesmo snapshot (com e sem as linhas), contar ações sociais e validade; liga com PEND-009.
- Feito 2026-12-05: `cognition.prompt_inner` (padrão desligado) mostra ao LLM o que mais e o que menos importa ao
  agente (de `motives`, em palavras comuns) e "looks hungry/thirsty" de quem está perto; testes
  `PromptShowsOwnValuesAndOthersDistressOnlyWhenAsked` e `ObservationCarriesThePromptSwitchFromTheConfig`.
- Falta: A/B `experiments/sweeps/pend009-social-prompt.json` (variantes `plain` e `inner`, iguais às do antigo `superseded/pend013-prompt-inner.json`; 05a Pure LLM, 5 seeds; saída em `runs/sweeps/pend013-prompt-inner`) com o `ase.exe` recompilado;
  a GPU e o `build/brain` estão ocupados pelos experimentos 01–10 da PEND-016. Aceite = ações sociais e validade
  com e sem as linhas, e o padrão decidido pela evidência.
- Decisão do dono 2026-12-05: o A/B fica com 4 variantes (`plain`, `inner`, `hints`, `inner_hints`; ~21 h de GPU, fim previsto na manhã de 06/12); temperatura 1 e gemma4:12b saíram para `experiments/sweeps/pend009-extras.json`, a rodar só depois, como experimento à parte.

**PEND-076 · P3 · Trocar config do backend nativo no viewer carrega o modelo duas vezes por um instante (2026-12-05)**
- O quê: `Host::restart` cria o backend novo (`checked_options`) antes de `m.sim.reset()`. Com `inference.backend =
  "native"` e `slots`, `context_tokens`, `native_chat_format`, `native_grammar_top_k` ou `native_lib_dir` mudados, o
  engine novo sobe enquanto o antigo ainda está vivo: duas cópias do modelo na GPU compartilhada até o reset.
- Por que ficou: `src/host/host.cpp` é editado por outras sessões; a ordem atual existe para falhar sem tocar o mundo
  quando o servidor HTTP não responde.
- Evidência: `host.cpp` (`Host::restart`, `checked_options`); `native_backend.cpp` (`shared_engine` com chave
  completa da config, correção do PEND-004).
- Como fechar: com backend nativo e config de inferência mudada, soltar o mundo antigo antes de criar o backend (ou
  medir o pico com `nvidia-smi` e aceitar); aceite = troca de `slots` no viewer sem passar do pico de uma cópia.

**PEND-088 · P3 · Dono de um estabelecimento aberto não recebe renda dele (2026-12-06)**
- O quê: serraria, pedreira e olaria abertas pagam salário do caixa e vendem ao mercado, mas o dono não tem
  retirada nem dividendo; o caixa só volta a ele quando o estabelecimento fecha. Sem isso não dá para seguir o fluxo de
  dinheiro de um negócio por décadas.
- Por que ficou: é decisão de desenho do plano da fase 3 (comércio, dono e preços); fora do escopo da fase 1.
- Evidência: `src/modern/establishments.cpp` (`production_shift`, `establishments_daily`); `docs/ODD.md`, linha
  "Production establishments (modern)".
- Como fechar: decidir na fase 3 entre retirada diária limitada pelo caixa acima do capital inicial e dividendo no
  fechamento. Aceite: o dinheiro de um negócio é rastreável do cliente ao dono no ledger e `money_ok` segue verdadeiro.

**PEND-089 · P3 · Interiores por clique e dica de hover de serraria, pedreira e olaria sem checagem na tela (2026-12-06)**
- O quê: NOT RUN: abrir o interior por clique e a dica de hover dos três prédios de produção no viewer.
- Por que ficou: a captura automatizada não pode fazer clique sintético.
- Evidência: nenhuma captura; o feed do host e os testes de observação cobrem só os dados.
- Também: a dica de um estabelecimento no viewer só tem dados enquanto o feed da sociedade (`watch_society`) está
  ligado; com ele desligado a lista `town.establishments` fica vazia e a dica sai sem caixa, vagas e estoque.
- Como fechar: o dono (ou captura com `--select`/`--tab` sem clique) abre a vila moderna com um estabelecimento aberto
  e confere o interior e a dica; a dica pede o feed da sociedade (ou um feed leve só dos estabelecimentos) quando o
  mouse está sobre um prédio de produção. Aceite: captura de cada um dos três, com a aba Sociedade fechada.

**PEND-090 · P3 · Fase 1 materiais: madeira e pedra não estabelecidas e estabelecimentos fecham cedo (2026-12-06)**
- O quê: a primeira rodada de 16c contra 16d (`runs/16c-materials-local`, `runs/16d-materials-control`) tinha receitas
  que perdiam dinheiro por aritmética (um turno ao preço base pagava menos que o salário). As receitas foram reajustadas
  (serraria 26 madeira, pedreira 18 pedra, olaria 119 tijolos por turno: ao preço base o turno paga o salário base com
  escolaridade média 0,45 e cerca de 20 % de folga; conta no `docs/ODD.md`) e o 16c/16d foi refeito, 5 seeds, 60 dias,
  exe congelado (`runs/phase1-final`). Madeira 9,83 ± 3,37 contra 15,00 ± 0,00 (importação 12): abaixo dos dois nas
  seeds 2 a 5, igual ao controle na seed 1 (só abriu uma pedreira). Pedra 14,46 ± 3,15 contra 17,00 ± 0,00
  (importação 14): abaixo da importação só nas seeds 4 e 5. Critério não atingido para nenhum dos dois: "não
  estabelecido". Abertos/fechados por rodada: 1/1, 4/4, 3/3, 8/8, 7/6. Nos 311 turnos de produção das 5 rodadas, 183 não
  acharam madeira ou pedra a 4 quadras, 54 tinham o depósito cheio porque a venda ao mercado parou, 74 colheram algo;
  36 salários não foram pagos.
- Limite do reajuste: a folga de ~20 % vale ao preço base. Com o mercado cheio o preço cai a 0,8 × base e o atacado vira
  madeira ⌊6,4 × 0,6⌋ = 3 e pedra ⌊8 × 0,6⌋ = 4: serraria 78 e pedreira 72 por turno contra salário 86, então a folga
  some na saturação (`src/world/buildings.cpp`, `src/modern/establishments.cpp`).
- Tijolo (resolvido na fase 2, 2026-12-06): o prédio de apartamentos usa 60 tijolos, a olaria abre e o mercado importa
  tijolo (`Establishments.BrickworksNoLongerWaitsForABuildingThatUsesBrick`, `Materials.BrickIsImportedOnceABuildingUsesIt`).
- Rotatividade de `free_slot` (resolvida pela correção da PEND-097, 2026-12-06): a vaga só abre quando o caixa paga o
  salário do próprio candidato pelo `production_wage` único, mais o insumo do turno
  (`Establishments.AVacancyIsOfferedOnlyWhenTheTillPaysThatWorker`). Quanto dos 36 salários não pagos do 16c vinha disso
  continua sem medida; o 16c/16d não foi refeito.
- Por que ficou: com a aritmética certa, o fechamento vem do mundo (fonte esgotada perto do prédio, mercado cheio);
  decidir se o prédio procura recurso mais longe, se a fonte se regenera ou se a venda vai além do mercado é desenho
  da fase 2/3, e o critério já estava fixado.
- Evidência: `runs/phase1-final/16c-materials-local/seed-*/summary.json` e `runs/phase1-final/16d-materials-control/seed-*/summary.json`
  (`metrics.modern.materials`); eventos `action_completed` e `job_changed` em
  `runs/phase1-final/16c-materials-local/seed-*/history.db`; `docs/ODD.md`, "Result: local production of materials";
  `src/modern/establishments.cpp` (`free_slot`, `production_shift`).
- Como fechar: dar à produção um alcance de fonte que acompanhe o esgotamento (ou fonte que regenera) e uma saída
  para o estoque além do mercado; repetir 16c/16d nas mesmas seeds.
  Aceite: madeira ou pedra abaixo do controle e de `material_import_cost` nas 5 seeds.

**PEND-091 · P3 · Custo do tick: 10 pessoas na vila moderna (2,3 a 3,5 vezes a referência de antes da fase 1), 300 pessoas e comércio (2026-12-06)**
- O quê: `ase bench-scale --config config/default.json --mode baseline --sizes 10,300`, mesma versão compilada (não registrada
  nos JSON); referência medida antes da fase 1 (`bench-before.json`): 10 pessoas 4,09 e 300 pessoas 4,85 µs por agente.
  A máquina foi compartilhada com outras sessões e a carga não foi registrada por execução; só o par intercalado
  liga/desliga é comparação sob a mesma carga. 300 pessoas, produção ligada (n = 7, faixa 4,89 a 10,6): 4,894
  (`final1`), 9,301 (`final2`), 8,231 (`final3`), 5,032 (`pair1-on`), 4,925 (`pair3-on`) e, da revisão, 9,5 e 10,6 (sem
  JSON). 300 pessoas, produção desligada (n = 4, faixa 4,43 a 9,4): 4,816 (`noprod`), 4,431 (`pair2-off`), 4,433
  (`pair4-off`) e, da revisão, 9,4 (sem JSON). Diferenças par a par ligado/desligado no par intercalado: com 300 pessoas, +11 a +14 %
  (+11,1; +11,2; +13,5; +13,6). Nas execuções da revisão, sob carga não registrada, ligado (9,5 e 10,6) e desligado (9,4)
  ficaram na mesma faixa. O orçamento de +25 %
  fica como "sem regressão dentro do ruído", não estabelecido como +1 %. 10 pessoas, ligado: 9,603; 10,621; 14,164;
  11,274; 10,164 (faixa 9,6 a 14,2); desligado: 3,15 (`noprod`), 2,787 (`pair2-off`), 3,444 (`pair4-off`).
  A causa é o custo fixo por tick de `observe_production`/`modern_open_check` (busca de lote por tipo de produção).
  Hipótese não medida: o scan compartilhado entre os tipos baixou esse custo.
- Por que ficou: com 300 pessoas, contra o controle sob a mesma carga (par intercalado), a produção custa +11 a
  +14 %, dentro do teto de 25 %. Contra a referência de antes da fase 1, as 7 execuções vão de +1 % a +119 % por causa
  da carga da máquina, sem regressão estabelecida. Com 10 pessoas o custo é +135 % a +247 % sobre a referência, e é isso
  que esta pendência trata. Baixar mais pede invalidar o cache do lote por
  mudança do mundo (estradas, prédios, recurso), não por tick, sem quebrar o retomar de snapshot.
- Evidência: `docs/reports/data/growing-city-phase1/bench-*.json` (before, final1..3, noprod, pair1..4); subsystem
  `cognition` 0,085 ms contra 0,019 ms com produção desligada com 10 pessoas. Outras sessões rodando deixam as medidas
  ruidosas.
- Como fechar: chavear o cache de `spot_candidates` num contador de revisão do mundo (sobe quando muda estrada,
  prédio, terreno ou recurso) em vez do tick; isso tira o scan por tick e, ao mesmo tempo, deixa a leitura do viewer
  entre passos sem efeito no passo sem precisar zerar o cache no começo de cada `Simulation::step`. Aceite: 10 pessoas
  até +25 % da referência e mesmo `state_hash`; repetir o par de 300 pessoas numa máquina quieta, várias vezes.
- Andamento 2026-12-06 (fim da fase 2, moradia): 4 rodadas intercaladas exe da fase 1 × exe congelado da fase 2 com
  `modern.housing` ligado e desligado, CPU da máquina a 61–86 % antes de cada execução
  (`docs/reports/data/growing-city-phase2/bench-{p1,p2on,p2off}-{1..4}.json`). 300 pessoas: fase 1 6,724 ± 1,871,
  ligado 5,866 ± 0,298, desligado 5,767 ± 0,400 µs por pessoa; ligado × fase 1 par a par +12,7; −36,2; −0,4; −10,6 %,
  dentro do teto. 10 pessoas: fase 1 9,359 ± 1,078, ligado 12,999 ± 1,877, desligado 13,991 ± 3,212 (+39 % sobre a fase 1
  com a chave ligada ou desligada): o aumento vem do que os dois braços têm em comum (lote de rua, extensão de rua e as
  mudanças de outras sessões no mesmo build), não dos tipos de moradia. Causa não medida por subsistema.
- Também (ex-PEND-123): com 300 pessoas o exe congelado da onda de correções da fase 2 gastava 7,439 e 6,621 µs por pessoa por tick contra 4,638 e 4,742 da fase 1 (+60,4 % e +39,6 %; cognição 0,93–1,00 → 1,80–2,30 ms). Causa achada e corrigida na sessão 90 (06/12): `informal_observe` calculava o preço pedido de todo vizinho à vista antes de cortar para os 4 mais perto e cada preço chamava `holder_at`; agora corta primeiro e pergunta "mercado aberto" uma vez por bairro, mesmo `state_hash` (64ce5b9c3fb7fb48, vila padrão, semente 4, 30 dias). Pares intercalados com 300 pessoas, mesma árvore: cognição 1,10/1,10/1,17/1,32 ms com a observação × 0,91/1,03/0,97/1,18 sem ela; µs por pessoa 5,96/5,97/6,31/7,06 × 5,56/6,15/5,82/6,90 (a 2f media 1,39–1,57 de cognição antes da correção). O que sobra sobre a fase 1 (cognição 0,71–0,73) acompanha o exe da fase 2 sem a venda na rua (0,93–1,00). Medido com a fila GPU rodando outras `ase.exe`. Dados: `docs/reports/data/growing-city-phase2/bench-fw-*.json` e `docs/reports/data/world-economy/pend123-*.json`.
- Também (ex-PEND-134): custo do tick do comércio. `ase run --no-log` de 16g com 250 pessoas, 40 dias, comércio ligado contra `--set modern.commerce=false`, cinco pares em série (sementes 1–5): razão 1,190, 1,179, 1,208, 0,971 e 1,324 (mediana +19,0 %, média +17,4 %, dp 12,7 pontos); por subsistema (razão mediana) ações 1,23, cognição 1,19, percepção 1,18, memória 1,13, economia 1,01. CPU a 100 % com 15 `ase.exe` da sessão 90 antes de cada rodada: a mediana cabe em +25 %, um par não, sem veredito. O `bench-scale` do dia 0 (`bench-c-*`) deixa 10 pessoas 20 % mais rápidas com comércio ligado em todos os pares, sem explicação. Evidência: `docs/reports/data/growing-city-phase3/cost-16g-16h.json`, `cost/load.json`, `cost/{on,off}-N/summary.json`, `summarize_cost.py`.
- Aceite do conjunto (ex-123/134): com a máquina quieta e ≥ 10 pares intercalados, 300 pessoas (fase 2 e comércio ligado × desligado) com mediana e pior par ≤ 1,25 por pessoa por dia; se a razão do comércio passar de 1,25, atribuir pela cognição e ações (observação de bens, `good_options`, 3 checagens de abertura por observação) e reduzi-la; hashes de referência iguais.

**PEND-094 · P3 · Estabelecimento fechado nunca reabre nem é vendido (2026-12-06)**
- O quê: o desenho da cidade que cresce (spec `docs/superpowers/specs/2026-12-05-growing-city-design.md`, decisão 3)
  diz que um estabelecimento fechado pode ser reaberto ou vendido. Hoje o registro fechado fica para sempre e o prédio
  pronto fica ocioso num lote de beira de estrada; no 16c refeito 22 dos 23 abertos fecharam em 60 dias
  (`runs/phase1-final/16c-materials-local/seed-*/summary.json`), e a fase 2 precisa desses lotes.
- Por que ficou: reabrir e vender pedem regra de preço do prédio e de quem pode comprar; fora da onda de correções da
  fase 1.
- Evidência: `src/modern/establishments.cpp` (`modern_on_built` não reabre um registro fechado;
  `Establishments.DailyRetryNeverReopensAClosedEstablishment`).
- Como fechar: um adulto com dinheiro pode reabrir o prédio fechado (novo registro com caixa inicial dele) ou comprá-lo
  do dono vivo; o prédio sem dono vivo vai à venda pela prefeitura. Aceite: teste em que um prédio fechado reabre com
  outro dono, `money_ok` e conservação verdadeiros.

**PEND-095 · P4 · Dica "aqui" do Build para prédios de produção (2026-12-06)**
- O quê: a dica do Build diz "start a new one here (place: here)", mas uma serraria ou pedreira vai para o lote mais
  perto à beira da estrada, a até 30 quadras, e o material carregado só entra se a pessoa estiver a 1 quadra do lote.
- Por que ficou: texto da observação, fora da onda de correções.
- Evidência: `src/cognition/observation.cpp` (caso `ActionType::Build` da dica); `src/actions/actions.cpp` (conclusão do Build).
- Como fechar: a parte de produção da dica diz onde o lote fica (ou "perto da estrada mais próxima") e que o construtor
  da vila abastece a obra. Aceite: teste de observação com o texto novo.

**PEND-096 · P3 · Repetir 10 mil / 10 milionários com o comércio e a cidade aberta (2026-12-06)**
- Andamento 2026-12-06: refeito fechado no motor das 10:37 (filhos desejados, materiais fase 1, moradia parcial), `runs/macro17v2`, seção "Rerun" do relatório: a conclusão sobre os 10 não muda; falta o comércio (fase 3) e a variante aberta.
- O quê: 17a/17b (`docs/reports/macro17-ten-millionaires.md`) rodaram com os canais de hoje (consumo, salário, imposto, herança) e cidade fechada; o dono escolheu "rodar com o que existe" e repetir quando o comércio entrar (`docs/DECISIONS.md` 2026-12-05). Resultado atual: os milionários quase não mexem no resto da cidade porque o dinheiro só sai por consumo e herança.
- Por que ficou: o comércio (estabelecimentos, materiais, moradia da 9e/2f) e a emigração/chegadas/filhos desejados (6a) entraram ou estão entrando depois do exe congelado (`build/macro17/ase.exe`, 2026-12-06 00:09).
- Evidência: `runs/macro17/*/seed-*/summary.json`; configs `experiments/17a-macro-equal.json`, `17b-macro-rich.json` (fixam `departure` e `partner_arrival` em 0; reproduzir o relatório só com `build/macro17/ase.exe`, porque a fase 2 da moradia muda regras nos dois braços).
- Como fechar: quando o comércio estabilizar, rodar 17a/17b com o exe novo (cidade fechada, comparável) e uma variante aberta (`departure`/`partner_arrival` padrão), 5 seeds, mesmo resumo (`tools/summarize_macro.py`). Aceite: relatório novo comparando com este, dizendo por qual canal o dinheiro dos 10 passa a circular (ou que não circula).

**PEND-098 · P3 · Calibração do século medida com a armadilha do farmer (2026-12-06)**
- O quê: as iterações c2–c11 de `docs/reports/century-calibration.md` (saídas, população no fim, desemprego, fome) foram medidas quando o farmer sem colheita ficava sem renda e sem benefício. Com a correção da PEND-093, nos 20 futuros do motor atual as saídas caem de 367 para 0 e os vivos no fim sobem de 77,5 para 132,3; desemprego e estrutura etária também devem mudar.
- Por que ficou: re-medir a calibração inteira é outra tarefa (decisões do dono sobre chegadas e saída foram tomadas com esses números).
- Evidência: `runs/pend093/now-default` × `runs/pend093/fix3-default` (`summary.json`, `village.json`).
- Como fechar: novo ponto de partida no motor atual, 20 futuros por variante (padrão, sem chegadas) e `tools/village_reality.py --from-year 30 --step 25` contra `docs/calibration/brasil-ibge.json`; nova seção no relatório. Aceite: tabela c7 refeita e cada afirmação sobre saída e desemprego conferida.

**PEND-099 · P3 · Chegada de famílias de fora quando há casa e emprego livres (2026-12-06)**
- O quê: a seção 3 do desenho da cidade que cresce (`docs/superpowers/specs/2026-12-05-growing-city-design.md`, "Arrivals") prevê que uma família de fora chegue quando há vaga de emprego e casa ou apartamento livres, com chance que cresce com o que está livre e cai com o preço da comida e do aluguel. Hoje só chega o parceiro de um solteiro (`modern.partner_arrival`).
- Por que ficou: fora da fase 2 (moradia); fica para uma fase posterior, a menos que o dono peça. Também é o que falta para medir os tipos de moradia: no 16e/16f a aglomeração (acima da capacidade + sem casa, dias 10–59) foi 0 nos dois braços nas 5 seeds, então o efeito não foi estabelecido.
- Evidência: `runs/16e-housing-kinds/seed-*/summary.json` e `runs/16f-housing-control/seed-*/summary.json` (`metrics.modern.housing.crowding_mean_10_59`); `docs/ODD.md`, "Result: home kinds and crowding"; `src/modern/migration.cpp` (`modern_arrivals`).
- Como fechar: `modern_arrivals` traz uma família (dinheiro como inflow, genomas e personalidades como fundadores) quando há vaga e casa ou apartamento livres, sorteio pela RNG semeada; teste de conservação e de "sem nada livre ninguém vem"; repetir 16e/16f. Aceite: rodada em que a aglomeração dos dias 10–59 é maior que 0 no controle, e o critério do 16e/16f medido de novo.

**PEND-100 · P3 · Contabilidade de pavimentação duplicada entre a extensão de rua e a trilha do Builder, e salário do Builder em dois lugares (2026-12-06)**
- O quê: `extend_street` (`src/modern/housing.cpp`) e o bloco do Builder que pavimenta a trilha (`src/modern/modern.cpp`, turno do Builder) repetem a mesma conta (pedra importada `kRoadStone` no `ledger.imported` e `ledger.transformed`, tile vira `kPaved`).
- Por que ficou: `modern.cpp` é de outra sessão (90); a extração precisa do acordo dela.
- Evidência: `src/modern/housing.cpp` (`extend_street`), `src/modern/modern.cpp` (caso `Occupation::Builder`, "paved the track").
- Como fechar: um helper único `pave_with_imported_stone(s, p)` chamado pelos dois. Aceite: suíte verde e mesmo `state_hash` na vila moderna e na estabelecida (`7077a6cb97cda5ca`).
- Também (ex-PEND-103): o salário base do Builder (85) está escrito duas vezes, `kBuilderWage` em `src/modern/housing.hpp` e `case Occupation::Builder: return 85` em `src/modern/modern.cpp`; um teste prende os dois (`Housing.TheOwnerPaysTheBuildersLabour`). Fechar: o salário sai de um lugar só e o preço da mão de obra lê dali; aceite: suíte verde e mesmo `labour_price` (4).

**PEND-101 · P3 · Geometria dos bairros reconstruída a partir da posição do mercado (2026-12-06)**
- O quê: `district_cores` (`src/modern/housing.cpp`, início do arquivo) deduz o centro e o raio do núcleo de cada bairro do deslocamento fixo do mercado (2,−1) e do espaçamento `2*core+3` de `lay_district`; se o leiaute mudar, a extensão de rua passa a errar o núcleo vizinho sem aviso.
- Por que ficou: `District` fica em `src/modern/modern.hpp`, compartilhado com outra sessão.
- Evidência: `src/modern/housing.cpp` (`district_cores`); `Housing.AStreetGrowsInsideTheBuildersOwnNeighbourhood`.
- Como fechar: `District` guarda centro e raio do núcleo no `lay_district` (snapshot e hash juntos); `district_cores` lê dali. Aceite: mesmo teste verde e mesmo `state_hash` numa cidade com bairros.

**PEND-102 · P3 · Duas regras de "quem se muda junto" (2026-12-06)**
- O quê: `who_moves_with` (`src/actions/actions.cpp`, mudança de casa) e `household_of` (`src/modern/migration.cpp`, saída da vila) decidem de forma diferente quem acompanha a pessoa; quando um padrasto ou madrasta lidera a mudança, o enteado fica para trás. `home_seekers` (`src/modern/housing.cpp`) recodifica a mesma regra numa passada própria.
- Por que ficou: mudar a regra de família muda trajetórias nos dois cenários modernos; fora do escopo da fase 2.
- Evidência: `src/actions/actions.hpp` (`who_moves_with`), `src/modern/migration.cpp` (`household_of`), `src/modern/housing.cpp` (`home_seekers`).
- Como fechar: uma regra de domicílio só, usada pela mudança, pela saída e pela contagem de quem procura casa. Aceite: teste em que um enteado acompanha a mudança e a saída liderada pelo padrasto; `home_seekers` igual à contagem por pessoa.

**PEND-104 · P3 · Menor sozinho num apartamento vira inquilino, é despejado e não é realojado (2026-12-06)**
- O quê: se os adultos de um apartamento morrem ou saem, o menor que fica vira cabeça do contrato, é despejado depois de 3 dias sem pagar e nunca volta a ter casa, porque a acomodação diária (`settle_households`) só move adultos. Um menor que herda um prédio também não é modelado (o prédio fica com ele sem regra própria).
- Por que ficou: tutela de órfãos é regra de família nova; fora da fase 2.
- Evidência: `src/modern/housing.cpp` (`flat_head`, `housing_daily`), `src/simulation/demography.cpp` (`settle_households`, laço só de adultos).
- Como fechar: o menor sem adulto em casa vai para o domicílio de um parente adulto (ou de um vizinho, com evento), e a herança de um menor fica com quem o acolhe até os 16. Aceite: teste em que o menor órfão de um apartamento passa a morar com um adulto e nenhum menor fica sem casa.

**PEND-105 · P3 · Cidade de 10 mil: olaria aberta quase sem trabalhadores (2026-12-06)**
- O quê: depois da correção da PEND-097, na cidade de 10 mil a olaria fica aberta com o caixa entre o salário de quem tem escolaridade 0 e o dos formados: oferece vaga, mas quem se candidata (formado) custa mais do que o caixa cobre; 4 contratações de oleiro em 24 anos.
- Por que ficou: resíduo registrado na resolução da PEND-097; fechar pede regra de preço ou de salário da olaria, desenho da fase 3.
- Evidência: `runs/pend097-fix/17b-seed2` (`acceptance-counts.json`: "became a brickmaker" 4); `src/modern/establishments.cpp` (`free_slot`, `establishments_daily`).
- Como fechar: o dia em que o caixa não paga o candidato mais barato da cidade conta como prejuízo (a olaria fecha) ou o salário oferecido é o que o caixa cobre. Aceite: na mesma rodada, nenhuma olaria aberta mais de 10 dias sem trabalhador.

**PEND-106 · P4 · Dois trabalhadores contratados contra um caixa só (2026-12-06)**
- O quê: `free_slot` confere o caixa para cada candidato isoladamente; dois contratados no mesmo dia contra um caixa que paga um turno fazem o segundo ficar sem pagamento uma vez ("left: unpaid").
- Por que ficou: efeito raro e de um turno; fora do escopo da fase 2.
- Evidência: `src/modern/establishments.cpp` (`free_slot`, `production_shift`).
- Como fechar: a vaga desconta os salários dos já contratados no turno (`payroll_owed`) antes de oferecer outra. Aceite: teste com caixa de um turno e dois candidatos: só um contratado.

**PEND-107 · P4 · "Financiável" deixa dois prédios de apartamentos em obra ao mesmo tempo (2026-12-06)**
- O quê: um prédio em obra só segura o próximo enquanto o dono pode pagar mais uma unidade (`site_fundable`); quando o dono fica sem dinheiro por um momento, outro investidor pode abrir um segundo prédio, e os dois ficam em obra por um tempo.
- Por que ficou: é a regra escolhida para não travar a cidade com um investidor falido (`Housing.ABrokeInvestorDoesNotHoldBackTheNextBlock`); o efeito é curto.
- Evidência: `src/modern/housing.cpp` (`apartment_under_way`), `src/modern/materials.cpp` (`site_fundable`).
- Como fechar: decidir se "em obra" considera o dinheiro do dono em vários dias (ex.: sem avanço por N dias) em vez de um instante. Aceite: teste em que um dono temporariamente sem dinheiro ainda segura o próximo prédio, e um falido de verdade não.

**PEND-108 · P4 · Desigualdade medida só em dinheiro; prédios de apartamentos são patrimônio (2026-12-06)**
- O quê: a série macro (`metrics.modern.macro`: Gini, participação do topo, mediana) mede só dinheiro; um prédio de apartamentos é propriedade herdável que rende aluguel e não entra na riqueza (achado da sessão 90).
- Por que ficou: precisa de um valor de imóvel (custo de construção, aluguel capitalizado) e de expor donos; desenho de outra tarefa.
- Evidência: `src/modern/modern.cpp` (`sample_macro`), `src/modern/housing.cpp` (`open_flats`, `hand_over_blocks`).
- Como fechar: expor dono e valor de cada prédio no `summary.json` e uma série de riqueza com imóveis ao lado da de dinheiro. Aceite: rodada com prédio herdado em que a riqueza do herdeiro inclui o prédio.

**PEND-109 · P4 · Mudança do dono para o próprio prédio, contratos e despejos invisíveis em `people.json` (2026-12-06)**
- O quê: `people.json` não mostra quem mora sem aluguel no próprio prédio nem a trilha de contratos e despejos de cada pessoa (só os eventos `LeaseSigned`/`Evicted` no `history.db`); o pico de quem procura casa (`home_seekers_peak`) é amostrado uma vez por dia, não no instante em que um prédio é decidido.
- Por que ficou: observabilidade, fora do escopo da fase 2.
- Evidência: `apps/ase/commands.cpp` (`people_json`), `src/modern/housing.cpp` (`housing_daily`, `apartment_start_check`).
- Como fechar: `people.json` ganha apartamento, contrato e despejos por pessoa; o pico passa a ser lido também na decisão de construir. Aceite: rodada 16e em que um despejo e um dono morando no próprio prédio aparecem por pessoa.

**PEND-110 · P4 · Viewer: detalhes da moradia (2026-12-06)**
- O quê: o filtro de população por apartamento do feed não é usado pelo viewer; a captura do tooltip de moradia e do panorama por ano pede hover/rolagem sem clique sintético; um prédio de apartamentos inacabado aparece achatado no mapa 3D; a condição de lote do `scene3d` escreve os nomes dos tipos (`house_small`, `townhouse`) fixos.
- Por que ficou: acabamento visual fora do escopo da tarefa 7; a captura automatizada não faz clique sintético.
- Evidência: `apps/viewer/scene3d.cpp` (condição `b.kind == "house_small" || b.kind == "townhouse"`), `apps/viewer/society.cpp` (seção "Moradia").
- Como fechar: lote marcado por propriedade da linha (família moradia, não bloco) em vez do nome; modelo de obra do prédio na altura proporcional; captura com `--select`/`--tab` e hover via `PrintWindow`. Aceite: capturas claro e escuro do tooltip e do panorama, sem clique sintético.

**PEND-111 · P4 · "Moradores por casa" (`life.household_cap`) engana na vila moderna (2026-12-06)**
- O quê: na vila moderna a capacidade vem do tipo de moradia (por apartamento); `life.household_cap`, rotulado "Moradores por casa", só vale para prédios que não são moradia e para quem não tem casa. O rótulo sugere que muda a capacidade das casas.
- Por que ficou: texto da interface; fora do escopo da fase 2.
- Evidência: `apps/common/texts_pt.hpp` (`life.household_cap`), `src/actions/actions.cpp` (`home_capacity`).
- Como fechar: na vila moderna o rótulo diz para que serve (ou o campo some), com a capacidade por tipo mostrada ao lado. Aceite: captura da tela de configuração com o texto novo.

**PEND-113 · P4 · "you already started a house" para qualquer tipo de moradia (2026-12-06)**
- O quê: a recusa de quem já tem uma obra de moradia própria diz "house" mesmo quando a obra é casa pequena ou sobrado.
- Por que ficou: texto de motor, fora do escopo da tarefa 7; muda a string que o viewer traduz.
- Evidência: `src/actions/actions.cpp` (validação do `Build`), `Housing.AnHeirWithAnInheritedBlockSiteCanStillLayOutTheirOwnHome`.
- Como fechar: a recusa usa o nome do tipo da obra; tradução em `apps/common/texts_pt.hpp`. Aceite: teste com o texto por tipo.

**PEND-115 · P4 · Feed da sociedade conta os moradores por apartamento duas vezes (2026-12-06)**
- O quê: a cada leitura do feed da sociedade, `modern_town` monta `flat_slots` e a contagem por apartamento para os moradores de cada casa e, logo depois, `housing_day` monta tudo de novo para acima da capacidade, sem casa e quem procura casa. É O(pessoas + prédios) a mais por leitura; o custo não foi medido (desprezível com 10 pessoas, talvez não com a cidade de 10 mil, onde o feed já custava +0,5 ms).
- Por que ficou: correção da revisão da tarefa 7 deixada para depois da medição; `modern_town` fica em `src/modern/modern.cpp`, compartilhado com outra sessão.
- Evidência: `src/modern/modern.cpp` (`modern_town`, bloco da moradia), `src/modern/housing.cpp` (`housing_day`).
- Como fechar: medir com `ase bench-observatory --sizes 1000,10000` antes e depois de passar a contagem por apartamento a um helper único usado pelos dois. Aceite: mesmo `TownInfo` (`Host.TownInfoListsHomesWithCapacityAndRent`) e o custo do feed medido nos dois.

**PEND-116 · P3 · Casa paga vai, com a escritura, para um estranho (2026-12-06)**
- O quê: se quem pagou a obra já não está sem casa nem apertado quando ela fica pronta (uma obra dura anos, 1 dia = 1 ano), `assign_new_home` cai na ordem antiga e `move_household` passa o dono para quem se muda; `settle_households` também entrega a escritura de uma casa vazia paga a quem se instala. O dinheiro se conserva, mas o investimento da família é transferido de graça.
- Por que ficou: decisão de modelo (o pagador fica com a casa vazia, aluga ou vende), fora da onda de correções da fase 2.
- Evidência: `src/modern/housing.cpp` (`assign_new_home`), `src/actions/actions.cpp` (`move_household`), `src/simulation/demography.cpp` (`settle_households`); revisão final da fase 2, M5.
- Como fechar: na vila moderna o pagador vivo mantém a escritura (casa vazia, alugada ou vendida, regra no ODD). Aceite: teste em que a obra paga termina com o pagador já alojado e a casa continua dele.

**PEND-117 · P4 · A reserva de vida só é checada na decisão da obra de moradia (2026-12-06)**
- O quê: `home_afford_check` exige a conta mais a reserva de 20 refeições ao decidir; depois `supply_site` e `pay_site_labour` descontam do dono até 0 (ou abaixo de uma unidade de trabalho), e uma família pobre pode ficar sem dinheiro pela própria obra e cair na regra de saída.
- Por que ficou: igual às obras de produção e já escrito no ODD (linha das casas); 0 saídas nas rodadas 16e.
- Evidência: `src/modern/materials.cpp` (`supply_site`), `src/modern/housing.cpp` (`pay_site_labour`); revisão final da fase 2, M6.
- Como fechar: medir num futuro de um século quantas famílias saem logo depois de uma obra própria; se acontecer, manter a reserva como piso do caixa da obra de moradia. Aceite: contagem medida e regra decidida no ODD.

**PEND-118 · P3 · Obras de moradia abandonadas nunca somem (2026-12-06)**
- O quê: a obra de casa de um dono morto (obra que não é prédio não passa ao herdeiro) e a obra de prédio de um investidor que foi embora (`migration.cpp` só passa prédios prontos) ficam para sempre, cada uma ocupando um lote de rua e, no prédio, o tijolo entregue (`site_brick`, conservado). Uma obra assim também segura, pela regra do mundo, uma casa nova do mesmo tipo a até 8 lotes (`kSiteSpacing`) de quem está perto dela.
- Por que ficou: precisa de regra de abandono ou herança das obras de casa; fora da onda de correções.
- Evidência: `src/modern/migration.cpp` (`hand_over_blocks` só com prédios prontos), `src/actions/actions.cpp` (validação do `Build`, `site_near` com `kSiteSpacing`), `Housing.AHomeSiteWhoseOwnerIsGoneStaysUnfinished`; revisão final da fase 2, M7.
- Como fechar: obra de casa passa ao herdeiro, e obra sem dono pagante por N dias é desmontada (material volta ao livro). Aceite: teste da regra e contagem de obras paradas num futuro de um século.

**PEND-119 · P4 · Pertences de inquilino morto ficam no depósito do prédio (2026-12-06)**
- O quê: quem morre num apartamento deixa o que carregava no depósito do prédio (`actions.cpp`, morte), que nenhum apartamento usa (`demography.cpp` não conta o depósito do prédio como comida da família): estoque parado (conservado).
- Por que ficou: regra de herança por apartamento fora do escopo da fase 2.
- Evidência: `src/actions/actions.cpp` (morte: "Belongings stay in the household"), `src/simulation/demography.cpp` (`household_food`); revisão final da fase 2, M8.
- Como fechar: os pertences vão para quem mora no mesmo apartamento, senão para o herdeiro. Aceite: teste com inquilino que morre e a comida chegando ao apartamento.

**PEND-120 · P4 · Pontos de século de antes da fase 2 não carregam no snapshot v19+ (2026-12-06)**
- O quê: a fase 2 subiu `kSnapshotVersion` para 19 (a sessão 90 já está no 20) e o carregamento exige a versão exata, então pontos de partida de um século salvos antes (`--load` em `runs/century`) não abrem mais.
- Por que ficou: esperado pela regra do projeto; falta só a nota no relatório do século para ninguém ramificar futuros de um ponto antigo com o motor novo.
- Evidência: `src/persistence/snapshot.cpp` (checagem de versão), `docs/reports/century-calibration.md`; revisão final da fase 2, M11.
- Como fechar: uma linha no relatório do século dizendo qual motor abre quais pontos e que futuros novos partem de um ponto salvo no motor novo. Aceite: nota no relatório.

**PEND-121 · P4 · Panorama da moradia some num run retomado (2026-12-06)**
- O quê: `Chronicle::housing_` (`observatory.hpp`) não vai no snapshot, então o panorama de um run retomado com `--load` não mostra prédios e despejos de antes do ponto salvo (só observação).
- Por que ficou: observação apenas; mexe no formato do snapshot.
- Evidência: `src/simulation/observatory.hpp` (`Chronicle`); revisão final da fase 2, M12.
- Como fechar: gravar a crônica da moradia junto com as outras séries do snapshot, ou remontá-la do histórico. Aceite: panorama igual entre o run contínuo e o retomado.

**PEND-122 · P4 · Olaria pode abrir no controle sem quem use tijolo (2026-12-06)**
- O quê: com `modern.housing` falso o mercado já não importa tijolo (`brick_has_a_use(s)`), mas uma olaria ainda pode abrir (`modern_open_check` não olha se algum tipo construível usa tijolo) e vender tijolo que ninguém compra no braço de controle.
- Por que ficou: a abertura da olaria sem esperar um prédio de tijolo é regra da produção (`Establishments.BrickworksNoLongerWaitsForABuildingThatUsesBrick`), de outra sessão; a onda de correções da fase 2 só tratou a importação (M9).
- Evidência: `src/modern/establishments.cpp` (`modern_open_check`), `src/modern/materials.cpp` (`brick_has_a_use`).
- Como fechar: decidir se a olaria só abre com `brick_has_a_use(s)`. Aceite: teste no controle sem olaria aberta, ou a regra atual registrada no ODD como escolha.

**PEND-125 · P4 · Builder varre o mapa inteiro a cada turno enquanto deve rua e toda ponta está bloqueada (2026-12-06)**
- O quê: `lot_extensions_owed` agora é limitado, mas enquanto fica acima de 0 e nenhuma ponta de rua pode crescer, cada turno do Builder chama `extend_street`, que percorre todos os tiles do mapa (~343 mil no mapa de 10 mil pessoas).
- Por que ficou: na vila de 10 pessoas o custo não aparece; achado residual da revisão final da fase 2 (M10).
- Evidência: `src/modern/housing.cpp:125-137` (`extend_street`), `src/modern/modern.cpp:1405` (ramo do Builder).
- Como fechar: guardar as pontas de rua (ou marcar "sem ponta livre" até mudar uma rua ou lote) e medir o tick no mapa de 10 mil com rua devida. Aceite: turno do Builder sem varredura do mapa inteiro; hash igual.

**PEND-126 · P3 · `ase bench-scale` sem `--out` sobrescreve o dado citado no relatório de escala (2026-12-06)**
- O quê: `benchmarks/results/bench-scale.json` é o dado bruto citado por `docs/reports/scale-benchmark.md` e pelo ADR 0007
  (10 a 1 000 000 pessoas), mas `ase bench-scale` grava nesse caminho quando falta `--out` (`apps/ase/commands.cpp:354`).
  Hoje o arquivo tem só a linha de 300 pessoas: as medições da PEND-091 (ex-123; 2f e sessão 90, 13:57) o sobrescreveram.
- Por que ficou: não há cópia do conteúdo anterior; refazer de 10 a 1 000 000 num exe atual não reproduz os números da
  tabela do relatório.
- Evidência: `stat` do arquivo 2026-12-06 13:57:50; `rows` = [300].
- Como fechar: (1) o relatório passa a citar a tabela que ele mesmo traz e um arquivo datado novo, gerado com
  `ase bench-scale --config config/default.json --sizes 10,100,1000,10000,100000,1000000 --out <pasta datada>` com a
  máquina quieta; (2) mudar o padrão de `--out` dos benchmarks para não gravar em `benchmarks/results` sem pedir (ou
  gravar com data no nome). Aceite: nenhum benchmark sobrescreve dado citado.

**PEND-127 · P4 · Ajustes menores da revisão final da economia do mundo (W1–W4) (2026-12-06)**
- O quê: sete pontos menores achados pelo revisor independente, não corrigidos: (1) as sementes de sorteio 0x1F0/0x1F1/0x1F2
  diferem só nos bits baixos e podem coincidir entre mecanismos; (2) o teste de snapshot v19 não exercita um arquivo sem o
  bloco da economia; (3) um vendedor pode vender pelo preço da loja a quem não tem fome; (4) criança pode vender na rua (o
  desenho diz adulto); (5) a opção de vender na rua ignora se é ilegal (sem tolerância a risco); (6) a venda de rua não tem
  chave de desligar; (7) `establishment_productivity` cresce o vetor mesmo com `innovation` desligada.
- Por que ficou: menores pela régua da revisão; nenhum muda dinheiro, conservação ou determinismo; corrigir (1), (3), (4) ou
  (5) muda o hash das rodadas já citadas.
- Evidência: `.superpowers/sdd/world-economy/progress.md` (linhas "Final: minor (deferred)"); `src/modern/informal.cpp`,
  `productivity.cpp`, `corruption.cpp`; `tests/simulation/test_economy.cpp` (`Economy.AVersion19SnapshotStillLoadsButOlderOnesDoNot`).
- Como fechar: cada item com teste que falha antes; (1) tag nos bits altos (`tag << 40`); (4) vendedor precisa ser adulto;
  (5) peso de risco quando ilegal; (6) chave `modern.informal` (padrão ligada). Aceite: suíte verde e os 20 futuros
  `runs/world-economy/futures.sh` com money_ok e conservação 20/20.

**PEND-128 · P4 · Turno ocioso do comércio cansa e gasta uma das duas vagas do dia (2026-12-06)**
- O quê: quando a prateleira está no alvo, o turno do padeiro/cozinheiro/atendente não faz nada nem paga (fase 3,
  Task 3 rodada 0b), mas o caso `Work` de `modern_complete` (`src/modern/modern.cpp`) já somou +6 de cansaço e um
  `shifts_today` antes de chamar `commerce_shift`; a pessoa anda até o trabalho, fica 4 horas parada e perde a vaga.
- Por que ficou: não é trivial. Devolver só o cansaço e a vaga deixa o trabalhador voltar a "trabalhar" ocioso o dia
  inteiro (o `Work` continua sendo a melhor opção); recusar na validação exige `shelf_target` (O(população)) dentro de
  `modern_validate`, que roda em toda observação (sonda `can_work`), contra a regra da revisão da Task 3 (M3).
- Evidência: rodada 0b da Task 3 (`AnIdleShiftEarnsNoRewardAndIsNotCounted` fixa só recompensa e contador); bakery de
  `runs` da fase 3 com 72 turnos ociosos em 30 dias antes das vendas.
- Como fechar: um sinal barato por estabelecimento calculado uma vez por tick (ex.: "prateleira no alvo" guardado ao fim
  do turno, derivado e não salvo) lido pela validação do `Work` de cargo do comércio, recusando "nada a fazer, a
  prateleira está cheia"; teste que falha antes: trabalhador com prateleira cheia não ganha cansaço nem gasta vaga e não
  escolhe `Work` de novo no mesmo dia. Aceite: suíte verde, `money_ok`/`goods_ok` e custo do tick ≤ +25 %.

**PEND-129 · P4 · Ajustes menores da revisão final do regime socialista (S1–S8) (2026-12-06)**
- O quê: quatro pontos menores do revisor independente, não corrigidos: (1) lojista público demitido por desvio pode ser
  recontratado na hora por `vacancy_for` (não há "afastado até"); (2) o desvio do caixa de cooperativa fica ligado à pessoa,
  não ao estabelecimento: com duas cooperativas sob o mesmo gerente as duas usam o mesmo sorteio e a recuperação volta ao
  primeiro caixa; (3) o salário da garantia entra no piso da faixa salarial mesmo com a garantia desligada, e uma lei que
  baixe a garantia baixa piso e teto de todos; (4) `Regime.UtilitiesAreFreeAtUseAndPaidByTheTreasury` não afirma que as
  pessoas não pagaram e `Regime.TheGuaranteeWageCanBeTheFloor` passa com a garantia desligada.
- Por que ficou: menores pela régua da revisão; nenhum muda dinheiro, conservação ou determinismo; mexer em (1)–(3) muda
  o hash dos braços do experimento de 200 anos já em curso.
- Evidência: `.superpowers/sdd/socialism-regime/progress.md` (linhas "Final: minor (deferred)"); `src/modern/corruption.cpp`
  (`expose`, `pool_cash`), `src/modern/modern.cpp` (`regulated_wage`, `band_floor`, `vacancy_for`); `tests/simulation/test_regime.cpp`.
- Como fechar: cada item com teste que falha antes; (1) dia de afastamento no `ModernPerson` (snapshot e hash); (2) índice
  do estabelecimento no `Graft`; (3) PublicWorker no piso só com `job_guarantee` e piso = max(garantia, menor salário-base de
  mercado); (4) completar as duas asserções. Aceite: suíte verde e smoke `experiments/18*.json` 10 dias/300 pessoas com
  money_ok e conservação.

**PEND-132 · P4 · Negócio fechado perde o dono e o perfil de quem abre só sai do histórico; feed sem a receita do último dia cheio (2026-12-06)**
- O quê: `close_establishments_of` zera `owner` de todo registro de quem morre ou sai, inclusive os já fechados; ao fim das
  rodadas 16g, 63 dos 65 negócios de comércio fechados estavam sem dono, então `metrics.modern.commerce.businesses`
  (`ambition`, `extraversion`, `owner`) não diz quem abriu. O perfil dos que abrem (ambição 0,59 ± 0,03 contra 0,52 ± 0,02
  dos adultos) veio dos eventos `establishment_opened` do `history.db` mais `people.json`. Os negócios fechados mostram
  `ambition` 0 quando `owner` é −1; ler só com `owner` ≥ 0.
- Por que ficou: guardar o dono original é campo novo no estado modern (blob e `modern_hash`), reservado à combinação com a
  sessão 90.
- Evidência: `docs/reports/data/growing-city-phase3/experiment-16g-16h.json` (`closed_without_owner` por rodada),
  `src/modern/establishments.cpp` (`close_establishments_of`).
- Como fechar: `opener` em `Establishment` (salvo, lido sob `if (!r.done())`, hasheado só se ≠ nenhum) e `commerce_json`
  lendo traços dele; teste que falha antes: negócio fechado após a morte do dono ainda informa os traços de quem abriu.
  Aceite: suíte verde e os três hashes de referência intactos.
- Também (ex-PEND-131): `EstablishmentInfo::sales` traz `day_revenue`, a receita de hoje até agora, que zera na virada do dia (quase 0 no meio do dia); a Task 5 pedia a do último dia cheio e o viewer não mostra o campo. Evidência: `src/modern/modern.cpp:2973` (`info.sales = e.day_revenue`), `src/modern/establishments.cpp:466` (`e.day_revenue = 0`), `include/ase/world_view.hpp`. Fechar: `prev_day_revenue` em `Establishment` copiado em `establishments_daily` antes do zero, salvo e lido sob `if (!r.done())` junto com `opener` (mesma ordem do blob, combinar com a sessão 90) e preenchido por `modern_town` em `sales`; teste que falha antes: após um dia com venda, `sales` do feed é a receita desse dia e o hash após retomar o snapshot é o do run contínuo.

**PEND-133 · P3 · Rodada 16g semente 3 perdeu 62 pessoas por saída e acabou com 245 vivos contra 449 do controle (2026-12-06)**
- O quê: saídas 14,4 ± 26,7 em 16g contra 2,6 ± 4,8 em 16h (n = 5); a semente 3 de 16g teve 62 (7, 0, 62, 2 e 1 nas cinco).
  A diferença de população entre os braços (359 ± 77 contra 406 ± 75 vivos) mistura o efeito do comércio com esse caso.
  Atualização após as correções PEND-136/137 (rodada refeita, `experiment-16g-16h.json`; antes em `experiment-16g-16h-before-fixes.json`):
  saídas 9,6 ± 10,6 (20, 0, 22, 5 e 1), vivos 372 ± 75 contra 406 ± 75, dinheiro no dia 59 R$ 578.841 ± 128.915 contra
  1.021.256 ± 199.843, importações 719.485 ± 158.260 contra 475.625 ± 100.250 (maiores em 16g nas 5 sementes). A semente 3
  ainda perde gente (22 saídas, 332 vivos contra 449) e a semente 1 passou a perder (20); a causa segue sem medida.
- Por que ficou: fora do pedido (medir concentração); a causa (preço de comida/pão, caixa dos negócios, fome em bairro sem
  mercado) não foi separada, e uma rodada não permite dizer se é o comércio. Pista medida na semente 3 (sem afirmar causa):
  as leis divergiram de todas as outras rodadas, com imposto de renda 15 → 10 → 5 → 0 (dias 16, 30, 34) e benefício
  subindo só no dia 22 e a 80 no dia 59, contra 100 até o dia 32 com imposto 15 no controle; benefícios pagos 102.600
  contra 632.280, com R$ 568.049 sobrando no tesouro; importações iguais ao controle (480.220 / 482.133). Como saída é
  família com fome sem dinheiro para comida (`modern.hpp:306`), a diferença aponta mais para essa trilha de leis do que para
  o dreno de importações (fonte: `runs/16g-commerce/seed-3/summary.json` e o controle em `runs/16h-commerce-control/seed-3`).
- Evidência: `docs/reports/data/growing-city-phase3/experiment-16g-16h.json` (`per_seed`, `departures`, `alive`);
  `runs/16g-commerce/seed-3/summary.json` e `history.db` (eventos `departure`).
- Causa candidata comum (medida, sem prova de causa): o dinheiro das pessoas no dia 59 (`macro[59].money_total`) é menor
  com comércio nas 5 sementes (582 mil ± 157 mil contra 1,02 milhão ± 200 mil), a mediana dos adultos cai de ~1.190 para ~410
  e as importações sobem de 475 mil para 737 mil: os negócios pagam fora comida, água, roupa e utilidades. Isso explicaria
  Gini maior (mediana menor) e menos nascimentos, mas as rodadas não separam o dreno da semente 3.
- Como fechar: ler os eventos `departure` da semente 3 (dia, bairro, preço do pão e da comida na hora), medir o fluxo de
  dinheiro por dia (renda de salários e vendas, importações dos negócios, imposto) em 16g contra 16h e repetir 16g/16h
  com 10 sementes. Aceite: dizer se a saída em massa e o dreno vêm do comércio ou da semente, com a medição.

**PEND-135 · P3 · Não se sabe se a falta de lote impediu negócios de comércio (2026-12-06)**
- O quê: o comércio usa o `housing_lot` mas não alimenta a necessidade de rua; `can_open` já inclui o lote, então a opção
  some da observação e a recusa "no free lot" quase nunca aparece (0 eventos em 10 rodadas, por construção). A rua foi
  estendida em 8 de 10 rodadas, e as primeiras extensões vieram mais cedo em 16g (dias 15, 15, 29, 39) do que em 16h (31, 40,
  43, 54), o que sugere falta de lote em alguns momentos.
- Por que ficou: a contagem de recusas não enxerga o caso; medir exige amostra diária nova.
- Evidência: `docs/reports/data/growing-city-phase3/experiment-16g-16h.json` (`commerce_lot_refusals`, `street_extended_events`);
  `src/modern/commerce.cpp` (`commerce_open_check`), `src/cognition/utility_policy.cpp:314`.
- Como fechar: medir por dia quantos adultos falham em `enterprise_open_check` só por `commerce_spot` (ou os dias em que o
  `housing_lot` perto de cada mercado de bairro está vazio) em 16g, e se isso coincide com a demora de abertura. Se bloquear,
  fazer a falta de lote do comércio contar na necessidade de rua. Aceite: série diária no `summary.json` e decisão.

**PEND-138 · P4 · `top10_share` duplicado em `commerce_json` (2026-12-06)**
- O quê: `src/modern/commerce.cpp:624-644` reimplementa `top_share` de `src/modern/modern.cpp:482-487`.
- Por que ficou: o helper compartilhado está na região da sessão 90 (`sample_macro`); o duplicado é testado numa
  distribuição construída.
- Evidência: os dois trechos acima.
- Como fechar: quando a sessão 90 liberar `sample_macro`, mover `top10_share` para a série macro diária e fazer
  `commerce_json` lê-lo dali. Aceite: teste da distribuição construída passa sem o duplicado.


**PEND-140 · P4 · `find_path` ainda é ~12 % da CPU do tick a 10 mil pessoas (2026-12-06)**
- O quê: depois do cache de observação, o maior custo exclusivo restante é `find_path` + heap (7,1 % + 4,7 % numa
  rodada 18b, 3 anos, 10 mil pessoas, medido com xperf antes do cache).
- Por que ficou: `src/actions/actions.cpp:403` é compartilhado e o experimento já ganhou 2,2–2,8×; fora do pedido.
- Evidência: trace xperf da rodada de perfil (exe `build/socprof`).
- Como fechar: medir de novo no exe `build/soc200d`; se continuar no topo, otimizar mantendo o mesmo `state_hash` nos 11
  braços 18* e nos hashes de referência (established `7077a6cb97cda5ca`, default `2bce2684e3388b10`, sem comércio
  `5d490be178ce893c`). Aceite: hashes iguais e tempo menor medido.

**PEND-142 · P3 · Prédios cívicos e comerciais sem composição por material (2026-12-06)**
- O quê: mercado, clínica, igreja, padaria, restaurante, loja e oficinas ainda usam a malha feita à mão no estilo
  Kenney, só dessaturada; ao lado das casas compostas leem como brinquedo (capturas do vertical slice).
- Por que ficou: o vertical slice cobriu as moradias (`house`, `house_small`, `townhouse`, `apartment`, `storehouse`).
- Evidência: `apps/viewer/houses.cpp` (`composed_kind`), arquétipos `@market`, `@bakery`, `@restaurant`, `@shop`, `@sawmill` em `src/world/buildings.cpp` e as malhas de `models.bin`.
- Como fechar: estender `compose_building` a cada tipo com o material de `Host::building_materials()`; aceite =
  captura tarde e noite sem malha Kenney no centro da vila.

**PEND-143 · P3 · Custo de GPU do mapa atmosférico não medido (2026-12-06)**
- O quê: o mapa passou a usar alvo HDR 4× MSAA, SSAO em meia resolução e composição; o tempo de quadro não foi
  medido em 10 mil pessoas nem com zoom afastado.
- Por que ficou: GPU compartilhada com outras sessões durante o vertical slice; medir com ela ocupada daria número falso.
- Evidência: ADR 0015 (Consequences); `apps/viewer/scene3d.cpp` (`render`).
- Como fechar: com GPU livre, medir ms por quadro (timer query) antigo × novo em 36 e 10 mil pessoas, zoom 45 e 420;
  aceite = número em `benchmarks/results/` e, se passar de 8 ms, qualidade reduzida no zoom afastado.

**PEND-146 · P3 · Socialismo em 200 anos e braços de uma chave só (18d–18k) não rodados (2026-12-06)**
- O quê: nenhuma rodada longa tem `summary.json`; o dono parou as de 200 anos (anos 48–84) e depois as de 50 anos. Só
  há população e tick pelos logs e métricas econômicas em rodadas de 3 anos e 10 dias, n = 1.
- Por que ficou: a cidade cresce (10 mil → ~25 mil no ano 48, ~40 mil no controle no ano 84) e o tick cresce junto:
  ~1 dia para 18a/b/c e ~2,5 dias com 18d–18k a 15 jobs; `ase run` só grava `summary.json` no fim, então parar antes
  perde tudo. O dono escolheu 50 anos nos braços principais (`docs/DECISIONS.md` 2026-12-06).
- Evidência: `runs/socialism200/full/*/seed-*/run.log` (rodadas paradas nos anos 48–84, sem summary).
- Como fechar: primeiro um resultado parcial gravado a cada N anos e parada limpa no `ase run` (mesmo `state_hash`
  com e sem); depois 18a/b/c em 200 anos e 18d–18k (seeds 1–3) com `runs\socialism200\run.cmd`. Aceite: summaries
  nos marcos, gates OK e o relatório `docs/reports/socialism200.md` com os pareados nos anos 50/100/150/199.

**PEND-147 · P4 · Estação não aparece no mapa 3D (2026-12-06)**
- O quê: com clima ligado o mapa mostra o céu, mas grama, árvores e plantações têm a mesma cor no verão e no inverno;
  a neve só cobre o chão enquanto neva e some depois.
- Por que ficou: o pedido foi o clima no motor; a aparência por estação é trabalho do renderer.
- Evidência: capturas `personal-ecosystem/.playwright-mcp/ase-slice/w-summer.png` e `w-winter.png`; o frame já
  publica `season` e `temperature_c` (`include/ase/world_view.hpp`).
- Como fechar: tingir vegetação e campos pela estação do frame e manter a neve acumulada enquanto a temperatura
  ficar abaixo de 0 °C; aceite = capturas de verão, outono e inverno distinguíveis sem ler o rótulo.

**PEND-149 · P2 · LLM por pessoa no Genesis (2026-12-06)**
- O quê: o laboratório não tem linguagem; o brief pede mini LLM local por indivíduo e avaliação de 10 modelos ×
  base compartilhada com estado individual.
- Por que ficou: o dono escolheu A, um modelo local próprio por pessoa (`docs/DECISIONS.md` 2026-12-06); é trabalho
  novo de porte (modelos, GPU compartilhada com o Buddy, treino por pessoa) fora desta fase.
  Revisto em 2026-12-08: continua aberta por autorização do dono. `ollama list` só tem `nomic-embed-text`,
  `gemma4:e4b` (6,6 GB), `gemma4:12b` e `qwen3:30b`; dez cópias de qualquer um não cabem ao lado do Buddy na GPU, e
  o modelo de 0,8B Q4 (≈ 1,3 GB por cópia) não existe na máquina. Baixar ou criar modelo e ocupar a GPU
  compartilhada pedem AUTORIZO (regra do projeto e `gpu-model-ownership`).
- Evidência: `docs/genesis/llm-per-person.md`; `ROADMAP.md` 10.8.
- Como fechar: escolher o tamanho (dez 0,8B Q4 ≈ 13 GB; maior não cabe com o Buddy) e pedir ao dono para baixar ou
  criar os modelos; sonda do conhecimento prévio em cada cópia antes de qualquer experiência; treino de cada cópia só
  com a vida daquela pessoa entre dias; braço com linguagem contra o braço atual com as mesmas seeds. Aceite: isolamento epistêmico verificado (sem termos de fora do mundo), diferença pareada com IC.

**PEND-150 · P3 · Grupos e comportamento coletivo no Genesis (2026-12-06)**
- O quê: brief §11 (grupos, cooperação, normas, tradição; religião só se emergir) não existe no laboratório.
- Por que ficou: depende de as dez pessoas terem vida longa estável e, para normas faladas, de PEND-149.
- Evidência: `docs/reports/genesis-first-ten.md` §7; `ROADMAP.md` 10.9.
- Como fechar: mecanismos gerais (trabalho conjunto numa mesma estrutura, divisão de tarefas, imitação), nada
  roteirizado; medir o que aparece, inclusive nada. Aceite: testes por mecanismo e experimento com controle.

**PEND-152 · P4 · Sobrecarga lida como fraqueza do material no Genesis (2026-12-06)**
- O quê: quando um vão quebra por flexão, a pessoa registra uma leitura baixa de `load_capacity` da matéria; o
  equívoco mais comum do experimento é a capacidade de carga da madeira (8 de 57 nas cinco seeds learning).
- Por que ficou: aproximação deliberada (a leitura ignora por que a peça falhou); mudar altera o resultado medido.
- Evidência: `src/genesis/lab.cpp` (`settle_structures`), `docs/reports/genesis-first-ten.md` §4 e §7.
- Como fechar: a leitura de sobrecarga desconta o vão (ou vira evidência do modelo de estabilidade, não da crença
  da matéria); rerodar o experimento. Aceite: equívocos de madeira caem sem piorar o abrigo, com IC pareado.

**PEND-153 · P3 · Testes deixam uma pasta `ase-test-*` no %TEMP% a cada execução (2026-12-13)**
- O quê: `ase::test::temp_dir` cria `%TEMP%\ase-test-<nome>-<n>` e nada apaga; o %TEMP% acumulou ~100 mil pastas
  (96 mil só de `ase-test-run-*`, de `small_config`), o que deixa a limpeza do disco lenta por horas.
- Por que ficou: achado na limpeza de disco; `tests/` é compartilhado com outras sessões.
- Evidência: `tests/test_support.hpp:13-18` (sem `remove_all`).
- Como fechar: registrar cada caminho criado e apagá-lo com `remove_all(p, ec)` ao fim do processo (ou guarda RAII
  por teste). Aceite: depois de `scripts\build.ps1 -Test`, nenhuma pasta `ase-test-*` nova no %TEMP%.
