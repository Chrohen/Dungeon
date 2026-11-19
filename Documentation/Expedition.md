# Persistent heroes and floor transactions

Implements TD §5.4, §6.4 and the expedition/result part of §6.7. Upgrade purchases and respec are outside this change.

`UExpeditionSubsystem` is a GameInstance subsystem. `FHeroRecord` owns a stable GUID, name, class definition, current/max HP, permanent death, exact XP, level, unspent points and open slot count. `AHeroUnit` is a battle projection: spawning an expedition floor copies a record, and health changes update the record. Actors do not create permanent identities or award XP. The legacy `Experience` actor property is a whole-number display projection; persistent calculations and saves use `ExperienceSixths`.

Call `StartNewGame` with the initial party configuration, then `StartExpedition` with one to three distinct living hero IDs and an expedition definition. Unselected heroes remain in reserve. `StartFloor` creates only selected heroes at the first matching number of placement positions. `ContinueExpedition` carries surviving IDs and HP to the next floor; dead heroes never return and reserves never replace them. Returning to town heals living heroes, preserves permanent deaths and pays the expedition loot once.

Every monster death adds `ExperienceReward * 6` to the floor pool once, including deaths caused by monsters and collisions. No last-hit XP remains, including in isolated legacy battles. A finalized expedition floor calls `CommitFloorResult` before publishing battle-end events. It stages HP, deaths, equal survivor shares, progression, rewards and the commit marker together. Retrying a floor GUID reads the archived result without applying it again. Evacuated survivors share XP; reserves and dead participants do not. Total defeat awards no XP and loses expedition loot and its relic.

Thresholds are cumulative XP `0, 4, 9, 14, 20, 30, 42, 56`. All calculations use integer sixths, capped at 336; levels are capped at 8. Each gained level awards one point, including skipped levels, without changing HP or base stats. The second slot opens at level 3. There are no point-spending operations yet. Results include exact allocated/received XP, previous/total XP, resulting level, points and slot count.

Caches credit 30 gold on opening, keyed by their reward GUID. Results never pay caches again. Only Victory/Forward grants the floor's main reward. Reaching the target depth with a nonempty relic ID grants the relic; its 100-gold payout occurs on return. Retreat retains prior loot and cache loot but grants no current main reward. The three-floor control with main rewards `0, 60, 0` and a delivered relic pays 160 gold.

For scenario GameModes, assign `ExpeditionDefinition` and its ordered `Floors` list to enable the Next Floor button. Index zero represents depth one and should match the initial `FloorDefinition`. An absent next floor disables continuation; returning to town remains available. C++ callers may supply a next floor explicitly to `ContinueExpedition`. GameMode initializes the roster once and starts scenario floors through the GameInstance subsystem. `StartBattle` remains an isolated legacy/debug path and cannot overwrite a bound expedition floor.

Save version 7 includes the complete roster, expedition state, reward markers and committed results in the existing checksummed alternating-slot save. Loading validates hero projections, XP arithmetic, participant chains, floor IDs and reward totals before replacing the world or persistent records. Loading results only restores state and notifications. Versions 1–4 remain isolated legacy/debug saves, including the existing scenario snapshot migration; they never manufacture persistent heroes or promote old last-hit XP into a new expedition.

`Dungeon.Expedition` covers exact shares, progression thresholds/caps, reserves, persistent wounds/deaths, repeated commits, restoration into a fresh GameInstance, cache rewards, monster-caused deaths, total defeat, and the 160-gold payout control. Existing battle tests now expect a shared floor pool instead of personal last-hit rewards.

## Expedition completion and town transactions

TD §7.4, §9.4 and §12: returning records goal delivery, the optional unlocked milestone, a new stable town visit ID and a reset hire counter in the same snapshot as town gold, healing and payout markers. Reading results, retrying return and loading preserve the visit ID and never replay rewards. Early return does not complete the goal or unlock its milestone. Permanent milestones survive subsequent expeditions and defeat.

The result/transition screen reads the expedition goal, carried loot, town gold and relic delivery status. Before continuing it previews the next task and main reward. Routes use `UExpeditionDefinition.Floors`; an undefined next floor cannot be entered. Invalid continuation retains the previous result, depth, party and resources.

Version 5 persistent expedition saves are explicitly rejected because they lack the town-visit and goal transaction fields; starting a new game is required. The rejected file remains untouched. Versions 1–4 retain their isolated debug loading policy.

## Town rules and hiring

`SelectTownParty` persists one to three distinct living IDs. `GetReserveIds`, `GetVacantPartySlots` and `GetHirePrice` are read-only; opening or refreshing a screen cannot create a visit or reset hires. `StartSelectedExpedition` requires confirmation when an incomplete party leaves living reservists behind. The explicit-ID `StartExpedition` API remains available for already-confirmed callers.

`HireHero` accepts the current visit ID and a unique request ID. The price is recalculated immediately before every hire: zero below three living heroes, otherwise 100. Both free and paid hires consume one of two hires per visit, with a six-living-hero roster cap. The class must belong to the initial base-class catalog. A successful transaction creates a fresh level-one hero, debits gold and writes a receipt/counter together. A repeated identical request returns its existing hero without another charge; stale visits and conflicting request IDs fail.

`ConfigureTownSaveSlot` enables durable town mutations: selection and hiring stage the complete next state and write it through the existing checksummed alternating slots before publishing it in memory. A failed write leaves the previous state intact. Without a configured slot callers can explicitly persist the full snapshot with `SaveTown`. `LoadTown` restores standalone town saves without requiring battle actors. Use a town slot with this API; battle saves continue to use `LoadBattle`. Version 7 adds standalone town records, party selection, the base-class catalog and hire receipts. Version 6 expedition saves remain supported (their hire count is zero).

## Screens and preparation

Assigning an expedition definition in the scenario GameMode enables the native town/preparation flow. Town shows selection, reserve, hiring, current health/progression and the next task/rewards. Departing uses the persisted selection and explicitly confirms incomplete parties with reserve. A floor with `bRequirePreparationConfirmation` creates its first wave, objects and selected heroes, then stays in Preparation at round zero until `ConfirmPreparation`. This flag defaults off for existing debug/control fixtures.

Results remain the mandatory entry to transitions for victory, retreat and defeat. Main and cache rewards are separate, losses include expedition loot and reserve information, and returning opens the town screen. Town and battle checkpoints carry timestamps so a newer standalone town mutation is not overwritten by a prior finished battle when the map resumes. Scenario floors also show the town if the route is missing, with departure disabled and an explanation; isolated legacy controls retain their old entry behavior.

Town inspection is independent of `SelectTownParty`; empty selection is allowed while assembling and rejected on departure. Hiring selects the new reserve hero for inspection. Opening town only renders state: the initial checkpoint is written by new-game initialization, mutations by town operations, and healing/payment/visit renewal by returning. Preparation is now a saved stable boundary, restored without phase entry, spawns or RNG advancement. `DeliveryRewardGold` is copied from the route into the expedition snapshot and used by previews and payment. See `../Reports/Sprint-3/Task-5.4.md` for native widgets, UE assignments and validation.

Three explicit fixture assets and a separate map live under `/Game/Tests/ExpeditionRoute`; see `TestExpeditionRoute.md` for the human checklist. No production scenarios were authored for this check.
