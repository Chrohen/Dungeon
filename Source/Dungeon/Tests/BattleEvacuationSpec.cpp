#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Battle/BattleSubsystem.h"
#include "Battle/EvacuateAction.h"
#include "Battle/InteractAction.h"
#include "Battle/MoveAction.h"
#include "Battle/UseAbilityAction.h"
#include "Components/CapsuleComponent.h"
#include "Components/Button.h"
#include "Components/TextBlock.h"
#include "Core/BattlePlayerController.h"
#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "Data/FloorDefinition.h"
#include "Data/ScenarioDefinition.h"
#include "Data/AbilityDefinition.h"
#include "Grid/DungeonGridActor.h"
#include "Input/BattleSelectionComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Save/DungeonSaveGame.h"
#include "Save/DungeonSaveStorage.h"
#include "Tests/AbilityTestHelpers.h"
#include "Tests/BattleTestHelpers.h"
#include "Units/HeroUnit.h"
#include "Units/MonsterUnit.h"
#include "Units/UnitHealthBarComponent.h"
#include "UI/BattleActionPanelWidget.h"
#include "UI/BattleResultWidget.h"

BEGIN_DEFINE_SPEC(FBattleEvacuationSpec, "Dungeon.Battle.Evacuation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
	FBattleTestWorld World;
	UBattleSubsystem* Battle = nullptr;
	UBattleSelectionComponent* Selection = nullptr;
	TStrongObjectPtr<UFloorDefinition> Floor;
	TStrongObjectPtr<UScenarioDefinition> Scenario;
	TStrongObjectPtr<UBattleEventRecorder> Recorder;
	FString Slot;
	bool Start()
	{
		FString Error;
		const bool bStarted = Battle->StartFloor(Floor.Get(), World.GetGrid(), Error);
		return TestTrue(FString::Printf(TEXT("start floor: %s"), *Error), bStarted);
	}
	AHeroUnit* Hero(int32 Index = 0) const { return Battle->GetHeroes()[Index]; }
	UEvacuateAction* Evac(AHeroUnit* Unit, EEvacuationDirection Direction, bool bConfirm = true)
	{
		UEvacuateAction* Action = NewObject<UEvacuateAction>();
		Action->Unit = Unit; Action->Direction = Direction; Action->bConfirmDirection = bConfirm;
		if (bConfirm) { Battle->BuildEvacuationConfirmation(Unit, Direction, Action->Confirmation); }
		return Action;
	}
	EBattleActionResult Move(ADungeonUnit* Unit, FIntPoint Tile)
	{
		UMoveAction* Action = NewObject<UMoveAction>(); Action->Unit = Unit; Action->Target = Tile;
		return Battle->TryExecute(Action);
	}
	EBattleActionResult Interact(AHeroUnit* Unit, int32 ObjectId = 10)
	{
		UInteractAction* Action = NewObject<UInteractAction>(); Action->Unit = Unit; Action->ObjectId = ObjectId;
		return Battle->TryExecute(Action);
	}
	EBattleActionResult Attack(AHeroUnit* Unit, FIntPoint Tile)
	{
		UUseAbilityAction* Action = NewObject<UUseAbilityAction>(); Action->Unit = Unit; Action->AbilityIndex = 0; Action->SelectedTile = Tile;
		return Battle->TryExecute(Action);
	}
	void Source()
	{
		Scenario->Type = EScenarioType::ProtectSource; Scenario->ProtectedObjectId = 12;
		FObjectiveObjectDefinition Object; Object.ObjectId = 12; Object.Type = EObjectiveObjectType::Source;
		Object.Position = FIntPoint(4, 4); Object.MaxHealth = 6; Floor->Objects.Add(Object);
	}
	void Seal()
	{
		Scenario->Type = EScenarioType::OpenPassage; Scenario->SealIds = {10, 11}; Scenario->ProtectedObjectId = 12;
		FObjectiveObjectDefinition Object; Object.ObjectId = 10; Object.Type = EObjectiveObjectType::Seal;
		Object.Position = FIntPoint(2, 2); Floor->Objects.Add(Object);
		Object.ObjectId = 11; Object.Position = FIntPoint(2, 3); Floor->Objects.Add(Object);
		Object.ObjectId = 12; Object.Type = EObjectiveObjectType::Mechanism; Object.Position = FIntPoint(4, 4); Object.MaxHealth = 6; Floor->Objects.Add(Object);
	}
	void MakeSelection()
	{
		AActor* Owner = World.GetWorld()->SpawnActor<AActor>();
		if (!Owner->HasActorBegunPlay()) { Owner->DispatchBeginPlay(); }
		Selection = NewObject<UBattleSelectionComponent>(Owner); Selection->RegisterComponent();
	}
	static FCursorTarget Tile(FIntPoint Position)
	{
		FCursorTarget Target; Target.bOnGrid = true; Target.Tile = Position; return Target;
	}
	bool Capture(UDungeonSaveGame& Save)
	{
		FString Error; const bool bOK = Battle->CaptureSave(Save, Error);
		return TestTrue(FString::Printf(TEXT("capture: %s"), *Error), bOK);
	}
END_DEFINE_SPEC(FBattleEvacuationSpec)

void FBattleEvacuationSpec::Define()
{
	BeforeEach([this]()
	{
		World.Create(); Battle = World.GetBattle(); World.SetRules(1, 0.f);
		UAbilityDefinition* Strike = World.MakeAbility({AbilityTest::MakeDamage(1)}, 1, 14, 2);
		for (FHeroPlacement& Placement : World.GetConfig()->HeroPlacements) { Placement.Hero = World.MakeHeroDefinition(6, {Strike}); }
		Scenario.Reset(NewObject<UScenarioDefinition>()); Scenario->Type = EScenarioType::Clearance;
		Floor.Reset(NewObject<UFloorDefinition>()); Floor->Battlefield = World.GetConfig(); Floor->Scenario = Scenario.Get();
		Floor->EntranceTiles = {FIntPoint(1, 2), FIntPoint(1, 3)};
		Floor->ExitTiles = {FIntPoint(2, 1), FIntPoint(3, 1)}; Floor->CacheConfig.Chance = 0.f;
		Recorder.Reset(NewObject<UBattleEventRecorder>()); Recorder->Subscribe(*Battle);
		Slot = TEXT("EvacuationTest_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
	});
	AfterEach([this]()
	{
		UGameplayStatics::DeleteGameInSlot(Slot + TEXT("_A"), 0); UGameplayStatics::DeleteGameInSlot(Slot + TEXT("_B"), 0);
		Recorder.Reset(); Floor.Reset(); Scenario.Reset(); Selection = nullptr; Battle = nullptr; World.Destroy();
	});
	It("requires a confirmation without spending or saving anything", [this]()
	{
		Source(); if (!Start()) { return; }
		Battle->ConfigureAutoSave(Slot, true);
		TestEqual("confirmation required", Battle->TryExecute(Evac(Hero(), EEvacuationDirection::Entrance, false)), EBattleActionResult::ConfirmationRequired);
		TestFalse("not spent", Hero()->TurnState.bHasActed);
		TestEqual("direction unlocked", Battle->GetEvacuationState().Direction, EEvacuationDirection::None);
		TestTrue("still occupies cell", Battle->IsUnitOnField(Hero()));
		TestFalse("no write", UGameplayStatics::DoesSaveGameExist(Slot + TEXT("_A"), 0));
		TestEqual("closed forward zone", Battle->TryExecute(Evac(Hero(1), EEvacuationDirection::Forward)), EBattleActionResult::InvalidEvacuationZone);
	});
	It("commits direction presence and flags before observers and denies nested actions", [this]()
	{
		if (!Start()) { return; }
		Battle->ConfigureAutoSave(Slot, true);
		AHeroUnit* First = Hero(); First->SetHealth(4);
		bool bObserved = false;
		Recorder->EvacuationHook = [this, First, &bObserved](AHeroUnit* Unit)
		{
			bObserved = true;
			TestTrue("same hero", Unit == First);
			TestEqual("direction committed", Battle->GetEvacuationState().Direction, EEvacuationDirection::Entrance);
			TestTrue("roster committed", Battle->GetEvacuationState().EvacuatedHeroIds.Contains(Unit->HeroId));
			TestEqual("presence committed", Unit->Presence, EHeroBattlePresence::Evacuated);
			TestTrue("flag committed", Unit->TurnState.bHasActed);
			TestFalse("grid free", Battle->GetGrid()->GetModel().IsOccupied(Unit->GridPosition));
			TestEqual("nested move denied", Move(Hero(1), FIntPoint(2, 0)), EBattleActionResult::InvalidPhase);
			const int32 Round = Battle->GetTurnNumber(); Battle->EndPlayerTurn(); TestEqual("nested end turn denied", Battle->GetTurnNumber(), Round);
		};
		TestEqual("evacuate", Battle->TryExecute(Evac(First, EEvacuationDirection::Entrance)), EBattleActionResult::Success);
		Recorder->EvacuationHook = nullptr;
		TestTrue("observer called", bObserved); TestTrue("alive", First->IsAlive()); TestEqual("HP unchanged", First->GetHealth(), 4);
		TestTrue("hidden", First->IsHidden()); TestEqual("no collision", First->Capsule->GetCollisionEnabled(), ECollisionEnabled::NoCollision);
		TestFalse("no pips", First->HealthBar->IsVisible()); TestFalse("cannot move", First->CanMove()); TestFalse("cannot act", First->CanAct());
		TestEqual("no death event", Recorder->DiedUnits.Num(), 0); TestFalse("battle continues", Battle->IsBattleOver());
		TestTrue("not simulated", Battle->MakeSimState().FindUnit(First->UnitId) == nullptr);
		TestEqual("opposite closed", Battle->TryExecute(Evac(Hero(1), EEvacuationDirection::Forward)), EBattleActionResult::InvalidEvacuationDirection);
		TestEqual("evacuated cannot move", Move(First, FIntPoint(0, 2)), EBattleActionResult::InvalidPresence);
		TestEqual("evacuated cannot cast", Attack(First, FIntPoint(0, 2)), EBattleActionResult::InvalidPresence);
		FString Error;
		TStrongObjectPtr<UDungeonSaveGame> Saved(FDungeonSaveStorage::Load(Slot, Error));
		if (TestNotNull("atomic checkpoint", Saved.Get()))
		{
			TestEqual("one write", Saved->Sequence, int64(1));
			TestEqual("saved direction", Saved->Evacuation.Direction, EEvacuationDirection::Entrance);
			TestEqual("saved presence", Saved->Units[0].Presence, EHeroBattlePresence::Evacuated);
		}
	});
	It("rejects stale first confirmation after moving or changing remaining heroes", [this]()
	{
		if (!Start()) { return; }
		TStrongObjectPtr<UEvacuateAction> Action(Evac(Hero(), EEvacuationDirection::Entrance));
		TestEqual("move within zone", Move(Hero(), FIntPoint(1, 3)), EBattleActionResult::Success);
		TestEqual("stale tile", Battle->TryExecute(Action.Get()), EBattleActionResult::InvalidConfirmation);
		TestFalse("no action spent", Hero()->TurnState.bHasActed);
		Battle->BuildEvacuationConfirmation(Hero(), EEvacuationDirection::Entrance, Action->Confirmation);
		Hero(2)->Abilities[0].Ability.Effects[0].Amount = 6;
		TestEqual("other hero dies", Attack(Hero(2), Hero(1)->GridPosition), EBattleActionResult::Success);
		TestEqual("stale roster", Battle->TryExecute(Action.Get()), EBattleActionResult::InvalidConfirmation);
		TestEqual("unlocked", Battle->GetEvacuationState().Direction, EEvacuationDirection::None);
	});
	It("allows moving into a zone without automatic evacuation and subsequent same direction exits", [this]()
	{
		if (!Start()) { return; }
		TestEqual("first", Battle->TryExecute(Evac(Hero(), EEvacuationDirection::Entrance)), EBattleActionResult::Success);
		TestEqual("move to vacated cell", Move(Hero(1), FIntPoint(1, 2)), EBattleActionResult::Success);
		TestTrue("still on field", Hero(1)->IsOnField()); TestFalse("action unused", Hero(1)->TurnState.bHasActed);
		TestEqual("no second warning", Battle->TryExecute(Evac(Hero(1), EEvacuationDirection::Entrance, false)), EBattleActionResult::Success);
		TestEqual("last moves", Move(Hero(2), FIntPoint(1, 2)), EBattleActionResult::Success);
		TestEqual("last exits", Battle->TryExecute(Evac(Hero(2), EEvacuationDirection::Entrance, false)), EBattleActionResult::Success);
		TestEqual("retreat", Battle->GetResult(), EBattleResult::Retreat); TestEqual("finished", Battle->GetCurrentPhase(), EBattlePhase::Finished);
		const int32 Round = Battle->GetTurnNumber(); Battle->EndPlayerTurn(); World.AdvanceTime(3.f);
		TestEqual("no further turns", Battle->GetTurnNumber(), Round); TestEqual("one result", Recorder->EndedResults.Num(), 1);
		TStrongObjectPtr<UDungeonSaveGame> Save(NewObject<UDungeonSaveGame>()); Capture(*Save);
	});
	It("uses one action resource for ability interaction and evacuation while movement stays independent", [this]()
	{
		Seal(); if (!Start()) { return; }
		TestEqual("interact", Interact(Hero()), EBattleActionResult::Success);
		TestFalse("movement not spent", Hero()->TurnState.bHasMoved);
		TestEqual("cast blocked", Attack(Hero(), FIntPoint(0, 2)), EBattleActionResult::AlreadyActed);
		TestEqual("evac blocked", Battle->TryExecute(Evac(Hero(), EEvacuationDirection::Entrance)), EBattleActionResult::AlreadyActed);
		TestEqual("movement after action", Move(Hero(), FIntPoint(1, 3)), EBattleActionResult::Success);
		TestEqual("cast another hero", Attack(Hero(1), FIntPoint(2, 0)), EBattleActionResult::Success);
		TestEqual("interact after ability", Interact(Hero(1)), EBattleActionResult::AlreadyActed);
	});
	It("does not spend resources for a diagonal used or missing object and ignores ability cooldowns", [this]()
	{
		Seal(); if (!Start()) { return; }
		TestEqual("diagonal", Interact(Hero(2)), EBattleActionResult::InvalidTarget);
		TestEqual("missing", Interact(Hero(), 999), EBattleActionResult::InvalidObject);
		TestFalse("still free", Hero()->TurnState.bHasActed);
		Hero()->StartCooldown(0, Battle->GetTurnNumber());
		TestEqual("cooldown does not block interaction", Interact(Hero()), EBattleActionResult::Success);
		Battle->EndPlayerTurn();
		TestEqual("used object", Interact(Hero()), EBattleActionResult::InvalidObject);
		TestFalse("used object costs nothing", Hero()->TurnState.bHasActed);
		TestEqual("cooldown does not block evacuation", Battle->TryExecute(Evac(Hero(), EEvacuationDirection::Entrance)), EBattleActionResult::Success);
	});
	It("keeps evacuated flags and cooldowns frozen across rounds", [this]()
	{
		if (!Start()) { return; }
		AHeroUnit* First = Hero(); First->StartCooldown(0, Battle->GetTurnNumber());
		Battle->TryExecute(Evac(First, EEvacuationDirection::Entrance)); Battle->EndPlayerTurn(); Battle->EndPlayerTurn();
		TestTrue("acted remains", First->TurnState.bHasActed); TestFalse("moved remains", First->TurnState.bHasMoved);
		TestEqual("CD frozen", First->GetAbilities()[0].RemainingCooldown, 2);
		TestFalse("remaining heroes reset", Hero(1)->TurnState.bHasActed);
	});
	It("finishes forward with living monsters after the last field hero dies", [this]()
	{
		Source(); if (!Start()) { return; }
		for (int32 Index = 0; Index < 5; ++Index) { Battle->EndPlayerTurn(); }
		TestEqual("forward", Battle->TryExecute(Evac(Hero(1), EEvacuationDirection::Forward)), EBattleActionResult::Success);
		TestEqual("second forward", Battle->TryExecute(Evac(Hero(2), EEvacuationDirection::Forward, false)), EBattleActionResult::Success);
		World.SpawnMonster(FIntPoint(7, 7), 10);
		Hero()->Abilities[0].Ability.Targeting.MinRange = 0;
		Hero()->Abilities[0].Ability.Area.bAffectsSource = true;
		Hero()->Abilities[0].Ability.Effects[0].Amount = 6;
		TestEqual("last hero dies in full action", Attack(Hero(), Hero()->GridPosition), EBattleActionResult::Success);
		TestTrue("end", Battle->CheckBattleEnd()); TestEqual("victory", Battle->GetResult(), EBattleResult::Victory);
		TestEqual("living monster remains", Battle->GetLivingMonsters().Num(), 1);
		TStrongObjectPtr<UDungeonSaveGame> Save(NewObject<UDungeonSaveGame>()); Capture(*Save);
	});
	It("defeats a fully dead squad even after the objective opened", [this]()
	{
		if (!Start()) { return; }
		Hero()->Abilities[0].Ability.Targeting.MinRange = 0;
		Hero()->Abilities[0].Ability.Area.bAffectsSource = true;
		Hero()->Abilities[0].Ability.Area.Type = EAreaType::Diamond;
		Hero()->Abilities[0].Ability.Area.Size = 14;
		Hero()->Abilities[0].Ability.Effects[0].Amount = 6;
		TestEqual("whole squad dies in full action", Attack(Hero(), Hero()->GridPosition), EBattleActionResult::Success);
		Battle->CheckBattleEnd(); TestEqual("defeat", Battle->GetResult(), EBattleResult::Defeat);
		TStrongObjectPtr<UDungeonSaveGame> Save(NewObject<UDungeonSaveGame>()); Capture(*Save);
	});
	It("round trips direction presence IDs HP and both flags with reused evacuated coordinates", [this]()
	{
		if (!Start()) { return; }
		const FGuid Id = Hero()->HeroId; Hero()->SetHealth(3);
		Move(Hero(), FIntPoint(1, 3)); Battle->TryExecute(Evac(Hero(), EEvacuationDirection::Entrance)); Move(Hero(1), FIntPoint(1, 3));
		TStrongObjectPtr<UDungeonSaveGame> Save(NewObject<UDungeonSaveGame>()); if (!Capture(*Save)) { return; }
		FString Error;
		if (!TestTrue("write", FDungeonSaveStorage::Save(Slot, *Save, Error))) { return; }
		Save.Reset(FDungeonSaveStorage::Load(Slot, Error)); if (!TestNotNull("load", Save.Get())) { return; }
		TestTrue("restore", Battle->RestoreSave(*Save, World.GetGrid(), Error));
		TestEqual("same ID", Hero()->HeroId, Id); TestEqual("same HP", Hero()->GetHealth(), 3);
		TestEqual("presence", Hero()->Presence, EHeroBattlePresence::Evacuated); TestTrue("moved", Hero()->TurnState.bHasMoved); TestTrue("acted", Hero()->TurnState.bHasActed);
		TestTrue("hidden", Hero()->IsHidden()); TestTrue("field cell belongs to other", Battle->IsUnitOnField(Hero(1)));
		TestEqual("locked direction", Battle->GetEvacuationState().Direction, EEvacuationDirection::Entrance);
		TestTrue("capture restored", Battle->CaptureSave(*Save, Error));
	});
	It("rejects inconsistent presence identities evacuation roster and direction", [this]()
	{
		if (!Start()) { return; }
		Battle->TryExecute(Evac(Hero(), EEvacuationDirection::Entrance));
		TStrongObjectPtr<UDungeonSaveGame> Save(NewObject<UDungeonSaveGame>()); FString Error; if (!Capture(*Save)) { return; }
		Save->Units[0].Presence = EHeroBattlePresence::OnField; TestFalse("roster mismatch", Battle->ValidateSave(*Save, Error));
		Capture(*Save); Save->Units[0].TurnState.bHasActed = false; TestFalse("no spent action", Battle->ValidateSave(*Save, Error));
		Capture(*Save); Save->Units[1].HeroId = Save->Units[0].HeroId; TestFalse("duplicate identity", Battle->ValidateSave(*Save, Error));
		Capture(*Save); Save->Evacuation.Direction = EEvacuationDirection::None; TestFalse("no direction", Battle->ValidateSave(*Save, Error));
		Capture(*Save); const FGuid Duplicate = Save->Evacuation.EvacuatedHeroIds[0]; Save->Evacuation.EvacuatedHeroIds.Add(Duplicate); TestFalse("duplicate roster", Battle->ValidateSave(*Save, Error));
	});
	It("migrates version 2 hero presence and identities without resetting flags", [this]()
	{
		if (!Start()) { return; } Hero()->MarkMoved(); Hero()->MarkActed();
		TStrongObjectPtr<UDungeonSaveGame> Save(NewObject<UDungeonSaveGame>()); if (!Capture(*Save)) { return; }
		Save->Version = 2; for (FDungeonUnitSaveState& Unit : Save->Units) { Unit.HeroId.Invalidate(); }
		FString Error; TestTrue("restore v2", Battle->RestoreSave(*Save, World.GetGrid(), Error));
		TestTrue("ID generated", Hero()->HeroId.IsValid()); TestTrue("on field", Battle->IsUnitOnField(Hero()));
		TestTrue("moved kept", Hero()->TurnState.bHasMoved); TestTrue("acted kept", Hero()->TurnState.bHasActed);
		TestTrue("upgrade", Battle->CaptureSave(*Save, Error)); TestEqual("version", Save->Version, UDungeonSaveGame::CurrentVersion);
	});
	It("cancels first confirmation without spending and never moves in evacuation mode", [this]()
	{
		if (!Start()) { return; } MakeSelection(); Selection->SelectHeroFromCard(Hero()); Selection->BeginEvacuation();
		TestEqual("mode", Selection->GetState(), ESelectionState::Evacuating);
		TestEqual("only current tile highlighted", Selection->GetCachedTargetable().Num(), 1);
		Selection->HandleConfirm(Tile(FIntPoint(1, 3))); TestEqual("did not move", Hero()->GridPosition, FIntPoint(1, 2));
		Selection->HandleConfirm(Tile(Hero()->GridPosition)); TestEqual("confirmation", Selection->GetState(), ESelectionState::ConfirmEvacuation);
		TestEqual("remaining two", Selection->GetPendingEvacuation().RemainingHeroIds.Num(), 2); TestFalse("no main reward", Selection->GetPendingEvacuation().bRetainsMainReward);
		Selection->ConfirmEvacuation(false); TestEqual("back", Selection->GetState(), ESelectionState::Evacuating);
		TestEqual("unlocked", Battle->GetEvacuationState().Direction, EEvacuationDirection::None); TestFalse("unspent", Hero()->TurnState.bHasActed);
		Selection->HandleCancel(); TestEqual("selected", Selection->GetState(), ESelectionState::HeroSelected);
		Selection->HandleCancel(); TestEqual("idle", Selection->GetState(), ESelectionState::Idle);
	});
	It("accepts confirmation through TryExecute and removes the evacuated selection", [this]()
	{
		if (!Start()) { return; } MakeSelection(); Selection->SelectHeroFromCard(Hero(1)); Selection->BeginEvacuation();
		Selection->HandleConfirm(Tile(Hero(1)->GridPosition)); TestTrue("main reward retained", Selection->GetPendingEvacuation().bRetainsMainReward);
		Selection->ConfirmEvacuation(true); TestEqual("idle", Selection->GetState(), ESelectionState::Idle); TestNull("no selection", Selection->GetSelectedHero());
		Selection->SelectHeroFromCard(Hero(1)); TestNull("cannot select evacuee", Selection->GetSelectedHero());
		Selection->SelectHeroFromCard(Hero(2)); Selection->BeginEvacuation(); Selection->HandleConfirm(Tile(Hero(2)->GridPosition));
		TestEqual("no repeated prompt", Hero(2)->Presence, EHeroBattlePresence::Evacuated);
	});
	It("interacts using highlighted adjacent objects and supports switching heroes and Esc", [this]()
	{
		Seal(); if (!Start()) { return; } MakeSelection(); Selection->SelectHeroFromCard(Hero()); Selection->BeginInteraction();
		TestEqual("interacting", Selection->GetState(), ESelectionState::Interacting); TestTrue("seal highlighted", Selection->GetCachedTargetable().Contains(FIntPoint(2, 2)));
		Selection->HandleConfirm(Tile(FIntPoint(0, 0))); TestFalse("miss free", Hero()->TurnState.bHasActed);
		Selection->SelectHeroFromCard(Hero(1)); TestEqual("other hero selected", Selection->GetState(), ESelectionState::HeroSelected);
		Selection->BeginInteraction(); Selection->HandleCancel(); TestEqual("Esc returns selected", Selection->GetState(), ESelectionState::HeroSelected);
		Selection->BeginInteraction(); Selection->HandleConfirm(Tile(FIntPoint(2, 2))); TestTrue("acted", Hero(1)->TurnState.bHasActed);
		TestEqual("selected after interaction", Selection->GetState(), ESelectionState::HeroSelected);
		Hero(1)->MarkMoved(); Selection->ClearSelection(); Selection->SelectHeroFromCard(Hero(1)); TestTrue("spent hero selectable", Selection->GetSelectedHero() == Hero(1));
	});
	It("clears pending confirmation when leaving the player turn", [this]()
	{
		if (!Start()) { return; } MakeSelection(); Selection->SelectHeroFromCard(Hero()); Selection->BeginEvacuation(); Selection->HandleConfirm(Tile(Hero()->GridPosition));
		Battle->EndPlayerTurn(); Selection->ConfirmEvacuation(true);
		TestEqual("idle next turn", Selection->GetState(), ESelectionState::Idle); TestTrue("hero stayed", Battle->IsUnitOnField(Hero()));
		TestEqual("no direction", Battle->GetEvacuationState().Direction, EEvacuationDirection::None);
	});
	It("shows native HUD actions and confirms or cancels using real buttons", [this]()
	{
		Seal(); if (!Start()) { return; }
		ABattlePlayerController* Controller = World.GetWorld()->SpawnActorDeferred<ABattlePlayerController>(ABattlePlayerController::StaticClass(), FTransform::Identity);
		TStrongObjectPtr<ULocalPlayer> Player(NewObject<ULocalPlayer>(GEngine));
		Controller->Player = Player.Get(); Player->PlayerController = Controller; Controller->SetAsLocalPlayerController();
		World.GetWorld()->AddController(Controller);
		// Run the selection component without a viewport or controller BeginPlay.
		Controller->GetSelection()->RegisterComponent(); static_cast<UActorComponent*>(Controller->GetSelection())->BeginPlay();
		Selection = Controller->GetSelection();
		TStrongObjectPtr<UBattleActionPanelWidget> Panel(CreateWidget<UBattleActionPanelWidget>(Controller));
		auto Slate = Panel->TakeWidget();
		UButton* InteractButton = Cast<UButton>(Panel->GetWidgetFromName(TEXT("InteractButton")));
		UButton* EvacuateButton = Cast<UButton>(Panel->GetWidgetFromName(TEXT("EvacuateButton")));
		UButton* AcceptButton = Cast<UButton>(Panel->GetWidgetFromName(TEXT("AcceptButton")));
		UButton* CancelButton = Cast<UButton>(Panel->GetWidgetFromName(TEXT("CancelButton")));
		UTextBlock* Warning = Cast<UTextBlock>(Panel->GetWidgetFromName(TEXT("ConfirmationText")));
		if (TestNotNull("interact button", InteractButton) && TestNotNull("evacuate button", EvacuateButton)
			&& TestNotNull("accept button", AcceptButton) && TestNotNull("cancel button", CancelButton) && TestNotNull("warning", Warning))
		{
			TestEqual("hidden without selection", Panel->GetVisibility(), ESlateVisibility::Collapsed);
			Selection->SelectHeroFromCard(Hero());
			TestTrue("interact enabled", InteractButton->GetIsEnabled()); TestTrue("evacuate enabled", EvacuateButton->GetIsEnabled());
			InteractButton->OnClicked.Broadcast(); TestEqual("interacting via button", Selection->GetState(), ESelectionState::Interacting);
			Selection->HandleCancel(); EvacuateButton->OnClicked.Broadcast(); Selection->HandleConfirm(Tile(Hero()->GridPosition));
			const FString Message = Warning->GetText().ToString();
			TestTrue("direction shown", Message.Contains(TEXT("ко входу"))); TestTrue("remaining count shown", Message.Contains(TEXT("2")));
			TestTrue("reward consequence shown", Message.Contains(TEXT("не будет получена")));
			CancelButton->OnClicked.Broadcast(); TestEqual("cancel via button", Selection->GetState(), ESelectionState::Evacuating);
			TestEqual("unlocked after cancel", Battle->GetEvacuationState().Direction, EEvacuationDirection::None);
			Selection->HandleConfirm(Tile(Hero()->GridPosition)); AcceptButton->OnClicked.Broadcast();
			TestEqual("evacuated via button", Hero()->Presence, EHeroBattlePresence::Evacuated);
			TestEqual("hidden after evacuation", Panel->GetVisibility(), ESlateVisibility::Collapsed);
		}
		Panel->ReleaseSlateResources(true); Panel.Reset();
		UClass* ResultClass = LoadClass<UBattleResultWidget>(nullptr, TEXT("/Game/UI/WBP_BattleResult.WBP_BattleResult_C"));
		if (TestNotNull("real result Blueprint", ResultClass))
		{
			TStrongObjectPtr<UBattleResultWidget> Result(CreateWidget<UBattleResultWidget>(Controller, ResultClass));
			Result->ShowResult(EBattleResult::Retreat);
			TestEqual("retreat result visible", Result->GetScreen(), EBattleResultScreen::Retreat);
			TestTrue("retreat title", CastChecked<UTextBlock>(Result->GetWidgetFromName(TEXT("TitleText")))->GetText().ToString().Contains(TEXT("Отряд отступил")));
		}
		Controller->Player = nullptr; Player->PlayerController = nullptr; World.GetWorld()->RemoveController(Controller); Controller->Destroy();
	});
	It("uses another zone tile when a monster occupies the first one", [this]()
	{
		Source(); if (!Start()) { return; }
		Battle->TryExecute(Evac(Hero(), EEvacuationDirection::Entrance)); World.SpawnMonster(FIntPoint(1, 2), 6);
		TestEqual("occupied tile", Move(Hero(1), FIntPoint(1, 2)), EBattleActionResult::Occupied);
		TestEqual("other tile reachable", Move(Hero(1), FIntPoint(1, 3)), EBattleActionResult::Success);
		TestEqual("other tile usable", Battle->TryExecute(Evac(Hero(1), EEvacuationDirection::Entrance, false)), EBattleActionResult::Success);
	});
}
#endif
