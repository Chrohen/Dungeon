#pragma once

#include "CoreMinimal.h"
#include "Battle/BattleAction.h"
#include "EvacuateAction.generated.h"

class ADungeonUnit;

UCLASS()
class DUNGEON_API UEvacuateAction : public UBattleAction
{
	GENERATED_BODY()
public:
	UPROPERTY()
	TObjectPtr<ADungeonUnit> Unit;
	UPROPERTY()
	EEvacuationDirection Direction = EEvacuationDirection::None;
	UPROPERTY()
	bool bConfirmDirection = false;
	UPROPERTY()
	FEvacuationConfirmation Confirmation;
	virtual EBattleActionResult CanExecute(const UBattleSubsystem& Battle) const override;
	virtual void Execute(UBattleSubsystem& Battle) override;
};
