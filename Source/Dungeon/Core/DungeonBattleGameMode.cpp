#include "Core/DungeonBattleGameMode.h"
#include "Battle/BattleSubsystem.h"
#include "Core/BattleCameraPawn.h"
#include "Data/BattlefieldConfig.h"
#include "Data/FloorDefinition.h"
#include "Data/ExpeditionDefinition.h"
#include "Expedition/ExpeditionSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Grid/DungeonGridActor.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/PackageName.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Save/DungeonSaveStorage.h"
#include "Save/DungeonSaveGame.h"
#include "UI/ExpeditionFlowWidget.h"
#include "UI/HeroProgressionWidget.h"
#include "UI/UIUtils.h"

ADungeonBattleGameMode::ADungeonBattleGameMode()
{
	DefaultPawnClass = ABattleCameraPawn::StaticClass();
}

void ADungeonBattleGameMode::StartPlay()
{
	Super::StartPlay();
	ResolvePrototypeRoute();
	if (ExpeditionDefinition && !ExpeditionDefinition->Floors.IsEmpty())
	{
		if (UFloorDefinition* First = ExpeditionDefinition->Floors[0].LoadSynchronous()) { FloorDefinition = First; }
	}
	if (FParse::Param(FCommandLine::Get(), TEXT("DungeonNoSave"))) { bAutoSaveEnabled = false; bResumeSavedBattle = false; }
	if (FloorDefinition != nullptr) { BattlefieldConfig = FloorDefinition->Battlefield; }

	if (BattlefieldConfig == nullptr || GridActorClass == nullptr)
	{
		UE_LOG(LogDungeonBattle, Error, TEXT("ADungeonBattleGameMode::StartPlay: BattlefieldConfig and GridActorClass must be set. The battle is not started."));
		return;
	}

	UWorld* World = GetWorld();
	UBattleSubsystem* Battle = World != nullptr ? World->GetSubsystem<UBattleSubsystem>() : nullptr;
	if (Battle == nullptr)
	{
		UE_LOG(LogDungeonBattle, Error, TEXT("ADungeonBattleGameMode::StartPlay: UBattleSubsystem is not available. The battle is not started."));
		return;
	}

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ADungeonGridActor* Grid = World->SpawnActor<ADungeonGridActor>(GridActorClass, FTransform::Identity, SpawnParams);
	if (Grid == nullptr)
	{
		UE_LOG(LogDungeonBattle, Error, TEXT("ADungeonBattleGameMode::StartPlay: could not spawn the grid actor. The battle is not started."));
		return;
	}
	Grid->BuildFromConfig(BattlefieldConfig);
	GridActor = Grid;
	if (ExpeditionDefinition || (FloorDefinition && FloorDefinition->Profile != EDungeonDataProfile::LegacyClearance))
	{
		Battle->OnPhaseChanged.AddDynamic(this, &ADungeonBattleGameMode::HandleFlowPhase);
		Battle->OnFloorTransitionRequested.AddDynamic(this, &ADungeonBattleGameMode::HandleFlowTransition);
		if (APlayerController* PC = World->GetFirstPlayerController())
		{
			ExpeditionFlow = CreateWidget<UExpeditionFlowWidget>(PC, UExpeditionFlowWidget::StaticClass());
			ExpeditionFlow->AddToViewport(DungeonUI::ExpeditionFlowZOrder); ExpeditionFlow->SetVisibility(ESlateVisibility::Collapsed);
		}
	}

	Battle->ConfigureAutoSave(GetSaveSlot(), bAutoSaveEnabled && !GIsAutomationTesting);
	UExpeditionSubsystem* TownOperations = GetGameInstance()->GetSubsystem<UExpeditionSubsystem>();
	TownOperations->ConfigureTownSaveSlot(bAutoSaveEnabled && !GIsAutomationTesting ? GetSaveSlot() + TEXT("_Town") : FString());
	const bool bNewGameRequested = UGameplayStatics::HasOption(OptionsString, TEXT("DungeonNewGame"));
	const bool bContinueRequested = !bNewGameRequested && UGameplayStatics::HasOption(OptionsString, TEXT("DungeonContinue"));
	const bool bImplicitResume = !bNewGameRequested && bResumeSavedBattle && FDungeonSaveStorage::Exists(GetSaveSlot());
	if (ExpeditionFlow && !bNewGameRequested && !GIsAutomationTesting && FDungeonSaveStorage::Exists(GetSaveSlot() + TEXT("_Town")))
	{
		FString Error;
		UDungeonSaveGame* Town = FDungeonSaveStorage::Load(GetSaveSlot() + TEXT("_Town"), Error);
		UDungeonSaveGame* Combat = FDungeonSaveStorage::Exists(GetSaveSlot()) ? FDungeonSaveStorage::Load(GetSaveSlot(), Error) : nullptr;
		if (Town && Town->bTownOnly && (!Combat || Town->CheckpointUtcTicks > Combat->CheckpointUtcTicks))
		{
			UExpeditionSubsystem* E = GetGameInstance()->GetSubsystem<UExpeditionSubsystem>();
			if (E->RestoreState(Town->ExpeditionState, Error)) { CenterCamera(); ShowTownFlow(); return; }
		}
	}
	if (!GIsAutomationTesting && (bContinueRequested || bImplicitResume))
	{
		if (Battle->LoadBattle(Grid))
		{
			CenterCamera();
			RefreshLoadedExpeditionFlow();
			return;
		}
		// Keep a failed save until the player starts a new battle explicitly.
		Battle->ConfigureAutoSave(GetSaveSlot(), false);
		if (bContinueRequested)
		{
			FString MenuPackage = UGameplayStatics::ParseOption(OptionsString, TEXT("DungeonMenu"));
			if (MenuPackage.IsEmpty())
			{
				MenuPackage = TEXT("/Game/Maps/L_MainMenu");
			}
			if (FPackageName::DoesPackageExist(MenuPackage))
			{
				UGameplayStatics::OpenLevel(this, FName(*MenuPackage), true, TEXT("DungeonLoadFailed"));
			}
			else
			{
				UE_LOG(LogDungeonBattle, Error, TEXT("Continue failed, and the menu map is unavailable: %s"), *MenuPackage);
			}
			return;
		}
		UE_LOG(LogDungeonBattle, Warning, TEXT("The saved battle could not be loaded. Autosave is disabled until RestartBattle."));
	}
	CenterCamera();
	if (FloorDefinition != nullptr)
	{
		FString Error;
		UExpeditionSubsystem* Expedition = GetGameInstance() != nullptr ? GetGameInstance()->GetSubsystem<UExpeditionSubsystem>() : nullptr;
		if (Expedition != nullptr)
		{
			if (ExpeditionDefinition && !bNewGameRequested && Expedition->GetHeroes().IsEmpty()
				&& !FDungeonSaveStorage::Exists(GetSaveSlot()) && FDungeonSaveStorage::Exists(GetSaveSlot() + TEXT("_Town")))
			{
				if (Expedition->LoadTown(GetSaveSlot() + TEXT("_Town"), Error)) { ShowTownFlow(); return; }
				UE_LOG(LogDungeonBattle, Error, TEXT("Town load failed: %s"), *Error); return;
			}
			if (bNewGameRequested || Expedition->GetHeroes().IsEmpty())
			{
				if (!Expedition->StartNewGame(*BattlefieldConfig, Error))
				{ UE_LOG(LogDungeonBattle, Error, TEXT("StartNewGame: %s"), *Error); return; }
				if (ExpeditionFlow && bAutoSaveEnabled && !GIsAutomationTesting && !Expedition->SaveTown(GetSaveSlot() + TEXT("_Town"), Error))
				{ UE_LOG(LogDungeonBattle, Error, TEXT("Save initial town: %s"), *Error); }
			}
			if (ExpeditionFlow && Expedition->GetExpedition().Phase == EExpeditionPhase::Town)
			{ ShowTownFlow(); return; }
			if (Expedition->GetExpedition().Phase == EExpeditionPhase::Town)
			{
				TArray<FGuid> Party;
				for (const FHeroRecord& Hero : Expedition->GetHeroes()) { if (!Hero.bPermanentlyDead && Party.Num() < 3) { Party.Add(Hero.HeroId); } }
				const UExpeditionDefinition* Definition = ExpeditionDefinition != nullptr ? ExpeditionDefinition.Get() : GetDefault<UExpeditionDefinition>();
				if (!Expedition->StartExpedition(Party, *Definition, Error)) { UE_LOG(LogDungeonBattle, Error, TEXT("StartExpedition: %s"), *Error); return; }
			}
			if (!Expedition->StartFloor(*Battle, FloorDefinition, Grid, Error)) { UE_LOG(LogDungeonBattle, Error, TEXT("StartFloor: %s"), *Error); }
		}
		else if (!Battle->StartFloor(FloorDefinition, Grid, Error)) { UE_LOG(LogDungeonBattle, Error, TEXT("StartFloor: %s"), *Error); }
	}
	else { Battle->StartBattle(BattlefieldConfig, Grid); }
}

void ADungeonBattleGameMode::CenterCamera() const
{
	APlayerController* PlayerController = GetWorld() != nullptr ? GetWorld()->GetFirstPlayerController() : nullptr;
	APawn* CameraPawn = PlayerController != nullptr ? PlayerController->GetPawn() : nullptr;
	if (CameraPawn != nullptr && GridActor != nullptr)
	{
		CameraPawn->SetActorLocation(GridActor->GetGridCenter());
	}
	else
	{
		UE_LOG(LogDungeonBattle, Warning, TEXT("ADungeonBattleGameMode::StartPlay: the player has no pawn, the camera is not moved."));
	}

}

FString ADungeonBattleGameMode::GetSaveSlot() const
{
	return ResolveSaveSlot(GetWorld(), SaveSlotName);
}

FString ADungeonBattleGameMode::ResolveSaveSlot(const UWorld* World, const FString& BaseSlot)
{
	return BaseSlot.IsEmpty() ? FString()
		: BaseSlot + (World != nullptr && World->WorldType == EWorldType::PIE ? TEXT("_PIE") : TEXT(""));
}

bool ADungeonBattleGameMode::LoadSavedBattle()
{
	UBattleSubsystem* Battle = GetWorld() != nullptr ? GetWorld()->GetSubsystem<UBattleSubsystem>() : nullptr;
	if (Battle == nullptr || GridActor == nullptr)
	{
		return false;
	}
	if (!Battle->LoadBattle(GridActor))
	{
		return false;
	}
	Battle->ConfigureAutoSave(GetSaveSlot(), bAutoSaveEnabled && !GIsAutomationTesting);
	CenterCamera();
	RefreshLoadedExpeditionFlow();
	return true;
}

void ADungeonBattleGameMode::RestartBattle()
{
	UWorld* World = GetWorld();
	UBattleSubsystem* Battle = World != nullptr ? World->GetSubsystem<UBattleSubsystem>() : nullptr;
	if (Battle == nullptr || BattlefieldConfig == nullptr || GridActor == nullptr)
	{
		UE_LOG(LogDungeonBattle, Error, TEXT("ADungeonBattleGameMode::RestartBattle: there is no battle to restart (subsystem, BattlefieldConfig or GridActor is missing)."));
		return;
	}

	if (Battle->GetFloorDefinition() != nullptr)
	{
		UE_LOG(LogDungeonBattle, Warning, TEXT("RestartBattle is only available for legacy battles. Scenario results require an expedition transition."));
		return;
	}
	// Explicit legacy/debug restart.
	Battle->ConfigureAutoSave(GetSaveSlot(), bAutoSaveEnabled && !GIsAutomationTesting);
	GridActor->BuildFromConfig(BattlefieldConfig);
	Battle->StartBattle(BattlefieldConfig, GridActor);
}

void ADungeonBattleGameMode::ShowTownFlow()
{
	if (!ExpeditionFlow) { return; }
	ExpeditionFlow->ShowTown();
}
void ADungeonBattleGameMode::HandleFlowPhase(EBattlePhase OldPhase, EBattlePhase NewPhase)
{
	if (ExpeditionFlow && NewPhase == EBattlePhase::Preparation && GetWorld()->GetSubsystem<UBattleSubsystem>()->GetFloorDefinition() && GetWorld()->GetSubsystem<UBattleSubsystem>()->GetFloorDefinition()->bRequirePreparationConfirmation) { ExpeditionFlow->ShowPreparation(); }
}
void ADungeonBattleGameMode::HandleFlowTransition(EFloorTransitionRequest Destination)
{
	if (Destination == EFloorTransitionRequest::ReturnToTown) { ShowTownFlow(); }
}

void ADungeonBattleGameMode::ResolvePrototypeRoute()
{
	if (ExpeditionDefinition || !FloorDefinition || FloorDefinition->Profile != EDungeonDataProfile::ScenarioPrototype || PrototypeExpeditionDefinition.IsNull()) { return; }
	UExpeditionDefinition* Route = PrototypeExpeditionDefinition.LoadSynchronous();
	if (!Route || Route->Floors.IsEmpty() || !Route->Floors[0].LoadSynchronous())
	{ UE_LOG(LogDungeonBattle, Error, TEXT("Configured prototype expedition route is missing or empty.")); return; }
	ExpeditionDefinition = Route;
	FloorDefinition = Route->Floors[0].Get();
}

void ADungeonBattleGameMode::RefreshLoadedExpeditionFlow()
{
	if (!ExpeditionFlow) { return; }
	UHeroProgressionWidget::CloseForPlayer(ExpeditionFlow->GetOwningPlayer());
	if (ExpeditionFlow) { ExpeditionFlow->SetVisibility(ESlateVisibility::Collapsed); }
	UBattleSubsystem* B = GetWorld()->GetSubsystem<UBattleSubsystem>();
	UExpeditionSubsystem* E = B->GetExpedition();
	if (!E) { return; } // Isolated debug snapshots do not acquire persistent rewards.
	if (E->GetExpedition().Phase == EExpeditionPhase::Town) { ShowTownFlow(); return; }
	if (E->GetExpedition().Phase == EExpeditionPhase::Preparing && ExpeditionFlow) { ExpeditionFlow->ShowPreparation(); }
	if (ExpeditionDefinition && E->GetExpedition().Floors.IsEmpty())
	{
		FString Error;
		if (!E->BindMissingRoute(*ExpeditionDefinition, Error)) { UE_LOG(LogDungeonBattle, Warning, TEXT("Route binding: %s"), *Error); return; }
		if (bAutoSaveEnabled && !GIsAutomationTesting) { B->SaveBattle(); }
		// Re-read the same immutable result; this notification never commits or pays it again.
		if (B->IsBattleOver()) { B->OnBattleEnded.Broadcast(B->GetResult()); }
	}
}
