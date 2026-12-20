#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Battle/BattleSubsystem.h"
#include "Battle/EvacuateAction.h"
#include "Battle/MoveAction.h"
#include "Battle/InteractAction.h"
#include "Battle/UseAbilityAction.h"
#include "Data/BattlefieldConfig.h"
#include "Data/ExpeditionDefinition.h"
#include "Data/FloorDefinition.h"
#include "Data/ScenarioDefinition.h"
#include "Engine/GameInstance.h"
#include "Core/DungeonBattleGameMode.h"
#include "Engine/World.h"
#include "Expedition/ExpeditionSubsystem.h"
#include "Grid/DungeonGridActor.h"
#include "Kismet/GameplayStatics.h"
#include "Progression/HeroProgressionRules.h"
#include "Save/DungeonSaveGame.h"
#include "Save/DungeonSaveStorage.h"
#include "Tests/AbilityTestHelpers.h"
#include "Tests/BattleTestHelpers.h"
#include "Units/HeroUnit.h"
#include "Units/MonsterUnit.h"

BEGIN_DEFINE_SPEC(FExpeditionSpec, "Dungeon.Expedition",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
	FBattleTestWorld World;
	UBattleSubsystem* Battle = nullptr;
	TStrongObjectPtr<UGameInstance> Instance;
	TStrongObjectPtr<UExpeditionSubsystem> Expedition;
	TStrongObjectPtr<UExpeditionDefinition> Route;
	TStrongObjectPtr<UFloorDefinition> Floor;
	TStrongObjectPtr<UScenarioDefinition> Scenario;
	FString Slot;
	TArray<FGuid> Party(int32 Count = 3)
	{
		TArray<FGuid> Ids;
		for (int32 Index = 0; Index < Count; ++Index) { Ids.Add(Expedition->GetHeroes()[Index].HeroId); }
		return Ids;
	}
	bool Start(int32 Count = 3)
	{
		FString Error;
		return TestTrue(TEXT("start expedition"), Expedition->StartExpedition(Party(Count), *Route, Error))
			&& TestTrue(FString::Printf(TEXT("start floor: %s"), *Error), Expedition->StartFloor(*Battle, Floor.Get(), World.GetGrid(), Error));
	}
	EBattleActionResult Hit(AHeroUnit* Hero, FIntPoint Tile)
	{
		UUseAbilityAction* Action = NewObject<UUseAbilityAction>();
		Action->Unit = Hero; Action->AbilityIndex = 0; Action->SelectedTile = Tile;
		return Battle->TryExecute(Action);
	}
	void Earn(int32 Reward)
	{
		AMonsterUnit* Monster = World.SpawnMonster(FIntPoint(6, 6), 1, nullptr, Reward);
		TestEqual(TEXT("kill monster"), Hit(Battle->GetHeroes()[0], Monster->GridPosition), EBattleActionResult::Success);
		Battle->EndPlayerTurn();
	}
	void ExitAll(EEvacuationDirection Direction = EEvacuationDirection::Entrance)
	{
		if (Direction == EEvacuationDirection::Forward)
		{
			for (int32 Turn = 0; Turn < 5; ++Turn) { Battle->EndPlayerTurn(); }
		}
		int32 Index = 0;
		for (AHeroUnit* Hero : Battle->GetHeroes())
		{
			if (!Hero->IsAlive()) { continue; }
			if (Direction == EEvacuationDirection::Forward)
			{
				UMoveAction* Move = NewObject<UMoveAction>(); Move->Unit = Hero; Move->Target = FIntPoint(++Index, 3);
				TestEqual(TEXT("move to forward exit"), Battle->TryExecute(Move), EBattleActionResult::Success);
			}
			UEvacuateAction* Exit = NewObject<UEvacuateAction>(); Exit->Unit = Hero; Exit->Direction = Direction;
			Exit->bConfirmDirection = true; Battle->BuildEvacuationConfirmation(Hero, Direction, Exit->Confirmation);
			TestEqual(TEXT("evacuate"), Battle->TryExecute(Exit), EBattleActionResult::Success);
		}
	}
END_DEFINE_SPEC(FExpeditionSpec)

void FExpeditionSpec::Define()
{
	BeforeEach([this]()
	{
		World.Create(); Battle = World.GetBattle(); World.SetRules(1, 0.f);
		UAbilityDefinition* Strike = World.MakeAbility({AbilityTest::MakeDamage(99, EAreaPart::All, ETargetFilter::AllUnits)}, 0, 14);
		for (FHeroPlacement& Placement : World.GetConfig()->HeroPlacements) { Placement.Hero = World.MakeHeroDefinition(6, {Strike}); }
		Instance.Reset(NewObject<UGameInstance>());
		Instance->Init(); World.GetWorld()->SetGameInstance(Instance.Get());
		Expedition.Reset(Instance->GetSubsystem<UExpeditionSubsystem>());
		Route.Reset(NewObject<UExpeditionDefinition>()); Route->TargetDepth = 3; Route->RelicId = TEXT("Relic");
		Scenario.Reset(NewObject<UScenarioDefinition>()); Scenario->Type = EScenarioType::ProtectSource; Scenario->ProtectedObjectId = 12;
		Floor.Reset(NewObject<UFloorDefinition>()); Floor->Profile = EDungeonDataProfile::TargetProgression;
		Floor->Battlefield = World.GetConfig(); Floor->Scenario = Scenario.Get(); Floor->MainRewardGold = 60;
		Floor->EntranceTiles = {FIntPoint(1, 2), FIntPoint(2, 1), FIntPoint(3, 1)};
		Floor->ExitTiles = {FIntPoint(1, 3), FIntPoint(2, 3), FIntPoint(3, 3)}; Floor->CacheConfig.Chance = 0.f;
		FObjectiveObjectDefinition Source; Source.ObjectId = 12; Source.Type = EObjectiveObjectType::Source; Source.Position = FIntPoint(4, 4); Source.MaxHealth = 6;
		Floor->Objects.Add(Source);
		FString Error; TestTrue(TEXT("initial roster"), Expedition->StartNewGame(*World.GetConfig(), Error));
		Slot = TEXT("Expedition_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
	});
	AfterEach([this]()
	{
		UGameplayStatics::DeleteGameInSlot(Slot + TEXT("_A"), 0); UGameplayStatics::DeleteGameInSlot(Slot + TEXT("_B"), 0);
		World.Destroy(); Expedition.Reset(); Instance->Shutdown(); Instance.Reset(); Route.Reset(); Floor.Reset(); Scenario.Reset(); Battle = nullptr;
	});
	It("crosses every cumulative threshold caps XP and never heals", [this]()
	{
		FHeroRecord Hero = Expedition->GetHeroes()[0]; Hero.Health = 2;
		const int32 Thresholds[] = {0, 4, 9, 14, 20, 30, 42, 56};
		for (int32 Index = 1; Index < UE_ARRAY_COUNT(Thresholds); ++Index)
		{
			const int64 Threshold = int64(Thresholds[Index]) * 6;
			FHeroProgressionRules::AddExperience(Hero, Threshold - 1 - Hero.ExperienceSixths);
			TestEqual(TEXT("below threshold"), Hero.Level, Index);
			FHeroProgressionRules::AddExperience(Hero, 1);
			TestEqual(TEXT("reached level"), Hero.Level, Index + 1);
			TestEqual(TEXT("one point per level"), Hero.UnspentPoints, Index);
			TestEqual(TEXT("slots"), Hero.OpenAbilitySlots, Index >= 2 ? 2 : 1);
		}
		FHeroProgressionRules::AddExperience(Hero, MAX_int64);
		TestEqual(TEXT("XP cap"), Hero.ExperienceSixths, int64(336)); TestEqual(TEXT("health unchanged"), Hero.Health, 2);
		Hero = Expedition->GetHeroes()[0]; FHeroProgressionRules::AddExperience(Hero, 30 * 6);
		TestEqual(TEXT("all skipped levels"), Hero.Level, 6); TestEqual(TEXT("all skipped points"), Hero.UnspentPoints, 5);
	});
	It("rejects empty duplicate and oversized parties and accepts reserves", [this]()
	{
		FString Error;
		TestFalse(TEXT("empty"), Expedition->StartExpedition({}, *Route, Error));
		TestFalse(TEXT("duplicates"), Expedition->StartExpedition({Party()[0], Party()[0]}, *Route, Error));
		TestFalse(TEXT("four heroes"), Expedition->StartExpedition({Party()[0], Party()[1], Party()[2], FGuid::NewGuid()}, *Route, Error));
		TestTrue(TEXT("one of three allowed"), Start(1)); TestEqual(TEXT("only selected actor"), Battle->GetHeroes().Num(), 1);
	});
	It("distributes one XP exactly among three survivors only at results and retries without rewards", [this]()
	{
		if (!Start()) { return; } Earn(1);
		for (const FHeroRecord& Hero : Expedition->GetHeroes()) { TestEqual(TEXT("no last-hit XP"), Hero.ExperienceSixths, int64(0)); }
		ExitAll();
		if (!TestNotNull(TEXT("result"), Battle->GetFloorResult())) { return; }
		TestTrue(TEXT("committed before result display"), Battle->GetFloorResult()->IsCommitted());
		for (const FHeroRecord& Hero : Expedition->GetHeroes()) { TestEqual(TEXT("one third XP"), Hero.ExperienceSixths, int64(2)); }
		FFloorResult Retry = *Battle->GetFloorResult(); FString Error;
		TestTrue(TEXT("idempotent retry"), Expedition->CommitFloorResult(Retry, Error));
		TestEqual(TEXT("one result"), Expedition->GetExpedition().Results.Num(), 1);
		for (const FHeroRecord& Hero : Expedition->GetHeroes()) { TestEqual(TEXT("no replay"), Hero.ExperienceSixths, int64(2)); }
		TestEqual(TEXT("retreat no main gold"), Expedition->GetExpedition().LootGold, int64(0));
	});
	It("shares XP with two survivors excludes permanent losses and keeps reserve untouched", [this]()
	{
		if (!Start()) { return; } Earn(3);
		const FGuid Fallen = Battle->GetHeroes()[2]->HeroId;
		TestEqual(TEXT("friendly casualty"), Hit(Battle->GetHeroes()[0], Battle->GetHeroes()[2]->GridPosition), EBattleActionResult::Success);
		TestTrue(TEXT("death is persistent immediately"), Expedition->FindHero(Fallen)->bPermanentlyDead);
		Battle->EndPlayerTurn(); ExitAll();
		TestEqual(TEXT("fallen XP"), Expedition->FindHero(Fallen)->ExperienceSixths, int64(0));
		TestEqual(TEXT("one and a half XP"), Expedition->FindHero(Party()[0])->ExperienceSixths, int64(9));
		TestEqual(TEXT("other survivor"), Expedition->FindHero(Party()[1])->ExperienceSixths, int64(9));
		FString Error; TestTrue(TEXT("town"), Expedition->ReturnToTown(Error));
		TestFalse(TEXT("dead cannot join"), Expedition->StartExpedition({Fallen}, *Route, Error));
		TestTrue(TEXT("one surviving hero"), Expedition->StartExpedition({Party()[0]}, *Route, Error));
		TestTrue(TEXT("next expedition"), Expedition->StartFloor(*Battle, Floor.Get(), World.GetGrid(), Error)); Earn(1); ExitAll();
		TestEqual(TEXT("sole survivor gets full XP"), Expedition->FindHero(Party()[0])->ExperienceSixths, int64(15));
		TestEqual(TEXT("reserve no XP"), Expedition->FindHero(Party()[1])->ExperienceSixths, int64(9));
	});
	It("carries identity wounded HP and permanent deaths to the next floor without reserve substitution", [this]()
	{
		if (!Start()) { return; }
		const FGuid Survivor = Battle->GetHeroes()[0]->HeroId;
		const FGuid Fallen = Battle->GetHeroes()[2]->HeroId;
		Battle->GetHeroes()[0]->SetHealth(2);
		TestEqual(TEXT("record owns current health"), Expedition->FindHero(Survivor)->Health, 2);
		Hit(Battle->GetHeroes()[1], Battle->GetHeroes()[2]->GridPosition);
		ExitAll(EEvacuationDirection::Forward);
		FString Error;
		TestTrue(TEXT("continue"), Expedition->ContinueExpedition(*Battle, Floor.Get(), World.GetGrid(), Error));
		TestEqual(TEXT("two heroes remain"), Battle->GetHeroes().Num(), 2); TestEqual(TEXT("depth"), Expedition->GetExpedition().Depth, 2);
		TestEqual(TEXT("same identity"), Battle->GetHeroes()[0]->HeroId, Survivor); TestEqual(TEXT("HP carried"), Battle->GetHeroes()[0]->Health, 2);
		TestTrue(TEXT("no resurrection"), Expedition->FindHero(Fallen)->bPermanentlyDead);
		TestFalse(TEXT("no town during battle"), Expedition->ReturnToTown(Error));
	});
	It("saves exact XP and commit together and restores without replaying allocation", [this]()
	{
		if (!Start()) { return; } Earn(1); ExitAll();
		TStrongObjectPtr<UDungeonSaveGame> Save(NewObject<UDungeonSaveGame>()); FString Error;
		if (!TestTrue(FString::Printf(TEXT("capture %s"), *Error), Battle->CaptureSave(*Save, Error))) { return; }
		TestEqual(TEXT("version"), Save->Version, UDungeonSaveGame::CurrentVersion); TestTrue(TEXT("persistent state present"), Save->bHasExpedition);
		TestTrue(TEXT("disk write"), FDungeonSaveStorage::Save(Slot, *Save, Error)); Save.Reset(FDungeonSaveStorage::Load(Slot, Error));
		if (!TestNotNull(TEXT("disk read"), Save.Get())) { return; }
		World.Destroy(); Expedition.Reset(); Instance->Shutdown(); Instance.Reset(NewObject<UGameInstance>());
		Instance->Init(); World.Create(); World.GetWorld()->SetGameInstance(Instance.Get()); Battle = World.GetBattle();
		Expedition.Reset(Instance->GetSubsystem<UExpeditionSubsystem>());
		TestTrue(TEXT("new game instance starts empty"), Expedition->GetHeroes().IsEmpty());
		// Synthetic test worlds have unique package names; they represent the same gameplay map here.
		Save->MapPackage = UGameplayStatics::GetCurrentLevelName(World.GetWorld(), true);
		const bool bRestored = Battle->RestoreSave(*Save, World.GetGrid(), Error);
		if (!TestTrue(FString::Printf(TEXT("restore: %s"), *Error), bRestored) || !TestNotNull(TEXT("restored result"), Battle->GetFloorResult())) { return; }
		FFloorResult Retry = *Battle->GetFloorResult(); TestTrue(TEXT("retry after restore"), Expedition->CommitFloorResult(Retry, Error));
		for (const FHeroRecord& Hero : Expedition->GetHeroes()) { TestEqual(TEXT("exact saved thirds"), Hero.ExperienceSixths, int64(2)); }
		Save->ExpeditionState.Heroes[0].ExperienceSixths += 1;
		TestFalse(TEXT("mismatched persistent state rejected"), Battle->RestoreSave(*Save, World.GetGrid(), Error));
		TestEqual(TEXT("rejected load is atomic"), Expedition->GetHeroes()[0].ExperienceSixths, int64(2));
	});
	It("pays main rewards only on forward victory and delivers the relic once on return", [this]()
	{
		Route->TargetDepth = 1;
		if (!Start(1)) { return; } ExitAll(EEvacuationDirection::Forward);
		TestEqual(TEXT("main loot"), Expedition->GetExpedition().LootGold, int64(60));
		TestEqual(TEXT("no town payout at results"), Expedition->GetTownGold(), int64(0));
		TestTrue(TEXT("relic acquired"), Expedition->GetExpedition().bHasRelic);
		FString Error; TestTrue(TEXT("return"), Expedition->ReturnToTown(Error)); TestTrue(TEXT("return retry"), Expedition->ReturnToTown(Error));
		TestEqual(TEXT("single payout"), Expedition->GetTownGold(), int64(160));
	});
	It("restores a live floor with wounded persistent health and unallocated XP", [this]()
	{
		if (!Start(2)) { return; } Earn(1); Battle->GetHeroes()[0]->SetHealth(2);
		TStrongObjectPtr<UDungeonSaveGame> Save(NewObject<UDungeonSaveGame>()); FString Error;
		TestTrue(TEXT("capture"), Battle->CaptureSave(*Save, Error));
		Battle->GetHeroes()[0]->SetHealth(1);
		TestTrue(TEXT("restore"), Battle->RestoreSave(*Save, World.GetGrid(), Error));
		TestEqual(TEXT("record HP"), Expedition->GetHeroes()[0].Health, 2);
		TestEqual(TEXT("actor HP"), Battle->GetHeroes()[0]->Health, 2);
		ExitAll(); TestEqual(TEXT("half XP after restore"), Expedition->GetHeroes()[0].ExperienceSixths, int64(3));
		TestEqual(TEXT("reserve no XP"), Expedition->GetHeroes()[2].ExperienceSixths, int64(0));
	});
	It("loses the expedition pool on total death without paying XP to the reserve", [this]()
	{
		if (!Start(2)) { return; } Earn(12);
		Hit(Battle->GetHeroes()[0], Battle->GetHeroes()[1]->GridPosition);
		UAbilityDefinition* Strike = World.MakeAbility({AbilityTest::MakeDamage(99, EAreaPart::All, ETargetFilter::AllUnits)}, 0, 14);
		AMonsterUnit* Monster = World.SpawnMonster(FIntPoint(6, 6), 2, Strike);
		FMonsterIntent Intent; Intent.bActive = true; Intent.AbilityIndex = 0; Intent.Order = 1;
		Intent.SelectedOffset = Battle->GetHeroes()[0]->GridPosition - Monster->GridPosition; Monster->SetIntent(Intent);
		Battle->EndPlayerTurn();
		TestEqual(TEXT("total death"), Battle->GetResult(), EBattleResult::Defeat);
		TestTrue(TEXT("defeat committed"), Battle->GetFloorResult() != nullptr && Battle->GetFloorResult()->IsCommitted());
		for (const FHeroRecord& Hero : Expedition->GetHeroes()) { TestEqual(TEXT("no XP awarded"), Hero.ExperienceSixths, int64(0)); }
		TestFalse(TEXT("reserve survives"), Expedition->GetHeroes()[2].bPermanentlyDead);
		FString Error; TestTrue(TEXT("return after defeat"), Expedition->ReturnToTown(Error));
		TestTrue(TEXT("fallen stays dead"), Expedition->GetHeroes()[0].bPermanentlyDead);
	});
	It("counts a monster killed by another monster in the same shared pool", [this]()
	{
		if (!Start()) { return; }
		UAbilityDefinition* Strike = World.MakeAbility({AbilityTest::MakeDamage(99, EAreaPart::All, ETargetFilter::AllUnits)}, 0, 14);
		AMonsterUnit* Caster = World.SpawnMonster(FIntPoint(6, 6), 2, Strike);
		AMonsterUnit* Victim = World.SpawnMonster(FIntPoint(6, 5), 1, nullptr, 3);
		FMonsterIntent Intent; Intent.bActive = true; Intent.AbilityIndex = 0; Intent.Order = 1;
		Intent.SelectedOffset = Victim->GridPosition - Caster->GridPosition; Caster->SetIntent(Intent);
		Battle->EndPlayerTurn();
		TestFalse(TEXT("monster killed by monster"), Victim->IsAlive());
		TestEqual(TEXT("shared pool"), Battle->GetFloorExperienceSixths(), int64(18));
		ExitAll();
		for (const FHeroRecord& Hero : Expedition->GetHeroes()) { TestEqual(TEXT("same share independent of killer"), Hero.ExperienceSixths, int64(6)); }
	});
	It("credits a cache on opening and preserves its marker through load results and town", [this]()
	{
		Floor->CacheConfig.Chance = 1.f;
		if (!Start(1) || !TestTrue(TEXT("cache exists"), Battle->GetCacheState().bExists)) { return; }
		AHeroUnit* Hero = Battle->GetHeroes()[0];
		const FIntPoint Entrance = Hero->GridPosition;
		const FIntPoint CacheTile = Battle->GetCacheState().Position;
		for (const FIntPoint Offset : {FIntPoint(1, 0), FIntPoint(-1, 0), FIntPoint(0, 1), FIntPoint(0, -1)})
		{
			if (Battle->MoveUnitInternal(Hero, CacheTile + Offset)) { break; }
		}
		UInteractAction* Open = NewObject<UInteractAction>(); Open->Unit = Hero; Open->ObjectId = Battle->GetCacheState().ObjectId;
		TestEqual(TEXT("open cache"), Battle->TryExecute(Open), EBattleActionResult::Success);
		TestEqual(TEXT("loot credited now"), Expedition->GetExpedition().LootGold, int64(30));
		TStrongObjectPtr<UDungeonSaveGame> Save(NewObject<UDungeonSaveGame>()); FString Error;
		TestTrue(TEXT("capture opened cache"), Battle->CaptureSave(*Save, Error));
		TestTrue(TEXT("restore opened cache"), Battle->RestoreSave(*Save, World.GetGrid(), Error));
		TestEqual(TEXT("no replay on load"), Expedition->GetExpedition().LootGold, int64(30));
		Battle->MoveUnitInternal(Battle->GetHeroes()[0], Entrance); Battle->EndPlayerTurn(); ExitAll();
		TestEqual(TEXT("no replay at results"), Expedition->GetExpedition().LootGold, int64(30));
		TestTrue(TEXT("town"), Expedition->ReturnToTown(Error)); TestEqual(TEXT("single payout"), Expedition->GetTownGold(), int64(30));
	});
	It("runs the three-floor 160-gold control and saves the final town payout", [this]()
	{
		Floor->MainRewardGold = 0;
		if (!Start(1)) { return; } ExitAll(EEvacuationDirection::Forward);
		FString Error; Floor->MainRewardGold = 60;
		TestTrue(TEXT("depth two"), Expedition->ContinueExpedition(*Battle, Floor.Get(), World.GetGrid(), Error)); ExitAll(EEvacuationDirection::Forward);
		Floor->MainRewardGold = 0;
		TestTrue(TEXT("depth three"), Expedition->ContinueExpedition(*Battle, Floor.Get(), World.GetGrid(), Error)); ExitAll(EEvacuationDirection::Forward);
		TestTrue(TEXT("town"), Battle->RequestFloorTransition(EFloorTransitionRequest::ReturnToTown));
		TestEqual(TEXT("control payout"), Expedition->GetTownGold(), int64(160));
		TStrongObjectPtr<UDungeonSaveGame> Save(NewObject<UDungeonSaveGame>());
		TestTrue(FString::Printf(TEXT("capture town: %s"), *Error), Battle->CaptureSave(*Save, Error));
		TestTrue(TEXT("restore paid town"), Battle->RestoreSave(*Save, World.GetGrid(), Error));
		TestTrue(TEXT("payout retry"), Expedition->ReturnToTown(Error)); TestEqual(TEXT("still 160"), Expedition->GetTownGold(), int64(160));
	});
	It("delivers the goal and opens a milestone once with the new town visit", [this]()
	{
		Route->TargetDepth = 1; Route->UnlockMilestoneId = TEXT("Depth4");
		if (!Start(1)) { return; }
		const FGuid Visit = Expedition->CaptureState().TownVisitId;
		ExitAll(EEvacuationDirection::Forward);
		TestFalse(TEXT("goal not delivered at results"), Expedition->GetExpedition().bGoalCompleted);
		TestTrue(TEXT("no unlock before town"), Expedition->CaptureState().UnlockedMilestones.IsEmpty());
		FString Error; TestTrue(TEXT("return"), Battle->RequestFloorTransition(EFloorTransitionRequest::ReturnToTown));
		const FGuid NewVisit = Expedition->CaptureState().TownVisitId;
		TestTrue(TEXT("new visit"), Visit != NewVisit);
		TestTrue(TEXT("goal delivered"), Expedition->GetExpedition().bGoalCompleted);
		TestEqual(TEXT("one unlock"), Expedition->CaptureState().UnlockedMilestones.Num(), 1);
		TStrongObjectPtr<UDungeonSaveGame> Save(NewObject<UDungeonSaveGame>());
		TestTrue(TEXT("capture"), Battle->CaptureSave(*Save, Error));
		TestTrue(TEXT("restore"), Battle->RestoreSave(*Save, World.GetGrid(), Error));
		TestTrue(TEXT("retry"), Expedition->ReturnToTown(Error));
		TestEqual(TEXT("visit unchanged on load or retry"), Expedition->CaptureState().TownVisitId, NewVisit);
		TestEqual(TEXT("unlock unchanged"), Expedition->CaptureState().UnlockedMilestones.Num(), 1);
		Save->ExpeditionState.Expedition.bGoalCompleted = false;
		TestFalse(TEXT("inconsistent delivery rejected"), Battle->ValidateSave(*Save, Error));
	});
	It("continues through the result transition and retains a failed transition atomically", [this]()
	{
		Route->Floors = {Floor.Get(), Floor.Get()};
		if (!Start(1)) { return; } Battle->GetHeroes()[0]->SetHealth(2);
		ExitAll(EEvacuationDirection::Forward);
		FString Error; const FGuid FloorId = Battle->GetFloorInstanceId();
		TestFalse(TEXT("invalid next floor"), Expedition->ContinueExpedition(*Battle, nullptr, World.GetGrid(), Error));
		TestEqual(TEXT("failed transition retains depth"), Expedition->GetExpedition().Depth, 1);
		TestEqual(TEXT("failed transition retains floor"), Battle->GetFloorInstanceId(), FloorId);
		TestTrue(TEXT("review first"), Battle->BeginFloorTransition());
		TestTrue(TEXT("continue button"), Battle->RequestFloorTransition(EFloorTransitionRequest::Continue));
		TestEqual(TEXT("next depth"), Expedition->GetExpedition().Depth, 2);
		TestEqual(TEXT("persistent HP"), Battle->GetHeroes()[0]->Health, 2);
		TestTrue(TEXT("new instance"), Battle->GetFloorInstanceId() != FloorId);
		TestFalse(TEXT("cannot return in battle"), Battle->RequestFloorTransition(EFloorTransitionRequest::ReturnToTown));
	});
	It("early return starts a visit without unlocking the undelivered goal", [this]()
	{
		Route->UnlockMilestoneId = TEXT("Depth4");
		if (!Start(1)) { return; } ExitAll(); FString Error;
		TestTrue(TEXT("town after retreat"), Expedition->ReturnToTown(Error));
		TestFalse(TEXT("goal incomplete"), Expedition->GetExpedition().bGoalCompleted);
		TestTrue(TEXT("no milestone"), Expedition->CaptureState().UnlockedMilestones.IsEmpty());
		TestTrue(TEXT("valid town transaction"), UExpeditionSubsystem::ValidateState(Expedition->CaptureState(), Error));
	});
	It("persists selected party and reserve without resetting the town visit", [this]()
	{
		FString Error; const FGuid Visit = Expedition->CaptureState().TownVisitId;
		Expedition->ConfigureTownSaveSlot(Slot);
		TestTrue("select one", Expedition->SelectTownParty(Party(1), Error));
		TestEqual("two reserve", Expedition->GetReserveIds().Num(), 2);
		TestTrue("empty selection while assembling", Expedition->SelectTownParty({}, Error));
		TestFalse("empty departure even when confirmed", Expedition->StartSelectedExpedition(*Route, true, Error));
		TestTrue("empty selection survives reload", Expedition->LoadTown(Slot, Error));
		TestEqual("empty party restored", Expedition->CaptureState().SelectedHeroIds.Num(), 0);
		TestTrue("restore one hero", Expedition->SelectTownParty(Party(1), Error));
		TestFalse("confirmation needed", Expedition->StartSelectedExpedition(*Route, false, Error));
		TestTrue("load complete town", Expedition->LoadTown(Slot, Error));
		TestEqual("same visit", Expedition->CaptureState().TownVisitId, Visit);
		TestEqual("selection restored", Expedition->CaptureState().SelectedHeroIds.Num(), 1);
		TestTrue("confirmed departure", Expedition->StartSelectedExpedition(*Route, true, Error));
		TestFalse("no hiring during expedition", Expedition->SelectTownParty(Party(), Error));
	});
	It("recalculates free then paid hiring and restores receipts without replay", [this]()
	{
		FExpeditionSaveState Setup = Expedition->CaptureState(); Setup.TownGold = 200;
		Setup.Heroes[2].Health = 0; Setup.Heroes[2].bPermanentlyDead = true;
		Setup.SelectedHeroIds = {Setup.Heroes[0].HeroId}; FString Error;
		TestTrue("setup", Expedition->RestoreState(Setup, Error)); Expedition->ConfigureTownSaveSlot(Slot);
		const FGuid Visit = Setup.TownVisitId, Op = FGuid::NewGuid(); FGuid Hired, Second, Retry;
		UUnitDefinition* Class = World.GetConfig()->HeroPlacements[0].Hero;
		TestEqual("free below three", Expedition->GetHirePrice(), 0);
		TestTrue("free hire", Expedition->HireHero(Class, FText(), Visit, Op, Hired, Error));
		TestEqual("now paid", Expedition->GetHirePrice(), 100);
		TestTrue("paid hire", Expedition->HireHero(Class, FText(), Visit, FGuid::NewGuid(), Second, Error));
		TestEqual("one payment", Expedition->GetTownGold(), int64(100));
		TestTrue("reload town", Expedition->LoadTown(Slot, Error));
		TestTrue("retry", Expedition->HireHero(Class, FText(), Visit, Op, Retry, Error));
		TestEqual("same hero", Retry, Hired);
		TestEqual("both count toward limit", Expedition->CaptureState().HiresThisVisit, 2);
		TestFalse("third hire denied", Expedition->HireHero(Class, FText(), Visit, FGuid::NewGuid(), Retry, Error));
		TestFalse("stale visit denied", Expedition->HireHero(Class, FText(), FGuid::NewGuid(), Op, Retry, Error));
		const FHeroRecord* H = Expedition->FindHero(Hired);
		TestEqual("new level", H->Level, 1); TestEqual("new points", H->UnspentPoints, 0);
		TestEqual("new HP", H->Health, H->MaxHealth);
	});
	It("rejects insufficient funds and the six-living cap without partial hires", [this]()
	{
		FString Error; FGuid Id; UUnitDefinition* Class = World.GetConfig()->HeroPlacements[0].Hero;
		TestFalse("no gold", Expedition->HireHero(Class, FText(), Expedition->CaptureState().TownVisitId, FGuid::NewGuid(), Id, Error));
		TestEqual("hire denial matches presenter", Error, Expedition->GetHireUnavailableReason(Class));
		TestEqual("gold reason", Error, FString(TEXT("Недостаточно золота")));
		TestEqual("counter unchanged", Expedition->CaptureState().HiresThisVisit, 0);
		FExpeditionSaveState Setup = Expedition->CaptureState(); Setup.TownGold = 500;
		while (Setup.Heroes.Num() < 6) { FHeroRecord H = Setup.Heroes[0]; H.HeroId = FGuid::NewGuid(); Setup.Heroes.Add(H); }
		TestTrue("six living", Expedition->RestoreState(Setup, Error));
		TestFalse("cap", Expedition->HireHero(Class, FText(), Setup.TownVisitId, FGuid::NewGuid(), Id, Error));
		TestEqual("no payment", Expedition->GetTownGold(), int64(500));
	});

	It("pauses preparation after spawning and starts only on explicit confirmation", [this]()
	{
		Floor->bRequirePreparationConfirmation = true;
		if (!Start()) { return; }
		TestEqual("preparation", Battle->GetCurrentPhase(), EBattlePhase::Preparation);
		TestEqual("heroes visible", Battle->GetHeroes().Num(), 3);
		TestEqual("no monster turn", Battle->GetTurnNumber(), 0);
		TestEqual("persistent preparing phase", Expedition->GetExpedition().Phase, EExpeditionPhase::Preparing);
		TStrongObjectPtr<UDungeonSaveGame> Save(NewObject<UDungeonSaveGame>()); FString Error;
		TestTrue("capture preparation", Battle->CaptureSave(*Save, Error));
		TestTrue(FString::Printf(TEXT("validate preparation: %s"), *Error), UBattleSubsystem::ValidateSave(*Save, Error));
		const FGuid FloorId = Battle->GetFloorInstanceId(); const int32 Seed = Save->Random.GetCurrentSeed();
		TestTrue("reload preparation", Battle->RestoreSave(*Save, World.GetGrid(), Error));
		TestEqual("same floor, no generation", Battle->GetFloorInstanceId(), FloorId);
		TestEqual("still preparation", Battle->GetCurrentPhase(), EBattlePhase::Preparation);
		TStrongObjectPtr<UDungeonSaveGame> Reloaded(NewObject<UDungeonSaveGame>());
		TestTrue("capture restored preparation", Battle->CaptureSave(*Reloaded, Error));
		TestEqual("RNG unchanged", Reloaded->Random.GetCurrentSeed(), Seed);
		TestEqual("no duplicate heroes", Battle->GetHeroes().Num(), 3);
		Battle->EndPlayerTurn(); TestEqual("end turn ignored", Battle->GetTurnNumber(), 0);
		TestTrue("confirm", Battle->ConfirmPreparation());
		TestTrue("player starts", Battle->IsPlayerTurn());
		TestFalse("duplicate confirm", Battle->ConfirmPreparation());
	});
	It("validates three explicitly test-only route floors", [this]()
	{
		UExpeditionDefinition* TestRoute = LoadObject<UExpeditionDefinition>(nullptr, TEXT("/Game/Tests/ExpeditionRoute/DA_TEST_Route.DA_TEST_Route"));
		if (!TestNotNull("test route", TestRoute)) { return; }
		TestEqual("three fixtures", TestRoute->Floors.Num(), 3);
		for (int32 Index = 0; Index < TestRoute->Floors.Num(); ++Index)
		{
			UFloorDefinition* Fixture = TestRoute->Floors[Index].LoadSynchronous();
			if (!TestNotNull("fixture", Fixture)) { continue; }
			TArray<FString> Errors; const bool Valid = Fixture->ValidateConfiguration(Errors);
			TestTrue(FString::Join(Errors, TEXT("; ")), Valid);
			TestTrue("test namespace", Fixture->GetPathName().StartsWith(TEXT("/Game/Tests/")));
			TestTrue("preparation required", Fixture->bRequirePreparationConfirmation);
			TestEqual("reward", Fixture->MainRewardGold, Index == 1 ? 60 : 0);
			FGridModel Grid; FBattleState Initial; Errors.Reset();
			TestTrue("build test floor", Fixture->BuildInitialState(Grid, Initial, Errors));
			TestEqual("cache only on floor two", Initial.Cache.bExists, Index == 1);
		}
	});

	It("resolves the main-menu prototype GameMode into a configured route", [this]()
	{
		ADungeonBattleGameMode* Mode = World.GetWorld()->SpawnActorDeferred<ADungeonBattleGameMode>(ADungeonBattleGameMode::StaticClass(), FTransform::Identity);
		Mode->FloorDefinition = LoadObject<UFloorDefinition>(nullptr, TEXT("/Game/Data/Scenarios/DA_Floor_Passage.DA_Floor_Passage"));
		Mode->ResolvePrototypeRoute();
		if (TestNotNull("main entry has route", Mode->ExpeditionDefinition.Get()))
		{
			TestEqual("three configured floors", Mode->ExpeditionDefinition->Floors.Num(), 3);
			TestTrue("first configured floor", Mode->FloorDefinition == Mode->ExpeditionDefinition->Floors[0].Get());
		}
		Mode->Destroy();
	});
	It("binds a route to old one-floor results without replaying rewards", [this]()
	{
		if (!Start(1)) { return; } ExitAll(EEvacuationDirection::Forward);
		const int64 Gold = Expedition->GetExpedition().LootGold; const int64 XP = Expedition->GetHeroes()[0].ExperienceSixths;
		Route->Floors = {Floor.Get(), Floor.Get(), Floor.Get()}; FString Error;
		TestTrue("attach configured route", Expedition->BindMissingRoute(*Route, Error));
		TestNotNull("next floor available", Expedition->GetNextFloor());
		TestEqual("gold unchanged", Expedition->GetExpedition().LootGold, Gold);
		TestEqual("XP unchanged", Expedition->GetHeroes()[0].ExperienceSixths, XP);
		TestTrue("repeat safe", Expedition->BindMissingRoute(*Route, Error));
	});

}
#endif
