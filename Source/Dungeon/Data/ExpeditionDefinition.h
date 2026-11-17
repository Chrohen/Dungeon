#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "ExpeditionDefinition.generated.h"

UCLASS(BlueprintType)
class DUNGEON_API UExpeditionDefinition : public UPrimaryDataAsset
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	FText Goal;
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
