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
#include "Progression/HeroProgressionRules.h"
#include "Progression/HeroProgressionConfig.h"
#include "Data/UnitDefinition.h"
#include "Components/ScrollBox.h"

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
		else if (Stage == 1 && Step < 11)
		{
			auto* Modal = CastChecked<UHeroProgressionWidget>(Panels()[0]);
			if (Pending)
			{
				Capture(Pending);
				Pending = nullptr;
				Last = FPlatformTime::Seconds();
				return false;
			}
			const FGuid Id = Flow->GetInspectedHeroId();
			auto Run = [&](EProgressionCommand Action, FName Item = NAME_None, int32 Index = 0)
			{
				Modal->Execute(Action, Id, Item, Index);
			};
			if (Step == 0)
			{
				Original = Expedition->CaptureState();
				Run(EProgressionCommand::Loadout);
				Pending = TEXT("slots-locked.png");
			}
			else if (Step == 1)
			{
				auto State = Original;
				State.TownGold = 200;
				for (auto& Hero : State.Heroes) FHeroProgressionRules::AddExperience(Hero, 336);
				FString Error;
				if (!Test->TestTrue(TEXT("max level profile"), Expedition->RestoreState(State, Error))) return true;
				Run(EProgressionCommand::Hero);
				Pending = TEXT("maximum.png");
			}
			else if (Step == 2)
			{
				TArray<UWidget*> Widgets;
				Modal->WidgetTree->GetAllWidgets(Widgets);
				for (auto* Widget : Widgets)
					if (auto* Scroll = Cast<UScrollBox>(Widget)) Scroll->ScrollToEnd();
			}
			else if (Step == 3) Pending = TEXT("scroll.png");
			else if (Step == 4)
			{
				const auto* Config = Expedition->FindHero(Id)->Definition.LoadSynchronous()->Progression.Get();
				const auto* First = Config->Acquisitions.FindByPredicate([](const FHeroAcquisition& A){ return A.Step == 1 && !A.DirectionId.IsNone(); });
				if (!Test->TestNotNull(TEXT("first rank"), First)) return true;
				Run(EProgressionCommand::Purchase, Config->FindStep(First->DirectionId, 2)->AcquisitionId);
				Test->TestEqual(TEXT("rank skipped without expense"), Expedition->FindHero(Id)->UnspentPoints, 7);
				for (int32 Rank = 1; Rank <= 4; ++Rank)
					Run(EProgressionCommand::Purchase, Config->FindStep(First->DirectionId, Rank)->AcquisitionId);
				Test->TestEqual(TEXT("four ranks"), Expedition->FindHero(Id)->UnspentPoints, 3);
				Run(EProgressionCommand::Specialization);
				Pending = TEXT("specialization.png");
			}
			else if (Step == 5)
			{
				Run(EProgressionCommand::Loadout);
				Run(EProgressionCommand::Equip);
				Test->TestTrue(TEXT("starter removed"), Expedition->FindHero(Id)->AbilitySlots[0].IsNone());
				Pending = TEXT("empty.png");
			}
			else if (Step == 6)
			{
				const auto Learned = Expedition->FindHero(Id)->LearnedAbilities;
				if (Learned.Num() < 2) { Test->AddError(TEXT("missing second skill")); return true; }
				Run(EProgressionCommand::Equip, Learned[0].AbilityId);
				Run(EProgressionCommand::Equip, Learned[1].AbilityId, 1);
				Run(EProgressionCommand::Swap);
				Test->TestEqual(TEXT("swapped first"), Expedition->FindHero(Id)->AbilitySlots[0], Learned[1].AbilityId);
				Pending = TEXT("swapped.png");
			}
			else if (Step == 7)
			{
				Run(EProgressionCommand::Preview);
				Pending = TEXT("reset.png");
			}
			else if (Step == 8 || Step == 9)
			{
				if (!Test->TestTrue(TEXT("three heroes"), Original.Heroes.Num() >= 3)) return true;
				Modal->Execute(EProgressionCommand::Hero, Original.Heroes[Step - 7].HeroId, NAME_None, 0);
				Pending = Step == 8 ? TEXT("second.png") : TEXT("third.png");
			}
			else
			{
				FString Error;
				Test->TestTrue(TEXT("restore original town"), Expedition->RestoreState(Original, Error));
				Run(EProgressionCommand::Hero);
			}
			++Step;
			Last = FPlatformTime::Seconds();
			return false;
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
			Test->TestTrue(TEXT("town focus restored"), Flow->HasUserFocus(PC));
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
	const TCHAR* Pending = nullptr;
	FExpeditionSaveState Original;
	int32 Step = 0, Stage = 0, ClosedCount = 0;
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
