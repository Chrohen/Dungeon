#include "Battle/BattleSubsystem.h"
#include "Expedition/ExpeditionSubsystem.h"
#include "Units/HeroUnit.h"
#include "Data/UnitDefinition.h"
#include "Abilities/AbilityRules.h"
#include "Data/BattlefieldConfig.h"
#include "Data/FloorDefinition.h"
#include "Data/MonsterDefinition.h"
#include "Data/ScenarioDefinition.h"
#include "Grid/DungeonGridActor.h"
#include "Objectives/ScenarioRules.h"
#include "Units/DungeonUnit.h"

bool UBattleSubsystem::StartFloor(UFloorDefinition* InFloor, ADungeonGridActor* InGrid, FString& Error, UExpeditionSubsystem* InExpedition)
{
	Error.Reset();
	if (bApplyingAction || bIsTransitioning || bRestoringSave || bCheckingBattleEnd || bNotifyingBattleEnd || InFloor == nullptr || InGrid == nullptr || InGrid->GetWorld() != GetWorld())
	{
		Error = TEXT("The floor cannot start in this world or while the battle is changing.");
		return false;
	}
	if (Expedition != nullptr && InExpedition == nullptr) { Error = TEXT("Use the expedition to start its floors."); return false; }
	FGridModel Model;
	FBattleState Initial;
	TArray<FString> Errors;
	if (!InFloor->BuildInitialState(Model, Initial, Errors)) { Error = FString::Join(Errors, TEXT("\n")); return false; }
	if (InExpedition != nullptr)
	{
		const FExpeditionState& E = InExpedition->GetExpedition();
		if (E.Phase != EExpeditionPhase::Preparing || E.ParticipantIds.IsEmpty() || E.ParticipantIds.Num() > 3
			|| InFloor->Battlefield->HeroPlacements.Num() < E.ParticipantIds.Num())
		{ Error = TEXT("The expedition party cannot be placed on this floor."); return false; }
		for (int32 Index = 0; Index < E.ParticipantIds.Num(); ++Index)
		{
			const FHeroRecord* Hero = InExpedition->FindHero(E.ParticipantIds[Index]);
			if (Hero == nullptr || Hero->bPermanentlyDead || Hero->Health <= 0 || Hero->Definition.LoadSynchronous() == nullptr
				|| !Model.IsPassable(InFloor->Battlefield->HeroPlacements[Index].Position))
			{ Error = TEXT("The expedition contains an unavailable hero or placement."); return false; }
		}
	}
	ResetBattleState(InFloor->Battlefield, InGrid);
	Expedition = InExpedition;
	if (Expedition != nullptr)
	{
		Expedition->State.Expedition.ActiveFloorId = Initial.FloorInstanceId;
		Expedition->State.Expedition.Phase = EExpeditionPhase::Preparing;
	}
	InGrid->BuildFromConfig(InFloor->Battlefield);
	InGrid->GetMutableModel() = MoveTemp(Model);
	Floor = InFloor;
	Objects = MoveTemp(Initial.Objects);
	Scenario = Initial.Scenario;
	Cache = Initial.Cache;
	Evacuation = Initial.Evacuation;
	FloorInstanceId = Initial.FloorInstanceId;
	Random = Initial.Random;
	bObjectivesInitialized = true;
	TotalWaves = InFloor->Waves.Num();
	OnBattleStarted.Broadcast();
	for (const FObjectiveObjectState& Object : Objects) { OnObjectChanged.Broadcast(Object.ObjectId); }
	OnScenarioChanged.Broadcast();
	TransitionTo(EBattlePhase::Preparation);
	return true;
}

bool UBattleSubsystem::HasNoFutureSpawns() const
{
	return Floor != nullptr ? NextWaveIndex >= Floor->Waves.Num() && PendingSpawns.IsEmpty() : CurrentWave >= TotalWaves;
}

void UBattleSubsystem::PrepareScheduledSpawns(int32 Round)
{
	if (Floor == nullptr || Grid == nullptr || IsBattleOver()) { return; }
	SpawnReservations.Reset();
	// Preserve every published assignment before searching for cells for waiting entries.
	// Occupying a warning during PlayerTurn must never reroll that warning.
	for (const FPendingSpawn& Pending : PendingSpawns)
	{
		if (Pending.bHasAssignedTile) { SpawnReservations.Add(Pending.AssignedTile, Pending.SpawnId); }
	}
	auto Candidates = [&]()
	{
		TArray<FIntPoint> ResultTiles;
		const FGridModel& Model = Grid->GetModel();
		// Stable tie order for deferred spawns: X first, then Y.
		for (int32 X = 0; X < Model.Width; ++X)
		{
			for (int32 Y = 0; Y < Model.Height; ++Y)
			{
				const FIntPoint Tile(X, Y);
				if (!Config->MonsterSpawnArea.Contains(Tile) || !Model.IsPassable(Tile) || Model.IsOccupied(Tile)
					|| SpawnReservations.Contains(Tile) || Evacuation.EntranceTiles.Contains(Tile) || Evacuation.ExitTiles.Contains(Tile)) { continue; }
				if (Round == 0 && Config->HeroPlacements.ContainsByPredicate([Tile](const FHeroPlacement& Hero) { return Hero.Position == Tile; })) { continue; }
				ResultTiles.Add(Tile);
			}
		}
		return ResultTiles;
	};
	auto Assign = [&](FPendingSpawn& Pending, bool bNew)
	{
		if (!Pending.bHasAssignedTile)
		{
			const TArray<FIntPoint> Tiles = Candidates();
			if (Tiles.IsEmpty()) { return; }
			int32 Index = 0;
			if (bNew) { Index = Random.RandRange(0, Tiles.Num() - 1); }
			else if (Pending.bHasLastBlockedTile)
			{
				for (int32 Candidate = 1; Candidate < Tiles.Num(); ++Candidate)
				{
					if (FAbilityRules::Distance(Tiles[Candidate], Pending.LastBlockedTile) < FAbilityRules::Distance(Tiles[Index], Pending.LastBlockedTile)) { Index = Candidate; }
				}
			}
			Pending.AssignedTile = Tiles[Index];
			Pending.bHasAssignedTile = true;
		}
		SpawnReservations.Add(Pending.AssignedTile, Pending.SpawnId);
	};
	for (FPendingSpawn& Pending : PendingSpawns) { Assign(Pending, false); }
	while (Floor->Waves.IsValidIndex(NextWaveIndex) && Floor->Waves[NextWaveIndex].SpawnRound <= Round)
	{
		const FWaveDefinition& Wave = Floor->Waves[NextWaveIndex++];
		for (const FWaveMonsterDefinition& Entry : Wave.Monsters)
		{
			FPendingSpawn Pending;
			Pending.SpawnId = Entry.SpawnId;
			Pending.WaveId = Wave.WaveId;
			Pending.Monster = Entry.Monster;
			Pending.Order = NextSpawnOrder++;
			Assign(Pending, true);
			PendingSpawns.Add(Pending);
		}
	}
	OnSpawnQueueChanged.Broadcast();
}

bool UBattleSubsystem::ResolveScheduledSpawns()
{
	if (Floor == nullptr || Grid == nullptr || IsBattleOver()) { return false; }
	bool bSpawned = false;
	TArray<FPendingSpawn> Deferred;
	for (FPendingSpawn Pending : PendingSpawns)
	{
		ADungeonUnit* Unit = nullptr;
		if (Pending.bHasAssignedTile) { Unit = SpawnUnit(Pending.Monster, Pending.AssignedTile); }
		if (Unit != nullptr)
		{
			bSpawned = true;
			OnScheduledArrival.Broadcast(Pending.AssignedTile);
			if (Scenario.Type == EScenarioType::KillGuardian && Floor->Scenario->GuardianSpawnId == Pending.SpawnId)
			{
				Scenario.GuardianUnitId = Unit->UnitId;
				OnScenarioChanged.Broadcast();
			}
		}
		else
		{
			if (Pending.bHasAssignedTile) { Pending.bHasLastBlockedTile = true; Pending.LastBlockedTile = Pending.AssignedTile; }
			Pending.bHasAssignedTile = false;
			Deferred.Add(Pending);
		}
	}
	PendingSpawns = MoveTemp(Deferred);
	SpawnReservations.Reset();
	OnSpawnQueueChanged.Broadcast();
	CurrentWave = NextWaveIndex;
	OnWaveChanged.Broadcast(CurrentWave, TotalWaves);
	RefreshScenario();
	return bSpawned;
}
