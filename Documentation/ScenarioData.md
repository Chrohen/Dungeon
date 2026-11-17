# Scenario data and grid objects

This layer implements the data contracts from TD §3, §5.1–5.2 and §6.1.

- `FBattleTargetRef` identifies a target by `Kind` and `Id`. Unit 7 and object 7 are different targets. Existing unit event fields remain available; new event producers fill the typed references, and preview damage can be queried by a typed reference.
- `FObjectiveObjectState`, `FScenarioState`, `FEvacuationState` and `FBattleState` contain mutable, actor-free state. Seals and caches have no HP; mechanisms and sources have HP. Objects have no team.
- `FGridModel::ObjectOccupants` is independent of unit occupancy. `GetOccupant` / `IsOccupied` continue to query units. `IsPassable` also checks objects, so movement, pathfinding, projectile interception and dash collision respect intact objects. Remove an object with `RemoveObject`; the underlying terrain is preserved. Evacuation cells and spawn warnings do not occupy this layer.
- `UFloorDefinition` references geometry in `UBattlefieldConfig`, rules in `UScenarioDefinition`, object placements, entrance/exit cells, the main gold reward and an ordered finite wave schedule. `WaveId` and `SpawnId` must be unique and nonnegative. Round 0 is before placement; positive rounds mean the end of that round. Array order resolves equal rounds and monster order.
- `UScenarioDefinition::GuardianSpawnId` identifies a single scheduled monster. `FScenarioState::GuardianUnitId` is initially unset and is resolved when that spawn becomes a unit.
- `UExpeditionDefinition` stores the expedition goal, target depth, relic and optional milestone description. No milestone reward is invented by the data layer.

`ValidateConfiguration` runs in both editor and runtime. Floor validation checks geometry, starts, references, object/zone overlaps, HP rules, wave order, guardian membership and ability definitions. Every zone needs at least two distinct passable cells. Each participating hero start must reach the zone cells and a free orthogonal approach to every object, considering terrain and indestructible objects. Temporary units are ignored; destructible objects may be removed when checking eventual topology. The live pathfinder blocks every intact object. Insufficient space for a wave is valid and is represented by `FPendingSpawn` and spawn reservations.

`BuildInitialState` validates first and atomically initializes terrain, object occupancy, scenario, evacuation, wave definitions and RNG. It creates no actors or roster entries. Hero roster binding, wave queue processing, objective transitions, damage to objects and evacuation actions are subsequent battle-system integration work. Existing `UBattleSubsystem::StartBattle(UBattlefieldConfig*, ...)` continues to run the legacy battle. The version 1 save format is unchanged and does not serialize this new scenario state.

Use `ScenarioPrototype` or `TargetProgression` with floor assets. Legacy `WaveCount` and `WaveComposition` are validated only for `LegacyClearance`; scenario floors use their own schedule and never infer victory from the number of waves. A standalone battlefield asset retains its legacy editor validation; validating a floor checks its referenced battlefield in the selected profile.

Automation coverage: `Dungeon.Scenarios.Data`.
