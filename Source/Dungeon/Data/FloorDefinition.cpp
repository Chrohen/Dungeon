#include "Data/FloorDefinition.h"
#include "Data/BattlefieldConfig.h"
#include "Data/MonsterDefinition.h"
#include "Data/ScenarioDefinition.h"
#include "Data/TileTypeDefinition.h"
#include "Misc/DataValidation.h"
#include "Units/MonsterUnit.h"
#include "Objectives/ScenarioRules.h"

namespace
{
	FGridModel MakeTerrain(const UBattlefieldConfig& Config)
	{
		FGridModel Grid;
		Grid.Initialize(Config.Width, Config.Height, Config.DefaultTileType);
		for (const FTileOverride& Override : Config.TileOverrides)
		{
			if (Override.Type != nullptr) { Grid.SetTileType(Override.Coord, Override.Type); }
		}
		return Grid;
	}

	TSet<FIntPoint> FloodFill(const FGridModel& Grid, FIntPoint Origin)
	{
		TSet<FIntPoint> Seen;
		TArray<FIntPoint> Queue, Neighbors;
		if (Grid.IsPassable(Origin)) { Queue.Add(Origin); Seen.Add(Origin); }
		for (int32 Head = 0; Head < Queue.Num(); ++Head)
		{
			Grid.GetNeighbors4(Queue[Head], Neighbors);
			for (const FIntPoint& Tile : Neighbors)
			{
				if (Grid.IsPassable(Tile) && !Seen.Contains(Tile))
				{
					Seen.Add(Tile);
					Queue.Add(Tile);
				}
			}
		}
		return Seen;
	}
}

FObjectiveObjectState FObjectiveObjectDefinition::MakeInitialState() const
{
	FObjectiveObjectState State;
	State.ObjectId = ObjectId;
	State.Type = Type;
	State.Position = Position;
	State.MaxHealth = MaxHealth;
	State.Health = MaxHealth;
	State.bDamageable = State.IsDestructible();
	return State;
}

bool UFloorDefinition::ValidateConfiguration(TArray<FString>& Errors) const
{
	const int32 InitialErrors = Errors.Num();
	if (!FMath::IsFinite(CacheConfig.Chance) || CacheConfig.Chance < 0.f || CacheConfig.Chance > 1.f)
	{
		Errors.Add(TEXT("Cache chance must be between zero and one."));
	}
	if (Battlefield == nullptr)
	{
		Errors.Add(TEXT("Battlefield is not set."));
		return false;
	}
	const bool bLegacy = Profile == EDungeonDataProfile::LegacyClearance;
	Battlefield->ValidateConfiguration(Errors, bLegacy);
	if (MainRewardGold < 0) { Errors.Add(TEXT("MainRewardGold must not be negative.")); }
	if (bLegacy)
	{
		if (!Objects.IsEmpty() || !Waves.IsEmpty() || !EntranceTiles.IsEmpty() || !ExitTiles.IsEmpty() || Scenario != nullptr)
		{
			Errors.Add(TEXT("LegacyClearance uses only Battlefield legacy waves; scenario data requires a scenario profile."));
		}
		return Errors.Num() == InitialErrors;
	}
	if (Scenario == nullptr)
	{
		Errors.Add(TEXT("Scenario is not set."));
	}
	else
	{
		Scenario->ValidateConfiguration(Errors);
	}
	if (Battlefield->HeroPlacements.IsEmpty()) { Errors.Add(TEXT("At least one participating hero placement is required.")); }
	for (const FHeroPlacement& Placement : Battlefield->HeroPlacements)
	{
		if (Placement.Hero != nullptr) { Placement.Hero->ValidateConfiguration(Errors); }
	}

	TSet<int32> WaveIds, SpawnIds;
	int32 PreviousRound = -1;
	for (const FWaveDefinition& Wave : Waves)
	{
		if (Wave.WaveId < 0 || WaveIds.Contains(Wave.WaveId)) { Errors.Add(TEXT("WaveId must be nonnegative and unique.")); }
		WaveIds.Add(Wave.WaveId);
		if (Wave.SpawnRound < 0 || Wave.SpawnRound < PreviousRound) { Errors.Add(TEXT("Waves must be ordered by nonnegative SpawnRound.")); }
		PreviousRound = Wave.SpawnRound;
		if (Wave.Monsters.IsEmpty()) { Errors.Add(TEXT("A scheduled wave must contain monsters.")); }
		for (const FWaveMonsterDefinition& Entry : Wave.Monsters)
		{
			if (Entry.SpawnId < 0 || SpawnIds.Contains(Entry.SpawnId)) { Errors.Add(TEXT("SpawnId must be nonnegative and unique across the schedule.")); }
			SpawnIds.Add(Entry.SpawnId);
			if (Entry.Monster == nullptr)
			{
				Errors.Add(TEXT("A scheduled monster definition is not set."));
			}
			else
			{
				Entry.Monster->ValidateConfiguration(Errors);
				if (Entry.Monster->UnitClass == nullptr || !Entry.Monster->UnitClass->IsChildOf(AMonsterUnit::StaticClass()))
				{
					Errors.Add(TEXT("A scheduled monster must use an AMonsterUnit subclass."));
				}
			}
		}
	}
	if (Scenario != nullptr && Scenario->Type == EScenarioType::KillGuardian && !SpawnIds.Contains(Scenario->GuardianSpawnId))
	{
		Errors.Add(TEXT("GuardianSpawnId does not identify a monster created by this floor schedule."));
	}
	// Do not allocate a model for malformed geometry.
	if (Battlefield->Width <= 0 || Battlefield->Height <= 0 || int64(Battlefield->Width) * Battlefield->Height > MAX_int32)
	{
		return false;
	}
	FGridModel Terrain = MakeTerrain(*Battlefield);
	const int32 CacheCount = Objects.FilterByPredicate([](const FObjectiveObjectDefinition& Object) { return Object.Type == EObjectiveObjectType::Cache; }).Num();
	if (CacheCount > 1 || (CacheCount > 0 && CacheConfig.bForcePlacement)) { Errors.Add(TEXT("Configure only one cache, either a placement or forced generation.")); }
	TSet<FIntPoint> HeroTiles, ObjectTiles, ZoneTiles;
	for (const FHeroPlacement& Placement : Battlefield->HeroPlacements) { HeroTiles.Add(Placement.Position); }
	TMap<int32, const FObjectiveObjectDefinition*> ObjectsById;
	for (const FObjectiveObjectDefinition& Object : Objects)
	{
		if (Object.ObjectId < 0 || ObjectsById.Contains(Object.ObjectId)) { Errors.Add(TEXT("ObjectId must be nonnegative and unique.")); }
		ObjectsById.Add(Object.ObjectId, &Object);
		if (!Terrain.IsPassable(Object.Position) || ObjectTiles.Contains(Object.Position) || HeroTiles.Contains(Object.Position))
		{
			Errors.Add(FString::Printf(TEXT("Object %d must occupy a unique passable tile without a starting unit."), Object.ObjectId));
		}
		ObjectTiles.Add(Object.Position);
		const bool bDestructible = Object.Type == EObjectiveObjectType::Mechanism || Object.Type == EObjectiveObjectType::Source;
		if ((bDestructible && Object.MaxHealth <= 0) || (!bDestructible && Object.MaxHealth != 0))
		{
			Errors.Add(TEXT("Mechanisms/sources require positive HP; seals/caches must have zero HP."));
		}
	}
	auto CheckZone = [&](const TArray<FIntPoint>& Tiles, const TCHAR* Name)
	{
		if (Tiles.Num() < 2) { Errors.Add(FString::Printf(TEXT("%s requires at least two passable tiles."), Name)); }
		for (const FIntPoint& Tile : Tiles)
		{
			if (!Terrain.IsPassable(Tile) || ObjectTiles.Contains(Tile) || ZoneTiles.Contains(Tile))
			{
				Errors.Add(FString::Printf(TEXT("%s tiles must be passable, unique, disjoint and free of objects."), Name));
			}
			ZoneTiles.Add(Tile);
		}
	};
	CheckZone(EntranceTiles, TEXT("Entrance"));
	CheckZone(ExitTiles, TEXT("Exit"));
	if (CacheConfig.bForcePlacement)
	{
		FGridModel CacheGrid = Terrain;
		TArray<FIntPoint> Starts;
		for (const FHeroPlacement& Hero : Battlefield->HeroPlacements) { Starts.Add(Hero.Position); }
		for (const FObjectiveObjectDefinition& Object : Objects)
		{
			FGridObjectOccupant Occupant;
			Occupant.ObjectId = Object.ObjectId;
			CacheGrid.PlaceObject(Occupant, Object.Position);
		}
		if (!FScenarioRules::CanPlaceCache(CacheGrid, CacheConfig.ForcedPosition, Starts, EntranceTiles, ExitTiles))
		{
			Errors.Add(TEXT("Forced cache placement requires a free reachable tile outside starts, objects and evacuation zones."));
		}
	}
	if (Scenario != nullptr)
	{
		auto CheckObjectRef = [&](int32 Id, EObjectiveObjectType Type)
		{
			const FObjectiveObjectDefinition* const* Object = ObjectsById.Find(Id);
			if (Object == nullptr || (*Object)->Type != Type)
			{
				Errors.Add(FString::Printf(TEXT("Scenario object %d is missing or has the wrong type."), Id));
			}
		};
		if (Scenario->Type == EScenarioType::OpenPassage)
		{
			for (int32 Id : Scenario->SealIds) { CheckObjectRef(Id, EObjectiveObjectType::Seal); }
			CheckObjectRef(Scenario->ProtectedObjectId, EObjectiveObjectType::Mechanism);
		}
		else if (Scenario->Type == EScenarioType::ProtectSource)
		{
			CheckObjectRef(Scenario->ProtectedObjectId, EObjectiveObjectType::Source);
		}
	}

	// Topology validation ignores temporary units and destructible barriers.
	// Only terrain and indestructible objects may make the layout permanently impossible.
	FGridModel Topology = Terrain;
	for (const FObjectiveObjectDefinition& Object : Objects)
	{
		if (Object.Type == EObjectiveObjectType::Seal || Object.Type == EObjectiveObjectType::Cache)
		{
			FGridObjectOccupant Occupant;
			Occupant.ObjectId = Object.ObjectId;
			Topology.PlaceObject(Occupant, Object.Position);
		}
	}
	for (const FHeroPlacement& Hero : Battlefield->HeroPlacements)
	{
		const TSet<FIntPoint> Reachable = FloodFill(Topology, Hero.Position);
		for (const FIntPoint& Tile : ZoneTiles)
		{
			if (!Reachable.Contains(Tile)) { Errors.Add(TEXT("An evacuation tile is unreachable from a participating hero placement.")); }
		}
		for (const FObjectiveObjectDefinition& Object : Objects)
		{
			TArray<FIntPoint> Neighbors;
			Topology.GetNeighbors4(Object.Position, Neighbors);
			const bool bHasApproach = Neighbors.ContainsByPredicate([&](FIntPoint Tile)
			{
				return !ObjectTiles.Contains(Tile) && Reachable.Contains(Tile);
			});
			if (!bHasApproach) { Errors.Add(FString::Printf(TEXT("Object %d has no reachable orthogonal approach."), Object.ObjectId)); }
		}
	}
	// A full spawn area is allowed: the spawn queue retains all unplaced monsters.
	return Errors.Num() == InitialErrors;
}

bool UFloorDefinition::BuildInitialState(FGridModel& OutGrid, FBattleState& OutState, TArray<FString>& Errors) const
{
	if (!ValidateConfiguration(Errors)) { return false; }
	if (Profile == EDungeonDataProfile::LegacyClearance)
	{
		Errors.Add(TEXT("BuildInitialState requires a scenario profile; use the legacy battle entry point for LegacyClearance."));
		return false;
	}
	FGridModel Grid = MakeTerrain(*Battlefield);
	FBattleState State;
	State.FloorInstanceId = FGuid::NewGuid();
	State.Phase = EBattlePhase::Preparation;
	State.Scenario = Scenario->MakeInitialState();
	State.Evacuation.EntranceTiles = EntranceTiles;
	State.Evacuation.ExitTiles = ExitTiles;
	State.Waves = Waves;
	State.Random.Initialize(Battlefield->RandomSeed != 0 ? Battlefield->RandomSeed : FMath::Rand());
	for (const FObjectiveObjectDefinition& Object : Objects)
	{
		FGridObjectOccupant Occupant;
		Occupant.ObjectId = Object.ObjectId;
		if (!Grid.PlaceObject(Occupant, Object.Position))
		{
			Errors.Add(FString::Printf(TEXT("Failed to place validated object %d."), Object.ObjectId));
			return false;
		}
		State.Objects.Add(Object.MakeInitialState());
	}
	FScenarioRules::Initialize(State.Scenario, State.Objects);
	TArray<FIntPoint> Starts;
	for (const FHeroPlacement& Hero : Battlefield->HeroPlacements) { Starts.Add(Hero.Position); }
	FScenarioRules::GenerateCache(Grid, State.Objects, State.Cache, State.Random, CacheConfig, Starts, EntranceTiles, ExitTiles);
	OutGrid = MoveTemp(Grid);
	OutState = MoveTemp(State);
	return true;
}

#if WITH_EDITOR
EDataValidationResult UFloorDefinition::IsDataValid(FDataValidationContext& Context) const
{
	const EDataValidationResult Parent = Super::IsDataValid(Context);
	TArray<FString> Errors;
	ValidateConfiguration(Errors);
	for (const FString& Error : Errors) { Context.AddError(FText::FromString(Error)); }
	return Errors.IsEmpty() && Parent != EDataValidationResult::Invalid ? EDataValidationResult::Valid : EDataValidationResult::Invalid;
}
#endif
