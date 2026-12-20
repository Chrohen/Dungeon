#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "UObject/UObjectIterator.h"
#include "Components/Button.h"
#include "Components/ScrollBox.h"
#include "Components/TextBlock.h"
#include "Data/UnitDefinition.h"
#include "Data/ExpeditionDefinition.h"
#include "Core/DungeonBattleGameMode.h"
#include "Blueprint/WidgetTree.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "UI/ExpeditionFlowWidget.h"
#include "UI/DungeonControls.h"
#include "UI/HeroProgressionWidget.h"
#include "UI/BattleResultWidget.h"
#include "Units/HeroUnit.h"
#include "Battle/BattleSubsystem.h"
#include "Battle/InteractAction.h"
#include "Battle/UseAbilityAction.h"
#include "Battle/EvacuateAction.h"
#include "Expedition/ExpeditionSubsystem.h"
#include "Grid/DungeonGridActor.h"
#include "Engine/GameInstance.h"
#include "Units/MonsterUnit.h"
#include "Misc/Paths.h"
#include "Misc/App.h"
#include "ShaderCompiler.h"
#include "Core/DungeonMenuPlayerController.h"
#include "UI/MainMenuWidget.h"
#include "UI/MenuSettingsWidget.h"
#include "Kismet/GameplayStatics.h"
#include "Framework/Application/SlateApplication.h"

class FMenuVisualCapture : public IAutomationLatentCommand
{
public:
	explicit FMenuVisualCapture(FAutomationTestBase* InTest) : Test(InTest) {}
	bool Update() override
	{
		if (FPlatformTime::Seconds() - Last < 0.8) { return false; }
		auto* World = GEngine->GameViewport->GetWorld();
		auto* PC = Cast<ADungeonMenuPlayerController>(World->GetFirstPlayerController());
		TArray<UUserWidget*> Found;
		UWidgetBlueprintLibrary::GetAllWidgetsOfClass(World, Found, UMainMenuWidget::StaticClass());
		if (!PC || !PC->BattleGameModeClass || Found.Num() != 1) { Test->AddError(TEXT("Requires L_MainMenu")); return true; }
		auto* Menu = CastChecked<UMainMenuWidget>(Found[0]);
		auto* Defaults = PC->BattleGameModeClass->GetDefaultObject<ADungeonBattleGameMode>();
		TGuardValue<FString> Guard(Defaults->SaveSlotName, Slot);
		auto Escape = []()
		{
			FSlateApplication::Get().ProcessKeyDownEvent(FKeyEvent(EKeys::Escape, FModifierKeysState(), 0, false, 0, 0));
		};
		auto Shot = [](const TCHAR* Name)
		{
			FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Screenshots/ExpeditionFlow") / Name, true, false);
		};
		auto* NewGame = CastChecked<UButton>(Menu->GetWidgetFromName(TEXT("NewGameButton")));
		auto* Settings = Menu->GetWidgetFromName(TEXT("SettingsButton"));
		const FString File = Slot + TEXT("_A");
		const TArray<uint8> Bytes = {1, 2, 3};
		switch (Stage++)
		{
		case 0:
			Menu->ShowMainMenu();
			Test->TestFalse(TEXT("no continue"), Menu->GetWidgetFromName(TEXT("ContinueButton"))->GetIsEnabled());
			break;
		case 1: Shot(TEXT("menu.png")); break;
		case 2: Menu->ShowSettings(); break;
		case 3:
			Test->TestTrue(TEXT("back focus"), CastChecked<UMenuSettingsWidget>(Menu->GetWidgetFromName(TEXT("SettingsPanel")))->GetWidgetFromName(TEXT("BackButton"))->HasKeyboardFocus());
			Shot(TEXT("settings.png")); break;
		case 4:
		{
			Escape();
			Test->TestTrue(TEXT("settings focus restored"), Settings->HasKeyboardFocus());
			if (!UGameplayStatics::SaveDataToSlot(Bytes, File, 0) || !PC->HasExistingSave()) { Test->AddError(TEXT("test slot unavailable")); return true; }
			Menu->RefreshMenu();
			auto* Status = CastChecked<UTextBlock>(Menu->GetWidgetFromName(TEXT("StatusText")));
			Test->TestTrue(TEXT("visible error"), Status->IsVisible() && !PC->LastMenuError.IsEmpty()
				&& Status->GetText().EqualTo(PC->LastMenuError));
			break;
		}
		case 5: Shot(TEXT("error.png")); break;
		case 6: NewGame->OnClicked.Broadcast(); break;
		case 7:
			Test->TestTrue(TEXT("cancel focus"), Menu->GetWidgetFromName(TEXT("CancelNewGameButton"))->HasKeyboardFocus());
			Shot(TEXT("confirm.png")); break;
		default:
			Escape();
			Test->TestTrue(TEXT("new game focus restored"), NewGame->HasKeyboardFocus());
			TArray<uint8> After;
			Test->TestTrue(TEXT("unchanged"), UGameplayStatics::LoadDataFromSlot(After, File, 0) && Bytes == After);
			UGameplayStatics::DeleteGameInSlot(File, 0);
			Menu->RefreshMenu();
			return true;
		}
		Last = FPlatformTime::Seconds();
		return false;
	}
private:
	FAutomationTestBase* Test;
	FString Slot = TEXT("MenuVisual_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
	double Last = 0;
	int32 Stage = 0;
};
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMenuVisualSmoke, "Dungeon.UI.MenuVisualSmoke", EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
bool FMenuVisualSmoke::RunTest(const FString& Parameters)
{
	if (!GEngine->GameViewport || !FApp::CanEverRender() || !FParse::Param(FCommandLine::Get(), TEXT("DungeonNoSave"))) { AddError(TEXT("Use -game -DungeonNoSave")); return false; }
	ADD_LATENT_AUTOMATION_COMMAND(FMenuVisualCapture(this));
	return true;
}

class FExpeditionVisualCapture : public IAutomationLatentCommand
{
public:
	explicit FExpeditionVisualCapture(FAutomationTestBase* InTest, bool bTownOnly = false) : Test(InTest), bTownCheck(bTownOnly) {}
	bool Update() override
	{
		if ((GShaderCompilingManager && GShaderCompilingManager->IsCompiling()) || FPlatformTime::Seconds() - Last < 0.9) { return false; }
		UWorld* World = GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
		if (!World) { Test->AddError(TEXT("No viewport world")); return true; }
		UExpeditionFlowWidget* Panel = nullptr;
		for (TObjectIterator<UExpeditionFlowWidget> It; It; ++It) { if (It->GetWorld() == World) { Panel = *It; break; } }
		if (!Panel) { Test->AddError(TEXT("Open L_TEST_ExpeditionRoute for this opt-in check.")); return true; }
		UBattleSubsystem* Battle = World->GetSubsystem<UBattleSubsystem>();
		UExpeditionSubsystem* Expedition = World->GetGameInstance()->GetSubsystem<UExpeditionSubsystem>();
		auto Click = [&](EExpeditionUIAction Action, FGuid Id = FGuid(), UUnitDefinition* Class = nullptr)
		{
			TArray<UWidget*> Widgets; Panel->WidgetTree->GetAllWidgets(Widgets);
			for (UWidget* Widget : Widgets)
			{
				UExpeditionChoiceButton* Button = Cast<UExpeditionChoiceButton>(Widget);
				if (Button && Button->Action == Action && (!Id.IsValid() || Button->HeroId == Id) && (!Class || Button->HireClass == Class))
				{
					if (!Test->TestTrue(TEXT("town button enabled"), Button->GetIsEnabled())) { return false; }
					auto* Host = CastChecked<UDungeonButtonHost>(Button->GetParent());
					Button->OnClicked.Broadcast();
					Test->TestFalse(TEXT("Command completed"), Host->bBusy);
					return true;
				}
			}
			Test->AddError(TEXT("Town action button missing")); return false;
		};
		auto CheckOffers = [&](const FString& Reason)
		{
			TArray<UWidget*> Widgets;
			Panel->WidgetTree->GetAllWidgets(Widgets);
			int32 Disabled = 0;
			bool bFound = false;
			for (UWidget* Widget : Widgets)
			{
				auto* Offer = Cast<UExpeditionChoiceButton>(Widget);
				if (Offer && Offer->Action == EExpeditionUIAction::Hire && !Offer->GetIsEnabled()) { ++Disabled; }
				auto* Label = Cast<UTextBlock>(Widget);
				if (Label && Label->GetText().ToString() == Reason) { bFound = true; }
			}
			Test->TestEqual(TEXT("All offers disabled"), Disabled, 3);
			Test->TestTrue(Reason, bFound);
		};
		if (Stage == -6)
		{
			Initial = Expedition->CaptureState();
			if (bTownCheck)
			{
				auto* GM = World->GetAuthGameMode<ADungeonBattleGameMode>();
				if (!GM || Initial.SelectedHeroIds.Num() != 3 || Initial.HireCatalog.Num() != 3) { Test->AddError(TEXT("Expected fresh target town")); return true; }
				{
					TGuardValue<TObjectPtr<UExpeditionDefinition>> Guard(GM->ExpeditionDefinition, nullptr);
					Panel->ShowTown();
					Test->TestFalse(TEXT("Missing route disables departure"), Panel->GetWidgetFromName(TEXT("FlowConfirmButton"))->GetIsEnabled());
				}
				Panel->ShowTown();
				CheckOffers(TEXT("Недостаточно золота"));
			}
			Test->TestFalse(TEXT("no initial inspection"), Panel->GetInspectedHeroId().IsValid());
			FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Screenshots/ExpeditionFlow/00-town-unselected.png"), true, false);
		}
		else if (Stage == -5)
		{
			if (!Click(EExpeditionUIAction::Inspect, Initial.SelectedHeroIds[0])) { return true; }
			Test->TestTrue(TEXT("inspection never changes party"), Expedition->CaptureState().SelectedHeroIds == Initial.SelectedHeroIds);
			FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Screenshots/ExpeditionFlow/00-town-selected.png"), true, false);
		}
		else if (Stage == -4)
		{
			for (const FGuid& Id : Initial.SelectedHeroIds)
			{
				if (!Click(EExpeditionUIAction::Inspect, Id) || !Click(EExpeditionUIAction::Move)) { return true; }
			}
			Test->TestTrue(TEXT("empty assembly allowed"), Expedition->CaptureState().SelectedHeroIds.IsEmpty());
			Test->TestFalse(TEXT("empty departure disabled"), Panel->GetWidgetFromName(TEXT("FlowConfirmButton"))->GetIsEnabled());
			if (!Click(EExpeditionUIAction::Move) || !Click(EExpeditionUIAction::Depart)) { return true; }
			Test->TestEqual(TEXT("confirmation does not start"), Expedition->GetExpedition().Phase, EExpeditionPhase::Town);
			FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Screenshots/ExpeditionFlow/00-incomplete-confirmation.png"), true, false);
		}
		else if (Stage == -3)
		{
			if (!Click(EExpeditionUIAction::CancelDeparture)) { return true; }
			Test->TestEqual(TEXT("cancel never starts expedition"), Expedition->GetExpedition().Phase, EExpeditionPhase::Town);
			FString Error;
			for (const auto& Class : Initial.HireCatalog)
			{
				FExpeditionSaveState Setup = Initial; Setup.TownGold = 200;
				Expedition->RestoreState(Setup, Error); Panel->ShowTown();
				// Simulate a stale offer after the view was built. The subsystem must reject it.
				TArray<UWidget*> Widgets;
				Panel->WidgetTree->GetAllWidgets(Widgets);
				bool bCheckedOffer = false;
				for (UWidget* Widget : Widgets)
				{
					auto* Offer = Cast<UExpeditionChoiceButton>(Widget);
					if (!Offer || Offer->Action != EExpeditionUIAction::Hire || !Offer->GetIsEnabled()) continue;
					auto* Host = CastChecked<UDungeonButtonHost>(Offer->GetParent());
					Host->bBusy = true;
					Offer->OnClicked.Broadcast();
					Test->TestEqual(TEXT("Busy suppresses hire"), Expedition->GetTownGold(), int64(200));
					Host->bBusy = false;
					Offer->HireClass = nullptr;
					Offer->OnClicked.Broadcast();
					Test->TestFalse(TEXT("Rejected hire clears Busy"), Host->bBusy);
					Test->TestEqual(TEXT("Rejected hire is free"), Expedition->GetTownGold(), int64(200));
					bCheckedOffer = true;
					break;
				}
				Test->TestTrue(TEXT("Found enabled offer"), bCheckedOffer);
				Panel->SetVisibility(ESlateVisibility::Collapsed);
				Panel->ShowTown();
				if (!Click(EExpeditionUIAction::Hire, FGuid(), Class.LoadSynchronous())) { return true; }
				Test->TestEqual(TEXT("hire paid once"), Expedition->GetTownGold(), int64(100));
				Test->TestEqual(TEXT("one hire used"), Expedition->CaptureState().HiresThisVisit, 1);
				Test->TestTrue(TEXT("new hero inspected in reserve"), Expedition->GetReserveIds().Contains(Panel->GetInspectedHeroId()));
				Test->TestTrue(TEXT("hire preserves party"), Expedition->CaptureState().SelectedHeroIds == Initial.SelectedHeroIds);
			}
			if (bTownCheck)
			{
				auto Wounded = Expedition->CaptureState();
				--Wounded.Heroes[0].Health;
				Test->TestTrue(TEXT("Wounded fixture"), Expedition->RestoreState(Wounded, Error));
				Panel->ShowTown();
				const FString Slot = TEXT("UI6_") + FGuid::NewGuid().ToString();
				const auto Reserve = Expedition->GetReserveIds();
				auto Verify = [&]()
				{
					const auto Current = Expedition->CaptureState();
					Test->TestTrue(TEXT("Town unchanged"), Current.SelectedHeroIds == Wounded.SelectedHeroIds
						&& Expedition->GetReserveIds() == Reserve && Current.TownGold == Wounded.TownGold
						&& Current.HiresThisVisit == 1 && Current.TownVisitId == Wounded.TownVisitId
						&& Current.Heroes[0].Health == Wounded.Heroes[0].Health);
				};
				Verify();
				Test->TestTrue(TEXT("Save town"), Expedition->SaveTown(Slot, Error));
				Panel->SetVisibility(ESlateVisibility::Collapsed);
				Panel->ShowTown();
				Verify();
				Test->TestTrue(TEXT("Replace town"), Expedition->RestoreState(Initial, Error));
				Test->TestTrue(TEXT("Load town"), Expedition->LoadTown(Slot, Error));
				Panel->ShowTown();
				Verify();
			}
			FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Screenshots/ExpeditionFlow/00-hired-reserve.png"), true, false);
		}
		else if (Stage == -2)
		{
			FString Error; FExpeditionSaveState Empty = Initial;
			if (bTownCheck)
			{
				auto Full = Initial;
				Full.TownGold = 200;
				for (auto Hero : Initial.Heroes) { Hero.HeroId = FGuid::NewGuid(); Full.Heroes.Add(Hero); }
				Test->TestTrue(TEXT("Six living heroes"), Expedition->RestoreState(Full, Error));
				Panel->ShowTown();
				CheckOffers(TEXT("Список героев заполнен"));
			}
			Empty.Heroes.Reset(); Empty.SelectedHeroIds.Reset();
			Test->TestTrue(TEXT("empty roster state"), Expedition->RestoreState(Empty, Error)); Panel->ShowTown();
			Test->TestFalse(TEXT("no heroes cannot depart"), Panel->GetWidgetFromName(TEXT("FlowConfirmButton"))->GetIsEnabled());
			FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Screenshots/ExpeditionFlow/00-empty-roster.png"), true, false);
		}
		else if (Stage == -1)
		{
			// The test deliberately starts from no living heroes: two free hires remain separate from party selection.
			if (!Click(EExpeditionUIAction::Hire) || !Click(EExpeditionUIAction::Hire, FGuid(), bTownCheck ? Initial.HireCatalog.Last().LoadSynchronous() : nullptr)) { return true; }
			Test->TestEqual(TEXT("two free hires"), Expedition->CaptureState().HiresThisVisit, 2);
			Test->TestEqual(TEXT("no gold charged"), Expedition->GetTownGold(), int64(0));
			if (bTownCheck)
			{
				CheckOffers(TEXT("Лимит найма исчерпан"));
				for (const auto& Id : Expedition->GetReserveIds())
				{
					if (!Click(EExpeditionUIAction::Inspect, Id) || !Click(EExpeditionUIAction::Move)) { return true; }
				}
				Test->TestTrue(TEXT("Two heroes without reserves"), Expedition->GetReserveIds().IsEmpty() && Expedition->GetVacantPartySlots() == 1);
			}
			else
			{
				if (bReserve)
				{
					auto Extra = Initial.Heroes[0];
					Extra.HeroId = FGuid::NewGuid();
					Initial.Heroes.Add(Extra);
				}
				FString Error;
				if (!Test->TestTrue(TEXT("restore party"), Expedition->RestoreState(Initial, Error))) { return true; }
				Panel->ShowTown();
			}
		}
		else if (Stage == 0)
		{
			Test->TestEqual(TEXT("town before battle"), Battle->GetCurrentPhase(), EBattlePhase::None);
			FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Screenshots/ExpeditionFlow/01-town.png"), true, false);
		}
		else if (Stage == 1)
		{
			CastChecked<UButton>(Panel->GetWidgetFromName(TEXT("FlowConfirmButton")))->OnClicked.Broadcast();
			Test->TestEqual(TEXT("explicit preparation"), Battle->GetCurrentPhase(), EBattlePhase::Preparation);
			Test->TestEqual(TEXT("preparation button caption"), CastChecked<UTextBlock>(CastChecked<UButton>(Panel->GetWidgetFromName(TEXT("FlowConfirmButton")))->GetContent())->GetText().ToString(), FString(TEXT("Начать бой")));
		}
		else if (Stage == 2) { FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Screenshots/ExpeditionFlow/02-preparation.png"), true, false); }
		else if (Stage == 3 && bTownCheck) { return true; }
		else if (Stage == 3) { CastChecked<UButton>(Panel->GetWidgetFromName(TEXT("FlowConfirmButton")))->OnClicked.Broadcast(); }
		else if (Stage == 4)
		{
			if (!Battle->IsPlayerTurn()) { if (++Waits < 100) { return false; } Test->AddError(TEXT("Player turn did not start")); return true; }
			FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Screenshots/ExpeditionFlow/03-battle.png"), true, false);
		}
		else if (Stage == 5 && FParse::Param(FCommandLine::Get(), TEXT("UIRetreat")))
		{
			for (AHeroUnit* Hero : Battle->GetHeroes())
			{
				Battle->MoveUnitInternal(Hero, Battle->GetEvacuationState().EntranceTiles[0]);
				auto* Exit = NewObject<UEvacuateAction>();
				Exit->Unit = Hero;
				Exit->Direction = EEvacuationDirection::Entrance;
				Exit->bConfirmDirection = true;
				Battle->BuildEvacuationConfirmation(Hero, Exit->Direction, Exit->Confirmation);
				Test->TestEqual(TEXT("entrance"), Battle->TryExecute(Exit), EBattleActionResult::Success);
			}
			Test->TestEqual(TEXT("retreat"), Battle->GetResult(), EBattleResult::Retreat);
			Stage = 12;
		}
		else if (Stage == 5)
		{
			// Only the visual fixture is repositioned. Real interaction/evacuation/result buttons are exercised.
			for (AMonsterUnit* Monster : Battle->GetLivingMonsters())
			{
				if (bReserve) { break; }
				AHeroUnit* Attacker = Battle->GetHeroes()[0];
				for (const FIntPoint Offset : {FIntPoint(1,0), FIntPoint(-1,0), FIntPoint(0,1), FIntPoint(0,-1)})
				{ if (Battle->MoveUnitInternal(Attacker, Monster->GridPosition + Offset)) { break; } }
				UUseAbilityAction* Hit = NewObject<UUseAbilityAction>(); Hit->Unit = Attacker; Hit->AbilityIndex = 0; Hit->SelectedTile = Monster->GridPosition;
				Test->TestEqual(TEXT("defeat test minion"), Battle->TryExecute(Hit), EBattleActionResult::Success);
				Battle->EndPlayerTurn();
			}
			const TArray<int32> Seals = Battle->GetScenario().SealIds;
			int32 Index = 0;
			for (int32 Id : Seals)
			{
				AHeroUnit* Hero = Battle->GetHeroes()[Index++];
				const FIntPoint Position = Battle->FindObjectById(Id)->Position;
				bool Placed = false;
				for (const FIntPoint Offset : {FIntPoint(1,0), FIntPoint(-1,0), FIntPoint(0,1), FIntPoint(0,-1)})
				{ if (Battle->MoveUnitInternal(Hero, Position + Offset)) { Placed = true; break; } }
				if (!Placed) { Test->AddError(TEXT("Cannot approach the test seal")); return true; }
				UInteractAction* Action = NewObject<UInteractAction>(); Action->Unit = Hero; Action->ObjectId = Id;
				Test->TestEqual(TEXT("activate seal"), Battle->TryExecute(Action), EBattleActionResult::Success);
			}
		}
		else if (Stage == 6 && !bEvacuated)
		{
			// Living monsters finish their turns asynchronously.
			if (!Battle->IsPlayerTurn())
			{
				if (++Waits < 100) { return false; }
				Test->AddError(TEXT("Player turn did not resume after seal activation"));
				return true;
			}
			if (RoundsAfterSeals < 3)
			{
				++RoundsAfterSeals;
				Battle->EndPlayerTurn();
				Last = FPlatformTime::Seconds();
				return false;
			}
			for (AHeroUnit* Hero : Battle->GetHeroes())
			{
				if (bReserve && Hero == Battle->GetHeroes().Last())
				{
					Hero->SetHealth(0);
					Hero->MarkDead();
					Battle->OnUnitChanged.Broadcast(Hero);
					Battle->CheckBattleEnd();
					continue;
				}
				Battle->MoveUnitInternal(Hero, Battle->GetEvacuationState().ExitTiles[0]);
				UEvacuateAction* Exit = NewObject<UEvacuateAction>(); Exit->Unit = Hero; Exit->Direction = EEvacuationDirection::Forward;
				Exit->bConfirmDirection = true; Battle->BuildEvacuationConfirmation(Hero, Exit->Direction, Exit->Confirmation);
				Test->TestEqual(TEXT("forward exit"), Battle->TryExecute(Exit), EBattleActionResult::Success);
			}
			if (!Test->TestEqual(TEXT("victory"), Battle->GetResult(), EBattleResult::Victory)) { return true; }
			bEvacuated = true;
			Last = FPlatformTime::Seconds();
			return false;
		}
		else if (Stage == 6) { FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Screenshots/ExpeditionFlow/04-victory.png"), true, false); }
		else if (Stage == 7 || Stage == 9 || Stage == 14)
		{
			UBattleResultWidget* Result = nullptr;
			for (TObjectIterator<UBattleResultWidget> It; It; ++It) { if (It->GetWorld() == World) { Result = *It; break; } }
			if (!Result) { Test->AddError(TEXT("No mandatory result widget")); return true; }
			if (bReserve && (Stage == 7 || Stage == 14))
			{
				Test->TestEqual(TEXT("reserve stays in town"), Expedition->GetReserveIds().Num(), 1);
				if (Stage == 7)
				{
					const auto* Snapshot = Battle->GetFloorResult();
					if (!Test->TestNotNull(TEXT("committed victory"), Snapshot)) { return true; }
					Test->TestEqual(TEXT("one loss"), Snapshot->GetFallenHeroIds().Num(), 1);
					Test->TestFalse(TEXT("victory with living enemies"), Battle->GetLivingMonsters().IsEmpty());
				}
				auto* Scroll = CastChecked<UScrollBox>(Result->GetWidgetFromName(TEXT("RewardsText"))->GetParent());
				auto* Primary = Result->GetWidgetFromName(TEXT("PrimaryButton"));
				if (!bScrolled)
				{
					ButtonPosition = FVector2D(Primary->GetCachedGeometry().GetAbsolutePosition());
					Scroll->ScrollToEnd();
					Last = FPlatformTime::Seconds();
					bScrolled = true;
					return false;
				}
				Test->TestTrue(TEXT("long report scrolls"), Scroll->GetScrollOffset() > 0);
				Test->TestTrue(TEXT("pinned action"), ButtonPosition.Equals(FVector2D(Primary->GetCachedGeometry().GetAbsolutePosition())));
				if (!bCaptured)
				{
					FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / (Stage == 7 ?
						TEXT("Screenshots/ExpeditionFlow/victory-end.png") : TEXT("Screenshots/ExpeditionFlow/defeat-end.png")), true, false);
					Last = FPlatformTime::Seconds();
					bCaptured = true;
					return false;
				}
				bScrolled = bCaptured = false;
			}
			auto ProgressionPanels = [&]()
			{
				TArray<UUserWidget*> Found;
				UWidgetBlueprintLibrary::GetAllWidgetsOfClass(World, Found, UHeroProgressionWidget::StaticClass());
				return Found;
			};
			if (Stage == 7 || Stage == 9)
			{
				UButton* Progression = CastChecked<UButton>(Result->GetWidgetFromName(TEXT("ProgressionButton")));
				Test->TestTrue(TEXT("successful result allows progression"), Progression->IsVisible());
				Progression->OnClicked.Broadcast(); Progression->OnClicked.Broadcast();
				if (!Test->TestEqual(TEXT("result progression cannot stack"), ProgressionPanels().Num(), 1)) { return true; }
				if (Stage == 7)
				{
					CastChecked<UHeroProgressionWidget>(ProgressionPanels()[0])->Execute(EProgressionCommand::Close, FGuid(), NAME_None, 0);
					Test->TestEqual(TEXT("result progression closes"), ProgressionPanels().Num(), 0);
				}
			}
			else { Test->TestNull(TEXT("defeat cannot open progression"), UHeroProgressionWidget::Open(World->GetFirstPlayerController())); }
			UButton* Button = CastChecked<UButton>(Result->GetWidgetFromName(TEXT("PrimaryButton")));
			if (!Test->TestTrue(TEXT("transition button enabled"), Button->GetIsEnabled())) { return true; }
			Button->OnClicked.Broadcast();
			if (Stage == 7) { Test->TestEqual(TEXT("result reviewed"), Battle->GetFloorPhase(), EFloorPhase::Transition); }
			if (Stage == 9)
			{
				Test->TestEqual(TEXT("next floor dismisses result progression"), ProgressionPanels().Num(), 0);
				Test->TestEqual(TEXT("next floor via button"), World->GetGameInstance()->GetSubsystem<UExpeditionSubsystem>()->GetExpedition().Depth, 2);
				Test->TestEqual(TEXT("second preparation"), Battle->GetCurrentPhase(), EBattlePhase::Preparation);
				Test->TestTrue(TEXT("preparation visible"), Panel->IsVisible());
			}
			if (Stage == 14) { Test->TestTrue(TEXT("town visible"), Panel->IsVisible()); Test->TestEqual(TEXT("town phase"), World->GetGameInstance()->GetSubsystem<UExpeditionSubsystem>()->GetExpedition().Phase, EExpeditionPhase::Town); }
		}
		else if (Stage == 8) { FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Screenshots/ExpeditionFlow/05-transition.png"), true, false); }
		else if (Stage == 10) { FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Screenshots/ExpeditionFlow/06-next-floor.png"), true, false); }
		else if (Stage == 11) { CastChecked<UButton>(Panel->GetWidgetFromName(TEXT("FlowConfirmButton")))->OnClicked.Broadcast(); }
		else if (Stage == 12)
		{
			if (!Battle->IsPlayerTurn()) { if (++Waits < 100) { return false; } Test->AddError(TEXT("Second player turn did not start")); return true; }
			for (AHeroUnit* Hero : Battle->GetHeroes()) { Hero->SetHealth(0); Hero->MarkDead(); Battle->OnUnitChanged.Broadcast(Hero); }
			Battle->CheckBattleEnd();
			Test->TestEqual(TEXT("mandatory defeat"), Battle->GetCurrentPhase(), EBattlePhase::Finished);
		}
		else if (Stage == 13) { FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / (Battle->GetResult() == EBattleResult::Retreat ? TEXT("Screenshots/ExpeditionFlow/07-retreat.png") : TEXT("Screenshots/ExpeditionFlow/07-defeat.png")), true, false); }
		else if (Stage == 15) { FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Screenshots/ExpeditionFlow/08-town.png"), true, false); }
		else { return true; }
		++Stage; Last = FPlatformTime::Seconds(); return false;
	}
private:
	FAutomationTestBase* Test;
	bool bTownCheck;
	const bool bReserve = FParse::Param(FCommandLine::Get(), TEXT("UIReserve"));
	bool bScrolled = false, bCaptured = false;
	bool bEvacuated = false;
	int32 RoundsAfterSeals = 0;
	FVector2D ButtonPosition = FVector2D::ZeroVector;
	FExpeditionSaveState Initial;
	int32 Stage = -6, Waits = 0;
	double Last = 0;
};
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FExpeditionVisualSmoke, "Dungeon.UI.ExpeditionVisualSmoke", EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
bool FExpeditionVisualSmoke::RunTest(const FString& Parameters)
{
	if (!GEngine->GameViewport || !FApp::CanEverRender()) { AddError(TEXT("Requires L_TEST_ExpeditionRoute -game -DungeonNoSave and a rendering viewport.")); return false; }
	ADD_LATENT_AUTOMATION_COMMAND(FExpeditionVisualCapture(this)); return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTownVisualSmoke, "Dungeon.UI.TownVisualSmoke", EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
bool FTownVisualSmoke::RunTest(const FString& Parameters)
{
	if (!GEngine->GameViewport || !FApp::CanEverRender() || !FParse::Param(FCommandLine::Get(), TEXT("DungeonNoSave")))
	{
		AddError(TEXT("Requires L_TargetProgression -game -DungeonNoSave with rendering."));
		return false;
	}
	ADD_LATENT_AUTOMATION_COMMAND(FExpeditionVisualCapture(this, true)); return true;
}
#endif
