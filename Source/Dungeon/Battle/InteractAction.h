#pragma once

#include "CoreMinimal.h"
#include "Battle/BattleAction.h"
#include "InteractAction.generated.h"

class ADungeonUnit;

UCLASS()
class DUNGEON_API UInteractAction : public UBattleAction
{
	GENERATED_BODY()
public:
	UPROPERTY()
	TObjectPtr<ADungeonUnit> Unit;
	UPROPERTY()
	int32 ObjectId = INDEX_NONE;
	virtual EBattleActionResult CanExecute(const UBattleSubsystem& Battle) const override;
	virtual void Execute(UBattleSubsystem& Battle) override;
};
