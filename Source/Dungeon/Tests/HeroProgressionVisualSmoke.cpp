#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "Misc/App.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Blueprint/WidgetTree.h"
#include "Framework/Application/SlateApplication.h"
#include "Layout/WidgetPath.h"
#include "UI/ExpeditionFlowWidget.h"
#include "UI/HeroProgressionWidget.h"
#include "UI/UIUtils.h"
#include "UI/DungeonTooltip.h"
#include "Core/BattlePlayerController.h"
#include "Input/BattleSelectionComponent.h"
#include "Units/HeroUnit.h"
#include "Battle/BattleSubsystem.h"
#include "Expedition/ExpeditionSubsystem.h"
#include "ShaderCompiler.h"

// Run with L_TargetProgression -game -DungeonNoSave so viewport ordering and
// Slate hit testing are exercised, including the original repeated-click sequence.
class FHeroProgressionVisualCapture : public IAutomationLatentCommand
{
public:
	explicit FHeroProgressionVisualCapture(FAutomationTestBase* InTest) : Test(InTest) {}
	bool Update() override
	{
		if ((GShaderCompilingManager && GShaderCompilingManager->IsCompiling()) || FPlatformTime::Seconds() - Last < 1) { return false; }
		UWorld* World = GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
		if (!World) { Test->AddError(TEXT("No viewport world")); return true; }
		APlayerController* PC = World->GetFirstPlayerController();
		TArray<UUserWidget*> Flows;
		UWidgetBlueprintLibrary::GetAllWidgetsOfClass(World, Flows, UExpeditionFlowWidget::StaticClass());
		if (Flows.IsEmpty()) { Test->AddError(TEXT("Open L_TargetProgression -game -DungeonNoSave")); return true; }
		auto* Flow = CastChecked<UExpeditionFlowWidget>(Flows[0]);
		auto* Expedition = World->GetGameInstance()->GetSubsystem<UExpeditionSubsystem>();
		auto* Battle = World->GetSubsystem<UBattleSubsystem>();
		auto Panels = [&]()
		{
			TArray<UUserWidget*> Found;
			UWidgetBlueprintLibrary::GetAllWidgetsOfClass(World, Found, UHeroProgressionWidget::StaticClass());
			return Found;
		};
		auto ClickFlow = [&](EExpeditionUIAction Action)
		{
			TArray<UWidget*> Widgets; Flow->WidgetTree->GetAllWidgets(Widgets);
			for (UWidget* Widget : Widgets)
			{
				auto* Button = Cast<UExpeditionChoiceButton>(Widget);
				if (Button && Button->Action == Action && Button->GetIsEnabled()) { Button->OnClicked.Broadcast(); return true; }
			}
			Test->AddError(TEXT("Enabled town action missing")); return false;
		};
		auto Capture = [](const TCHAR* Name)
		{
			FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Screenshots/HeroProgression") / Name, true, false);
		};
		if (Stage == 0)
		{
			if (!Test->TestEqual(TEXT("starts in town"), Expedition->GetExpedition().Phase, EExpeditionPhase::Town)) { return true; }
			Flow->HandleAction(EExpeditionUIAction::Inspect, Expedition->CaptureState().SelectedHeroIds[0]);
			if (!ClickFlow(EExpeditionUIAction::Progression)) { return true; }
			if (!Test->TestEqual(TEXT("one town modal"), Panels().Num(), 1)) { return true; }
			Capture(TEXT("01-town-progression.png"));
		}
		else if (Stage == 1)
		{
			auto* Modal = CastChecked<UHeroProgressionWidget>(Panels()[0]);
			for (int32 Click = 0; Click < 5; ++Click)
			{
				if (!ClickFlow(EExpeditionUIAction::Progression)) { return true; }
				Test->TestTrue(TEXT("repeated open reuses modal"), UHeroProgressionWidget::Open(PC) == Modal);
			}
			Test->TestEqual(TEXT("repeated clicks cannot stack windows"), Panels().Num(), 1);
			Test->TestTrue(TEXT("modal ordered above town"), DungeonUI::HeroProgressionZOrder > DungeonUI::ExpeditionFlowZOrder);
			TArray<UWidget*> Widgets; Modal->WidgetTree->GetAllWidgets(Widgets);
			UProgressionButton* Close = nullptr;
			for (UWidget* Widget : Widgets)
			{
				auto* Button = Cast<UProgressionButton>(Widget);
				if (Button && Button->Command == EProgressionCommand::Close) { Close = Button; break; }
			}
			if (!Test->TestNotNull(TEXT("close button"), Close)) { return true; }
			const FGeometry& Geometry = Close->GetCachedGeometry();
			const FVector2D Center = Geometry.LocalToAbsolute(Geometry.GetLocalSize() * .5f);
			const FWidgetPath Hit = FSlateApplication::Get().LocateWindowUnderMouse(Center, FSlateApplication::Get().GetInteractiveTopLevelWindows());
			Test->TestTrue(TEXT("Slate routes mouse to modal above city"), Hit.ContainsWidget(Close->GetCachedWidget().Get()));
			Close->OnClicked.Broadcast();
			Test->TestEqual(TEXT("close removes modal"), Panels().Num(), 0);
			Test->TestTrue(TEXT("town stays visible"), Flow->IsVisible());
			Capture(TEXT("02-town-after-close.png"));
		}
		else if (Stage == 2)
		{
			auto* Modal = UHeroProgressionWidget::Open(PC, Flow->GetInspectedHeroId(), FSimpleDelegate::CreateLambda([this]() { ++ClosedCount; }));
			if (!Test->TestNotNull(TEXT("can reopen"), Modal)) { return true; }
			UHeroProgressionWidget::Open(PC);
			Modal->Execute(EProgressionCommand::Close, FGuid(), NAME_None, 0);
			Modal->Execute(EProgressionCommand::Close, FGuid(), NAME_None, 0);
			Test->TestEqual(TEXT("original callback runs once"), ClosedCount, 1);
			UHeroProgressionWidget::Open(PC, Flow->GetInspectedHeroId(), FSimpleDelegate::CreateLambda([this]() { ++ClosedCount; }));
			// Force a transition while the modal exists, as loading or a queued action can do.
			Flow->HandleAction(EExpeditionUIAction::Depart);
			Test->TestEqual(TEXT("enters preparation"), Battle->GetCurrentPhase(), EBattlePhase::Preparation);
			Test->TestEqual(TEXT("departure dismisses all modals"), Panels().Num(), 0);
			Test->TestEqual(TEXT("transition never refreshes previous host"), ClosedCount, 1);
			Test->TestNull(TEXT("cannot open during preparation"), UHeroProgressionWidget::Open(PC));
			Capture(TEXT("03-preparation.png"));
		}
		else if (Stage == 3)
		{
			Flow->HandleAction(EExpeditionUIAction::Depart);
			Test->TestEqual(TEXT("no modal after battle starts"), Panels().Num(), 0);
			Test->TestNull(TEXT("cannot open during combat"), UHeroProgressionWidget::Open(PC));
			Capture(TEXT("04-battle.png"));
		}
		else if (Stage >= 4 && Stage <= 7)
		{
			if (Stage == 4 && !Battle->IsPlayerTurn() && FPlatformTime::Seconds() - Last < 10) return false;
			auto* Controller = CastChecked<ABattlePlayerController>(PC);
			auto* Selection = Controller->GetSelection();
			auto* Tips = World->GetSubsystem<UDungeonTooltipService>();
			if (Battle->GetHeroes().IsEmpty() || Battle->GetObjects().IsEmpty())
			{
				Test->AddError(TEXT("Missing battle targets"));
				return true;
			}
			FCursorTarget Target;
			Target.bOnGrid = true;
			if (Stage == 4)
			{
				auto* Hero = Battle->GetHeroes()[0];
				Target.Unit = Hero;
				Target.Tile = Hero->GridPosition;
				Selection->HandleSelect(Target);
				Test->TestTrue(TEXT("Hero selected"), Selection->GetSelectedHero() == Hero);
				Selection->HandleHover(Target);
			}
			else if (Stage == 5)
			{
				Test->TestNotNull(TEXT("Hero hover"), Tips->GetPopup());
				Capture(TEXT("05-hero.png"));
			}
			else if (Stage == 6)
			{
				Target.ObjectId = Battle->GetObjects()[0].ObjectId;
				Target.Tile = Battle->GetObjects()[0].Position;
				Selection->HandleHover(Target);
				Test->TestNull(TEXT("Reset on object change"), Tips->GetPopup());
			}
			else
			{
				Test->TestNotNull(TEXT("Object hover"), Tips->GetPopup());
				Capture(TEXT("06-object.png"));
			}
		}
		else { return true; }
		++Stage; Last = FPlatformTime::Seconds(); return false;
	}
private:
	FAutomationTestBase* Test;
	int32 Stage = 0, ClosedCount = 0;
	double Last = 0;
};

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHeroProgressionVisualSmoke, "Dungeon.UI.HeroProgressionVisualSmoke",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
bool FHeroProgressionVisualSmoke::RunTest(const FString&)
{
	if (!GEngine->GameViewport || !FApp::CanEverRender()) { AddError(TEXT("Requires L_TargetProgression -game -DungeonNoSave and a rendering viewport.")); return false; }
	ADD_LATENT_AUTOMATION_COMMAND(FHeroProgressionVisualCapture(this)); return true;
}
#endif
