#pragma once

#include "CoreMinimal.h"
#include "AI/MonsterAITypes.h"
#include "Battle/BattleTypes.h"
#include "Objectives/ObjectiveTypes.h"
#include "BattleState.generated.h"

class UMonsterDefinition;

// Array order is spawn order. SpawnId is unique within the floor schedule.
USTRUCT(BlueprintType)
struct FWaveMonsterDefinition
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	int32 SpawnId = INDEX_NONE;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	TObjectPtr<UMonsterDefinition> Monster = nullptr;
};

USTRUCT(BlueprintType)
struct FWaveDefinition
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	int32 WaveId = INDEX_NONE;
	// 0: before placement; N > 0: end of round N.
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	int32 SpawnRound = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	TArray<FWaveMonsterDefinition> Monsters;
};

USTRUCT(BlueprintType)
struct FPendingSpawn
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	int32 SpawnId = INDEX_NONE;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	int32 WaveId = INDEX_NONE;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	TObjectPtr<UMonsterDefinition> Monster = nullptr;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	int32 Order = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	bool bHasAssignedTile = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FIntPoint AssignedTile = FIntPoint::ZeroValue;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	bool bHasLastBlockedTile = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FIntPoint LastBlockedTile = FIntPoint::ZeroValue;
};

USTRUCT(BlueprintType)
struct FUnitBattleState
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	int32 UnitId = INDEX_NONE;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FIntPoint Position = FIntPoint::ZeroValue;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	int32 Health = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	int32 MaxHealth = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FUnitTurnState TurnState;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	TArray<FUnitAbilityState> Abilities;
};

USTRUCT(BlueprintType)
struct FHeroBattleState : public FUnitBattleState
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FGuid HeroId;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	EHeroBattlePresence Presence = EHeroBattlePresence::OnField;
};

USTRUCT(BlueprintType)
struct FMonsterBattleState : public FUnitBattleState
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	int32 SpawnId = INDEX_NONE;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FMonsterIntent Intent;
};

// Actor-free scenario state. This is separate from the version 1 legacy save format.
USTRUCT(BlueprintType)
struct FBattleState
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FGuid FloorInstanceId;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	EBattlePhase Phase = EBattlePhase::None;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	EFloorPhase FloorPhase = EFloorPhase::Battle;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	int32 Round = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	TArray<FHeroBattleState> Heroes;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	TArray<FMonsterBattleState> Monsters;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	TArray<FObjectiveObjectState> Objects;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FScenarioState Scenario;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FCacheState Cache;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FEvacuationState Evacuation;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	TArray<FWaveDefinition> Waves;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	TArray<FPendingSpawn> PendingSpawns;
	// Tile -> SpawnId. Warnings and reservations do not occupy the grid.
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	TMap<FIntPoint, int32> SpawnReservations;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	int32 NextWaveIndex = 0;
	// Exact units of 1/6 XP.
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	int64 FloorExperience = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FRandomStream Random;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	EBattleResult Result = EBattleResult::None;
};
