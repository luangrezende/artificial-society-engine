# Owner decisions

Decisions the owner made, newest first. Architecture detail lives in `docs/adr/`; this file records what was decided
and why, so later work does not reopen it.

## 2026-12-06
- **Genesis: one language model per person (option A)** (owner, choice offered after the lab results: "A: 10
  modelos separados", over C now with B as an experiment, which was recommended, and over deferring language): each of
  the ten gets their own small local model with their own weights (`docs/genesis/llm-per-person.md`, option A). What
  follows from it and stays true: ten copies of the same pre-trained weights are ten identical minds, so individuality
  in language comes only from training each copy on that person's own lived experience; the prior probe runs on every
  copy before any experience; words stay Told and never become Lived evidence; the arm is compared with the same
  seeds without language. The GPU is shared with Buddy: ten 0.8B Q4 models need ≈ 13 GB, larger sizes do not fit, so
  model size, loading and training windows are planned against `nvidia-smi`/`ollama ps`, and downloading or creating
  models asks the owner first (PEND-149).
- **Genesis observatory in the existing viewer** (owner, recommended option, over a Claude Design mockup first or
  leaving it for later): a Genesis mode in `ase-viewer` fed through `include/ase/host.hpp` (ADR 0008), reusing the
  observatory and the 3D map (PEND-148, PEND-153; delivered with its own 2D and 3D maps of the lab, `apps/viewer/genesis_scene.*`).
- **Genesis — The First Ten: individual intelligence before civilization** (owner brief
  `prompts/GENESIS — THE FIRST TEN.md`, ADR 0016): the priority is ten individuals in a small natural world who learn
  what matter does and solve their own problems with primitive acts. Massive populations, cinematic rendering, urban
  growth, economy, regimes, institutions, industry and cloud models stop expanding; nothing is deleted. The engine
  holds physical truth; people hold beliefs with evidence and provenance; structures have effects from their pieces,
  never from a label; graphics stay apart from physics and from what people know. A discovery counts only from
  engine-verified consequences, never from words. Controls: learning off (`frozen`) and prior knowledge (`recipe`).
  Built as a lab in `src/genesis/` that reuses weather, RNG, the per-agent network and provenance, so the scale
  simulation and other sessions' files stay untouched. The per-person language model is the owner's choice
  (`docs/genesis/llm-per-person.md`).
- **Weather on in every modern village** (owner, choice offered after experiment 19a/19b: "Ligar na vila moderna",
  over keeping it off or turning it on only in `config/default.json`): a config file with `modern_village` gets
  `weather.enabled` true unless it says `"weather": {"enabled": false}`; other scenarios stay without weather; a
  snapshot saved before version 21 loads without weather, as it ran. Results reported before this change came from
  worlds without weather: to reproduce them, add `--set weather.enabled=false` to a fresh `ase run`.
- **Atmospheric semi-realistic map, vertical slice in the viewer** (owner, after the lookdev canvas: "aprovado, pode
  começar o vertical slice no motor"): the 3D map gets real light by the simulated minute, soft shadows, AO, haze,
  tone map and grade, houses composed from the engine's material table, procedural trees with wind, lit windows
  only where awake people are inside, and rain, snow and fog as a labelled visual preview (the simulation has no
  weather). ADR 0015.
- **Weather enters the engine and affects people** (owner, choice offered after the vertical slice: "Clima com efeito
  nas pessoas", over keeping it a preview or simulating it without effect): weather becomes world state drawn from
  the seed and the season, rain and cold change movement, harvest, health and mood, and the map shows the real
  weather instead of the preview label. Off by default until its experiment with a control is reported (PEND-145).
  Implemented with a temperate default climate (mean 12 °C, ±9 by season, ±6 by hour, so it snows on some winter
  nights) and a chill chance of 0.002 per exposed hour; experiment 19a/19b in `docs/ODD.md` (Result: weather).
- **Socialism measured over 50 years, main arms only** (owner, offered restart with partial results, keep waiting, or
  "Só 50 anos, braços principais"): the town grows by itself (10 000 to ~25 000 in 48 years, ~40 000 in the control
  by year 84) and the tick slows with it, so 200 years would take about a day for 18a/b/c and 2.5 days with the
  single-switch arms, and `ase run` writes nothing before the end. The 200-year runs were stopped at years 48–84
  (lost, no summary) and 18a, 18b and 18c rerun for 50 years, seeds 1–5, in `runs/socialism200/y50`; minutes later
  the owner stopped those too ("para, vamos analisar com oq temos agora") and the analysis uses the progress logs and
  the short runs (`docs/reports/socialism200.md`). The 200-year horizon and the single-switch arms wait (PEND-146).
- **The 200-year socialism run made faster, not wider** (owner, asked to raise the jobs: "Pausar fila GPU, Otimizar o tick,
  3 seeds nos braços isolados"; then "AUTORIZO GODMODE"): more jobs would not help (CPU at 100 % on 16 threads, 1.2 GB
  free), so the GPU queue was paused after PEND-004 (it resumes with `runs\gpu-queue-2026-12-06.ps1 -From "PEND-009"`),
  the observe path got a cache that gives the same state hash (2.2–2.8× less CPU at 10 000 people), and the arms with
  one switch alone run seeds 1–3 instead of 1–5 (34 runs). All runs restarted on one frozen exe, `build/soc200d`.
- **Restaurant overload and the shop's idle-shift wage fixed together; 16g/16h rerun** (owner's choice, PEND-136 and
  PEND-137): an opening next to a seller needs load > 1 with load = (served + turned away yesterday) / serves, for all
  three kinds, and a shop shift that stocked nothing pays no wage, gives no reward and does not count as worked. The
  verdict stays "not established". Evidence: `docs/reports/data/growing-city-phase3/experiment-16g-16h.json` (before:
  `experiment-16g-16h-before-fixes.json`), `docs/ODD.md` (result: commerce).
- **What the shop sells is bought with spare money** (owner, choice offered before phase 3 of the growing city:
  "Gasto com a sobra", over clothes that make people ill when worn out, or leaving the shop for later): an adult with
  money above their living reserve spends part of it on clothes and household goods, with a propensity from their
  traits; the goods wear out over time and buying them gives satisfaction. Spending moves money to the shop's owner
  and, through imports, out of the town, which the phase 3 experiment measures as money concentration.
- **Housing keeps two model choices made during phase 2** (owner, choice offered at the close of phase 2: "Manter as
  duas"): rent is paid by the household (the tenant, then a partner in the same flat), not only by the tenant; a
  family that fits no home kind builds the largest it can afford and lives over capacity, instead of being refused.
  Both stay as described in `docs/ODD.md`.
- **The world has black markets, innovation, corruption and the pricing problem; a modern socialism to compare**
  (owner: "simular uma sociedade relativamente grande num regime socialista por 200 anos"; then "tenta bolar algo
  realista", "vamos implementar todos os itens que têm no limite também", "precisa ter tudo isso desde sempre, isso
  sempre teve no mundo todo"): in the modern village, money trades between people (a parallel market where the
  official price or the shelf fails), productivity that grows with investment and experience, corruption by whoever
  handles public or collective money (honesty, need and the risk of being caught; punishment by vote or law) and a
  price rule for the market (adjusts to stock, or administered from lagged information) are part of the world and on
  by default for both regimes. A "modern socialism" regime is a set of switches, each testable alone: public
  essentials (food and water market at cost, utilities), production as worker cooperatives, job guarantee, a 3:1 pay
  band, progressive tax and capped inheritance, a public fund paying an equal dividend, social housing with rent tied
  to income, elections and laws kept. Order: world mechanisms validated on today's town, then the regime, then the
  experiment (about 10 000 people, 200 years, control × regime × each mechanism alone). Approach A (switches) chosen
  over a separate regime module or a quick approximation with today's laws.
- **People from outside arrive by default** (owner, choice offered after c7: "Ligar 0,1"): `modern.partner_arrival`
  is 0.1 by default, so a single adult of 18–40 with room at home brings a partner from outside about once in ten
  years. With wanted children and departures this keeps the century run close to Brazil's age structure; a closed
  village dies out. Experiments that need the old behaviour set it to 0. Evidence:
  `docs/reports/century-calibration.md` (c7).
- **Couples stop at the children they want** (owner, choice offered for PEND-092: "Filhos desejados"): in the modern
  village each person wants 0–4 children, drawn once from the seed with mean 2.1 (PNDS 2006 ideal for women 15–49;
  the spread around it is assumed), and a woman stops conceiving once she has borne that many. The established
  village keeps its rule. Evidence: `docs/reports/century-calibration.md` (c7).
- **People who cannot make a living move away** (owner, choice offered for PEND-085: "Emigração"): in the modern
  village a hungry adult whose couple cannot pay for a day's food leaves with the partner and the children under 18,
  `modern.departure` 0.5 a year by default. Leaving is its own state, not death: `left_at` in the population and the
  snapshot (v18), a `departure` event, the money leaves as ledger outflow, no grief or estate, and the calibration
  tool treats it as censoring. Arrivals stay off by default; with them the village no longer starves but is too
  young (5 children per woman). Evidence: `docs/reports/century-calibration.md` (c6).

## 2026-12-05
- **The shop follows the village; first-year deaths** (owner, 2026-12-06: "vamos atuar nas correções"): every
  market's stock target is recomputed daily from the people living in its neighbourhood, and a baby in its first year
  dies of illness with `modern.infant_death` 0.0125 a year (IBGE 2023). Arrivals stay off by default: a large village
  still starves because farming has no job limit and nobody leaves (PEND-085). Evidence:
  `docs/reports/century-calibration.md` (c5).
- **Attraction only in the modern village; old runs compacted** (owner, choices offered at the end of the calibration
  round): the attraction rule stays modern-village only, so the established village keeps its behaviour for its
  past experiments. After the disk filled up (0 bytes free), the raw logs (`history.db`, `export/`) of
  `runs/pend084`, `runs/pend081` and `runs/panorama-check` were removed. Each run keeps `summary.json`,
  `people.json` and `village.json` (`tools/village_reality.py --compact`). Century futures keep only those, too.
- **Outside influence can also lead out of religion** (same calibration order): the destination of a faith change
  under outside influence follows the 2022 census shares, "none" included; `modern.faith_switch` default 0.005 →
  0.015 (lifetime switching close to Pew 2014). Evidence: `docs/reports/century-calibration.md` (c4).
- **People from outside and whom people fall for** (owner chose the calibration order "Migração, Casal mais cedo,
  Sair da religião, Doenças da infância"): a single adult can bring a partner from outside when their home has room
  (`modern.partner_arrival`, off by default until food keeps up with growth, PEND-085); each person has an attraction
  drawn once at Brazilian shares (PNS 2019) and, in the modern village, pairs only with someone of a sex each is
  attracted to (52% of couples were of one sex before). The established village keeps its behaviour; only its
  `state_hash` changes (new field). Evidence: `docs/reports/century-calibration.md` (c2, c3).
- **Ten thousand people, ten millionaires, seen from above** (owner: "gerar uma população de umas 10mil pessoas, dar
  10mil pra cada uma e apenas 10 pessoas terão 1 milhão de reais, quero ver o que acontece, de maneira macro"): the
  modern village scales to 10 000 people as neighbourhoods (market, clinic, school and houses repeated about every
  250 people, one town hall), each person using the nearest market; starting money set in the config
  (`modern.start_money`, `modern.rich`); a daily macro series (inequality, top shares, the rich's wealth, prices,
  jobs, births, deaths); then a paired experiment, equal start vs ten millionaires, instincts only. The owner chose
  neighbourhoods over a separate map-less macro mode, and to run with the channels the engine has (consumption, taxes,
  production businesses, inheritance) instead of waiting for commerce, repeating the experiment when commerce lands.
  Scaling, start money and the series belong to the viewer-observatory session; establishments and materials stay
  with the growing-city session (spec `docs/superpowers/specs/2026-12-05-growing-city-design.md`).
- **A century from one point, calibrated against Brazil** (owner: "rodar 100 anos partindo de um ponto, ver a
  evolução e ir arrumando parâmetros pra acompanhar a realidade"): the village at year 30 (seed 4) is branched into
  20 futures of 100 years (`ase run --load ... --set`), measured with `tools/village_reality.py` against IBGE targets
  (`docs/calibration/brasil-ibge.json`), one change per iteration, logged in `docs/reports/century-calibration.md`.
- **Family values keep the village's views apart** (owner: "resolve a PEND-084"): each person carries family values
  inherited from the parents' own (with variation) and returns toward them every day (`modern.culture_anchor` 0.05),
  while talk keeps pulling toward others. Anchoring adults to what the village taught them as children did not help
  (sd 0.038 against 0.037), because children absorbed the village consensus; anchoring to the family line did.
  0.05 was chosen because it is about as strong as the pull of talk; the anchor sweep (0.02–0.2) tops out near
  sd 0.08.
- **More than one religion in the village** (owner: "quero mais de uma religião na vila", PEND-081): inherited faith
  in a small village drifts to one religion, so people who care about religion can take up another under outside
  influence (media, friends elsewhere), less the more traditional they are, drawn from the country's shares
  (`modern.faith_switch`). Limiting cultural drift to like-minded people was tried and left out (5 of 6 villages died
  out, which the unchanged village also does half the time; PEND-084).
- **The modern village grows into a town** (owner's choices, design in
  `docs/superpowers/specs/2026-12-05-growing-city-design.md`): better homes, shops, production and public services
  that people need and pay for with real materials; inhabitants and the town hall decide; all four families
  (housing, commerce, production, public); a few hundred people; a building table in the engine (over a JSON
  catalogue or zoning). Growth by births and arrivals (families come when jobs and homes are free). Theft and fire
  are modelled so police and fire stations do something (over leaving them out). Public works are voted like tax and
  benefit (over the mayor alone). Materials first in the phase order.
- **The village has an illness and named religions** (owner's choice "Doença e religiões" for PEND-080): one
  contagious illness (arrives from outside, passes face to face and at home, never by phone; hurts elders and
  children more; recovery gives immunity; the doctor cures; it can kill) and named religions (catholic, evangelical,
  spiritist, umbanda/candomblé, none) held per person, shared at home, passed to children, spread by conversion and
  left when religiosity falls. `modern.disease` switches the illness; rates in `docs/ODD.md`. The Panorama reads the
  outbreak or epidemic and the main religion from this state.
- **The plaza sits in a roundabout** (owner's choice among a round roundabout, a square ring and the earlier diagonal
  diamond): the owner rejected a plaza sitting on the crossing ("it covers the street"). In the modern village the two
  streets meet in a real paved ring on the eight tiles around the plaza (`modern_generate`). The 3D map draws a plaza
  whose eight neighbours are all road as a round roundabout: an asphalt ring with kerbs, the streets joining it,
  and a round plaza on a grass island in the middle (`apps/viewer/scene3d.cpp`, `kRoundPlaza`…`kRingKerb`).
- **No selection beam**: the selected person keeps only the ring on the ground; the blue pole above them is gone.
- **Panorama of the society beside the map**: the owner wanted "a side summary of what happens as the years pass:
  economic regime, how few hold the money, the main faith, an illness spreading". The map has a "Panorama" card
  (toolbar button, open by default) with the society now (regime, power, money, faith, health, population, ties,
  work, culture) and one entry per year (births and deaths, elections, laws, groups formed, inequality, health and
  happiness that moved). The engine builds it (`view::Panorama` in the Society feed, `src/simulation/panorama.cpp`)
  with the thresholds in `docs/ODD.md`; the viewer only phrases it. What the engine does not model the card says
  instead of inventing it.
- **No colour legend over the map**: the "Cor por" card is gone; the colour of people moved into a toolbar menu
  (same layers and keys).
- **The village reads as a town**: the owner found it senseless ("as casas não são viradas pra rua, não tem
  delimitações, a praça está desalinhada"). Houses stand on the tile beside a street (`modern_generate`), face it
  (`facing_road`), and sit in a fenced lot with a gate and a path to the sidewalk; paved streets are asphalt with
  sidewalks; a diagonal road step is drawn only where no square corner links the two tiles, which removed the
  diamond around the plaza. The plaza's own shape is being settled with the owner by the 3D session.
- **Hover names objects and people only**: terrain (grass, coordinates, "x of y to gather") has no tooltip; a
  building shows its name (and progress while under construction).
- **The Culture view says what it is and sums it up first**: the owner found it confusing ("quero algo simples de
  entender do que se trata e uma breve descrição sobre o geral"). The view opens with one sentence saying what it
  shows, then "Em resumo" (strongest village value, strongest motive, most marked trait), then each section with one
  line explaining its scale: village values (modern only), "Jeito de ser" (personality 0–100, the birth value only
  when it differs) and "O que buscam" (motives 0–1). What the simulation lacks closes the page in one muted line
  (`view_culture` in `apps/viewer/society.cpp`).
- **The timeline always starts closed and reads by day** ("linha do tempo, precisamos remodelar e ela precisa sempre
  nascer fechada"): the bottom panel opens closed on every launch (the open state is no longer saved; `--timeline`
  opens it for captures). One header row holds the title, the event count, the search and a "Filtros" button; the
  event-type chips and the two options live behind that button, and only what differs from the default shows as a
  removable chip (social talk and failures start hidden). Events are grouped under day headers ("Hoje · dia 9",
  "Dia 8") with the time only on each line; paging sits at the end of the list (`apps/viewer/timeline.cpp`).
- **Clicking a person opens a summary of who they are** ("ao clicar na pessoa, quero que abra um resumo sobre ela"):
  a click on a person (map, list, link) opens the inspector on Resumo, whose first section "Quem é" says in one
  paragraph what they do (modern village), partner and children, the most pressing need now, the most marked trait
  and the strongest motive, all from the engine's detail. Back and forward keep the tab (`Viewer::select`,
  `tab_summary` in `apps/viewer/inspector.cpp`).
- **Every society view follows the same pattern** ("faz o mesmo nas outras telas também"): page title, one sentence
  saying what the view shows, "Em resumo" with two or three engine numbers, then each section with one muted line
  saying what it measures or how to read it. A view that has nothing in the current scenario says so in that line
  instead of an empty block. Engine names are shown in Portuguese: groups by purpose and founder (the engine's
  "X's mutual_aid group" becomes "Ajuda mútua de X"), modes and scenarios through `pt::option`. Numbers use the
  comma decimal and the thousands dot (`ui::dec`, `ui::thousands`). All views in `apps/viewer/society.cpp`.
- **A building opens only when clicked** (replaces the street-level cut below): zooming in no longer removes roofs.
  A click on a house, storehouse or service building cuts that one building 2.3 m above its floor so the room and the
  people inside show; a second click on it, or a click elsewhere on the map, closes it. A click on a person still
  selects the person (`apps/viewer/scene3d.cpp`).
- **Time steps are one segmented track, no logo in the top bar** (owner's choice among a segmented group, a split
  button with a menu, a playback card and icon-only buttons): after play, "Avançar" leads one track with 10 min,
  1 h, 1 dia and 7 dias, drawn like the speed control beside it but with no item staying selected, because a step is
  an action. The steps grey out while the clock runs. The cube logo left the bar (`apps/viewer/viewer.cpp`).
- **The society restarts as a 21st-century village of 10 people** (scenario `modern_village`, now in
  `config/default.json`; the earlier 100-person default lives on as `config/established-village.json`): the owner
  asked to "imagine the 21st century now": culture, politics, economy, technology and the rest, implemented first,
  in a village of ten. Nothing was deleted: old runs and the established village stay, and the reset is the new
  default. Five homes (two couples with a child, an elder couple, two people living alone) around a paved crossroads
  with a market, town hall, church, clinic, school and fields. Money in whole reais with its own ledger (it enters and
  leaves only at the village edge), jobs and shifts, a market with prices that follow stock, taxes, a town treasury,
  an elected mayor and laws voted by everyone, phones, computers and cars, schooling and four cultural values that
  drift in conversation. Jobs, money, devices, the tax rate and the treasury are initial conditions only: who is
  mayor, which laws pass, who works, buys, votes or studies comes from the agents' own decisions (utility, network or
  LLM), never from a script (`src/modern/`, `docs/ODD.md` §7.13).
- **Everyday modern technology is part of the world in the modern village**: the owner "freed modern technology", so
  phones, computers, cars, software, screens and games are ordinary things inhabitants see and name. Only there,
  those words stop counting as contamination; anything about simulation, AI, models, agents, prompts, engines,
  observers or the simulation hypothesis is still flagged in every world, and no prompt teaches that the world is
  artificial (`contamination_terms(text, modern_world)` in `src/psyche/reflection.cpp`; test
  `EverydayTechnologyIsNotContaminationOnlyInTheModernWorld`).
- **People on the 3D map look like little people at real scale**: the owner found the figures shapeless and asked for
  small people in proportion to the houses. Each person is a low-poly figure about 1.8 m tall (a house is 7.6 m
  wide): legs, torso, bare arms, head with hair or a straw hat, eyes and shoes. The shirt carries the map colour
  (activity, needs, mood or layer), so the legend still reads; trousers, skin and hair vary by person, grey hair from
  60, children have larger heads. Limbs animate the action (walking, working, eating, talking, lying asleep). Above a
  320 m view a person is one instance, and figures off screen are skipped (`apps/viewer/scene3d.cpp`).
- **Houses open like a doll's house at street level** (owner's choice among cutaway, outline through the wall or
  closed houses): below a 95 m view houses and storehouses are cut, the cut lowering to 2.3 m above the floor by 60 m,
  so a plank floor and the people inside show. Whoever sleeps in a house lies in a bed in the middle of the room,
  beds side by side; people awake indoors keep away from the walls. Further out the houses close again. Replaced the
  same day by "A building opens only when clicked"; floors, beds and indoor spots stay.
- **Native llama.cpp backend inside the engine** (PEND-004): after the measurement prototype beat llama-server
  with `--kv-unified` by 1.6–2.5× in decisions/s at equal validity, the owner chose to build it as an
  `IInferenceBackend` (`inference.backend = "native"`). It loads the prebuilt b12977 DLLs at run time, keeps the
  HTTP backends, and is adopted for experiments only after it matches the server on validity and coherence
  (ADR 0003, `docs/reports/inference-benchmark.md`).
- **Phase 6a–6c closed; scored plots stay optional; house sizes and workshop go to 6e** (PEND-006): demography,
  construction with roads and settlements are tested and visible in the viewer. A new site goes to the builder's
  nearest free tile by default; `world.street_plots` (best free tile within two, beside a road) stays off because
  10 paired seeds showed no established difference, while separate hamlets already emerge without it (2.6 ± 1.5 per
  village of 60 by day 60). House sizes and the workshop moved from 6b to 6e (crafts and tools). Report:
  `docs/reports/pend006-living-society.md`.
- **The viewer looks like a modern app: neutral, calm, cards on a canvas**: the owner asked for a well designed,
  modern but clean and understandable interface, with no UI slop. Neutral grey palette (no green tint) in light and dark,
  panels as rounded cards with gaps on a canvas (the 3D map included), the top bar on the canvas, navigation tabs as
  pills, page titles one step above section titles, section titles without rules, and the inspector shows only the
  tabs and actions that fit in one row, the rest under "Mais…" and "⋯". Tokens live in `apps/viewer/ui.hpp`.
- **Beliefs reach the choice only as an opt-in arm** (PEND-038): `psyche.belief_weight` lets a supported hypothesis
  move the options it applies to; at weight 1 futile attempts after a law change halve once the belief is supported
  (days 11–14, 14j vs 14b), with no visible cost in the world without a law. The owner kept the default at 0 so the
  Reality Inquiry series 12–14 stay comparable; experiments that want it set the weight in their config. Report:
  `docs/reports/reality-inquiry.md`, "Beliefs reach the choice".
- **Hostility stays rare until the world has real conflict** (PEND-019): with 100 people over 30 days (5 seeds)
  hostile ties appear slowly, about one per 100 people against about 500 friendships, because people avoid those
  they dislike and refusals fall on friends they keep talking to. The owner kept the dynamics as they are, with no
  extra weight for negative events and no tuning toward hostility; it should come from a real cause once the
  conflict domain exists. Report: `docs/reports/pend019-affinity.md`; the daily affinity histogram stays in the
  observatory.
- **Agriculture comes from the inhabitants** (PEND-032, option b): above ~400 people the generated fields cannot feed
  the village, and instead of sizing fields to the population the owner chose planting as an action. `Plant` sows 1
  food on open ground (grass with no building or road); the tile becomes an empty field that regrows like the
  generated ones. Nobody is told to farm: instincts and networks pick it like any other action. With 1000 and 3000
  people over 10 days (5 paired seeds) survivors rose by 163 and 339 at the same tick cost; the village still shrinks
  once people have no food to spare for seed. Evidence: `benchmarks/results/pend032-plant-ab-2026-12-05.json`,
  `docs/reports/pend032-plant-brain.md`.
- **Scarcity stays part of the world** (PEND-034): in famine nobody has food to spare for seed, so planting fades
  and a village of 1000 still shrinks (~490-580 alive at day 20, against ~320-360 without planting). The owner
  chose to keep it: no extra yield for sown fields and no instinct pushing the hungry to sow. A village grows only
  as far as its people plant.
- **Storehouses grow with the village** (PEND-031, option a): generation places one storehouse per 500 people among
  the houses and splits the starting stock; Deposit uses the nearest finished storehouse, Take the nearest one that
  holds the resource, and each villager starts knowing the two nearest home. Storehouses people build now count too.
  Up to 500 people nothing changes (`state_hash` equal). At 1M the tick went from 29.7 s to 12.9 s; survival in a
  village short of food moved both ways (deaths spread out instead of hitting those far from the single storehouse
  first), reported in `benchmarks/results/pend031-storehouses-ab-2026-12-05.json`.
- **Fixed places take at most half of a person's place memory; villagers know the wells nearest home** (PEND-029,
  option a): in a village of more than ~2,200 people the memory used to fill with the first wells in building order,
  and nobody could remember a resource again. Now a fixed place other than a home enters only while fixed places
  hold under half of the 24 slots, and each villager starts with home, plaza, storehouse and the nine wells nearest
  home. Up to nine wells nothing changes (`state_hash` equal); with 3000 people, 5 paired seeds, survival after 6 days
  went from 812 to 1518 (`benchmarks/results/pend029-memory-ab-2026-12-05.json`).

## 2026-12-04
- **Instincts sample, without a strategy bonus** (PEND-016): the instinct-only policy picks by softmax over instinct
  score plus motive bias at the genome's exploration temperature, like the neural policy, and no longer adds the
  per-action strategy statistic or uniform noise (`cognition.utility`, defaults `softmax`, 0, 0). Measured: the
  statistic is a context-free bonus that made people sleep more and explore less (village −11.4 ± 3.1 alive), and
  softmax helps on its own (village +5.3 ± 2.2) (`docs/reports/pend016-instinct-choice.md`). Every Baseline and
  Hybrid trajectory changes; experiments 01–10 were rerun into `runs/pend016/`.
- **Initialisation grows linearly to 1M** (PEND-028): handing the village's civic places to each person stops once
  that person's place memory is full; the rest were refused anyway, so the world is the same (`state_hash`
  unchanged at the time; PEND-029 later replaced the loop). Init at 1M went from 27.7 min to 12 s
  (`benchmarks/results/bench-scale-init-fix-2026-12-04.json`). A loop that offers something to every person never
  runs past what that person can hold.
- **Observation never scans the whole population per decision** (PEND-027): the owner chose to fix `observe()`, which
  counted children, residents and adults at home and searched every building, once per decision. That cost grew as
  decisions × people: a tick took 17 s at 100k. A per-batch `ObservationBatch` now gives the same observation
  (`state_hash` unchanged; test `BatchedObservationEqualsTheFullScan`), and cognition grows linearly
  (`benchmarks/results/bench-scale-observe-fix-2026-12-04.json`). Anything new in `observe()` that needs whole-world
  counts goes into the batch.
- **Learning within one life costs survival; that is the result** (closes PEND-015): against hand-tuned instincts,
  a per-agent network that learns in one lifetime lowers survival, and no channel tried removes it (lessons from
  others' deaths, parents teaching, heritable trust, per-action heads, a heavier body, lower influence in the
  village). Accepted as a negative result, not hidden or tuned away; every parameter stays available and the
  defaults stay as measured (`docs/reports/pend015-lessons-across-lives.md`).
- **The body weighs more** (PEND-015): hunger, thirst and death enter what a person experiences with a fixed weight
  on top of the eight personal motives, as in living beings; the other motives stay personal. Chosen after
  measurements showed that networks learning personal utility trade survival for comfort and company, and that
  lessons from others or inheritance did not change it (`docs/reports/pend015-lessons-across-lives.md`).
  Implemented as `motivation.body_weight`; measured on 60 paired seeds it lowers survival at every weight (it
  amplifies the learner's drink bias and births fall), so the default stays 0 and the parameter stays available.
- **Brazilian names**: inhabitants get a Brazilian given name for their sex (sometimes compound, "Maria Clara") and a
  Brazilian surname; children carry the father's surname, or the mother's when there is no father
  (`random_name` in `src/population/population.cpp`). The generator still takes three RNG draws, like the old
  syllable names, so the rest of the founding draw sequence keeps its shape.
- **Individual cognition and Reality Inquiry** (briefs "Emergent Self-Awareness & Individual Cognition" and
  "Scientific Foundations", ADR 0013): per-agent psyche (world and self models, metacognition, curiosity, hypotheses,
  autobiography, theory of mind, imagination, goals, optional workspace and LLM reflection), off by default. Science
  first in `research/` with verified sources only; three knowledge spaces; inhabitants never taught the simulation
  hypothesis (Bostrom developer-only); no consciousness score; every mechanism traced in
  `research/evidence-matrix.json`; negative results reported as they are.
- **Individual observatory** (ADR 0014): the viewer becomes a lab for watching artificial life with the individual at
  the centre (population explorer, inspector, comparison, global views, timeline, map layers), built on the existing
  viewer and identity, no external engine, no business logic in the UI, from 100 to 1M people without blocking the
  simulation.
- **UI always clean, responsive, intuitive**, with deliberate spacing, visual feedback and meaningful colours
  (`.claude/rules/viewer-ui.md`).
- **Never invent on screen**: what the engine does not model shows as unavailable with the reason; unknown values
  show N/D. Odd metrics are audited before being called bugs (hostility zero, validity before any decision, fast
  old-age deaths were all real behaviour, documented in ADR 0014).
- **Document every rule and decision inside the project** (rules, ADRs, this file) so later sessions keep them.
- **Civilization Engine, bottom-up** (`prompts/CIVILIZATION ENGINE.md`): the project is a civilization engine where
  society emerges from individuals; audit first (`CIVILIZATION_MODEL.md`), then implement progressively with real
  state, rules, events, tests and docs. Do not stop at planning.
- **Individual Brain & Digital Life** (`prompts/INDIVIDUAL BRAIN & DIGITAL LIFE.md`, ADR 0012): every agent gets its
  own trainable network; genome separate from what is acquired; development by life stage; personality that emerges;
  multidimensional personal rewards; learning proven by parameter change; GENESIS scenario with a control.
  Phase order: 1 trainable brain → 2 ten agents learning to survive → 3 memory, personality, rewards → 4 a hundred
  agents → … → 9 massive scale (`ROADMAP.md` Phase 7).
- **Architecture B first**: shared local LLM + one network per agent. Network sizes measured at 1k / 10k / 100k
  parameters (`benchmarks/results/bench-brain.json`); default hidden = 16 (~1.2k parameters).
- **Report learning honestly**: first GENESIS measurement shows real weight change but no survival gain; kept as
  PEND-012, no tuning to make numbers look good.
- **No external engine, Godot deleted**: after testing Godot the owner chose "everything inside our project"
  (ADR 0010, ADR 0009 superseded) and then "delete for good" the leftovers (`godot/`, `apps/godot_ext/`,
  `tools/godot/`, `*.import` under `assets/kenney`).
- **Superseded runs deleted**: `runs/brain`, `runs/brain5`, `runs/mind` (earlier versions of the brain experiment);
  the reference run is `runs/mind2`.
- **Society that grows** (Phase 6): reproduction, ageing, houses, roads, settlements, real-scale map in the viewer.
- **Several sessions in parallel**: sessions split ownership by file and coordinate by message; each builds in its
  own `build/<name>` folder. Current split: viewer/host/inspect → viewer session; `src/brain`, `src/motivation` →
  brain session; `src/psyche` → psyche session (ADR 0013).
