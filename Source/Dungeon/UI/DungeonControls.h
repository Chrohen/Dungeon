#pragma once

#include "CoreMinimal.h"
#include "Components/Border.h"
#include "UI/DungeonUITheme.h"
#include "UI/DungeonTooltip.h"
#include "DungeonControls.generated.h"

class UButton;
class UWidgetTree;

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FDungeonCommand);

// Enabled input boundary around an existing UButton or a composite Blueprint tree.
UCLASS()
class DUNGEON_API UDungeonButtonHost : public UBorder
{
	GENERATED_BODY()
public:
	UFUNCTION(BlueprintCallable, Category="Dungeon|UI")
	void AttachButton(UButton* Target, bool bPrimary = false, bool bCompact = false);

	UPROPERTY(BlueprintAssignable, Category="Dungeon|UI")
	FDungeonCommand OnCommand;

	UPROPERTY(BlueprintReadWrite, Category="Dungeon|UI")
	bool bSelected = false;

	void SetHint(const FDungeonHint& Data) { Hint = Data; ++Revision; }
	void SetDetails(const FString& Details) { Hint.Details = Details; ++Revision; }
	virtual void ReleaseSlateResources(bool bReleaseChildren) override;

	UPROPERTY(BlueprintReadOnly, Category="Dungeon|UI")
	bool bBusy = false;

#if WITH_DEV_AUTOMATION_TESTS
	bool PreviewHover = false;
	bool PreviewPress = false;
	bool PreviewFocus = false;
#endif

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;

private:
	friend class SDungeonButtonBoundary;
	FDungeonHint Hint;
	uint32 Revision = 0;
	UPROPERTY() TObjectPtr<UButton> Button;
	UPROPERTY() FDungeonUIStyle Theme;
	UFUNCTION() void Dispatch();
};

namespace DungeonUI
{
	UBorder* MakePanel(UWidgetTree& Tree, UWidget* Content, float DPI);
}
