#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "ExpeditionDefinition.generated.h"

class UFloorDefinition;

UCLASS(BlueprintType)
class DUNGEON_API UExpeditionDefinition : public UPrimaryDataAsset
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	FText Goal;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta = (ClampMin = "0"))
	int32 DeliveryRewardGold = 100;
	// Optional ordered route. Entry zero is depth one.
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	TArray<TSoftObjectPtr<UFloorDefinition>> Floors;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta = (ClampMin = "1"))
	int32 TargetDepth = 3;
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	FName RelicId;
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	FName UnlockMilestoneId;
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	FText UnlockMilestoneDescription;
#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(FDataValidationContext& Context) const override;
#endif
};
