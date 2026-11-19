#pragma once

#include "CoreMinimal.h"
#include "Expedition/FloorResult.h"
#include "Expedition/HeroRecord.h"
#include "ExpeditionState.generated.h"

class UFloorDefinition;

UENUM(BlueprintType)
enum class EExpeditionPhase : uint8 { Town, Preparing, Battle, Result };

USTRUCT(BlueprintType)
struct DUNGEON_API FExpeditionState
{
	GENERATED_BODY()
	UPROPERTY(SaveGame, BlueprintReadOnly)
	FGuid ExpeditionId;
	UPROPERTY(SaveGame, BlueprintReadOnly)
	EExpeditionPhase Phase = EExpeditionPhase::Town;
	UPROPERTY(SaveGame, BlueprintReadOnly)
	int32 Depth = 0;
	UPROPERTY(SaveGame, BlueprintReadOnly)
	int32 TargetDepth = 3;
	UPROPERTY(SaveGame, BlueprintReadOnly)
	FText Goal;
	UPROPERTY(SaveGame, BlueprintReadOnly)
	int32 DeliveryRewardGold = 100;
	UPROPERTY(SaveGame, BlueprintReadOnly)
	FName UnlockMilestoneId;
	UPROPERTY(SaveGame, BlueprintReadOnly)
	bool bGoalCompleted = false;
	UPROPERTY(SaveGame)
	TArray<TSoftObjectPtr<UFloorDefinition>> Floors;
	UPROPERTY(SaveGame, BlueprintReadOnly)
	FName RelicId;
	UPROPERTY(SaveGame, BlueprintReadOnly)
	bool bHasRelic = false;
	UPROPERTY(SaveGame, BlueprintReadOnly)
	bool bReturned = false;
	UPROPERTY(SaveGame, BlueprintReadOnly)
	bool bPaidOut = false;
	UPROPERTY(SaveGame, BlueprintReadOnly)
	int64 LootGold = 0;
	UPROPERTY(SaveGame, BlueprintReadOnly)
	FGuid ActiveFloorId;
	UPROPERTY(SaveGame, BlueprintReadOnly)
	TArray<FGuid> ParticipantIds;
	UPROPERTY(SaveGame, BlueprintReadOnly)
	TArray<FFloorResult> Results;
	UPROPERTY(SaveGame)
	TArray<FGuid> CacheRewardIds;
};

// Serialized with the battle in the same checked, alternating-slot transaction.
USTRUCT()
struct FTownHireTransaction
{
	GENERATED_BODY()
	UPROPERTY(SaveGame)
	FGuid OperationId;
	UPROPERTY(SaveGame)
	FGuid HeroId;
	UPROPERTY(SaveGame)
	int32 Price = 0;
};

USTRUCT()
struct DUNGEON_API FExpeditionSaveState
{
	GENERATED_BODY()
	UPROPERTY(SaveGame)
	TArray<FHeroRecord> Heroes;
	UPROPERTY(SaveGame)
	int64 TownGold = 0;
	UPROPERTY(SaveGame)
	FGuid TownVisitId;
	UPROPERTY(SaveGame)
	int32 HiresThisVisit = 0;
	UPROPERTY(SaveGame)
	TArray<FGuid> SelectedHeroIds;
	UPROPERTY(SaveGame)
	TArray<TSoftObjectPtr<UUnitDefinition>> HireCatalog;
	UPROPERTY(SaveGame)
	TArray<FTownHireTransaction> HireTransactions;
	UPROPERTY(SaveGame)
	TArray<FName> UnlockedMilestones;
	UPROPERTY(SaveGame)
	FExpeditionState Expedition;
};
