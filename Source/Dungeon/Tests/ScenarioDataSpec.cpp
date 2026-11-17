#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Misc/AutomationTest.h"
#include "Misc/DataValidation.h"
#include "UObject/StrongObjectPtr.h"
#include "Data/AbilityDefinition.h"
#include "Data/BattlefieldConfig.h"
#include "Data/BattleRulesConfig.h"
#include "Data/FloorDefinition.h"
#include "Data/MonsterDefinition.h"
#include "Data/ScenarioDefinition.h"
#include "Data/TileTypeDefinition.h"
#include "Grid/GridPathfinder.h"
#include "Units/HeroUnit.h"
#include "Units/MonsterUnit.h"
#include "Tests/AbilityTestHelpers.h"
#include "Abilities/AbilityRules.h"

static_assert(static_cast<uint8>(EBattleResult::Defeat) == 2);
static_assert(static_cast<uint8>(EBattleActionResult::NoIntent) == 12);
static_assert(static_cast<uint8>(ETargetFilter::Allies) == 2);
static_assert(static_cast<uint8>(ETrajectory::Projectile) == 1);

BEGIN_DEFINE_SPEC(FScenarioDataSpec, "Dungeon.Scenarios.Data",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
	TStrongObjectPtr<UFloorDefinition> Floor;
	TStrongObjectPtr<UBattlefieldConfig> Battlefield;
	TStrongObjectPtr<UScenarioDefinition> Scenario;
	TStrongObjectPtr<UUnitDefinition> Hero;
	TStrongObjectPtr<UMonsterDefinition> Monster;
	TStrongObjectPtr<UTileTypeDefinition> Stone;
	TStrongObjectPtr<UTileTypeDefinition> Wall;
	TStrongObjectPtr<UBattleRulesConfig> Rules;
	TArray<FString> Errors;

	void AddWall(FIntPoint Tile)
	{
		FTileOverride Override;
		Override.Coord = Tile;
		Override.Type = Wall.Get();
		Battlefield->TileOverrides.Add(Override);
	}
	bool Validate() { Errors.Reset(); return Floor->ValidateConfiguration(Errors); }
END_DEFINE_SPEC(FScenarioDataSpec)

void FScenarioDataSpec::Define()
{
	BeforeEach([this]()
	{
		Errors.Reset();
		Stone.Reset(NewObject<UTileTypeDefinition>());
		Stone->bPassable = true;
		Stone->MoveCost = 1;
		Wall.Reset(NewObject<UTileTypeDefinition>());
		Wall->bPassable = false;
		Rules.Reset(NewObject<UBattleRulesConfig>());
		Hero.Reset(NewObject<UUnitDefinition>());
		Hero->UnitClass = AHeroUnit::StaticClass();
		Monster.Reset(NewObject<UMonsterDefinition>());
		Monster->UnitClass = AMonsterUnit::StaticClass();
		Battlefield.Reset(NewObject<UBattlefieldConfig>());
		Battlefield->Width = 8;
		Battlefield->Height = 8;
		Battlefield->DefaultTileType = Stone.Get();
		Battlefield->HeroSpawnArea = {1, 1, 3, 6};
		Battlefield->MonsterSpawnArea = {4, 1, 4, 6};
		Battlefield->Rules = Rules.Get();
		FHeroPlacement Placement;
		Placement.Hero = Hero.Get();
		Placement.Position = FIntPoint(1, 2);
		Battlefield->HeroPlacements.Add(Placement);
		Scenario.Reset(NewObject<UScenarioDefinition>());
		Scenario->SealIds = {0, 1};
		Scenario->ProtectedObjectId = 2;
		Floor.Reset(NewObject<UFloorDefinition>());
		Floor->Battlefield = Battlefield.Get();
		Floor->Scenario = Scenario.Get();
		auto AddObject = [&](int32 Id, EObjectiveObjectType Type, FIntPoint Position, int32 HP = 0)
		{
			FObjectiveObjectDefinition Object;
			Object.ObjectId = Id;
			Object.Type = Type;
			Object.Position = Position;
			Object.MaxHealth = HP;
			Floor->Objects.Add(Object);
		};
		AddObject(0, EObjectiveObjectType::Seal, FIntPoint(3, 2));
		AddObject(1, EObjectiveObjectType::Seal, FIntPoint(5, 5));
		AddObject(2, EObjectiveObjectType::Mechanism, FIntPoint(4, 4), 6);
		AddObject(3, EObjectiveObjectType::Cache, FIntPoint(6, 2));
		Floor->EntranceTiles = {FIntPoint(1, 1), FIntPoint(1, 2)};
		Floor->ExitTiles = {FIntPoint(6, 6), FIntPoint(6, 7)};
		int32 NextSpawnId = 0;
		for (int32 Index = 0; Index < 3; ++Index)
		{
			FWaveDefinition Wave;
			Wave.WaveId = Index;
			Wave.SpawnRound = Index * 2;
			for (int32 Count = 0; Count < (Index == 0 ? 3 : 2); ++Count)
			{
				FWaveMonsterDefinition Entry;
				Entry.SpawnId = NextSpawnId++;
				Entry.Monster = Monster.Get();
				Wave.Monsters.Add(Entry);
			}
			Floor->Waves.Add(Wave);
		}
	});

	AfterEach([this]()
	{
		Floor.Reset(); Battlefield.Reset(); Scenario.Reset(); Hero.Reset(); Monster.Reset(); Stone.Reset(); Wall.Reset(); Rules.Reset();
	});

	It("accepts the control layout without using legacy wave fields", [this]()
	{
		Battlefield->WaveCount = 0;
		Battlefield->WaveComposition.Add(nullptr);
		TestTrue("control scenario", Validate());
		TestEqual("no errors", Errors.Num(), 0);
	});

	It("builds independent object occupancy and mutable scenario state", [this]()
	{
		FGridModel Grid;
		FBattleState State;
		TestTrue("build", Floor->BuildInitialState(Grid, State, Errors));
		TestEqual("objects", Grid.ObjectOccupants.Num(), 4);
		TestEqual("objects are not units", Grid.Occupants.Num(), 0);
		TestEqual("mechanism HP", State.Objects[2].Health, 6);
		TestTrue("mechanism damageable", State.Objects[2].bDamageable);
		TestFalse("seal damageable", State.Objects[0].bDamageable);
		TestEqual("timer not started", State.Scenario.SecondActivationRound, int32(INDEX_NONE));
		TestFalse("exit initially closed", State.Scenario.bForwardExitOpen);
		TestTrue("entrance remains passable", Grid.IsPassable(FIntPoint(1, 2)));
		TestTrue("exit remains passable", Grid.IsPassable(FIntPoint(6, 7)));
		TestFalse("object blocks floor", Grid.IsPassable(FIntPoint(3, 2)));
		State.Objects[2].Health = 1;
		TestEqual("definition unchanged", Floor->Objects[2].MaxHealth, 6);
	});

	It("keeps outputs unchanged when initialization fails", [this]()
	{
		Floor->Objects[0].Position = FIntPoint(-1, 2);
		FGridModel Grid;
		Grid.Initialize(2, 3, Stone.Get());
		FBattleState State;
		State.Round = 42;
		TestFalse("invalid build", Floor->BuildInitialState(Grid, State, Errors));
		TestEqual("grid retained", Grid.Width, 2);
		TestEqual("state retained", State.Round, 42);
	});

	It("rejects object and unit overlap", [this]()
	{
		Floor->Objects[0].Position = Battlefield->HeroPlacements[0].Position;
		TestFalse("overlap", Validate());
	});
	It("rejects object and evacuation overlap", [this]()
	{
		Floor->Objects[0].Position = Floor->ExitTiles[0];
		TestFalse("overlap", Validate());
	});
	It("rejects duplicate object positions and IDs", [this]()
	{
		const FObjectiveObjectDefinition Duplicate = Floor->Objects[0];
		Floor->Objects.Add(Duplicate);
		TestFalse("duplicates", Validate());
	});
	It("rejects HP on indestructible objects and missing HP on destructible ones", [this]()
	{
		Floor->Objects[0].MaxHealth = 6;
		TestFalse("seal HP", Validate());
		Floor->Objects[0].MaxHealth = 0;
		Floor->Objects[2].MaxHealth = 0;
		TestFalse("mechanism without HP", Validate());
	});
	It("requires two distinct passable tiles per evacuation zone", [this]()
	{
		Floor->EntranceTiles = {FIntPoint(1, 1), FIntPoint(1, 1)};
		TestFalse("duplicate zone tiles", Validate());
		Floor->EntranceTiles = {FIntPoint(1, 1)};
		TestFalse("one zone tile", Validate());
		Floor->EntranceTiles.Add(FIntPoint(-1, 1));
		TestFalse("outside zone tile", Validate());
		Floor->EntranceTiles[1] = FIntPoint(2, 1);
		AddWall(FIntPoint(2, 1));
		TestFalse("wall zone tile", Validate());
	});
	It("rejects duplicate and impassable hero starts", [this]()
	{
		const FHeroPlacement Duplicate = Battlefield->HeroPlacements[0];
		Battlefield->HeroPlacements.Add(Duplicate);
		TestFalse("duplicate", Validate());
		Battlefield->HeroPlacements.Pop();
		AddWall(Battlefield->HeroPlacements[0].Position);
		TestFalse("wall", Validate());
	});
	It("rejects a seal with no orthogonal approach", [this]()
	{
		for (FIntPoint Tile : {FIntPoint(2, 2), FIntPoint(4, 2), FIntPoint(3, 1), FIntPoint(3, 3)}) { AddWall(Tile); }
		TestFalse("enclosed seal", Validate());
	});
	It("rejects disconnected exits across an indestructible barrier", [this]()
	{
		for (int32 Y = 0; Y < 8; ++Y) { if (Y != 2) { AddWall(FIntPoint(3, Y)); } }
		TestFalse("seal closes sole crossing", Validate());
	});
	It("allows an eventual exit path through destructible barriers", [this]()
	{
		for (int32 Y = 0; Y < 8; ++Y) { if (Y != 4) { AddWall(FIntPoint(4, Y)); } }
		TestTrue("mechanism may be destroyed", Validate());
	});
	It("rejects invalid scenario references and timers", [this]()
	{
		Scenario->ProtectedObjectId = 0;
		TestFalse("seal is not mechanism", Validate());
		Scenario->ProtectedObjectId = 2;
		Scenario->PassageIntentPhases = 0;
		TestFalse("timer", Validate());
	});
	It("requires the guardian to occur exactly once in the spawn schedule", [this]()
	{
		Scenario->Type = EScenarioType::KillGuardian;
		Scenario->GuardianSpawnId = 999;
		TestFalse("missing guardian", Validate());
		Scenario->GuardianSpawnId = 0;
		TestTrue("scheduled guardian", Validate());
		Floor->Waves[1].Monsters[0].SpawnId = 0;
		TestFalse("duplicate guardian spawn", Validate());
	});
	It("rejects unordered rounds and duplicate wave IDs", [this]()
	{
		Floor->Waves[2].SpawnRound = 1;
		TestFalse("round order", Validate());
		Floor->Waves[2].SpawnRound = 4;
		Floor->Waves[2].WaveId = 0;
		TestFalse("duplicate ID", Validate());
	});
	It("accepts a wave larger than the available spawn area", [this]()
	{
		for (int32 Id = 100; Id < 150; ++Id)
		{
			FWaveMonsterDefinition Entry;
			Entry.SpawnId = Id;
			Entry.Monster = Monster.Get();
			Floor->Waves[0].Monsters.Add(Entry);
		}
		TestTrue("excess monsters belong in the queue", Validate());
	});
	It("rejects missing monster or ability references and invalid ability parameters", [this]()
	{
		Floor->Waves[0].Monsters[0].Monster = nullptr;
		TestFalse("missing monster", Validate());
		Floor->Waves[0].Monsters[0].Monster = Monster.Get();
		Hero->Abilities.AddDefaulted();
		TestFalse("missing ability", Validate());
		TStrongObjectPtr<UAbilityDefinition> Ability(NewObject<UAbilityDefinition>());
		Hero->Abilities[0].Ability = Ability.Get();
		Ability->Targeting.MinRange = -1;
		TestFalse("invalid targeting", Validate());
	});
	It("uses the same validation in the editor", [this]()
	{
		FDataValidationContext Context;
		TestEqual("valid editor asset", Floor->IsDataValid(Context), EDataValidationResult::Valid);
		Floor->ExitTiles.Reset();
		TestEqual("invalid editor asset", Floor->IsDataValid(Context), EDataValidationResult::Invalid);
	});
	It("keeps legacy geometry validation independent of scenario schedules", [this]()
	{
		Errors.Reset();
		TestFalse("legacy requires WaveCount", Battlefield->ValidateConfiguration(Errors));
		Errors.Reset();
		TestTrue("scenario geometry does not", Battlefield->ValidateConfiguration(Errors, false));
	});

	It("distinguishes unit and object IDs in events and preview totals", [this]()
	{
		TSet<FBattleTargetRef> Targets;
		Targets.Add(FBattleTargetRef::Unit(7));
		Targets.Add(FBattleTargetRef::Object(7));
		TestEqual("two namespaces", Targets.Num(), 2);
		FAbilityOutcome Outcome;
		FAbilityEvent Event;
		Event.Target = FBattleTargetRef::Object(7);
		Event.Amount = 3;
		Outcome.Events.Add(Event);
		TestEqual("object damage", Outcome.GetDamageTo(FBattleTargetRef::Object(7)), 3);
		TestEqual("unit untouched", Outcome.GetDamageTo(7), 0);
		TestFalse("object damage is not unit death", Outcome.IsKilled(7));
	});
	It("blocks paths with a separate object layer for both teams", [this]()
	{
		FGridModel Grid;
		Grid.Initialize(3, 1, Stone.Get());
		FGridOccupant Unit;
		Unit.UnitId = 7;
		Grid.PlaceUnit(Unit, FIntPoint(0, 0));
		FGridObjectOccupant Object;
		Object.ObjectId = 7;
		TestTrue("same numeric ID allowed", Grid.PlaceObject(Object, FIntPoint(1, 0)));
		TestNull("no fake unit", Grid.GetOccupant(FIntPoint(1, 0)));
		for (EUnitTeam Team : {EUnitTeam::Hero, EUnitTeam::Monster})
		{
			FPathQuery Query;
			Query.Origin = FIntPoint(0, 0);
			Query.MovePoints = 5;
			Query.Team = Team;
			TestFalse("cannot cross", FGridPathfinder::ComputeReachable(Grid, Query).Nodes.Contains(FIntPoint(2, 0)));
		}
		TestFalse("cannot move onto object", Grid.MoveUnit(FIntPoint(0, 0), FIntPoint(1, 0)));
		TestFalse("cannot place unit onto object", Grid.PlaceUnit(Unit, FIntPoint(1, 0)));
		TestFalse("cannot place object onto unit", Grid.PlaceObject(Object, FIntPoint(0, 0)));
		FGridModel Copy = Grid;
		Copy.RemoveObject(FIntPoint(1, 0));
		TestTrue("copy frees floor", Copy.IsPassable(FIntPoint(1, 0)));
		TestFalse("original still blocked", Grid.IsPassable(FIntPoint(1, 0)));
		Grid.RemoveUnit(FIntPoint(1, 0));
		TestNotNull("unit removal does not remove object", Grid.GetObjectOccupant(FIntPoint(1, 0)));
		Grid.Initialize(3, 1, Stone.Get());
		TestEqual("reinitialize clears objects", Grid.ObjectOccupants.Num(), 0);
	});
	It("lets units pass a ClearLine but blocks it and projectiles with objects", [this]()
	{
		FAbilityTestBed Bed;
		Bed.Init();
		Bed.AddUnit(0, EUnitTeam::Hero, FIntPoint(0, 0), 6);
		Bed.AddUnit(1, EUnitTeam::Hero, FIntPoint(1, 0), 6);
		Bed.AddUnit(2, EUnitTeam::Monster, FIntPoint(3, 0), 6);
		FResolvedAbility Ability = AbilityTest::MakeTargeting(ETargetingShape::Cross, 1, 4, ETrajectory::ClearLine, ETargetRequirement::Unit);
		FAbilityCast Cast;
		TestTrue("unit does not intercept ClearLine", FAbilityRules::MakeCast(Bed.State, 0, Ability, FIntPoint(3, 0), Cast));
		TestEqual("selected unit", Cast.TargetPoint, FIntPoint(3, 0));
		FGridObjectOccupant Object;
		Object.ObjectId = 0;
		Bed.State.Grid.PlaceObject(Object, FIntPoint(2, 0));
		TestFalse("object blocks ClearLine", FAbilityRules::MakeCast(Bed.State, 0, Ability, FIntPoint(3, 0), Cast));
		Bed.State.Grid.RemoveUnit(FIntPoint(1, 0));
		TestEqual("object intercepts projectile", FAbilityRules::TraceProjectile(Bed.State.Grid, FIntPoint(0, 0), EGridDirection::Right, 4), FIntPoint(2, 0));
	});
}

#endif
