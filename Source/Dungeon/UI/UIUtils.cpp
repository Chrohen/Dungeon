#include "UI/UIUtils.h"
#include "Blueprint/UserWidget.h"
#include "Battle/BattleSubsystem.h"
#include "Components/Image.h"
#include "Blueprint/WidgetTree.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/SizeBox.h"
#include "Core/BattlePlayerController.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"

void DungeonUI::AddPortrait(UWidgetTree& Tree, UHorizontalBox& Row, UTexture2D* Texture, float Size, bool bFallen)
{
	if (!Texture) { return; }
	UImage* Portrait = Tree.ConstructWidget<UImage>();
	SetIcon(Portrait, Texture);
	if (bFallen) { Portrait->SetRenderOpacity(.7f); }
	USizeBox* Box = Tree.ConstructWidget<USizeBox>();
	Box->SetWidthOverride(Size);
	Box->SetHeightOverride(Size);
	Box->SetContent(Portrait);
	UHorizontalBoxSlot* Layout = Row.AddChildToHorizontalBox(Box);
	Layout->SetVerticalAlignment(VAlign_Center);
	Layout->SetPadding(FMargin(4, 3));
}

UBattleSubsystem* DungeonUI::GetBattle(const UUserWidget& Widget)
{
	const UWorld* World = Widget.GetWorld();
	return World != nullptr ? World->GetSubsystem<UBattleSubsystem>() : nullptr;
}

UBattleSelectionComponent* DungeonUI::GetSelection(const UUserWidget& Widget)
{
	const ABattlePlayerController* Controller = Widget.GetOwningPlayer<ABattlePlayerController>();
	return Controller != nullptr ? Controller->GetSelection() : nullptr;
}

void DungeonUI::SetIcon(UImage* Image, UTexture2D* Texture)
{
	if (Image == nullptr)
	{
		return;
	}
	if (Texture != nullptr)
	{
		Image->SetBrushFromTexture(Texture);
		Image->SetVisibility(ESlateVisibility::HitTestInvisible);
	}
	else
	{
		Image->SetVisibility(ESlateVisibility::Hidden);
	}
}
