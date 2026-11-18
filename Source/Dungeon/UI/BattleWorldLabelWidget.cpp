#include "UI/BattleWorldLabelWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/TextBlock.h"

void UBattleWorldLabelWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	UBorder* Back = WidgetTree->ConstructWidget<UBorder>();
	Back->SetBrushColor(FLinearColor(.025f, .025f, .025f, .9f));
	Back->SetPadding(FMargin(5.f, 2.f));
	Label = WidgetTree->ConstructWidget<UTextBlock>();
	FSlateFontInfo Font = Label->GetFont(); Font.Size = 12; Label->SetFont(Font);
	Label->SetJustification(ETextJustify::Center);
	Back->SetContent(Label);
	WidgetTree->RootWidget = Back;
	SetVisibility(ESlateVisibility::HitTestInvisible);
}

void UBattleWorldLabelWidget::SetLabel(const FText& Text, FLinearColor Color)
{
	if (Label != nullptr && !Label->GetText().EqualTo(Text)) { Label->SetText(Text); }
	if (Label != nullptr) { Label->SetColorAndOpacity(Color); }
}
