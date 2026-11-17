#pragma once

#include "CoreMinimal.h"
#include "ObjectiveTypes.generated.h"

UENUM(BlueprintType)
enum class EScenarioType : uint8
{
	OpenPassage,
	ProtectSource,
	KillGuardian,
	Clearance
};

UENUM(BlueprintType)
enum class EObjectiveState : uint8
{
	Pending,
	Active,
	Completed,
	Failed
};

UENUM(BlueprintType)
enum class EObjectiveObjectType : uint8
{
	Seal,
	Mechanism,
	Source,
	Cache
};

UENUM(BlueprintType)
enum class EEvacuationDirection : uint8
{
	None,
	Forward,
	Entrance
};

UENUM(BlueprintType)
enum class EFloorPhase : uint8
{
	Battle,
	Result,
	Transition
};

// Objects have neither a unit team nor a unit actor.
USTRUCT(BlueprintType)
struct DUNGEON_API FObjectiveObjectState
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	int32 ObjectId = INDEX_NONE;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	EObjectiveObjectType Type = EObjectiveObjectType::Seal;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FIntPoint Position = FIntPoint::ZeroValue;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	int32 Health = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	int32 MaxHealth = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	bool bActivated = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	bool bOpened = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	bool bDestroyed = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	bool bDamageable = false;

	bool IsDestructible() const { return Type == EObjectiveObjectType::Mechanism || Type == EObjectiveObjectType::Source; }
};

USTRUCT(BlueprintType)
struct DUNGEON_API FScenarioState
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	EScenarioType Type = EScenarioType::OpenPassage;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FText MainObjective;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	EObjectiveState State = EObjectiveState::Pending;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	TArray<int32> SealIds;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	int32 ProtectedObjectId = INDEX_NONE;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	int32 GuardianUnitId = INDEX_NONE;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	int32 SecondActivationRound = INDEX_NONE;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	int32 TimerProgress = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	int32 PassageIntentPhases = 2;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	int32 ProtectionIntentPhases = 5;
	// Last fully resolved round; prevents duplicate progress after load or repeated callbacks.
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	int32 LastResolvedRound = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	bool bForwardExitOpen = false;
};

USTRUCT(BlueprintType)
struct DUNGEON_API FEvacuationState
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	TArray<FIntPoint> EntranceTiles;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	TArray<FIntPoint> ExitTiles;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	EEvacuationDirection Direction = EEvacuationDirection::None;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	TArray<FGuid> EvacuatedHeroIds;
};

USTRUCT(BlueprintType)
struct FCacheGenerationConfig
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta = (ClampMin = "0", ClampMax = "1"))
	float Chance = 0.1f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	bool bForcePlacement = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FIntPoint ForcedPosition = FIntPoint::ZeroValue;
};

USTRUCT(BlueprintType)
struct FCacheState
{
	GENERATED_BODY()
	// True also when the roll failed or there was no candidate. Never roll again on load.
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	bool bGenerationResolved = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	bool bExists = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	int32 ObjectId = INDEX_NONE;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FIntPoint Position = FIntPoint::ZeroValue;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	bool bOpened = false;
	// Stable transaction key. Opened means eligible; no currency is credited here.
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FGuid RewardId;
};
