#if WITH_DEV_AUTOMATION_TESTS
#include "UI/DungeonControls.h"
#include "UI/AbilityButtonWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Button.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/TextBlock.h"
#include "Engine/GameViewportClient.h"
#include "HighResScreenshot.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDungeonHintData, "Dungeon.UI.Tooltip.Data",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FDungeonHintData::RunTest(const FString&)
{
	TestTrue(TEXT("Empty slot"), UAbilityButtonWidget::MakeTooltipText(FResolvedAbility{}).IsEmpty());
	TestTrue(TEXT("Spent action"), FDungeonHint::Explain(EBattleActionResult::AlreadyActed).Contains(TEXT("потрачено")));
	TestTrue(TEXT("Locked slot"), FDungeonHint::Explain(EBattleActionResult::LockedAbilitySlot).Contains(TEXT("3")));
	return true;
}

namespace
{
class FHintPreview : public IAutomationLatentCommand
{
	FAutomationTestBase& Test;
	TStrongObjectPtr<UDungeonTooltipWidget> Screen;
	UCanvasPanelSlot* Layout = nullptr;
	UDungeonButtonHost* Host = nullptr;
	int32 Frame = 0, Index = 0;
	const FVector2D Anchors[8] = {{0,0},{.5,0},{1,0},{1,.5},{1,1},{.5,1},{0,1},{0,.5}};
public:
	explicit FHintPreview(FAutomationTestBase& InTest) : Test(InTest) {}
	virtual bool Update() override
	{
		auto* World = GEngine->GameViewport->GetWorld();
		auto* Service = World->GetSubsystem<UDungeonTooltipService>();
		if (FScreenshotRequest::IsScreenshotRequested()) return false;
		if (++Frame == 1)
		{
			Screen.Reset(CreateWidget<UDungeonTooltipWidget>(World));
			auto* Tree = Screen->WidgetTree.Get();
			auto* Root = Tree->ConstructWidget<UCanvasPanel>();
			Tree->RootWidget = Root;
			Host = Tree->ConstructWidget<UDungeonButtonHost>();
			auto* Button = Tree->ConstructWidget<UButton>();
			auto* Label = Tree->ConstructWidget<UTextBlock>();
			Label->SetText(FText::FromString(TEXT("Пламенный удар • 2")));
			Button->SetContent(Label);
			Host->SetContent(Button);
			Host->AttachButton(Button);
			Button->SetIsEnabled(false);
			Host->SetDetails(TEXT("Пламенный удар хранителя древних подземелий\nУдар по области поражает противников в центре и на соседних клетках.\nУрон: 3 (центр) • 1 (край)\nДальность: 1–4 • 1 общее действие\nХодов до готовности: 2"));
			Layout = Root->AddChildToCanvas(Host);
			Layout->SetAutoSize(true);
			Layout->SetPosition(FVector2D::ZeroVector);
			Screen->AddToViewport(15000);
		}
		if (Frame == 4)
		{
			Host->SetKeyboardFocus();
			Test.TestNull(TEXT("Delayed"), Service->GetPopup());
		}
		if (Frame == 6) Test.TestNull(TEXT("Still waiting after two frames at 30 fps"), Service->GetPopup());
		if (Frame < 24) return false;
		if (Frame == 24 || (Frame - 24) % 5 == 0)
		{
			if (Index == 8)
			{
				Screen->RemoveFromParent();
				return false;
			}
			Layout->SetAnchors(FAnchors(Anchors[Index].X, Anchors[Index].Y));
			Layout->SetAlignment(Anchors[Index]);
		}
		if (Frame >= 67)
		{
			Test.TestNull(TEXT("Closed"), Service->GetPopup());
			return true;
		}
		if ((Frame - 24) % 5 == 4)
		{
			if (const auto* Tip = Service->GetPopup())
			{
				Test.TestTrue(TEXT("Pass through"), Tip->GetVisibility() == ESlateVisibility::HitTestInvisible);
				const auto Rect = Tip->GetCachedGeometry().GetLayoutBoundingRect();
				const auto Bounds = Screen->GetCachedGeometry().GetLayoutBoundingRect();
				Test.TestTrue(TEXT("Safe edges"), Rect.Left >= Bounds.Left + 7 && Rect.Top >= Bounds.Top + 7 &&
					Rect.Right <= Bounds.Right - 7 && Rect.Bottom <= Bounds.Bottom - 7);
				Test.TestFalse(TEXT("Clear of button"), FSlateRect::DoRectanglesIntersect(Rect, Host->GetCachedGeometry().GetLayoutBoundingRect()));
				FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir()/FString::Printf(TEXT("Screenshots/UI3/Edge%d.png"), Index), true, false);
			}
			else Test.AddError(TEXT("Missing focus hint"));
			++Index;
		}
		return false;
	}
};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDungeonHintCapture, "Dungeon.UI.Tooltip.Preview",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FDungeonHintCapture::RunTest(const FString&)
{
	if (!GEngine->GameViewport || !FParse::Param(FCommandLine::Get(), TEXT("DungeonNoSave"))) return false;
	ADD_LATENT_AUTOMATION_COMMAND(FHintPreview(*this));
	return true;
}
#endif
