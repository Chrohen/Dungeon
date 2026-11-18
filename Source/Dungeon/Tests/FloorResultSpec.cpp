#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Battle/BattleSubsystem.h"
#include "Battle/EvacuateAction.h"
#include "Battle/InteractAction.h"
#include "Battle/MoveAction.h"
#include "Battle/UseAbilityAction.h"
#include "Components/Button.h"
#include "Components/TextBlock.h"
#include "Core/BattlePlayerController.h"
#include "Data/AbilityDefinition.h"
#include "Data/BattlefieldConfig.h"
#include "Data/FloorDefinition.h"
#include "Data/MonsterDefinition.h"
#include "Data/ScenarioDefinition.h"
#include "Data/UnitDefinition.h"
#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "Grid/DungeonGridActor.h"
#include "Kismet/GameplayStatics.h"
#include "Save/DungeonSaveGame.h"
#include "Save/DungeonSaveStorage.h"
#include "Tests/AbilityTestHelpers.h"
#include "Tests/BattleTestHelpers.h"
#include "UI/BattleResultWidget.h"
#include "Units/HeroUnit.h"
#include "Units/MonsterUnit.h"

BEGIN_DEFINE_SPEC(FFloorResultSpec, "Dungeon.Battle.FloorResult",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
	FBattleTestWorld World;
	UBattleSubsystem* Battle = nullptr;
	TStrongObjectPtr<UFloorDefinition> Floor;
	TStrongObjectPtr<UScenarioDefinition> Scenario;
	TStrongObjectPtr<UBattleEventRecorder> Recorder;
	FString Slot;
	AHeroUnit* Hero(int32 Index = 0) const { return Battle->GetHeroes()[Index]; }
	bool Start()
	{
		FString Error;
		const bool bOK = Battle->StartFloor(Floor.Get(), World.GetGrid(), Error);
		return TestTrue(FString::Printf(TEXT("start: %s"), *Error), bOK);
	}
	EBattleActionResult Attack(AHeroUnit* Source, FIntPoint Tile)
	{
		UUseAbilityAction* Action = NewObject<UUseAbilityAction>(); Action->Unit = Source; Action->AbilityIndex = 0; Action->SelectedTile = Tile;
		return Battle->TryExecute(Action);
	}
	EBattleActionResult Move(AHeroUnit* Unit, FIntPoint Tile)
	{
		UMoveAction* Action = NewObject<UMoveAction>(); Action->Unit = Unit; Action->Target = Tile; return Battle->TryExecute(Action);
	}
	EBattleActionResult Exit(AHeroUnit* Unit, EEvacuationDirection Direction)
	{
		UEvacuateAction* Action = NewObject<UEvacuateAction>(); Action->Unit = Unit; Action->Direction = Direction;
		Action->bConfirmDirection = true; Battle->BuildEvacuationConfirmation(Unit, Direction, Action->Confirmation);
		return Battle->TryExecute(Action);
	}
	void CompleteSource() { for (int32 Index = 0; Index < 5; ++Index) { Battle->EndPlayerTurn(); } }
	bool FinishRetreat()
	{
		return Exit(Hero(), EEvacuationDirection::Entrance) == EBattleActionResult::Success
			&& Move(Hero(1), FIntPoint(1, 2)) == EBattleActionResult::Success && Exit(Hero(1), EEvacuationDirection::Entrance) == EBattleActionResult::Success
			&& Move(Hero(2), FIntPoint(1, 2)) == EBattleActionResult::Success && Exit(Hero(2), EEvacuationDirection::Entrance) == EBattleActionResult::Success;
	}
	bool FinishVictory()
	{
		CompleteSource();
		return Exit(Hero(1), EEvacuationDirection::Forward) == EBattleActionResult::Success && Exit(Hero(2), EEvacuationDirection::Forward) == EBattleActionResult::Success
			&& Move(Hero(), FIntPoint(2, 1)) == EBattleActionResult::Success && Exit(Hero(), EEvacuationDirection::Forward) == EBattleActionResult::Success;
	}
	bool Capture(UDungeonSaveGame& Save)
	{
		FString Error; const bool bOK = Battle->CaptureSave(Save, Error); return TestTrue(FString::Printf(TEXT("capture: %s"), *Error), bOK);
	}
	void SetIntent(AMonsterUnit* Unit, FIntPoint Target, int32 Order)
	{
		FMonsterIntent Intent; Intent.bActive = true; Intent.AbilityIndex = 0; Intent.SelectedOffset = Target - Unit->GridPosition; Intent.Order = Order;
		Unit->SetIntent(Intent);
	}
END_DEFINE_SPEC(FFloorResultSpec)

void FFloorResultSpec::Define()
{
	BeforeEach([this]()
	{
		World.Create(); Battle = World.GetBattle(); World.SetRules(1, 0.f);
		UAbilityDefinition* Strike = World.MakeAbility({AbilityTest::MakeDamage(99, EAreaPart::All, ETargetFilter::UnitsAndDestructibleObjects)}, 0, 14);
		int32 Index = 0;
		for (FHeroPlacement& Placement : World.GetConfig()->HeroPlacements)
		{
			Placement.Hero = World.MakeHeroDefinition(6, {Strike}); Placement.Name = FText::FromString(FString::Printf(TEXT("Hero%d"), Index++));
		}
		Scenario.Reset(NewObject<UScenarioDefinition>()); Scenario->Type = EScenarioType::ProtectSource; Scenario->ProtectedObjectId = 12;
		Scenario->MainObjective = FText::FromString(TEXT("Protect the source"));
		Floor.Reset(NewObject<UFloorDefinition>()); Floor->Profile = EDungeonDataProfile::TargetProgression;
		Floor->Battlefield = World.GetConfig(); Floor->Scenario = Scenario.Get(); Floor->MainRewardGold = 20;
		Floor->EntranceTiles = {FIntPoint(1, 2), FIntPoint(1, 3)}; Floor->ExitTiles = {FIntPoint(2, 1), FIntPoint(3, 1)}; Floor->CacheConfig.Chance = 0.f;
		FObjectiveObjectDefinition Source; Source.ObjectId = 12; Source.Type = EObjectiveObjectType::Source; Source.Position = FIntPoint(4, 4); Source.MaxHealth = 6; Floor->Objects.Add(Source);
		Recorder.Reset(NewObject<UBattleEventRecorder>()); Recorder->Subscribe(*Battle);
		Slot = TEXT("FloorResult_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
	});
	AfterEach([this]()
	{
		UGameplayStatics::DeleteGameInSlot(Slot + TEXT("_A"), 0); UGameplayStatics::DeleteGameInSlot(Slot + TEXT("_B"), 0);
		Recorder.Reset(); Floor.Reset(); Scenario.Reset(); Battle = nullptr; World.Destroy();
	});
	for (EDungeonDataProfile Profile : {EDungeonDataProfile::ScenarioPrototype, EDungeonDataProfile::TargetProgression})
	{
		It(FString::Printf(TEXT("does not finish a target profile %d for empty monsters completed or failed objectives"), int32(Profile)), [this, Profile]()
		{
			Floor->Profile = Profile; if (!Start()) { return; }
			TestFalse("empty monsters does not finish", Battle->IsBattleOver()); TestNull("no result in battle", Battle->GetFloorResult());
			CompleteSource(); TestTrue("exit open", Battle->GetScenario().bForwardExitOpen); TestFalse("completed does not finish", Battle->IsBattleOver());
			FString Error; TestTrue("new floor", Battle->StartFloor(Floor.Get(), World.GetGrid(), Error));
			Attack(Hero(), FIntPoint(4, 4)); TestEqual("failed", Battle->GetScenario().State, EObjectiveState::Failed); TestFalse("failed does not finish", Battle->IsBattleOver());
			TestFalse("no leaving field heroes by button", Battle->RequestFloorTransition(EFloorTransitionRequest::ReturnToTown));
			TestTrue("entrance still usable", Exit(Hero(1), EEvacuationDirection::Entrance) == EBattleActionResult::InvalidEvacuationZone);
		});
	}
	It("freezes victory with losses living monsters and unallocated XP before notifications", [this]()
	{
		if (!Start()) { return; } CompleteSource();
		AMonsterUnit* Dead = World.SpawnMonster(FIntPoint(7, 7), 1, nullptr, 3);
		Attack(Hero(2), Dead->GridPosition); const FGuid Fallen = Hero(2)->HeroId;
		TestEqual("pool earned", Battle->GetFloorExperienceSixths(), int64(18)); TestEqual("no killer payout", Hero(2)->Experience, 0);
		Attack(Hero(), Hero(2)->GridPosition); World.SpawnMonster(FIntPoint(7, 6), 6);
		TestEqual("first exits", Exit(Hero(1), EEvacuationDirection::Forward), EBattleActionResult::Success); Battle->EndPlayerTurn();
		bool bSawFinished = false; bool bSawEnd = false;
		Recorder->PhaseHook = [this, &bSawFinished](EBattlePhase Phase)
		{
			if (Phase != EBattlePhase::Finished) { return; } bSawFinished = true;
			TestNotNull("snapshot ready in phase notification", Battle->GetFloorResult()); TestEqual("result phase ready", Battle->GetFloorPhase(), EFloorPhase::Result);
		};
		Recorder->EndHook = [this, &bSawEnd](EBattleResult Result)
		{
			bSawEnd = true; TestNotNull("snapshot ready at end", Battle->GetFloorResult());
			Battle->AdvancePhase(); TestTrue("recursive check stays ended", Battle->CheckBattleEnd());
			TestFalse("cannot skip result in callback", Battle->BeginFloorTransition());
		};
		Move(Hero(), FIntPoint(2, 1)); TestEqual("last exits", Exit(Hero(), EEvacuationDirection::Forward), EBattleActionResult::Success);
		Recorder->PhaseHook = nullptr; Recorder->EndHook = nullptr;
		const FFloorResult* Result = Battle->GetFloorResult(); if (!TestNotNull("finalized", Result)) { return; }
		TestTrue("phase observed", bSawFinished); TestTrue("end observed", bSawEnd);
		TestEqual("floor identity", Result->GetFloorInstanceId(), Battle->GetFloorInstanceId()); TestEqual("victory", Result->GetOutcome(), EBattleResult::Victory);
		TestEqual("evacuated", Result->GetEvacuatedHeroIds().Num(), 2); TestEqual("loss", Result->GetFallenHeroIds().Num(), 1);
		TestTrue("loss ID", Result->GetFallenHeroIds().Contains(Fallen)); TestEqual("survivors", Result->GetSurvivorIds().Num(), 2);
		TestEqual("XP facts", Result->GetExperienceSixths(), int64(18)); TestEqual("gold facts", Result->GetMainRewardGold(), 20); TestTrue("main eligible", Result->IsMainRewardEligible());
		TestEqual("monster remains", Battle->GetLivingMonsters().Num(), 1); TestEqual("one end", Recorder->EndedResults.Num(), 1);
		const FFloorResult Copy = *Result; Hero()->SetHealth(2); Floor->MainRewardGold = 999; Hero()->SetHeroName(FText::FromString(TEXT("Changed")));
		Battle->CheckBattleEnd();
		TestTrue("snapshot unchanged", FFloorResult::StaticStruct()->CompareScriptStruct(&Copy, Battle->GetFloorResult(), 0));
		for (AHeroUnit* Unit : Battle->GetHeroes()) { TestEqual("no XP committed", Unit->Experience, 0); }
	});
	It("defers the result through all effects and ignores reentrant end checks", [this]()
	{
		if (!Start()) { return; } Exit(Hero(), EEvacuationDirection::Entrance);
		Hero(1)->Abilities[0].Ability.Area.Type = EAreaType::Diamond; Hero(1)->Abilities[0].Ability.Area.Size = 14; Hero(1)->Abilities[0].Ability.Area.bAffectsSource = true;
		Hero(1)->Abilities[0].Ability.Effects[0].Filter = ETargetFilter::Allies;
		Hero(1)->Abilities[0].Ability.Effects.Add(AbilityTest::MakeDamage(99, EAreaPart::All, ETargetFilter::UnitsAndDestructibleObjects));
		int32 IntermediateChecks = 0;
		Recorder->UnitChangedHook = [this, &IntermediateChecks](ADungeonUnit* Unit)
		{
			++IntermediateChecks; TestFalse("not finished inside action", Battle->CheckBattleEnd()); TestNull("not frozen midway", Battle->GetFloorResult());
		};
		TestEqual("whole action", Attack(Hero(1), Hero(1)->GridPosition), EBattleActionResult::Success); Recorder->UnitChangedHook = nullptr;
		TestTrue("intermediate callback occurred", IntermediateChecks > 0); TestEqual("retreat survivor", Battle->GetResult(), EBattleResult::Retreat);
		const FFloorResult* Result = Battle->GetFloorResult(); if (!TestNotNull("snapshot", Result)) { return; }
		TestEqual("final effect destruction included", Result->GetFailureReason(), EFloorFailureReason::ProtectedObjectDestroyed);
		TestEqual("final scenario included", Result->GetScenario().State, EObjectiveState::Failed); TestEqual("two losses", Result->GetFallenHeroIds().Num(), 2);
		TestFalse("retreat no main reward", Result->IsMainRewardEligible());
	});
	It("defeats everyone even with a completed task and records no survivors", [this]()
	{
		if (!Start()) { return; } CompleteSource();
		Hero()->Abilities[0].Ability.Area.Type = EAreaType::Diamond; Hero()->Abilities[0].Ability.Area.Size = 14; Hero()->Abilities[0].Ability.Area.bAffectsSource = true;
		Attack(Hero(), Hero()->GridPosition);
		const FFloorResult* Result = Battle->GetFloorResult(); if (!TestNotNull("snapshot", Result)) { return; }
		TestEqual("defeat", Result->GetOutcome(), EBattleResult::Defeat); TestEqual("completed task retained", Result->GetScenario().State, EObjectiveState::Completed);
		TestEqual("no survivors", Result->GetSurvivorIds().Num(), 0); TestEqual("three losses", Result->GetFallenHeroIds().Num(), 3);
		TestFalse("no continuation", Battle->BeginFloorTransition()); TestFalse("no forward request", Battle->RequestFloorTransition(EFloorTransitionRequest::Continue));
	});
	It("keeps forward victory when the final on-field hero dies to an intent", [this]()
	{
		if (!Start()) { return; }
		CompleteSource();
		const FGuid Evacuated = Hero(1)->HeroId;
		TestEqual("forward survivor", Exit(Hero(1), EEvacuationDirection::Forward), EBattleActionResult::Success);
		TestEqual("first loss", Attack(Hero(2), Hero()->GridPosition), EBattleActionResult::Success);
		AMonsterUnit* Monster = World.SpawnMonster(FIntPoint(7, 7), 3, World.MakeAbility({AbilityTest::MakeDamage(99)}, 1, 14));
		SetIntent(Monster, Hero(2)->GridPosition, 1);
		Battle->EndPlayerTurn();
		const FFloorResult* Result = Battle->GetFloorResult();
		if (!TestNotNull("snapshot", Result)) { return; }
		TestEqual("victory despite final death", Result->GetOutcome(), EBattleResult::Victory);
		TestEqual("two losses", Result->GetFallenHeroIds().Num(), 2);
		TestEqual("one evacuee", Result->GetEvacuatedHeroIds().Num(), 1);
		TestTrue("surviving evacuee", Result->GetSurvivorIds().Contains(Evacuated));
		TestTrue("eligible to continue", Battle->BeginFloorTransition());
		TestEqual("one end", Recorder->EndedResults.Num(), 1);
	});
	It("rejects restart restore and navigation from both finished notifications outside an action", [this]()
	{
		if (!Start()) { return; }
		TStrongObjectPtr<UDungeonSaveGame> Save(NewObject<UDungeonSaveGame>());
		if (!Capture(*Save)) { return; }
		const FGuid FloorId = Battle->GetFloorInstanceId();
		TestEqual("retreat survivor", Exit(Hero(), EEvacuationDirection::Entrance), EBattleActionResult::Success);
		for (int32 Index : {1, 2})
		{
			Hero(Index)->SetHealth(0);
			Hero(Index)->MarkDead();
		}
		auto TryReentry = [this, &Save, FloorId]()
		{
			TestNotNull("result already frozen", Battle->GetFloorResult());
			Battle->StartBattle(World.GetConfig(), World.GetGrid());
			FString Error;
			TestFalse("floor restart blocked", Battle->StartFloor(Floor.Get(), World.GetGrid(), Error));
			TestFalse("restore blocked", Battle->RestoreSave(*Save, World.GetGrid(), Error));
			TestFalse("navigation blocked", Battle->RequestFloorTransition(EFloorTransitionRequest::ReturnToTown));
			Battle->AdvancePhase();
			TestTrue("reentrant check", Battle->CheckBattleEnd());
			TestEqual("same floor", Battle->GetFloorInstanceId(), FloorId);
		};
		Recorder->PhaseHook = [TryReentry](EBattlePhase Phase) { if (Phase == EBattlePhase::Finished) { TryReentry(); } };
		Recorder->EndHook = [TryReentry](EBattleResult Result) { TryReentry(); };
		TestTrue("finished outside action", Battle->CheckBattleEnd());
		Recorder->PhaseHook = nullptr; Recorder->EndHook = nullptr;
		TestEqual("retreat", Battle->GetResult(), EBattleResult::Retreat);
		TestEqual("one notification", Recorder->EndedResults.Num(), 1);
		TestEqual("no restart", Recorder->BattleStartedCount, 1);
		TestTrue("town allowed after notifications", Battle->RequestFloorTransition(EFloorTransitionRequest::ReturnToTown));
	});
	It("finishes an empty intent queue before objective progress or spawning", [this]()
	{
		if (!Start()) { return; }
		for (AHeroUnit* Unit : Battle->GetHeroes())
		{
			Unit->SetHealth(0);
			Unit->MarkDead();
		}
		Recorder->Reset();
		Battle->EndPlayerTurn();
		TestEqual("defeat", Battle->GetResult(), EBattleResult::Defeat);
		TestEqual("no objective tick", Battle->GetScenario().TimerProgress, 0);
		TestFalse("no wave phase", Recorder->PhaseChanges.Contains(EBattlePhase::WaveSpawn));
		TestEqual("one end", Recorder->EndedResults.Num(), 1);
	});
	It("cancels the wave pause when defeat is finalized", [this]()
	{
		World.SetRules(1, .4f);
		FWaveDefinition Wave; Wave.WaveId = 1; Wave.SpawnRound = 1;
		FWaveMonsterDefinition Entry; Entry.SpawnId = 100; Entry.Monster = World.MakeMonsterDefinition(3, 0);
		Wave.Monsters.Add(Entry); Floor->Waves.Add(Wave);
		if (!Start()) { return; }
		Battle->EndPlayerTurn();
		TestEqual("waiting for wave pause", Battle->GetCurrentPhase(), EBattlePhase::WaveSpawn);
		for (AHeroUnit* Unit : Battle->GetHeroes())
		{
			Unit->SetHealth(0);
			Unit->MarkDead();
		}
		TestTrue("defeat during pause", Battle->CheckBattleEnd());
		const int32 PhaseCount = Recorder->PhaseChanges.Num();
		World.AdvanceTime(5.f);
		TestEqual("no phases after finished", Recorder->PhaseChanges.Num(), PhaseCount);
		TestEqual("round stopped", Battle->GetTurnNumber(), 1);
		TestEqual("objective stopped", Battle->GetScenario().TimerProgress, 1);
		TestEqual("one end", Recorder->EndedResults.Num(), 1);
	});
	It("stops later intents timers wave spawning cooldowns and objective progress", [this]()
	{
		World.SetRules(1, .4f);
		FWaveDefinition Wave; Wave.WaveId = 1; Wave.SpawnRound = 1;
		FWaveMonsterDefinition Entry; Entry.SpawnId = 100; Entry.Monster = World.MakeMonsterDefinition(3, 0); Wave.Monsters.Add(Entry); Floor->Waves.Add(Wave);
		if (!Start()) { return; }
		Exit(Hero(), EEvacuationDirection::Entrance); Move(Hero(2), FIntPoint(1, 3)); Exit(Hero(2), EEvacuationDirection::Entrance);
		AMonsterUnit* First = World.SpawnMonster(FIntPoint(5, 5), 3, World.MakeAbility({AbilityTest::MakeDamage(1)}, 1, 14));
		AMonsterUnit* Second = World.SpawnMonster(FIntPoint(6, 5), 3, World.MakeAbility({AbilityTest::MakeDamage(99)}, 1, 14));
		AMonsterUnit* Third = World.SpawnMonster(FIntPoint(7, 5), 3, World.MakeAbility({AbilityTest::MakeDamage(99)}, 1, 14));
		SetIntent(First, Hero(1)->GridPosition, 1); SetIntent(Second, Hero(1)->GridPosition, 2); SetIntent(Third, Hero(1)->GridPosition, 3); Recorder->Reset();
		Battle->EndPlayerTurn(); TestEqual("paused in resolve", Battle->GetCurrentPhase(), EBattlePhase::ResolveIntents);
		World.AdvanceTime(1.2f); TestEqual("retreat", Battle->GetResult(), EBattleResult::Retreat); TestEqual("two intents", Recorder->AbilitySources.Num(), 2);
		World.AdvanceTime(5.f); TestEqual("no third intent", Recorder->AbilitySources.Num(), 2); TestEqual("one end", Recorder->EndedResults.Num(), 1);
		TestEqual("round unchanged", Battle->GetTurnNumber(), 1); TestEqual("no wave processed", Battle->GetCurrentWave(), 0);
		TestEqual("no objective tick", Battle->GetScenario().TimerProgress, 0); TestFalse("no wave phase", Recorder->PhaseChanges.Contains(EBattlePhase::WaveSpawn));
		TestEqual("finished", Battle->GetCurrentPhase(), EBattlePhase::Finished); TestEqual("empty intents", Battle->GetIntentViews().Num(), 0);
	});
	It("restores the exact frozen result and transition without applying or regenerating it", [this]()
	{
		if (!Start() || !FinishVictory()) { return; } const FFloorResult Frozen = *Battle->GetFloorResult();
		TestTrue("result to transition", Battle->BeginFloorTransition()); TestTrue("continue request", Battle->RequestFloorTransition(EFloorTransitionRequest::Continue));
		TestFalse("duplicate rejected", Battle->RequestFloorTransition(EFloorTransitionRequest::ReturnToTown));
		TStrongObjectPtr<UDungeonSaveGame> Save(NewObject<UDungeonSaveGame>()); if (!Capture(*Save)) { return; }
		FString Error; TestTrue("disk write", FDungeonSaveStorage::Save(Slot, *Save, Error)); Save.Reset(FDungeonSaveStorage::Load(Slot, Error));
		if (!TestNotNull("disk read", Save.Get())) { return; }
		Floor->MainRewardGold = 999;
		TestTrue("restore", Battle->RestoreSave(*Save, World.GetGrid(), Error)); TestTrue("same immutable result", FFloorResult::StaticStruct()->CompareScriptStruct(&Frozen, Battle->GetFloorResult(), 0));
		TestEqual("transition restored", Battle->GetFloorPhase(), EFloorPhase::Transition); TestEqual("destination restored", Battle->GetFloorTransitionRequest(), EFloorTransitionRequest::Continue);
		TestTrue("recapture", Battle->CaptureSave(*Save, Error)); TestFalse("no replay request", Battle->RequestFloorTransition(EFloorTransitionRequest::Continue));
		for (AHeroUnit* Unit : Battle->GetHeroes()) { TestEqual("no XP on load", Unit->Experience, 0); }
	});
	It("migrates old finished saves once and rejects missing or foreign final snapshots", [this]()
	{
		if (!Start() || !FinishRetreat()) { return; }
		TStrongObjectPtr<UDungeonSaveGame> Save(NewObject<UDungeonSaveGame>()); if (!Capture(*Save)) { return; } FString Error;
		Save->FloorResult = FFloorResult(); TestFalse("missing result rejected", Battle->ValidateSave(*Save, Error));
		Save->Version = 3; TestTrue("old finished save", Battle->RestoreSave(*Save, World.GetGrid(), Error));
		TestNotNull("migration snapshot", Battle->GetFloorResult()); TestEqual("result phase", Battle->GetFloorPhase(), EFloorPhase::Result);
		TestTrue("upgrade capture", Battle->CaptureSave(*Save, Error)); TestEqual("schema", Save->Version, UDungeonSaveGame::CurrentVersion);
		Save->FloorInstanceId = FGuid::NewGuid(); TestFalse("foreign result rejected", Battle->ValidateSave(*Save, Error));
	});
	It("renders frozen losses and only town navigation after retreat without restarting", [this]()
	{
		if (!Start()) { return; } CompleteSource(); if (!TestTrue("retreat", FinishRetreat())) { return; }
		ABattlePlayerController* Controller = World.GetWorld()->SpawnActorDeferred<ABattlePlayerController>(ABattlePlayerController::StaticClass(), FTransform::Identity);
		TStrongObjectPtr<ULocalPlayer> Player(NewObject<ULocalPlayer>(GEngine)); Controller->Player = Player.Get(); Player->PlayerController = Controller;
		Controller->SetAsLocalPlayerController(); World.GetWorld()->AddController(Controller);
		UClass* WidgetClass = LoadClass<UBattleResultWidget>(nullptr, TEXT("/Game/UI/WBP_BattleResult.WBP_BattleResult_C"));
		if (TestNotNull("real result widget", WidgetClass))
		{
			TStrongObjectPtr<UBattleResultWidget> Widget(CreateWidget<UBattleResultWidget>(Controller, WidgetClass)); Widget->ShowResult(Battle->GetResult());
			UButton* Primary = CastChecked<UButton>(Widget->GetWidgetFromName(TEXT("PrimaryButton")));
			TestEqual("retreat screen", Widget->GetScreen(), EBattleResultScreen::Retreat);
			const FString Summary = CastChecked<UTextBlock>(Widget->GetWidgetFromName(TEXT("RewardsText")))->GetText().ToString();
			TestTrue("hero HP shown", Summary.Contains(TEXT("Hero0: 6/6"))); TestTrue("main reward absent", Summary.Contains(TEXT("Основная награда не получена")));
			Primary->OnClicked.Broadcast(); TestEqual("no unconsumed town request", Battle->GetFloorTransitionRequest(), EFloorTransitionRequest::None);
			TestTrue("prototype limitation visible", Summary.Contains(TEXT("Переходы экспедиции и город пока не подключены")));
			TestFalse("button disabled", Primary->GetIsEnabled()); TestEqual("battle remains finished", Battle->GetCurrentPhase(), EBattlePhase::Finished);
			Widget->ShowResult(Battle->GetResult()); Primary->OnClicked.Broadcast(); TestEqual("same result", Battle->GetResult(), EBattleResult::Retreat);
		}
		Controller->Player = nullptr; Player->PlayerController = nullptr; World.GetWorld()->RemoveController(Controller); Controller->Destroy();
	});
}
#endif
