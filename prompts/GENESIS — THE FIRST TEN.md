# GENESIS — THE FIRST TEN

Owner brief, 2026-12-06 (verbatim, in Portuguese). Implementation: ADR 0016, `ROADMAP.md` Phase 10,
`docs/reports/genesis-first-ten.md`.

## Redirecionamento estratégico do projeto

Quero reduzir drasticamente o escopo atual da Artificial Society Engine.

Nossa ambição continua sendo desenvolver indivíduos artificiais com cérebros próprios, capazes de aprender, desenvolver personalidades, crenças, valores, conhecimentos, objetivos e interpretações da realidade.

Entretanto, não quero mais tentar implementar uma civilização inteira antes de validar a inteligência individual.

Nossa prioridade será uma pequena sociedade com apenas dez habitantes.

## 1. Princípio fundamental

A engine representa o universo.

Os indivíduos representam a inteligência que existe dentro dele.

A engine deverá fornecer leis, propriedades físicas, recursos, restrições, possibilidades de interação e consequências.

Os indivíduos deverão descobrir como utilizar essas possibilidades para resolver seus problemas.

Não programe soluções específicas quando mecanismos gerais forem suficientes.

Não programe o desenvolvimento obrigatório da civilização.

## 2. Redução de escopo

Suspenda temporariamente a expansão de:

- Populações massivas.
- Renderização cinematográfica.
- Arquitetura urbana avançada.
- Economia sofisticada.
- Regimes políticos completos.
- Sistemas institucionais complexos.
- Simulação industrial.
- Integrações com modelos de nuvem.

Não exclua funcionalidades existentes.

Preserve-as para utilização futura quando justificadas.

Concentre os esforços no desenvolvimento cognitivo de dez indivíduos.

## 3. Universo inicial

Implemente um pequeno ambiente natural contendo:

- Terreno.
- Água.
- Vegetação.
- Madeira.
- Pedra.
- Terra.
- Folhas.
- Fibras vegetais.
- Alimentos.
- Temperatura.
- Chuva.
- Vento.
- Ciclo de dia e noite.

Utilize abstrações físicas simples, mas consistentes.

Não simule física molecular ou fenômenos desnecessariamente complexos.

## 4. Propriedades dos materiais

Crie um sistema reutilizável de propriedades.

Cada material poderá possuir:

- Massa.
- Densidade.
- Resistência.
- Rigidez.
- Flexibilidade.
- Permeabilidade.
- Isolamento térmico.
- Combustibilidade.
- Durabilidade.
- Capacidade de suportar cargas.

A engine conhece as propriedades reais.

Os indivíduos deverão adquirir conhecimento sobre elas através de observação, experimentação, comunicação e aprendizado.

Diferencie propriedades objetivas de crenças individuais sobre essas propriedades.

## 5. Ações primitivas

Implemente ações fundamentais que possam ser compostas em soluções complexas.

Exemplos:

- Observar.
- Explorar.
- Pegar.
- Soltar.
- Transportar.
- Posicionar.
- Empilhar.
- Apoiar.
- Unir.
- Separar.
- Quebrar.
- Cobrir.
- Escavar.
- Aquecer.
- Misturar.
- Experimentar.
- Comunicar.
- Demonstrar.
- Ensinar.

Cada ação deverá possuir condições de execução, custos, consequências e resultados observáveis.

O indivíduo poderá formular planos combinando ações.

O motor deverá validar e executar apenas ações fisicamente suportadas.

Não permita geração ou execução arbitrária de código pelos habitantes.

## 6. Construção emergente

Não quero que a construção dependa exclusivamente de receitas predefinidas como:

20 madeiras + 10 pedras = casa.

Quero investigar a capacidade dos indivíduos de desenvolver soluções construtivas.

Implemente um sistema estrutural simplificado e composicional.

Suporte inicialmente:

- Elementos posicionáveis.
- Apoios.
- Conexões.
- Coberturas.
- Paredes.
- Estabilidade.
- Resistência.
- Proteção contra chuva.
- Proteção contra vento.
- Isolamento térmico.
- Capacidade de abrigo.

Não é necessário implementar um solver de engenharia estrutural completo.

Utilize regras aproximadas, determinísticas e verificáveis.

Uma estrutura deverá possuir efeitos físicos decorrentes de suas características, e não apenas de uma classificação como House.

Permita que indivíduos descubram combinações úteis e aprendam com tentativas malsucedidas.

Não force a descoberta de uma casa específica.

## 7. Preservação dos modelos gráficos

Já possuímos modelos gráficos de casas e outras estruturas.

Preserve esses assets.

Separe rigorosamente:

- Representação física.
- Conhecimento individual.
- Capacidade construtiva.
- Representação gráfica.

Um modelo gráfico existente não representa automaticamente uma tecnologia conhecida pelos habitantes.

O renderer poderá selecionar assets compatíveis com estruturas efetivamente construídas.

Quando não existir um asset compatível, utilize composição de peças ou geometria procedural simplificada.

Não altere as propriedades físicas de uma construção apenas para fazê-la corresponder a um modelo gráfico.

Não reinicie toda a camada gráfica.

## 8. Cérebro individual

Cada um dos dez habitantes deverá possuir:

- Identidade persistente.
- Mini LLM local.
- Estado cognitivo independente.
- Memória autobiográfica.
- Rede neural treinável.
- Personalidade.
- Predisposições iniciais.
- Valores.
- Crenças.
- Necessidades.
- Emoções simuladas.
- Recompensas.
- Pesos motivacionais.
- Objetivos pessoais.
- Curiosidade.
- Self Model.
- World Model.
- Capacidade de reflexão.
- Capacidade de aprender com consequências.

Avalie dez modelos independentes e modelos-base compartilhados com estados e parâmetros individuais.

Não imponha compartilhamento obrigatório apenas por uma necessidade futura de escalabilidade.

Documente as limitações de cada arquitetura.

Não declare consciência subjetiva como comprovada.

## 9. Conhecimento inicial

Os indivíduos deverão começar com capacidades motoras, cognitivas e comunicativas fundamentais.

Não inicialize obrigatoriamente:

- Religiões.
- Ideologias.
- Profissões.
- Tecnologias.
- Receitas construtivas.
- Conhecimentos científicos.
- Histórias de vida.
- Objetivos complexos.
- Instituições.

Documente quais capacidades são inatas, pré-programadas, pré-treinadas ou adquiridas.

Reconheça que modelos de linguagem pré-treinados possuem conhecimento humano anterior.

Implemente controles experimentais para distinguir conhecimento prévio de aprendizado adquirido no universo.

## 10. Descoberta e aprendizado

Implemente um ciclo funcional:

Necessidade ou curiosidade → observação → hipótese → planejamento → experimentação → resultado → recompensa → memória → aprendizado → adaptação.

Permita que indivíduos:

- Identifiquem problemas.
- Proponham soluções.
- Experimentem materiais.
- Desenvolvam estratégias.
- Aprendam propriedades.
- Descubram combinações úteis.
- Aprendam com erros.
- Transmitam conhecimento.
- Revisem crenças.

Uma descoberta deverá possuir origem, evidências, autor, experiências relacionadas e consequências verificáveis.

Não considere uma descrição textual do LLM uma descoberta física validada.

## 11. Crenças, cultura e religião

Não implemente sistemas religiosos complexos antecipadamente.

Implemente mecanismos gerais para:

- Formação de crenças.
- Revisão de crenças.
- Confiança.
- Evidências.
- Interpretação de acontecimentos.
- Comunicação.
- Influência social.
- Transmissão de ideias.
- Formação de grupos.
- Comportamentos coletivos.

Esses mecanismos deverão permitir que filosofias, tradições, valores e possíveis crenças religiosas surjam espontaneamente.

Não force seu surgimento.

## 12. Isolamento

Nenhum indivíduo poderá consultar GPT, Claude, internet, documentação científica, código-fonte ou estado administrativo do universo.

Modelos externos poderão ser utilizados exclusivamente para desenvolvimento e observação científica.

Não deverão participar do desenvolvimento cognitivo dos habitantes durante a execução principal.

## 13. Interface

Preserve uma representação visual simples, bonita e funcional.

Priorize:

- Visualização dos dez habitantes.
- Seleção individual.
- Acompanhamento da movimentação.
- Estado atual.
- Memórias.
- Conhecimentos.
- Crenças.
- Personalidade.
- Recompensas.
- Aprendizado neural.
- Experimentos realizados.
- Hipóteses.
- Reflexões.
- Relacionamentos.
- História de vida.

Quero investigar como cada pessoa aprende e se desenvolve.

O acabamento gráfico avançado não deverá bloquear o desenvolvimento cognitivo.

## 14. Roadmap reduzido

### One Mind

Um indivíduo capaz de perceber o ambiente, manipular objetos, aprender propriedades, resolver problemas e preservar experiências.

### Two Minds

Dois indivíduos capazes de comunicar descobertas, discordar, cooperar e aprender um com o outro.

### The First Ten

Dez indivíduos vivendo autonomamente no mesmo ambiente, desenvolvendo conhecimentos, personalidades, crenças e relacionamentos distintos.

### Discovery Experiment

Investigar se os indivíduos conseguem desenvolver soluções úteis utilizando ações primitivas e experiências acumuladas.

Compare indivíduos com aprendizado habilitado, aprendizado desabilitado e receitas previamente conhecidas.

### Long-Term Observation

Executar a sociedade por períodos prolongados e acompanhar a evolução individual.

## 15. Critérios de aceite

Não considere a quantidade de sistemas implementados uma medida de sucesso.

Priorize evidências de que:

- Os indivíduos possuem estados independentes.
- Suas experiências produzem aprendizado verificável.
- Conseguem resolver problemas utilizando capacidades disponíveis.
- Desenvolvem conhecimentos distintos.
- Podem transmitir descobertas.
- Suas personalidades e crenças podem mudar.
- Soluções construídas possuem consequências físicas reais.
- O conhecimento adquirido permanece entre sessões.
- A interface permite investigar toda essa evolução.

Utilize minha infraestrutura existente do ai-engine-tools.

Reaproveite o código, assets, sistemas e testes já implementados.

Não faça uma reescrita desnecessária.

Audite o projeto, reorganize o roadmap e implemente progressivamente essa versão reduzida.

Nosso objetivo imediato não é simular um milhão de pessoas.

Nosso objetivo é criar dez indivíduos que sejam realmente interessantes de observar.
