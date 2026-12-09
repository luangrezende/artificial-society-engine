# CIVILIZATION ENGINE — EXPANSÃO DA ENGINE DE SIMULAÇÃO DE SOCIEDADES ARTIFICIAIS

## 1. Mudança definitiva de direção

Atue como Principal Software Architect, C++ Systems Engineer, AI Research Engineer, especialista em Artificial Life, Computational Social Science, Agent-Based Modeling, Cognitive Science, Economics e Complex Adaptive Systems.

Estamos desenvolvendo uma engine própria de simulação de civilizações artificiais.

A partir deste momento, não utilizaremos Godot, Unity, Unreal Engine ou qualquer outra engine de jogos externa.

Nossa aplicação será a própria engine.

Ela será responsável por:

- Simulação do universo.
- Simulação física.
- Simulação temporal.
- Simulação de indivíduos.
- Inteligência artificial.
- Cognição.
- Aprendizado.
- Memória.
- Sociedade.
- Economia.
- Política.
- Cultura.
- Tecnologia.
- História.
- Construção.
- Evolução de civilizações.
- Representação espacial.
- Renderização própria futuramente.

Bibliotecas especializadas continuam permitidas. Não precisamos reinventar compiladores, bibliotecas matemáticas, APIs gráficas, bancos de dados, runtimes de inferência ou operações tensoriais.

Entretanto, nenhuma engine externa deverá controlar nosso mundo, entidades, regras, tempo ou comportamento.

Inicialmente, a aplicação continuará headless, com inspeção pelo terminal e ferramentas de observabilidade.

A renderização própria será uma etapa posterior.

## 2. Objetivo fundamental

Não quero construir apenas um jogo de gerenciamento de cidades.

Quero construir um universo artificial no qual indivíduos possam existir, aprender, desenvolver crenças, criar relacionamentos, construir instituições, descobrir tecnologias, desenvolver culturas e participar da evolução de uma sociedade.

Quero que o universo possua regras físicas, sociais, econômicas e cognitivas suficientemente interligadas para permitir comportamentos complexos.

Não programe uma história previamente definida.

Não obrigue civilizações a seguir o desenvolvimento histórico humano.

Não obrigue sociedades a evoluírem de tribalismo para monarquia, democracia ou qualquer regime predeterminado.

Não obrigue indivíduos a possuir as mesmas crenças ou objetivos.

Permita que diferentes condições iniciais produzam diferentes civilizações.

Uma sociedade poderá prosperar, estagnar, entrar em colapso, fragmentar-se, desenvolver novas instituições ou desaparecer.

Esses resultados deverão surgir das interações possíveis dentro do modelo, e não de scripts narrativos obrigatórios.

## 3. Auditoria do projeto existente

Antes de implementar:

- Audite todo o código atual.
- Identifique os sistemas já implementados.
- Execute os testes existentes.
- Analise os benchmarks disponíveis.
- Identifique funcionalidades simuladas, mockadas ou incompletas.
- Identifique comportamentos excessivamente roteirizados.
- Identifique acoplamentos com engines externas.
- Identifique limitações cognitivas.
- Identifique gargalos de CPU, RAM, GPU e armazenamento.
- Analise persistência, snapshots e reprodutibilidade.
- Identifique oportunidades de reaproveitamento.

Não reinicie o projeto do zero sem necessidade.

Preserve funcionalidades existentes que estejam corretas.

Remova ou substitua referências arquiteturais ao Godot e outras engines externas quando necessário.

Não apague arquivos ou funcionalidades de maneira irreversível sem autorização.

Utilize meu ai-engine-tools e suas skills especializadas para auxiliar na implementação.

## 4. Arquitetura fundamental

Organize a engine em camadas independentes, mas interligadas:

```text
CIVILIZATION ENGINE
│
├── Foundation
│   ├── ECS
│   ├── Memory
│   ├── Scheduler
│   ├── Event Bus
│   ├── Job System
│   ├── Serialization
│   └── Determinism
│
├── Universe
│   ├── Time
│   ├── Space
│   ├── Physics
│   ├── Materials
│   ├── Energy
│   ├── Climate
│   └── Ecology
│
├── Individual
│   ├── Biology
│   ├── Psychology
│   ├── Cognition
│   ├── Personality
│   ├── Emotions
│   ├── Motivation
│   ├── Beliefs
│   ├── Ethics
│   ├── Memory
│   └── Learning
│
├── Society
│   ├── Relationships
│   ├── Family
│   ├── Sociology
│   ├── Anthropology
│   ├── Culture
│   ├── Language
│   ├── Religion
│   └── Education
│
├── Civilization
│   ├── Economy
│   ├── Politics
│   ├── Law
│   ├── Institutions
│   ├── Architecture
│   ├── Engineering
│   ├── Science
│   ├── Technology
│   ├── Infrastructure
│   └── History
│
├── Intelligence
│   ├── Native LLM Runtime
│   ├── Neural Networks
│   ├── Reinforcement Learning
│   ├── Cognitive Scheduler
│   └── Knowledge Systems
│
├── Observation
│   ├── Telemetry
│   ├── Experiments
│   ├── Analytics
│   ├── Replay
│   └── World Inspector
│
└── Presentation
    ├── CLI
    ├── Debug Visualization
    └── Native Renderer (Future)
```

Essa estrutura é conceitual.

Adapte-a à arquitetura existente e evite criar dezenas de módulos vazios.

Cada sistema deverá possuir responsabilidades, entradas, saídas, invariantes, eventos e testes.

## 5. Universe Engine

Implemente as leis fundamentais do universo.

Conceitos:

- Tempo.
- Espaço.
- Distância.
- Massa.
- Energia.
- Matéria.
- Temperatura.
- Gravidade.
- Movimento.
- Colisão.
- Fricção.
- Resistência.
- Transformação de materiais.
- Conservação de recursos.
- Entropia em nível de abstração apropriado.

O universo deverá possuir escalas de simulação configuráveis.

Não simule átomos ou moléculas individualmente.

Utilize abstrações físicas suficientes para produzir consequências coerentes.

Um indivíduo não poderá criar matéria, energia, ferramentas ou construções simplesmente por declarar sua existência.

O motor deverá validar as condições necessárias para qualquer transformação.

Implemente um relógio virtual independente do tempo real.

Permita simular segundos, minutos, dias, anos, décadas e gerações, conforme a granularidade necessária.

## 6. Environment & Ecology Engine

Implemente:

- Terrenos.
- Biomas.
- Rios.
- Lagos.
- Oceanos.
- Florestas.
- Montanhas.
- Solos.
- Fertilidade.
- Recursos minerais.
- Recursos renováveis.
- Recursos não renováveis.
- Temperatura.
- Estações.
- Clima.
- Precipitação.
- Secas.
- Inundações.
- Regeneração ambiental.
- Poluição.
- Capacidade de suporte populacional.

Implemente relações entre sociedade e ambiente.

Exemplos:

- Desmatamento reduz disponibilidade de madeira.
- Agricultura modifica fertilidade do solo.
- Crescimento populacional aumenta consumo de recursos.
- Desenvolvimento tecnológico pode alterar produtividade.
- Escassez pode estimular migração, inovação, cooperação ou conflito.

Não determine antecipadamente qual reação social ocorrerá.

## 7. Individual Identity Engine

Cada indivíduo deverá possuir identidade persistente.

Características:

- Identificador único.
- Nome.
- Idade.
- Origem.
- Local de nascimento.
- Família.
- Genealogia.
- Saúde.
- Características biológicas.
- Personalidade.
- Temperamento.
- Habilidades.
- Conhecimentos.
- Crenças.
- Valores.
- Objetivos.
- Preferências.
- Memórias.
- Relacionamentos.
- Experiências.
- Reputação.
- Patrimônio.
- Ocupação.
- Histórico individual.

O indivíduo não deve ser apenas um prompt associado a um ID.

Seu estado deverá existir independentemente do LLM.

Informações frequentemente acessadas deverão permanecer em estruturas compactas.

Informações históricas deverão utilizar persistência adequada.

## 8. Biological Engine

Implemente abstrações de:

- Fome.
- Sede.
- Sono.
- Energia.
- Saúde.
- Nutrição.
- Envelhecimento.
- Desenvolvimento.
- Reprodução.
- Hereditariedade.
- Doenças.
- Ferimentos.
- Recuperação.
- Mortalidade.

Permita que fatores ambientais e sociais influenciem a saúde.

Características herdadas deverão ser separadas de características aprendidas.

Não utilize categorias raciais, culturais ou religiosas como determinantes biológicos de inteligência ou valor moral.

A morte de um indivíduo deverá possuir consequências reais:

- Encerramento de suas ações.
- Distribuição de bens conforme regras existentes.
- Impacto nos relacionamentos.
- Perda potencial de conhecimento.
- Preservação de registros históricos.
- Consequências familiares e sociais.

## 9. Psychology Engine

Implemente um modelo psicológico individual extensível.

Utilize como referências conceituais:

- Big Five.
- Teorias de motivação.
- Teorias de necessidades humanas.
- Racionalidade limitada.
- Aprendizado comportamental.
- Desenvolvimento psicológico.
- Vieses cognitivos.
- Teorias de identidade.

Essas referências deverão ser tratadas como modelos aproximados, não verdades universais.

Características possíveis:

- Curiosidade.
- Ambição.
- Empatia.
- Impulsividade.
- Autocontrole.
- Abertura.
- Extroversão.
- Conscienciosidade.
- Amabilidade.
- Neuroticismo.
- Coragem.
- Agressividade.
- Criatividade.
- Persistência.
- Confiança.
- Resiliência.
- Tolerância ao risco.
- Necessidade de pertencimento.
- Necessidade de reconhecimento.

Diferencie:

- Traços relativamente estáveis.
- Estados temporários.
- Valores adquiridos.
- Preferências aprendidas.
- Respostas condicionadas pelo ambiente.

Não altere radicalmente a personalidade de um indivíduo a cada interação.

Utilize mecanismos graduais, configuráveis e rastreáveis de desenvolvimento.

## 10. Emotional Engine

Modele estados emocionais como abstrações computacionais.

Exemplos:

- Alegria.
- Tristeza.
- Medo.
- Raiva.
- Ansiedade.
- Estresse.
- Solidão.
- Esperança.
- Frustração.
- Gratidão.
- Orgulho.
- Vergonha.
- Culpa.
- Inveja.
- Satisfação.
- Apego.

Implemente:

- Intensidade.
- Duração.
- Decaimento.
- Gatilhos.
- Memórias associadas.
- Influência nas decisões.
- Influência nas relações sociais.
- Estratégias de regulação.

Uma emoção não deverá determinar automaticamente uma ação.

Indivíduos semelhantes poderão reagir de maneiras diferentes ao mesmo acontecimento.

Não afirme que esses agentes possuem consciência ou experiências subjetivas reais.

## 11. Motivation & Personal Challenges Engine

Cada indivíduo deverá possuir necessidades, desejos e objetivos próprios.

Categorias:

### Sobrevivência

- Alimentação.
- Água.
- Saúde.
- Abrigo.
- Segurança.

### Desenvolvimento pessoal

- Aprendizado.
- Competência.
- Autonomia.
- Criatividade.
- Superação.
- Realização.

### Desenvolvimento social

- Amizades.
- Família.
- Pertencimento.
- Reconhecimento.
- Reputação.
- Influência.

### Desenvolvimento material

- Patrimônio.
- Propriedade.
- Conforto.
- Estabilidade.
- Prosperidade.

### Desenvolvimento filosófico

- Propósito.
- Justiça.
- Fé.
- Liberdade.
- Verdade.
- Significado.
- Contribuição coletiva.

Permita objetivos:

- Imediatos.
- Diários.
- De médio prazo.
- De longo prazo.
- Individuais.
- Familiares.
- Coletivos.

Os próprios indivíduos deverão conseguir propor objetivos pessoais e revisar seus objetivos existentes.

Exemplos:

- Aprender uma profissão.
- Construir uma residência.
- Superar uma dificuldade.
- Criar uma invenção.
- Conquistar independência financeira.
- Melhorar a sociedade.
- Obter reconhecimento.
- Desenvolver uma organização.
- Investigar uma crença.
- Viajar para outra região.

Objetivos deverão possuir progresso, custos, dependências, prazo quando aplicável e condições de conclusão.

## 12. Reward, Utility & Weight Engine

Implemente um sistema multidimensional de recompensas e motivações.

Não utilize uma única função global de recompensa para toda a população.

Cada indivíduo deverá possuir pesos próprios para diferentes dimensões.

Exemplos:

- Sobrevivência.
- Segurança.
- Prazer.
- Conhecimento.
- Riqueza.
- Poder.
- Liberdade.
- Justiça.
- Lealdade.
- Família.
- Pertencimento.
- Empatia.
- Reputação.
- Curiosidade.
- Realização.
- Cooperação.
- Competição.
- Espiritualidade.
- Estabilidade.
- Inovação.

Implemente recompensas:

- Intrínsecas.
- Extrínsecas.
- Sociais.
- Materiais.
- Cognitivas.
- Imediatas.
- Atrasadas.

Implemente custos:

- Esforço.
- Tempo.
- Energia.
- Risco.
- Recursos.
- Oportunidades perdidas.
- Consequências sociais.
- Conflitos com valores pessoais.

Utilize funções de utilidade, objetivos múltiplos, restrições, preferências e mecanismos de aprendizado.

Permita que indivíduos sacrifiquem benefícios imediatos por objetivos futuros.

Permita que indivíduos escolham ações contrárias aos seus interesses materiais por razões éticas, emocionais ou sociais.

Separe:

- Personalidade.
- Pesos motivacionais.
- Crenças.
- Recompensas recebidas.
- Utilidade esperada.
- Valor efetivamente observado.
- Pesos de redes neurais.

Não confunda esses conceitos.

Os pesos motivacionais deverão poder mudar através de experiências, aprendizado, socialização e desenvolvimento individual.

Implemente limites para mudanças abruptas e mecanismos contra instabilidade numérica.

Registre a evolução dos pesos ao longo do tempo.

Evite reward hacking, objetivos contraditórios não tratados e recompensas que incentivem comportamentos artificiais não desejados pelo modelo experimental.

## 13. Cognitive Architecture

Cada indivíduo deverá possuir um ciclo cognitivo:

1. Perceber.
2. Interpretar.
3. Recuperar memórias.
4. Avaliar crenças.
5. Identificar necessidades.
6. Priorizar objetivos.
7. Considerar alternativas.
8. Estimar consequências.
9. Selecionar uma ação.
10. Executar através das regras do motor.
11. Observar o resultado.
12. Atualizar conhecimento.
13. Adaptar comportamento.

Implemente racionalidade limitada.

Nenhum indivíduo deverá possuir conhecimento completo do universo.

Permita erros, desconhecimento, informações incompletas e decisões subótimas.

Utilize uma arquitetura híbrida:

- Regras determinísticas.
- Utility AI.
- GOAP.
- Planejamento.
- Redes neurais pequenas.
- Aprendizado por reforço.
- LLMs.
- Memória persistente.

O LLM poderá interpretar situações, elaborar propostas, gerar planos, comunicar-se e escolher ações.

O motor deverá verificar todas as consequências.

Mantenha Pure LLM, Hybrid e Baseline como modos experimentais comparáveis.

## 14. Belief & Epistemology Engine

Implemente um sistema formal de crenças.

Cada crença poderá possuir:

- Identificador.
- Proposição.
- Tipo.
- Origem.
- Confiança.
- Evidências favoráveis.
- Evidências contrárias.
- Data de aquisição.
- Última atualização.
- Importância pessoal.
- Relação com outras crenças.

Diferencie:

- Fatos observáveis do universo.
- Observações individuais.
- Hipóteses.
- Opiniões.
- Rumores.
- Tradições.
- Crenças religiosas.
- Crenças filosóficas.
- Informações incorretas.
- Conhecimento científico validado.

Permita:

- Formação de crenças.
- Revisão de crenças.
- Conflitos entre crenças.
- Dissonância cognitiva.
- Influência social.
- Questionamento.
- Ceticismo.
- Persuasão.
- Aprendizado baseado em evidências.

Uma crença não se torna verdadeira apenas porque muitos indivíduos acreditam nela.

A engine deverá preservar separadamente o estado objetivo simulado e as representações subjetivas dos agentes.

## 15. Ethics & Philosophy Engine

Implemente mecanismos de raciocínio moral e filosófico.

Referências conceituais:

- Ética das virtudes.
- Consequencialismo.
- Utilitarismo.
- Deontologia.
- Contratualismo.
- Ética do cuidado.
- Direitos individuais.
- Justiça distributiva.
- Reciprocidade.
- Altruísmo.
- Individualismo.
- Coletivismo.
- Existencialismo.

Não obrigue todos os indivíduos a adotarem uma teoria filosófica completa.

Modele valores como dimensões independentes, princípios e restrições que possam entrar em conflito.

Permita dilemas como:

- Interesse pessoal versus interesse coletivo.
- Lealdade versus honestidade.
- Liberdade versus segurança.
- Igualdade versus recompensa individual.
- Obediência à lei versus convicção moral.
- Benefício imediato versus consequências futuras.

Indivíduos deverão conseguir alterar ou reinterpretar seus princípios.

Não codifique um grupo, ideologia ou religião como moralmente superior por definição.

A engine deverá permitir observar consequências sem produzir julgamentos científicos indevidos sobre pessoas reais.

## 16. Sociology Engine

Implemente mecanismos sociológicos fundamentais.

Conceitos:

- Socialização.
- Identidade social.
- Papéis sociais.
- Status.
- Hierarquias.
- Classes sociais.
- Mobilidade social.
- Normas.
- Valores coletivos.
- Controle social.
- Capital social.
- Redes de confiança.
- Prestígio.
- Cooperação.
- Competição.
- Desigualdade.
- Exclusão.
- Inclusão.
- Conflitos sociais.
- Movimentos sociais.
- Institucionalização.
- Mudança social.

Estude perspectivas sociológicas como:

- Funcionalismo.
- Teorias do conflito.
- Interacionismo simbólico.
- Teoria da troca social.
- Teoria da identidade social.
- Construção social da realidade.
- Teoria das redes sociais.

Use essas perspectivas como hipóteses e mecanismos configuráveis, não como leis universais.

Implemente grafos sociais esparsos.

Permita formação, manutenção e dissolução de comunidades.

Estruturas sociais deverão ser identificáveis por indicadores reais da simulação.

Não crie classes sociais artificialmente apenas atribuindo nomes aos habitantes.

## 17. Family & Demography Engine

Implemente:

- Relações familiares.
- Parentesco.
- Genealogia.
- Formação de famílias.
- Parcerias.
- Residências compartilhadas.
- Criação de filhos.
- Responsabilidades familiares.
- Herança.
- Transmissão de conhecimento.
- Transmissão cultural.
- Migração.
- Natalidade.
- Mortalidade.
- Crescimento populacional.

Permita diferentes estruturas familiares.

Não imponha uma estrutura cultural ou familiar universal.

Demografia deverá ser consequência de condições biológicas, ambientais, econômicas e sociais.

Registre árvores genealógicas persistentes.

## 18. Culture & Anthropology Engine

Implemente mecanismos de formação e transmissão cultural.

Conceitos:

- Identidade cultural.
- Tradições.
- Costumes.
- Hábitos.
- Rituais.
- Símbolos.
- Narrativas.
- Festividades.
- Tabus.
- Normas.
- Valores.
- Arte.
- Vestimentas.
- Gastronomia.
- Arquitetura cultural.
- Memória coletiva.
- Patrimônio cultural.

Uma cultura deverá possuir representação estruturada.

Exemplo conceitual:

```json
{
  "culture_id": 17,
  "members": 182,
  "values": {
    "hospitality": 0.82,
    "individual_autonomy": 0.63,
    "tradition": 0.71
  },
  "traditions": [],
  "symbols": [],
  "shared_narratives": [],
  "historical_origins": []
}
```

Esse exemplo representa dados ilustrativos, não uma estrutura definitiva.

Permita:

- Surgimento de culturas.
- Transmissão entre gerações.
- Mistura cultural.
- Divergência cultural.
- Assimilação.
- Preservação.
- Transformação.
- Formação de subculturas.
- Extinção cultural.

Culturas não deverão ser homogêneas.

Indivíduos pertencentes à mesma cultura poderão possuir opiniões divergentes.

## 19. Language & Communication Engine

Implemente:

- Comunicação verbal.
- Comunicação escrita.
- Símbolos.
- Vocabulário.
- Significados compartilhados.
- Transmissão de informações.
- Negociação.
- Argumentação.
- Persuasão.
- Ensino.
- Narrativas.
- Rumores.
- Registros históricos.

Inicialmente, utilize uma linguagem comum para viabilizar a interação.

Crie mecanismos futuros para:

- Formação de novos símbolos.
- Variações linguísticas.
- Dialetos.
- Mudanças de significado.
- Barreiras linguísticas.
- Tradução.
- Evolução linguística.

Não utilize uma chamada de LLM para cada mensagem simples.

Controle frequência, alcance, custo e capacidade de comunicação.

Informações deverão viajar através de canais existentes no universo.

## 20. Religion & Spirituality Engine

Implemente mecanismos para:

- Crenças metafísicas.
- Espiritualidade.
- Narrativas de origem.
- Rituais.
- Símbolos.
- Comunidades religiosas.
- Tradições.
- Instituições religiosas.
- Conversão.
- Questionamento.
- Divergências.
- Secularização.
- Transmissão intergeracional.

Permita indivíduos religiosos, não religiosos, agnósticos e com crenças híbridas.

Não force o surgimento de religião.

Não atribua efeitos sobrenaturais reais a crenças religiosas, salvo em experimentos que explicitamente alterem as leis do universo.

Diferencie crenças religiosas, efeitos sociais da religião e regras físicas do mundo.

## 21. Political Engine

Implemente política como distribuição, exercício, contestação e legitimação do poder.

Conceitos:

- Autoridade.
- Legitimidade.
- Poder.
- Liderança.
- Influência.
- Representação.
- Participação.
- Governança.
- Soberania.
- Centralização.
- Descentralização.
- Sucessão.
- Coalizões.
- Oposição.
- Controle institucional.
- Decisões coletivas.
- Responsabilidade.
- Prestação de contas.

Permita mecanismos compatíveis com:

- Democracia direta.
- Democracia representativa.
- República.
- Monarquia.
- Oligarquia.
- Aristocracia.
- Autocracia.
- Ditadura.
- Teocracia.
- Tecnocracia.
- Meritocracia.
- Governança comunitária.
- Federalismo.
- Confederalismo.
- Anarquismo.
- Sistemas híbridos.

Não represente regimes políticos apenas com um enum.

Represente dimensões estruturais:

- Quem possui autoridade.
- Como autoridades são selecionadas.
- Como decisões são tomadas.
- Como decisões são executadas.
- Como leis são alteradas.
- Como líderes são removidos.
- Quem pode participar.
- Como o poder é distribuído.
- Como recursos públicos são administrados.
- Como direitos são protegidos ou restringidos.
- Quais mecanismos de fiscalização existem.

Permita que indivíduos criem propostas de organização política.

As propostas deverão depender de apoio, autoridade, regras vigentes, recursos e capacidade institucional.

Regimes poderão mudar ao longo do tempo.

Não programe o surgimento obrigatório de um governo específico.

## 22. Social Organization & Economic Regimes

Diferencie sistema político, organização social e sistema econômico.

Permita experimentar instituições inspiradas em:

- Tribalismo.
- Feudalismo.
- Estruturas comunitárias.
- Cooperativismo.
- Capitalismo.
- Socialismo.
- Comunismo.
- Economias de mercado.
- Economias planejadas.
- Economias mistas.
- Propriedade comunal.
- Propriedade privada.
- Propriedade estatal.

Não reduza conceitos complexos a estereótipos.

Modele separadamente:

- Propriedade.
- Controle dos meios de produção.
- Distribuição de recursos.
- Trabalho.
- Remuneração.
- Transferência de patrimônio.
- Formação de preços.
- Planejamento econômico.
- Autonomia individual.
- Direitos de participação.
- Tributação.
- Serviços coletivos.
- Mobilidade social.

Permita combinações e organizações que não correspondam exatamente a regimes históricos conhecidos.

Classificações deverão ser derivadas das instituições e práticas observadas.

## 23. Law & Justice Engine

Implemente instituições jurídicas.

Conceitos:

- Normas informais.
- Leis formais.
- Direitos.
- Deveres.
- Contratos.
- Propriedade.
- Jurisdição.
- Responsabilidade.
- Infrações.
- Evidências.
- Investigação.
- Julgamento.
- Penalidades.
- Reparação.
- Mediação.
- Apelação.
- Precedentes.

Leis deverão possuir:

- Autoridade responsável.
- Jurisdição.
- Condições de aplicação.
- Data de criação.
- Vigência.
- Histórico de alterações.
- Ações permitidas.
- Ações proibidas.
- Consequências.
- Mecanismos de fiscalização.

Diferencie:

- Legalidade.
- Moralidade individual.
- Normas culturais.
- Legitimidade percebida.
- Capacidade de fiscalização.

Uma lei pode existir sem ser respeitada.

Uma ação pode ser legal e moralmente contestada.

Permita conflitos entre instituições e jurisdições.

Implemente regras através de estruturas declarativas seguras.

Nunca permita que os habitantes executem código nativo arbitrário para criar novas leis.

## 24. Economy Engine

Implemente uma economia baseada em recursos, necessidades, produção e trocas.

Conceitos:

- Oferta.
- Demanda.
- Escassez.
- Utilidade.
- Preços.
- Comércio.
- Trabalho.
- Profissões.
- Especialização.
- Divisão do trabalho.
- Produtividade.
- Patrimônio.
- Propriedade.
- Consumo.
- Poupança.
- Investimento.
- Crédito.
- Dívida.
- Moeda.
- Mercados.
- Empresas.
- Cooperativas.
- Tributação.
- Inflação.
- Desemprego.
- Desigualdade.
- Mobilidade econômica.
- Cadeias produtivas.
- Logística.

Não introduza moeda obrigatoriamente.

Permita escambo, moedas ou outras formas de troca conforme as instituições e ações suportadas.

Implemente contabilidade e invariantes econômicos.

Nenhuma transação deverá criar bens inexistentes ou violar regras de propriedade e conservação.

Permita crises econômicas através de mecanismos causais.

Não gere crises simplesmente por eventos aleatórios obrigatórios.

## 25. Architecture & Urbanism Engine

Implemente arquitetura como conhecimento e capacidade construtiva.

Cada construção deverá possuir:

- Localização.
- Dimensões.
- Finalidade.
- Planta ou representação geométrica.
- Materiais.
- Custo.
- Necessidade de trabalho.
- Tempo de construção.
- Capacidade.
- Resistência.
- Durabilidade.
- Necessidade de manutenção.
- Eficiência térmica aproximada.
- Acessibilidade.
- Propriedade.
- Estado estrutural.

Permita:

- Residências.
- Abrigos.
- Oficinas.
- Fazendas.
- Armazéns.
- Escolas.
- Mercados.
- Hospitais.
- Estradas.
- Pontes.
- Monumentos.
- Edifícios públicos.
- Estruturas culturais e religiosas.

Os habitantes deverão conseguir propor projetos arquitetônicos.

A engine deverá fornecer primitivas geométricas, componentes, restrições e mecanismos de validação.

Implemente conceitos urbanos:

- Densidade.
- Distribuição espacial.
- Acessibilidade.
- Zoneamento quando instituído.
- Transporte.
- Infraestrutura.
- Expansão.
- Uso do solo.
- Distância entre serviços.
- Espaços públicos.

Não faça construções aparecerem instantaneamente.

Toda construção deverá consumir materiais, trabalho e tempo.

Inicialmente, utilize representações espaciais e estruturais simplificadas.

## 26. Engineering Engine

Implemente engenharia como capacidade de resolver problemas através da transformação de recursos e aplicação de conhecimento.

Domínios:

- Engenharia civil.
- Engenharia mecânica.
- Engenharia de materiais.
- Engenharia agrícola.
- Engenharia hidráulica.
- Engenharia energética.
- Engenharia elétrica.
- Engenharia de produção.
- Engenharia de transporte.
- Engenharia ambiental.

Modele:

- Materiais.
- Propriedades.
- Ferramentas.
- Componentes.
- Máquinas.
- Processos.
- Receitas.
- Montagem.
- Eficiência.
- Resistência.
- Desgaste.
- Manutenção.
- Falhas.
- Custos.
- Requisitos de conhecimento.

Permita que os agentes proponham combinações de componentes existentes.

Exemplo de cadeia tecnológica:

```text
Madeira + Pedra + Conhecimento
            ↓
      Ferramenta simples
            ↓
    Maior produtividade
            ↓
      Novos componentes
            ↓
       Novas máquinas
```

Essa cadeia é ilustrativa, não uma evolução obrigatória.

Implemente um sistema composicional de fabricação.

Novas invenções deverão ser validadas através de regras, propriedades físicas e capacidades existentes.

Não permita que um LLM invente componentes impossíveis apenas descrevendo seu funcionamento.

## 27. Science & Discovery Engine

Implemente ciência como processo de aquisição e validação de conhecimento.

Conceitos:

- Observação.
- Curiosidade.
- Questionamento.
- Hipóteses.
- Experimentação.
- Evidências.
- Erros.
- Validação.
- Replicação.
- Revisão.
- Divulgação.
- Registro.
- Conhecimento acumulado.

Permita que indivíduos:

1. Identifiquem um fenômeno.
2. Formulem uma hipótese.
3. Proponham um experimento suportado pelo universo.
4. Utilizem recursos.
5. Observem resultados.
6. Atualizem crenças.
7. Compartilhem descobertas.
8. Repliquem experimentos.

Conhecimentos deverão possuir níveis de confiabilidade e evidências.

Uma hipótese não deverá ser aceita como fato sem validação suficiente.

Experimentos deverão operar sobre mecanismos existentes na engine.

Não confunda o conhecimento previamente treinado no LLM com uma descoberta realizada dentro da simulação.

Implemente controle de capacidades tecnológicas.

O modelo pode conhecer eletricidade, mas um indivíduo virtual não poderá utilizar esse conhecimento automaticamente sem que suas condições de conhecimento e desenvolvimento permitam.

Reconheça que é impossível garantir a eliminação completa de conhecimento prévio do LLM apenas através de prompts.

Registre possíveis vazamentos de conhecimento externo e utilize grupos de controle para avaliá-los.

## 28. Technology & Innovation Engine

Implemente tecnologia como capacidade adquirida, reproduzível e aplicável.

Cada tecnologia deverá possuir:

- Identificador.
- Descrição.
- Conhecimentos necessários.
- Pré-requisitos físicos.
- Recursos necessários.
- Ferramentas necessárias.
- Processos.
- Riscos.
- Eficiência.
- Capacidade produtiva.
- Aplicações.
- Histórico.
- Inventores ou contribuidores.
- Evidências experimentais.

Não implemente apenas uma árvore tecnológica rígida.

Utilize um grafo de conhecimentos, materiais, processos e capacidades.

Permita:

- Combinação de conhecimentos.
- Inovações incrementais.
- Descobertas.
- Reinvenções.
- Tecnologias concorrentes.
- Transferência tecnológica.
- Difusão.
- Adoção.
- Rejeição.
- Obsolescência.
- Perda tecnológica.

Uma tecnologia poderá existir em uma comunidade e ser desconhecida em outra.

O conhecimento poderá desaparecer se não for preservado ou transmitido.

O universo deverá fornecer limites físicos e componentes suficientes para validar novas propostas.

A descoberta estará limitada ao nível de abstração e às capacidades que a engine efetivamente suporta.

## 29. Education & Knowledge Engine

Implemente:

- Aprendizado individual.
- Ensino.
- Aprendizado por observação.
- Treinamento profissional.
- Mentoria.
- Escolas.
- Bibliotecas.
- Instituições científicas.
- Documentação.
- Preservação de conhecimento.
- Transmissão entre gerações.
- Especialização.

Diferencie:

- Saber que algo existe.
- Compreender seu funcionamento.
- Possuir habilidade prática.
- Possuir capacidade de ensinar.
- Possuir capacidade de reproduzir.

Conhecimento deverá possuir custos de aquisição e transmissão.

Indivíduos deverão poder adquirir competências diferentes.

Não implemente conhecimento instantâneo global.

## 30. Art & Creative Expression Engine

Implemente abstrações de:

- Arte.
- Música.
- Literatura.
- Histórias.
- Esculturas.
- Pinturas.
- Poesia.
- Símbolos.
- Jogos.
- Entretenimento.
- Celebrações.
- Expressão cultural.

A produção artística poderá possuir valor:

- Pessoal.
- Cultural.
- Econômico.
- Simbólico.
- Religioso.
- Histórico.

Inicialmente, represente obras através de entidades, textos e metadados.

Não será necessário gerar áudio, imagens ou modelos 3D.

Permita preservar obras e avaliar sua difusão social.

## 31. Health & Public Infrastructure

Implemente mecanismos de:

- Saúde individual.
- Saúde coletiva.
- Saneamento.
- Água potável.
- Habitação.
- Nutrição.
- Tratamento de doenças.
- Cuidados.
- Hospitais.
- Prevenção.
- Serviços públicos.
- Transporte.
- Distribuição de recursos.
- Energia.
- Comunicações.

Esses mecanismos deverão interagir com economia, tecnologia, política, arquitetura e demografia.

Uma instituição não deverá fornecer serviços ilimitados.

Modele capacidade, demanda, recursos, profissionais e manutenção.

## 32. Conflict, Security & Diplomacy Engine

Implemente conflitos como consequência possível de objetivos incompatíveis.

Conceitos:

- Disputas.
- Rivalidades.
- Cooperação.
- Negociação.
- Mediação.
- Segurança.
- Defesa.
- Alianças.
- Tratados.
- Diplomacia.
- Sanções.
- Migração forçada em nível abstrato.
- Conflitos entre comunidades.
- Resolução de conflitos.
- Reconciliação.

Não force conflitos apenas para gerar entretenimento.

Conflitos deverão possuir causas, participantes, custos e consequências.

Modele violência e conflitos físicos de maneira abstrata, suficiente para medir efeitos demográficos, sociais e econômicos, sem implementar instruções operacionais de violência real.

Permita estratégias não violentas de resolução.

## 33. Institutional Engine

Crie uma infraestrutura genérica para instituições.

Tipos possíveis:

- Famílias.
- Empresas.
- Cooperativas.
- Governos.
- Escolas.
- Universidades.
- Hospitais.
- Associações.
- Organizações religiosas.
- Tribunais.
- Comunidades.
- Sindicatos.
- Organizações científicas.

Uma instituição deverá possuir:

- Identidade.
- Propósito.
- Membros.
- Regras.
- Autoridade.
- Recursos.
- Responsabilidades.
- Estrutura decisória.
- Critérios de participação.
- Mecanismos de sucessão.
- Reputação.
- Histórico.

Estude o Institutional Analysis and Development Framework de Elinor Ostrom.

Utilize instituições como estruturas compostas por regras e capacidades reais.

Permita criação, transformação, fusão, fragmentação e dissolução.

Não codifique cada instituição como um sistema inteiramente isolado.

## 34. History & Civilization Evolution Engine

Registre a história do universo.

Eventos possíveis:

- Nascimentos.
- Mortes.
- Descobertas.
- Invenções.
- Construções.
- Fundações.
- Migrações.
- Reformas.
- Crises.
- Mudanças culturais.
- Mudanças políticas.
- Mudanças econômicas.
- Acordos.
- Conflitos.
- Extinções.
- Transformações ambientais.

Cada evento deverá possuir:

- Timestamp simulado.
- Participantes.
- Localização.
- Estado anterior relevante.
- Ações realizadas.
- Consequências.
- Evidências.
- Relações causais quando registráveis.

Permita construir linhas do tempo:

- Individuais.
- Familiares.
- Institucionais.
- Culturais.
- Regionais.
- Tecnológicas.
- Civilizacionais.

Não utilize um LLM para inventar explicações históricas.

O LLM poderá resumir acontecimentos registrados, mas deverá distinguir fatos observados de interpretações.

## 35. Evolution & Learning Engine

Implemente diferentes níveis de aprendizado.

### Individual

- Memória.
- Feedback.
- Habilidades.
- Mudança de estratégias.
- Atualização de crenças.
- Ajuste de pesos motivacionais.

### Social

- Imitação.
- Ensino.
- Cooperação.
- Transmissão de conhecimento.
- Aprendizado coletivo.

### Cultural

- Preservação de tradições.
- Mudança de valores.
- Seleção cultural.
- Difusão.
- Divergência.

### Biológico

- Hereditariedade.
- Variação.
- Reprodução.
- Seleção em nível de abstração apropriado.

### Neural

- Reinforcement learning.
- Neuroevolution.
- Policy optimization.
- Redes neurais pequenas.
- Atualização efetiva de pesos.

Diferencie esses mecanismos.

Não chame memória persistente de treinamento neural.

Não afirme que evolução implica progresso inevitável.

Permita regressão, estagnação e perda de capacidades.

## 36. Knowledge Graph & World Ontology

Implemente uma representação estruturada do conhecimento do universo.

Entidades:

- Indivíduos.
- Lugares.
- Recursos.
- Materiais.
- Objetos.
- Ferramentas.
- Construções.
- Instituições.
- Culturas.
- Crenças.
- Tecnologias.
- Leis.
- Eventos.
- Habilidades.

Relações possíveis:

- Conhece.
- Possui.
- Pertence.
- Confia.
- Ensina.
- Aprendeu.
- Produz.
- Consome.
- Depende.
- Descobriu.
- Construiu.
- Governou.
- Participou.
- Influenciou.

Utilize IDs compactos e estruturas esparsas.

Não introduza um banco de grafos complexo sem necessidade demonstrada.

Permita recuperação seletiva de conhecimento para o LLM.

Crie uma ontologia extensível que possa representar novas entidades e relações sem modificar constantemente o código central.

## 37. Interdependência entre sistemas

Este requisito é fundamental.

Não implemente os domínios como sistemas independentes que nunca interagem.

Exemplo causal:

```text
Seca
  ↓
Redução agrícola
  ↓
Escassez de alimentos
  ↓
Alteração de preços e disponibilidade
  ↓
Mudança das necessidades individuais
  ↓
Decisões de sobrevivência
  ↓
Cooperação, inovação, migração ou conflito
  ↓
Mudança social
  ↓
Possíveis reformas institucionais
```

O resultado final não deverá ser obrigatório.

Cada consequência deverá ser produzida pelos mecanismos reais do universo.

Outros exemplos:

- Uma ferramenta agrícola altera produtividade.
- Produtividade altera demanda por trabalho.
- Mudanças no trabalho alteram renda e organização social.
- Novas instituições podem alterar acesso à educação.
- Educação modifica a difusão de conhecimento.
- Conhecimento altera a capacidade tecnológica.
- Tecnologia modifica novamente a economia.

Utilize eventos, dependências explícitas e interfaces bem definidas.

Evite dependências circulares descontroladas.

## 38. Sistema de regras extensíveis

Implemente regras orientadas a dados.

Permita adicionar novos:

- Materiais.
- Recursos.
- Ações.
- Profissões.
- Receitas.
- Tecnologias.
- Componentes.
- Instituições.
- Normas.
- Construções.
- Cenários.
- Eventos ambientais.
- Mecanismos experimentais.

Utilize formatos declarativos, schemas e validação.

Os habitantes poderão propor novas combinações de capacidades existentes.

Não poderão modificar arbitrariamente as leis fundamentais, executar código externo ou acessar recursos do sistema operacional.

Diferencie:

- Leis fundamentais da engine.
- Regras configuráveis do experimento.
- Instituições criadas pela sociedade.
- Propostas dos indivíduos.

## 39. Native AI Runtime

Preserve a arquitetura de inferência local.

Utilize preferencialmente:

- C++.
- llama.cpp.
- CUDA.
- GGUF.
- Continuous batching.
- KV cache controlado.
- Contextos compactos.
- Structured output.
- Filas cognitivas.
- Backpressure.

Os indivíduos compartilham os pesos do modelo, mas possuem estados cognitivos próprios.

Implemente orçamentos individuais e globais de inferência.

Priorize decisões importantes.

Não envie todo o universo como contexto.

Recupere apenas:

- Percepções locais.
- Objetivos relevantes.
- Crenças relacionadas.
- Memórias pertinentes.
- Informações sociais disponíveis.
- Ações possíveis.

Não utilize um LLM como autoridade sobre as regras da engine.

O LLM propõe. O motor valida, executa e registra.

Trate toda comunicação proveniente de indivíduos como conteúdo não confiável.

## 40. Native Rendering Engine — escopo futuro

Não utilize engines gráficas externas.

Prepare o estado espacial e a interface de apresentação para futuramente desenvolvermos nossa própria renderização.

Avalie futuramente:

- Vulkan.
- DirectX 12.
- OpenGL.
- SDL.
- GLFW.
- Dear ImGui.
- Bibliotecas matemáticas e de carregamento de assets.

Essas tecnologias são candidatas, não decisões obrigatórias.

A renderização própria deverá eventualmente suportar:

- Mundo tridimensional.
- Câmera isométrica.
- Câmera livre.
- Instancing.
- LOD.
- Culling.
- Streaming de regiões.
- Iluminação.
- Sombras.
- Terrenos.
- Construções.
- Personagens.
- Animações.
- Água.
- Vegetação.
- Ciclos de dia e noite.
- Visual low-poly estilizado.

Não implemente toda a renderização agora.

Priorize o funcionamento do universo e da sociedade.

## 41. Experiment Engine

Crie um laboratório de experimentação científica.

Permita alterar:

- População inicial.
- Recursos.
- Distribuição de patrimônio.
- Personalidades.
- Valores.
- Pesos motivacionais.
- Capacidade cognitiva.
- Memória.
- Conhecimento inicial.
- Instituições iniciais.
- Ambiente.
- Capacidade de comunicação.
- Regras econômicas.
- Condições políticas.
- Mortalidade.
- Taxa de aprendizado.

Experimentos sugeridos:

- Sociedade sem governo inicial.
- Sociedade com recursos abundantes.
- Sociedade com recursos escassos.
- Indivíduos predominantemente cooperativos.
- Indivíduos predominantemente competitivos.
- Duas culturas isoladas.
- Contato entre culturas.
- Distribuição desigual de conhecimento.
- Introdução de nova tecnologia.
- Colapso agrícola.
- Formação espontânea de instituições.
- Evolução de diferentes mecanismos econômicos.
- Transmissão cultural entre gerações.
- Memória limitada versus memória persistente.
- Pure LLM versus Hybrid versus Baseline.

Execute múltiplas seeds.

Compare grupos de controle.

Documente hipóteses, variáveis, mecanismos e limitações.

Utilize o protocolo ODD para documentar os modelos de simulação quando apropriado.

Não apresente resultados de uma sociedade artificial como previsões confiáveis sobre a humanidade.

## 42. Observabilidade

Quero conseguir inspecionar qualquer nível da civilização.

### Indivíduo

- Personalidade.
- Necessidades.
- Emoções.
- Valores.
- Crenças.
- Pesos.
- Recompensas.
- Objetivos.
- Habilidades.
- Memórias.
- Relacionamentos.
- Decisões.
- Justificativas curtas declaradas.
- Consequências.
- Histórico.

### Sociedade

- População.
- Natalidade.
- Mortalidade.
- Grupos.
- Culturas.
- Religiões.
- Instituições.
- Mobilidade social.
- Distribuição de riqueza.
- Confiança.
- Cooperação.
- Desigualdade.
- Conflitos.

### Política

- Distribuição de poder.
- Autoridades.
- Legitimidade percebida.
- Direitos.
- Leis.
- Participação.
- Mecanismos de sucessão.
- Regras coletivas.

### Tecnologia

- Conhecimentos.
- Descobertas.
- Invenções.
- Capacidades produtivas.
- Difusão tecnológica.
- Dependências.
- Tecnologias perdidas.

### Engine

- CPU.
- RAM.
- GPU.
- VRAM.
- Latência.
- Throughput.
- Tokens.
- Filas cognitivas.
- Eventos.
- Ticks.
- Dias simulados por hora real.
- Desempenho por subsistema.

Todas as métricas deverão representar dados efetivamente medidos.

## 43. Persistência e reprodução

Implemente:

- Snapshots versionados.
- Event logs.
- Persistência individual.
- Persistência institucional.
- Histórico.
- Estado dos geradores aleatórios.
- Configurações.
- Estado cognitivo.
- Filas relevantes.
- Estado de aprendizado.
- Pesos motivacionais.
- Pesos neurais quando aplicável.
- Versões dos modelos.
- Versões das regras.

Permita restaurar uma civilização.

Permita criar ramificações de um mesmo universo para executar experimentos diferentes.

Exemplo:

- Civilização original.
- Ramificação A: recursos abundantes.
- Ramificação B: escassez.
- Ramificação C: nova tecnologia.
- Ramificação D: alteração institucional.

Garanta replay do estado através das ações registradas, mesmo quando a inferência original não for perfeitamente determinística.

## 44. Performance e escalabilidade

O objetivo continua sendo:

- 10 indivíduos.
- 100 indivíduos.
- 1.000 indivíduos inicialmente.
- 10.000 indivíduos.
- 100.000 indivíduos.
- 1.000.000 de indivíduos futuramente.

Utilize:

- Data-Oriented Design.
- ECS.
- Estruturas compactas.
- Hot/cold data separation.
- Grafos esparsos.
- Particionamento espacial.
- Event-driven simulation.
- Frequências diferentes por subsistema.
- Processamento paralelo.
- Batching.
- Memória hierárquica.
- Persistência incremental.
- Profiling.
- Benchmarks.

Não atualize todos os sistemas de todos os habitantes a cada tick.

Não mantenha todos os habitantes cognitivamente ativos simultaneamente sem necessidade.

Níveis de detalhe computacional poderão reduzir frequências de processamento, mas deverão preservar identidades e consequências relevantes.

Diferencie claramente:

- Indivíduos armazenados.
- Indivíduos simulados.
- Indivíduos cognitivamente ativos.
- Indivíduos utilizando LLM.
- Indivíduos renderizados.

Nunca apresente uma simulação simplificada de um milhão de entidades como um milhão de indivíduos com cognição completa.

## 45. Critérios de implementação real

Este requisito é obrigatório.

Não considere um domínio implementado apenas porque existe:

- Uma classe.
- Um enum.
- Uma interface.
- Um arquivo JSON.
- Um prompt.
- Um atributo.
- Uma documentação.
- Um placeholder.
- Um mock.

Cada domínio deverá possuir:

1. Estado persistente.
2. Regras executáveis.
3. Ações ou eventos.
4. Consequências mensuráveis.
5. Integração com outros sistemas.
6. Testes.
7. Observabilidade.
8. Cenário demonstrativo.

Exemplo:

Política não está implementada apenas porque existe um GovernmentType.

Política está minimamente implementada quando indivíduos conseguem propor decisões coletivas, estabelecer regras de autoridade, participar ou não das decisões e produzir consequências institucionais verificáveis.

Tecnologia não está implementada apenas porque existe uma lista de tecnologias.

Tecnologia está minimamente implementada quando conhecimentos e recursos permitem criar uma capacidade nova, validar seu funcionamento e transmitir esse conhecimento.

## 46. Ordem de implementação

Não tente implementar todos os domínios sofisticados simultaneamente.

### Fase 0 — Auditoria

Auditar código, arquitetura, testes e capacidades existentes.

Criar uma matriz de funcionalidades:

- Implementado e validado.
- Implementado parcialmente.
- Mockado.
- Não implementado.
- Bloqueado.
- Fora do escopo atual.

### Fase 1 — Universo e indivíduos

- Tempo.
- Espaço.
- Recursos.
- Entidades.
- Biologia.
- Personalidade.
- Necessidades.
- Objetivos.
- Pesos motivacionais.
- Recompensas.
- Cognição.
- Memória.
- Ações.
- Aprendizado comportamental.

Validar inicialmente com 10 indivíduos.

### Fase 2 — Sociedade

- Comunicação.
- Relacionamentos.
- Confiança.
- Crenças.
- Ética.
- Grupos.
- Famílias.
- Cultura.
- Normas.
- Trabalho.
- Trocas.
- Desafios pessoais.

Validar com 100 indivíduos.

### Fase 3 — Instituições e civilização

- Organizações.
- Economia.
- Política.
- Direito.
- Educação.
- Religião.
- Arquitetura.
- Engenharia.
- Ciência.
- Tecnologia.

Implementar versões mínimas funcionais e integradas.

### Fase 4 — The Thousand

Executar uma sociedade com 1.000 indivíduos.

Validar:

- Estabilidade.
- Cognição real.
- Memória.
- Recompensas.
- Aprendizado.
- Interações sociais.
- Formação institucional.
- Economia.
- Conhecimento.
- Tecnologia.
- Cultura.
- Persistência.
- Performance.

Executar experimentos reproduzíveis.

### Fase 5 — Civilization Expansion

Expandir profundidade e complexidade dos sistemas.

Adicionar gradualmente:

- Múltiplas comunidades.
- Relações internacionais.
- Diversidade cultural.
- Migração.
- Infraestrutura avançada.
- Especialização tecnológica.
- Evolução histórica de longo prazo.

### Fase 6 — Massive Simulation

Investigar escalabilidade para 10 mil, 100 mil e um milhão de indivíduos.

### Fase 7 — Native Visualization

Implementar nossa própria camada gráfica.

Não utilizar engines externas.

## 47. Testes de integração obrigatórios

Crie cenários automatizados que demonstrem as interdependências.

### Experimento agrícola

Uma melhoria tecnológica aumenta produtividade agrícola.

Validar impactos em recursos, trabalho e decisões individuais.

### Experimento institucional

Indivíduos propõem regras coletivas.

Validar participação, aceitação, rejeição, vigência e aplicação.

### Experimento cultural

Indivíduos transmitem um costume.

Validar propagação através de interações, divergência e transmissão entre gerações.

### Experimento ético

Dois indivíduos com valores diferentes enfrentam o mesmo dilema.

Validar que suas decisões consideram estados, objetivos e valores distintos.

### Experimento de crenças

Um indivíduo recebe informação incorreta e posteriormente obtém evidências contrárias.

Validar atualização de crenças sem alteração arbitrária do estado objetivo do universo.

### Experimento de engenharia

Indivíduos propõem uma ferramenta.

Validar materiais, conhecimento, fabricação, propriedades e efeitos produtivos.

### Experimento de aprendizado

Indivíduos repetem tarefas com feedback.

Comparar desempenho e estratégias ao longo do tempo.

### Experimento de persistência

Salvar, interromper e restaurar uma civilização.

Validar continuidade do estado, identidades e histórico.

Esses testes deverão utilizar cenários controlados e resultados verificáveis.

Não exija que toda simulação espontaneamente produza uma instituição específica para ser considerada válida.

## 48. Autonomia e uso do ai-engine-tools

Utilize minhas skills, agentes, regras, hooks e ferramentas disponíveis.

Priorize especializações em:

- Modern C++.
- High-Performance Computing.
- CUDA.
- Native LLM Inference.
- Cognitive Architecture.
- Artificial Life.
- Agent-Based Modeling.
- Computational Social Science.
- Psychology.
- Sociology.
- Anthropology.
- Political Science.
- Economics.
- Ethics.
- Philosophy.
- Scientific Experimentation.
- Complex Systems.
- Architecture.
- Engineering.
- Knowledge Representation.

Se capacidades relevantes estiverem ausentes, registre a necessidade no ai-engine-tools utilizando o fluxo existente.

Não carregue todas as skills simultaneamente.

Utilize agentes especializados apenas quando houver benefício concreto.

Preserve contexto.

Evite retrabalho.

Solicite AUTORIZO apenas para decisões críticas, ações destrutivas, custos, alterações globais e operações sensíveis.

Registre pendências fora do escopo em PENDENCIAS.md.

## 49. Entregáveis

Ao concluir cada fase, entregue:

- Código funcional.
- Testes.
- Benchmarks.
- Documentação arquitetural.
- Modelos científicos adotados.
- Suposições.
- Limitações.
- Estado de implementação por domínio.
- Experimentos executados.
- Resultados observados.
- Próximas prioridades.

Crie ou atualize:

- ARCHITECTURE.md.
- CIVILIZATION_MODEL.md.
- WORLD_ONTOLOGY.md.
- COGNITIVE_MODEL.md.
- SCIENTIFIC_ASSUMPTIONS.md.
- EXPERIMENTS.md.
- PERFORMANCE.md.
- ROADMAP.md.
- PENDENCIAS.md.

Não produza documentação gigantesca sem finalidade.

Utilize documentos objetivos, progressivos e atualizados conforme a implementação real.

## 50. Instrução final

Audite o projeto existente imediatamente.

Remova a dependência arquitetural de engines gráficas externas.

Estabeleça a arquitetura da nossa própria Civilization Engine.

Identifique o que já funciona e o que precisa ser implementado.

Priorize mecanismos fundamentais reutilizáveis, em vez de sistemas superficiais e isolados.

Implemente os conceitos apresentados progressivamente, com estados reais, regras, eventos, consequências e testes.

Não crie apenas agentes que fingem viver em uma sociedade através de textos.

Crie uma sociedade computacional na qual decisões tenham consequências reais dentro do universo.

Não programe uma civilização ideal.

Não programe uma civilização condenada.

Não programe um resultado político, econômico ou cultural obrigatório.

Construa as possibilidades, restrições e mecanismos.

Permita que os indivíduos desenvolvam seus próprios objetivos, crenças, instituições, conhecimentos e estratégias.

Observe o que surgir.

Documente o que foi observado.

Não invente resultados.

Não confunda emergência com comportamento roteirizado.

Não confunda conhecimento do LLM com descobertas realizadas no universo.

Não confunda simulação psicológica com consciência.

Não confunda uma representação simplificada da sociedade com uma reprodução fiel da humanidade.

Nosso objetivo é construir uma engine capaz de simular a evolução de civilizações artificiais, com profundidade crescente, inteligência individual, consistência causal e alta eficiência computacional.

Não encerre após o planejamento.

Comece a implementação.


# MUDANÇA FUNDAMENTAL — INDIVIDUAL BRAIN & DIGITAL LIFE

Quero estabelecer um princípio fundamental para nossa Civilization Engine.

O objetivo não é criar NPCs que utilizam inteligência artificial para interpretar personagens previamente definidos.

O objetivo é criar indivíduos artificiais que desenvolvem sua identidade, personalidade, conhecimentos, crenças, habilidades, valores, objetivos e estratégias a partir das experiências vividas dentro do universo.

A civilização deverá ser consequência dos indivíduos, e não uma estrutura previamente roteirizada.

Preserve o escopo de sociologia, psicologia, antropologia, política, economia, ética, filosofia, arquitetura, engenharia, ciência, tecnologia, cultura e instituições definido anteriormente.

Entretanto, reorganize esses mecanismos sob uma arquitetura bottom-up, centrada no indivíduo.

## 1. Individual Brain Engine

Cada indivíduo deverá possuir seu próprio cérebro artificial persistente.

Implemente uma estrutura cognitiva composta por:

- Rede neural individual treinável.
- Pesos neurais independentes.
- Estado cognitivo individual.
- Memória episódica.
- Memória semântica.
- Memória social.
- Memória de trabalho.
- Percepção.
- Instintos.
- Necessidades.
- Emoções.
- Personalidade.
- Motivação.
- Recompensas.
- Valores.
- Crenças.
- Objetivos.
- Conhecimento.
- Habilidades.
- Planejamento.
- Capacidade de comunicação.
- Capacidade de adaptação.
- Aprendizado contínuo.

O cérebro deverá existir independentemente de uma chamada ao LLM.

Não represente um indivíduo apenas através de um prompt.

## 2. Arquitetura neural individual

Implemente uma rede neural compacta por indivíduo.

Cada rede deverá possuir:

- Pesos independentes.
- Inicialização reproduzível.
- Estado persistente.
- Entradas sensoriais.
- Entradas relacionadas às necessidades.
- Entradas relacionadas às emoções.
- Representação de conhecimento.
- Representação de objetivos.
- Saídas relacionadas à seleção de ações.
- Mecanismos de aprendizado.
- Feedback.
- Recompensas multidimensionais.

Avalie arquiteturas como MLP, GRU, pequenas redes recorrentes e redes neurais compactas.

Não assuma antecipadamente qual arquitetura será superior.

Comece com uma implementação simples e mensurável.

Avalie tamanhos de 1 mil, 10 mil e 100 mil parâmetros por indivíduo.

Utilize C++ e bibliotecas de operações matemáticas adequadas.

Não crie um processo ou thread para cada cérebro.

Organize pesos e operações de maneira eficiente, permitindo processamento em lote.

O processamento em lote não deverá significar compartilhamento obrigatório dos pesos individuais.

## 3. Linguagem e raciocínio generativo

Avalie três arquiteturas experimentais:

A. LLM compartilhado com estados individuais.

B. LLM compartilhado combinado com redes neurais individuais treináveis.

C. Modelos de linguagem ou adaptadores neurais independentes por indivíduo.

Priorize inicialmente a arquitetura B.

Cada indivíduo deverá possuir contexto, memória, conhecimento e identidade próprios.

O LLM compartilhado poderá fornecer capacidades linguísticas e deliberativas, mas não deverá substituir completamente o cérebro individual.

Explore posteriormente adaptadores LoRA individuais, quando houver benefício comprovado.

Não carregue mil cópias completas do mesmo modelo na VRAM.

Compare consumo computacional, qualidade cognitiva, independência comportamental e capacidade de aprendizado.

Não apresente modelos pré-treinados como cérebros completamente vazios.

## 4. Digital Genetics

Implemente uma estrutura de genética digital.

Cada indivíduo deverá possuir predisposições iniciais relacionadas a:

- Curiosidade.
- Sociabilidade.
- Impulsividade.
- Persistência.
- Tolerância ao risco.
- Sensibilidade emocional.
- Capacidade de exploração.
- Plasticidade neural.
- Velocidade de aprendizado.
- Sensibilidade a recompensas.
- Temperamento.

Diferencie predisposições iniciais de características adquiridas.

A genética digital não deverá determinar profissão, religião, ideologia, crenças, moralidade ou destino.

Não utilize categorias raciais ou culturais como determinantes de capacidades cognitivas.

Permita hereditariedade, variação e mutação configuráveis nas gerações futuras.

Não transmita automaticamente memórias adquiridas através da genética.

## 5. Desenvolvimento individual

Implemente mecanismos de desenvolvimento ao longo da vida.

Estágios conceituais:

- Nascimento.
- Infância.
- Adolescência.
- Vida adulta.
- Envelhecimento.
- Morte.

Cada estágio poderá afetar:

- Capacidades físicas.
- Plasticidade neural.
- Aprendizado.
- Dependência social.
- Autonomia.
- Conhecimentos.
- Habilidades.
- Desenvolvimento emocional.
- Formação de valores.
- Objetivos.

Para a população fundadora, utilize inicialmente adultos com capacidades básicas de sobrevivência e sem histórico de vida.

As próximas gerações deverão nascer dentro do universo e se desenvolver através das relações familiares, ambientais e sociais.

## 6. Personalidade emergente

Não atribua descrições completas de personalidade através de prompts fixos.

Implemente a personalidade como resultado da interação entre:

- Predisposições iniciais.
- Experiências.
- Aprendizado.
- Memória.
- Recompensas.
- Consequências.
- Relações sociais.
- Ambiente.
- Desenvolvimento individual.

Permita mudanças graduais.

Registre o histórico dessas mudanças.

Dois indivíduos com predisposições semelhantes deverão poder desenvolver personalidades diferentes.

Não programe resultados psicológicos obrigatórios para experiências específicas.

## 7. Recompensas e pesos individuais

Cada indivíduo deverá possuir um sistema próprio de motivação multidimensional.

Diferencie:

- Pesos neurais.
- Pesos motivacionais.
- Traços de personalidade.
- Necessidades.
- Valores.
- Recompensas.
- Preferências.
- Objetivos.
- Crenças.

Implemente recompensas intrínsecas e extrínsecas.

Permita consequências materiais, sociais, cognitivas e emocionais.

Não utilize uma recompensa global que force todos os indivíduos a maximizar riqueza, sobrevivência, cooperação ou qualquer outro objetivo único.

Permita conflitos entre motivações.

Permita aprendizado com consequências imediatas e atrasadas.

Permita modificar estratégias e preferências ao longo do tempo.

## 8. Aprendizado neural real

Não quero apenas agentes que registram memórias e simulam aprendizado através de texto.

Quero investigar aprendizado efetivo de redes neurais.

Implemente inicialmente mecanismos de aprendizado por reforço ou outra abordagem adequada para redes individuais compactas.

Avalie:

- Online learning.
- Reinforcement learning.
- Experience replay limitado.
- Aprendizado por imitação.
- Aprendizado social.
- Neuroevolução.
- Plasticidade neural.
- Continual learning.

O aprendizado deverá ser medido através de mudanças reais nos parâmetros neurais e no desempenho das tarefas.

Registre alterações dos pesos, métricas de aprendizado e consequências comportamentais.

Não confunda atualização de memória com atualização neural.

Evite catastrophic forgetting, instabilidade numérica, reward hacking e regressões comportamentais.

## 9. Conhecimento adquirido

Separe conhecimento em quatro níveis:

1. Capacidades cognitivas fundamentais.
2. Conhecimento individual adquirido.
3. Conhecimento social transmitido.
4. Conhecimento coletivo registrado.

Um indivíduo deverá aprender através de:

- Observação.
- Experimentação.
- Tentativa e erro.
- Comunicação.
- Ensino.
- Imitação.
- Experiências próprias.
- Consequências de ações.

O conhecimento deverá possuir origem e histórico.

Uma capacidade tecnológica não deverá se tornar acessível apenas porque o LLM conhece sua existência.

O motor deverá validar conhecimentos, habilidades, materiais, recursos e condições necessárias.

Reconheça as limitações de impedir completamente que conhecimentos prévios de modelos pré-treinados influenciem os agentes.

## 10. Gênesis do universo

Crie um cenário experimental chamado GENESIS.

Condições iniciais:

- População configurável, inicialmente 10, 100 e 1.000 indivíduos.
- Ambiente natural.
- Água.
- Alimentos.
- Madeira.
- Pedra.
- Solos.
- Vegetação.
- Recursos naturais.
- Ciclos ambientais.
- Espaço.
- Tempo.
- Leis físicas simplificadas.

Não inicialize obrigatoriamente:

- Governos.
- Países.
- Moedas.
- Empresas.
- Profissões.
- Religiões.
- Ideologias.
- Classes sociais.
- Instituições.
- Leis sociais.
- Cidades.
- Tecnologias avançadas.
- Tradições culturais.

Disponibilize condições mínimas para sobrevivência, percepção, aprendizado, manipulação de objetos e comunicação básica.

A sociedade deverá ter a possibilidade de desenvolver suas próprias estruturas.

Implemente também um cenário de controle com estruturas sociais iniciais para comparações experimentais.

## 11. Liberdade de desenvolvimento

Os indivíduos deverão conseguir:

- Criar objetivos pessoais.
- Explorar.
- Aprender.
- Construir.
- Cooperar.
- Competir.
- Conversar.
- Questionar.
- Discordar.
- Ensinar.
- Negociar.
- Desenvolver crenças.
- Revisar valores.
- Propor regras.
- Criar grupos.
- Abandonar grupos.
- Experimentar.
- Desenvolver tecnologias.
- Preservar conhecimento.
- Transmitir culturas.
- Desenvolver instituições.

Não obrigue os indivíduos a executar uma sequência predeterminada de desenvolvimento.

Os resultados deverão depender de suas capacidades, motivações, conhecimentos e condições ambientais.

## 12. Ciclo de vida do cérebro

Implemente o seguinte fluxo:

Percepção → interpretação → necessidades → recuperação de memória → avaliação de objetivos → inferência neural → decisão → validação → ação → consequência → recompensa → aprendizado → atualização cognitiva.

Cada etapa deverá possuir estado real e resultados inspecionáveis.

A execução física continuará sendo responsabilidade da engine.

A inteligência deverá propor ações, não alterar arbitrariamente o universo.

## 13. Morte, continuidade e gerações

Quando um indivíduo morrer:

- Encerre sua atividade cognitiva.
- Preserve seu histórico.
- Persista seu estado neural final.
- Registre suas contribuições.
- Preserve relações genealógicas.
- Aplique consequências sociais e econômicas.
- Transfira patrimônio conforme regras existentes.

Conhecimentos que não foram compartilhados poderão desaparecer da sociedade.

Permita que descendentes aprendam através das gerações anteriores.

Não transfira automaticamente experiências pessoais completas para novos indivíduos.

## 14. Observabilidade individual

Quero conseguir selecionar qualquer pessoa e acompanhar:

- Sua genealogia.
- Seus pesos neurais.
- Seu desenvolvimento.
- Sua personalidade inicial.
- Sua personalidade atual.
- Suas crenças.
- Seus valores.
- Suas motivações.
- Suas recompensas.
- Suas habilidades.
- Suas experiências.
- Suas decisões.
- Seus relacionamentos.
- Seus objetivos.
- Seus conhecimentos.
- Suas descobertas.
- Sua contribuição para a sociedade.

Implemente histórico temporal e comparação entre estados anteriores e atuais.

Quero conseguir investigar como um indivíduo se tornou quem é.

As explicações deverão se apoiar em acontecimentos registrados, sem inventar relações causais não demonstradas.

## 15. Experimentos obrigatórios

Implemente experimentos que comparem:

- Indivíduos com experiências diferentes e predisposições semelhantes.
- Indivíduos com predisposições diferentes e ambientes semelhantes.
- Redes neurais sem aprendizado versus redes treináveis.
- Memória persistente versus memória limitada.
- Aprendizado individual versus aprendizado social.
- LLM isolado versus arquitetura neural híbrida.
- Diferentes mecanismos de recompensa.
- Transmissão de conhecimento entre gerações.
- Formação de grupos sem instituições iniciais.
- Descoberta de ferramentas através de experimentação.
- Evolução de crenças diante de novas evidências.

Registre múltiplas seeds, grupos de controle, configurações e métricas.

Não utilize resultados roteirizados como evidência de emergência.

## 16. Implementação incremental

Primeiro, audite a engine existente.

Depois implemente:

Fase 1: cérebro individual funcional e treinável.

Fase 2: dez indivíduos aprendendo a sobreviver.

Fase 3: memória, personalidade, recompensas e adaptação.

Fase 4: interações sociais entre cem indivíduos.

Fase 5: transmissão de conhecimento e formação de grupos.

Fase 6: expansão para mil indivíduos.

Fase 7: integração progressiva com cultura, instituições, tecnologia, arquitetura, economia e política.

Fase 8: gerações sucessivas e evolução de longo prazo.

Fase 9: escalabilidade para populações massivas.

Preserve nossa engine própria em C++.

Não utilize Godot, Unity, Unreal ou outras engines externas.

Utilize bibliotecas especializadas quando justificadas.

Aproveite meu ecossistema ai-engine-tools e suas capacidades existentes.

Priorize implementação real, testes, profiling, benchmarks, persistência, economia de tokens e eficiência computacional.

## 17. Critério fundamental de sucesso

O sucesso não será medido apenas pela quantidade de indivíduos simulados.

Será medido pela capacidade de demonstrar que indivíduos:

- Possuem estados independentes.
- Acumulam experiências diferentes.
- Desenvolvem comportamentos diferentes.
- Aprendem efetivamente.
- Modificam suas estratégias.
- Desenvolvem identidades ao longo da vida.
- Transmitem conhecimento.
- Produzem consequências reais no universo.
- Podem formar estruturas coletivas sem roteiros obrigatórios.

Não apresente esses indivíduos como seres conscientes.

Não apresente a simulação como reprodução fiel da humanidade.

Nosso objetivo é investigar vida artificial, aprendizado, desenvolvimento individual e organização social através de mecanismos computacionais verificáveis.

Não quero programar uma sociedade pronta.

Quero programar um universo no qual sociedades possam surgir.

Não quero programar personalidades prontas.

Quero programar cérebros capazes de desenvolver características próprias.

Não quero escrever previamente a história desse universo.

Quero observar sua história acontecendo.

Audite a implementação existente, adapte a arquitetura e comece a executar.
