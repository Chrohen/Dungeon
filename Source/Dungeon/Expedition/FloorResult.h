#pragma once

#include "CoreMinimal.h"
#include "Battle/BattleTypes.h"
#include "Objectives/ObjectiveTypes.h"
#include "FloorResult.generated.h"

UENUM(BlueprintType)
enum class EFloorFailureReason : uint8
{
	None,
	ProtectedObjectDestroyed
};

UENUM(BlueprintType)
enum class EFloorTransitionRequest : uint8
{
	None,
	Continue,
	ReturnToTown
};

// Values only: no actor references survive the floor.
USTRUCT(BlueprintType)
struct DUNGEON_API FFloorHeroResult
{
	GENERATED_BODY()
	UPROPERTY(SaveGame, BlueprintReadOnly)
	FGuid HeroId;
	UPROPERTY(SaveGame, BlueprintReadOnly)
	FText Name;
	UPROPERTY(SaveGame, BlueprintReadOnly)
	EHeroBattlePresence Presence = EHeroBattlePresence::Dead;
	UPROPERTY(SaveGame, BlueprintReadOnly)
	int32 Health = 0;
	UPROPERTY(SaveGame, BlueprintReadOnly)
	int32 MaxHealth = 0;
	// Exact share and actual gain (the level-eight cap can discard part of a share).
	UPROPERTY(SaveGame, BlueprintReadOnly)
	int64 AllocatedExperienceSixths = 0;
	UPROPERTY(SaveGame, BlueprintReadOnly)
	int64 GainedExperienceSixths = 0;
	UPROPERTY(SaveGame, BlueprintReadOnly)
	int64 PreviousExperienceSixths = 0;
	UPROPERTY(SaveGame, BlueprintReadOnly)
	int64 TotalExperienceSixths = 0;
	UPROPERTY(SaveGame, BlueprintReadOnly)
	int32 Level = 1;
	UPROPERTY(SaveGame, BlueprintReadOnly)
	int32 UnspentPoints = 0;
	UPROPERTY(SaveGame, BlueprintReadOnly)
	int32 OpenAbilitySlots = 1;
};

// Frozen once before Finished is published. The later expedition transaction owns
// allocation/commit bookkeeping; neither displaying nor loading this record pays rewards.
USTRUCT(BlueprintType)
struct DUNGEON_API FFloorResult
{
	GENERATED_BODY()
public:
	bool IsFinalized() const { return Outcome != EBattleResult::None; }
	const FGuid& GetFloorInstanceId() const { return FloorInstanceId; }
	EBattleResult GetOutcome() const { return Outcome; }
	const FScenarioState& GetScenario() const { return Scenario; }
	EFloorFailureReason GetFailureReason() const { return FailureReason; }
	EEvacuationDirection GetDirection() const { return Direction; }
	int32 GetRound() const { return Round; }
	const TArray<FFloorHeroResult>& GetHeroes() const { return Heroes; }
	const TArray<FGuid>& GetSurvivorIds() const { return SurvivorIds; }
	const TArray<FGuid>& GetFallenHeroIds() const { return FallenHeroIds; }
	const TArray<FGuid>& GetEvacuatedHeroIds() const { return EvacuatedHeroIds; }
	int64 GetExperienceSixths() const { return ExperienceSixths; }
	int32 GetMainRewardGold() const { return MainRewardGold; }
	bool IsMainRewardEligible() const { return Outcome == EBattleResult::Victory && Direction == EEvacuationDirection::Forward && !EvacuatedHeroIds.IsEmpty(); }
	const FCacheState& GetCache() const { return Cache; }
	bool IsCacheRetained() const { return Outcome != EBattleResult::Defeat && Cache.bOpened; }
	bool IsCommitted() const { return bCommitted; }
private:
	friend class UBattleSubsystem;
	friend class UExpeditionSubsystem;
	UPROPERTY(SaveGame, BlueprintReadOnly, meta = (AllowPrivateAccess = "true"))
	bool bCommitted = false;
	UPROPERTY(SaveGame, BlueprintReadOnly, meta = (AllowPrivateAccess = "true"))
	FGuid FloorInstanceId;
	UPROPERTY(SaveGame, BlueprintReadOnly, meta = (AllowPrivateAccess = "true"))
	EBattleResult Outcome = EBattleResult::None;
	UPROPERTY(SaveGame, BlueprintReadOnly, meta = (AllowPrivateAccess = "true"))
	FScenarioState Scenario;
	UPROPERTY(SaveGame, BlueprintReadOnly, meta = (AllowPrivateAccess = "true"))
	EFloorFailureReason FailureReason = EFloorFailureReason::None;
	UPROPERTY(SaveGame, BlueprintReadOnly, meta = (AllowPrivateAccess = "true"))
	EEvacuationDirection Direction = EEvacuationDirection::None;
	UPROPERTY(SaveGame, BlueprintReadOnly, meta = (AllowPrivateAccess = "true"))
	int32 Round = 0;
	UPROPERTY(SaveGame, BlueprintReadOnly, meta = (AllowPrivateAccess = "true"))
	TArray<FFloorHeroResult> Heroes;
	UPROPERTY(SaveGame, BlueprintReadOnly, meta = (AllowPrivateAccess = "true"))
	TArray<FGuid> SurvivorIds;
	UPROPERTY(SaveGame, BlueprintReadOnly, meta = (AllowPrivateAccess = "true"))
	TArray<FGuid> FallenHeroIds;
	UPROPERTY(SaveGame, BlueprintReadOnly, meta = (AllowPrivateAccess = "true"))
	TArray<FGuid> EvacuatedHeroIds;
	// Unallocated pool, in exact units of 1/6 XP. No hero XP is changed here.
	UPROPERTY(SaveGame, BlueprintReadOnly, meta = (AllowPrivateAccess = "true"))
	int64 ExperienceSixths = 0;
	UPROPERTY(SaveGame, BlueprintReadOnly, meta = (AllowPrivateAccess = "true"))
	int32 MainRewardGold = 0;
	UPROPERTY(SaveGame, BlueprintReadOnly, meta = (AllowPrivateAccess = "true"))
	FCacheState Cache;
};
