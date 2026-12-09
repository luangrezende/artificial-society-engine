# The world's hidden economy, and a modern socialism to compare — design

Owner's request (2026-12-06): "simular uma sociedade relativamente grande num regime socialista por 200 anos, pra ver o
que acontece, quais as consequências e benefícios"; "algo bem completo, simulação do nosso mundo real, todas as
possibilidades, todos os pontos a se considerar"; then "tenta bolar algo realista" (a modern socialism) and "vamos
implementar todos os itens que têm no limite também", "precisa ter tudo isso desde sempre, isso sempre teve no mundo
todo". Decision recorded in `docs/DECISIONS.md` (2026-12-06).

## Intent

Answer, from the bottom up, what happens to a town of about 10 000 people over 200 years under a realistic modern
socialism compared with today's market town: who gains, who loses, what improves and what breaks. The answer must
come from people's choices under rules, never from a scripted outcome (`.claude/rules/civilization-principles.md`).
The mechanisms that decide this debate in the real world (black markets, innovation, corruption, the information
problem of setting prices) must exist in the world for both regimes, so neither side is judged on a world that
lacks its typical failure or strength.

## Goals

1. Four world mechanisms, on by default in the modern village, for every regime:
   W1 informal sale between people for money (the parallel market), W2 a price rule for the markets (market or
   administered), W3 productivity that grows with experience and investment (innovation), W4 corruption by whoever
   handles money that is not their own.
2. A "modern socialism" regime as a set of switches S1–S8, each usable alone.
3. An experiment: about 10 000 people, 200 years, instincts only, 5 seeds paired; control (market) × full regime ×
   each S switch alone on top of the control; a report with what happened, mean ± sd, and limits.
4. Every mechanism with persistent state (snapshot and `state_hash`), executable rules, events, metrics in
   `summary.json`, tests, an ODD row and a `CIVILIZATION_MODEL.md` status.

## Non-goals

- No LLM decisions at 10 000 people (instincts only, as in macro17). A small LLM run can come later.
- No money creation, central bank, interest, credit or exchange rate; money still only enters and leaves through the
  ledger channels (pay from outside, imports, exports, departures).
- No police, courts or prison as agents; punishment is a rule applied when an act is detected.
- No change to the established (non-modern) village.

## Anti-goals (a failure even if it runs)

- An outcome written as a rule ("planned prices cause shortages", "cooperatives are less productive"). Each effect
  must come from an agent's choice or a budget that does not close.
- A regime that is only a renamed tax/benefit law.
- Parameters tuned so one regime "wins". Parameters come from a cited source or are declared as assumed in the
  report and the ODD; sensitivity runs for the assumed ones that matter.
- Results reported without the control or with n < 5.

## Constraints

- `modern.cpp`, `establishments.cpp`, `housing.cpp`, `materials.cpp` are shared with the growing-city session (2f).
  Establishment ownership (S2), housing rent (S7) and public sites touch their files: message before each edit,
  re-read, touch only the agreed lines.
- New hot state into the snapshot (bump `kSnapshotVersion`) and `state_hash()` together. Features that allocate per
  agent allocate nothing outside the modern village.
- The world mechanisms are on by default (owner), so every modern-village run changes from the day they land: the
  macro17/century/16* baselines become "before" runs, and 2f must rebaseline (tell them each time a mechanism lands).
- Conservation: money and resource ledgers must close in every run with every mechanism on (`money_ok`).
- Build in `build/socialism`; full suite after each mechanism.

## Approaches (chosen: A)

- **A. Each mechanism a switch in the modern village, the regime a preset of switches (chosen).** Decomposition
  (which part causes what) and old experiments stay reproducible by turning switches off. Most work.
- B. A separate regime module with its own economy: cleaner isolation, but duplicates market, wages and
  establishments, conflicts with 2f's files and makes the control less comparable.
- C. Today's laws pushed to the limit (tax 40 %, benefit 100) plus small hacks: results in hours, but it is not
  socialism and has none of the world mechanisms.

## The world mechanisms (on by default)

### W1 Informal sale (the parallel market)
- New modern action `sell_to`: an adult carrying food or water (later materials) offers a quantity to a person within
  talking distance at a unit price; the buyer accepts or not (`accept_trade`/`reject_trade` reused for the answer).
  Money and goods move directly; no tax (informality is tax evasion by construction).
- Seller's price: a reservation price from the official price where the buyer lives, the shelf stock there (empty
  shelf → premium), the seller's own need for food and cash, and their ambition; buyer accepts when the price is
  below their willingness to pay (hunger/thirst urgency × spendable money) and the official route is worse (shelf
  empty, market closed, distance).
- Legality is a parameter: `modern.informal_legal` (default true). When false, each sale may be detected
  (`modern.informal_detection`) → goods confiscated to the market, fine to the treasury; the risk enters the
  seller's choice through risk tolerance.
- Where the goods come from: own harvest (farmers), purchases from the official market (resale: buying cheap at an
  administered price and selling dear is the classic black-market arbitrage), gathering.
- Metrics: informal sales, volume, mean premium over the official price, share of food that went informal, fines.
- Calibration target: the informal share of food spending in a market town should be small; in Brazil about 40 % of
  workers are informal (IBGE PNAD 2023), which is a job measure, not a spending one, so the target is declared as
  "small and positive" and reported, not tuned.

### W2 The price rule
- Today: price = config base × (1 + 0.6 × scarcity) clamped to 0.8–1.6, so the base never moves.
- `modern.price_rule` = `market` (default): the base follows cost and stock — daily, base moves toward
  wholesale cost × (1 + markup) and by stock pressure, without the clamp on the base (the 0.8–1.6 band stays as the
  day's swing). Under rising productivity the cost falls and so does the price.
- `administered`: the price is set every `modern.plan_review_days` from the average cost and sales of the previous
  review period (lagged information) plus a planned margin (`modern.plan_margin_pct`, 0 = at cost); between reviews it
  does not move. If the market's cash cannot pay restocking at that price, the shelf empties: the shortage emerges
  from the budget, not from a rule.
- Metrics per district: stockout hours, failed purchases ("shelf empty"), price vs cost, queue length at the market
  (people waiting for stock).

### W3 Productivity and innovation
- Each establishment and each district farm area has `productivity` (1.0 at start) multiplying output per shift.
- Learning by doing: productivity rises with cumulative output, progress ratio 0.85 per doubling (Wright's law
  range 0.75–0.95, Arrow 1962); bounded by a frontier.
- Investment: whoever controls an establishment's cash (owner, cooperative vote, fund) may spend on improvement; each
  investment has a chance of a step up (size and chance assumed, declared), larger for decision makers with openness
  and curiosity; a failed investment is spent money.
- Diffusion: a district's best practice spreads to others slowly (workers who move, conversation between owners).
- The frontier grows with the town's education and the number of independent experiments (more firms trying → more
  chances), so concentration vs. variety matters without being written as a rule.
- Calibration: long-run total factor productivity growth about 1–2 % a year (Penn World Table); with 1 day = 1 year
  the growth per day of simulation is per year of life.
- Metrics: mean and spread of productivity, output per worker, investments made and succeeded.

### W4 Corruption
- Who can divert: the mayor (treasury), whoever runs a public market or public fund (S1, S6), a cooperative's elected
  manager (S2), a builder paid by the treasury, an owner's manager. Private owners spending their own cash are not
  corrupt by definition.
- Each day such a person may divert an amount: chance from honesty (agreeableness, conscientiousness, empathy against
  ambition and risk tolerance; the HEXACO honesty–humility factor correlates with the first two), need (money below the
  living reserve), opportunity (cash under their control) and perceived risk.
- Detection: an audit chance (`modern.audit`, institution strength) plus witnesses: coworkers and people who talk to
  them learn of it with a chance per conversation (transparency). Detected → money returned as far as it exists, fine,
  removal from the post, trust of those who know drops; voters who know weigh it in the next election.
- Metrics: diverted amount, cases, detected, removals, the share of public money lost, mayors re-elected after
  being caught.
- Calibration: no hard target (corruption is measured by perception indices); report what emerges under audit
  levels 0.1–0.5 (sensitivity).

## The regime switches (off in the control, all on in "modern socialism")

`modern.regime` = `market` (default) or `modern_socialism` sets S1–S8; each S key can be set alone.

- **S1 Public essentials** (`modern.public_markets`): each district market is the town's; the shopkeeper is a public
  employee paid from the treasury; restocking is paid from the treasury; price rule `administered` at cost
  (`plan_margin_pct` 0). Utilities (water, power, internet) paid by the treasury, free at use.
- **S2 Cooperatives** (`modern.cooperatives`): a production establishment belongs to its workers. Opening: workers pool
  a deposit or the public fund lends it. Daily surplus after costs and a reserve (`modern.coop_reserve_pct`) is split
  equally among members; members elect a manager (W4 applies to the manager); investment (W3) is decided by the
  members' vote. Existing private establishments convert when the regime starts (owners compensated from the fund at
  book value, assumed).
- **S3 Job guarantee** (`modern.job_guarantee`): an adult with no vacancy can take public work (road and site labour,
  maintenance) at `modern.guarantee_wage` from the treasury; the fields stay open to those who want to farm.
- **S4 Pay band** (`modern.pay_band`, 3): the highest wage the town or a cooperative pays is at most 3 × the lowest;
  wages are rescaled at the regime start and when the band law changes.
- **S5 Progressive tax and capped inheritance** (`modern.tax_brackets`, `modern.inheritance_cap`): brackets on daily
  pay (0 / 15 / 30 / 45 %, assumed from European social democracies); estate above the cap goes to the fund.
- **S6 Public fund** (`modern.public_fund`): fed by a share of taxes, estates above the cap, cooperative loan returns
  and rents of public housing; invests in new cooperatives and social housing; pays an equal daily dividend to every
  adult (`modern.dividend_share` of the fund's return). Norway's fund and the Alaska dividend as prior art.
- **S7 Social housing** (`modern.social_housing`): the town builds blocks with the fund; rent is 25 % of the
  household's income (assumed from rent-to-income rules; Brazil's Minha Casa Minha Vida uses 10–30 %); waiting list
  by need.
- **S8 Democracy kept**: elections and laws continue; new law kinds let residents move the regime's parameters: pay
  band, inheritance cap, guarantee wage, dividend share, informal trade legal or not, audit level. What the town votes
  for over 200 years is itself a result.

## The experiment

- Scale: the 17a setup (10 000 founders, 40 neighbourhoods, map 600), `days_per_year` 1, 200 days = 200 years,
  baseline cognition, `--no-log`, arrivals and departures on (defaults: people can vote with their feet).
- Arms (5 seeds each, paired): control (market, world mechanisms on); modern socialism (all S); each S alone on the
  control (8 arms). 50 runs; about 2–3 h each with ten in parallel on CPU (to be measured on a 20-year pilot first).
- Sensitivity for the assumed parameters that move the result most (audit, informal detection, innovation step,
  plan review days): one arm each at a low and a high value, full regime and control.
- Measures over time, from the daily macro series plus new series: Gini, top shares, median money, poverty (adults
  below a day's food), hunger and dehydration deaths, life expectancy, births, departures and arrivals, employment and
  job guarantee use, output per worker, productivity, shortages and failed purchases, informal share and premium,
  corruption (diverted, detected), treasury and fund, dividend, rent burden and homelessness, stress and happiness,
  laws passed (which way the town moves the regime).
- Report: `docs/reports/socialism200.md` with charts (paired control vs regime), the decomposition table (each S
  alone), what happened in plain words, and limits.

## Order of work

1. W2 price rule (smallest; makes cost visible), W1 informal sale, W3 productivity, W4 corruption — each with tests and
   a check on today's town (control): conservation, no hunger regression, sane magnitudes; tell 2f to rebaseline.
2. S1–S8, each with tests and a short run of the switch alone.
3. 20-year pilot at 10 000 (timing, sanity), then the full experiment and the report.

## Answers to the builder check (builder's calls unless marked)

1. **Fractional productivity.** `productivity` is a float multiplier; output per shift keeps a fractional carry per
   establishment (and per district farm area), saved and hashed, so a 1–2 % yearly gain is not lost to rounding.
2. **Timescale.** With `days_per_year` 1 a simulated day is a year of life; every "daily" rate here is per simulated
   day, i.e. per year. The plan is reviewed every `modern.plan_review_years` (default 1, an annual plan; 5 is the
   five-year plan as a sensitivity arm). Within a day the 144 ticks are hours of that year's typical day.
3. **Anchor for the market price.** The market rule is anchored to an outside cost: the country's wholesale price
   (`modern.food_price × wholesale_pct`, constant, money leaves the ledger at that price). Retail = that cost × (1 +
   markup) × the day's scarcity swing (0.8–1.6, as today). The circularity of today's rule (import cost = 60 % of the
   town's own retail) goes away; local supply (farmers, productivity) competes with that fixed outside price.
4. **Treasury and shortfalls (from the code).** The treasury is fed by taxes on pay, the outside transfer per head
   (`transfer_per_capita`), estates without heirs and fines; `pay_from_town` pays only what exists and unpaid shifts
   are counted. No credit: a shortfall stays a result (unpaid public wages, empty public shelves), reported.
5. **Pay band scope.** S4 is a legal rule for every employer inside the town (town jobs, cooperatives, private
   establishments); remote work paid from outside is not covered. So S4 alone on the control caps private wages too.
6. **Single arms bring their minimal funding.** An S switch alone that needs a payer uses the treasury when the
   fund is off (S2 loans, S7 building, S3 wages); the arm measures the switch with today's revenue, not a starved
   version.
7. **Laws in every arm.** Democracy is kept everywhere (S8): the new law kinds exist in every arm, and the mayor
   proposes them by the existing utility rule; whether the regime drifts is a result. An extra arm, full regime with
   its parameters locked, separates the regime's effect from the town voting it away.
8. **No buy-out.** Existing private establishments stay with their owner; when the owner dies or moves away the
   establishment passes to its workers as a cooperative instead of closing. New establishments open as
   cooperatives. A gradual, non-revolutionary transition; no compensation money needed.
9. **Pairing.** Paired = same seed and founders. Every new mechanism draws from its own stream
   (`Rng(mix_seed(seed, tag ^ agent), tick)`, the engine's existing pattern) so a switch that is off draws nothing and
   does not shift the others.
10. **W1 goods.** Food and water at launch; materials later (keeps `materials.cpp` untouched).
11. **Gates per mechanism.** Every run conserves money and resources (`money_ok`, `conservation_ok`); hunger deaths
    on the 20 century futures (`runs/pend093/p30-now`, current engine) not above the control by more than two sds;
    other magnitudes reported, not tuned.
12. **Shared files (known).** 2f allows `production_shift` (output multiplier only) and `update_prices` now; not
    `free_slot`, `production_wage`, `payroll_owed`, `cannot_pay` without asking; cooperatives (Establishment owner)
    and social housing after 2f closes phase 2. 2f's 16e/16f runs use a frozen exe; tell them at each landing.

## Decided by the owner
- A realistic modern socialism (the S list above was proposed and not objected to); the four limits implemented as
  world mechanisms; the world mechanisms are part of the world from now on (on by default); approach A.

## Left to the builder
- Exact formulas and assumed constants (declared in ODD and report); action names; where each piece lives in files
  (new files `src/modern/informal.cpp`, `productivity.cpp`, `corruption.cpp`, `regime.cpp` preferred to keep the
  shared files' edits small).
