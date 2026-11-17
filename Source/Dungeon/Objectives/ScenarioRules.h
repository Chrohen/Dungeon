#pragma once

#include "CoreMinimal.h"
#include "Objectives/ObjectiveTypes.h"

struct FGridModel;
struct FBattleSimState;
struct FAbilityOutcome;

// Pure rules used by the subsystem and by its simulation copies, never by actor/UI setters.
struct DUNGEON_API FScenarioRules
{
	static void Initialize(FScenarioState& State, TArray<FObjectiveObjectState>& Objects);
	static bool ActivateSeal(FScenarioState& State, TArray<FObjectiveObjectState>& Objects, int32 ObjectId, int32 Round);
	static bool Refresh(FScenarioState& State, TArray<FObjectiveObjectState>& Objects,
		bool bGuardianDefeated, bool bNoMonsters, bool bNoFutureSpawns);
	static bool CompleteIntentPhase(FScenarioState& State, TArray<FObjectiveObjectState>& Objects, int32 Round);
	static void AfterAbility(FBattleSimState& State, FAbilityOutcome& Outcome);
	static bool CanPlaceCache(const FGridModel& Grid, FIntPoint Tile, const TArray<FIntPoint>& Starts,
		const TArray<FIntPoint>& Entrance, const TArray<FIntPoint>& Exit);
	// Returns false only when generation was already resolved; absence is a resolved result too.
	static bool GenerateCache(FGridModel& Grid, TArray<FObjectiveObjectState>& Objects, FCacheState& Cache,
		FRandomStream& Random, const FCacheGenerationConfig& Config, const TArray<FIntPoint>& Starts,
		const TArray<FIntPoint>& Entrance, const TArray<FIntPoint>& Exit);
	static bool OpenCache(TArray<FObjectiveObjectState>& Objects, FCacheState& Cache, int32 ObjectId);
};
