#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "BattleWorldLabelWidget.generated.h"

class UTextBlock;

// Native UMG label used by objects, evacuation tiles and spawn warnings.
UCLASS()
class DUNGEON_API UBattleWorldLabelWidget : public UUserWidget
{
	GENERATED_BODY()
public:
	void SetLabel(const FText& Text, FLinearColor Color = FLinearColor::White);
protected:
	virtual void NativeOnInitialized() override;
private:
	UPROPERTY(Transient) TObjectPtr<UTextBlock> Label;
};
