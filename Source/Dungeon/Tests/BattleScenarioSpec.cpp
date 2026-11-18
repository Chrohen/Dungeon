#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Battle/BattleSubsystem.h"
#include "Battle/InteractAction.h"
#include "Battle/UseAbilityAction.h"
#include "Data/AbilityDefinition.h"
#include "Data/FloorDefinition.h"
#include "Data/MonsterDefinition.h"
#include "Data/ScenarioDefinition.h"
#include "Grid/DungeonGridActor.h"
#include "Kismet/GameplayStatics.h"
#include "Save/DungeonSaveGame.h"
#include "Save/DungeonSaveStorage.h"
#include "Tests/AbilityTestHelpers.h"
#include "Tests/BattleTestHelpers.h"
#include "Units/HeroUnit.h"
#include "Units/MonsterUnit.h"

BEGIN_DEFINE_SPEC(FBattleScenarioSpec, "Dungeon.Scenarios.Battle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
	FBattleTestWorld World;
	UBattleSubsystem* Battle = nullptr;
	TStrongObjectPtr<UFloorDefinition> Floor;
	TStrongObjectPtr<UScenarioDefinition> Scenario;
	TStrongObjectPtr<UBattleEventRecorder> Recorder;
	FString Slot;

	void AddObject(int32 Id, EObjectiveObjectType Type, FIntPoint Position, int32 HP = 0)
	{
		FObjectiveObjectDefinition Object;
		Object.ObjectId = Id; Object.Type = Type; Object.Position = Position; Object.MaxHealth = HP;
		Floor->Objects.Add(Object);
	}
	void Passage()
	{
		Scenario->Type = EScenarioType::OpenPassage;
		Scenario->SealIds = {10, 11};
		Scenario->ProtectedObjectId = 12;
		AddObject(10, EObjectiveObjectType::Seal, FIntPoint(2, 2));
		AddObject(11, EObjectiveObjectType::Seal, FIntPoint(2, 3));
		AddObject(12, EObjectiveObjectType::Mechanism, FIntPoint(4, 4), 6);
		FHeroPlacement Second;
		Second.Hero = World.MakeHeroDefinition(6);
		Second.Position = FIntPoint(1, 3);
		World.GetConfig()->HeroPlacements.Add(Second);
	}
	void AddWave(int32 WaveId, int32 Round, const TArray<int32>& SpawnIds)
	{
		FWaveDefinition Wave;
		Wave.WaveId = WaveId; Wave.SpawnRound = Round;
		for (int32 Id : SpawnIds)
		{
			FWaveMonsterDefinition Entry;
			Entry.SpawnId = Id; Entry.Monster = World.MakeMonsterDefinition(1, 0);
			Wave.Monsters.Add(Entry);
		}
		Floor->Waves.Add(Wave);
	}
	bool Start()
	{
		FString Error;
		return TestTrue(FString::Printf(TEXT("start: %s"), *Error), Battle->StartFloor(Floor.Get(), World.GetGrid(), Error));
	}
	EBattleActionResult Interact(AHeroUnit* Hero, int32 ObjectId)
	{
		UInteractAction* Action = NewObject<UInteractAction>();
		Action->Unit = Hero; Action->ObjectId = ObjectId;
		return Battle->TryExecute(Action);
	}
	EBattleActionResult Attack(ADungeonUnit* Target)
	{
		UUseAbilityAction* Action = NewObject<UUseAbilityAction>();
		Action->Unit = Battle->GetHeroes()[0]; Action->AbilityIndex = 0; Action->SelectedTile = Target->GridPosition;
		return Battle->TryExecute(Action);
	}
	bool ActivateBoth()
	{
		return TestEqual("first seal", Interact(Battle->GetHeroes()[0], 10), EBattleActionResult::Success)
			&& TestEqual("second seal", Interact(Battle->GetHeroes()[1], 11), EBattleActionResult::Success);
	}
	bool SaveToDisk()
	{
		TStrongObjectPtr<UDungeonSaveGame> Save(NewObject<UDungeonSaveGame>());
		FString Error;
		return TestTrue("capture", Battle->CaptureSave(*Save, Error)) && TestTrue("write", FDungeonSaveStorage::Save(Slot, *Save, Error));
	}
	bool LoadFromDisk()
	{
		FString Error;
		TStrongObjectPtr<UDungeonSaveGame> Save(FDungeonSaveStorage::Load(Slot, Error));
		if (!TestNotNull(FString::Printf(TEXT("load: %s"), *Error), Save.Get())) { return false; }
		return TestTrue("restore", Battle->RestoreSave(*Save, World.GetGrid(), Error));
	}
END_DEFINE_SPEC(FBattleScenarioSpec)

void FBattleScenarioSpec::Define()
{
	BeforeEach([this]()
	{
		World.Create();
		Battle = World.GetBattle();
		World.SetRules(1, 0.f);
		UAbilityDefinition* Strike = World.MakeAbility({AbilityTest::MakeDamage(1, EAreaPart::All, ETargetFilter::UnitsAndDestructibleObjects)}, 1, 14);
		World.SetSingleHero(World.MakeHeroDefinition(6, {Strike}), FIntPoint(1, 2));
		Scenario.Reset(NewObject<UScenarioDefinition>());
		Scenario->Type = EScenarioType::Clearance;
		Floor.Reset(NewObject<UFloorDefinition>());
		Floor->Battlefield = World.GetConfig(); Floor->Scenario = Scenario.Get();
		Floor->EntranceTiles = {FIntPoint(0, 0), FIntPoint(0, 1)};
		Floor->ExitTiles = {FIntPoint(7, 6), FIntPoint(7, 7)};
		Floor->CacheConfig.Chance = 0.f;
		Recorder.Reset(NewObject<UBattleEventRecorder>());
		Recorder->Subscribe(*Battle);
		Slot = TEXT("ScenarioTest_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
	});
	AfterEach([this]()
	{
		UGameplayStatics::DeleteGameInSlot(Slot + TEXT("_A"), 0);
		UGameplayStatics::DeleteGameInSlot(Slot + TEXT("_B"), 0);
		Recorder.Reset(); Floor.Reset(); Scenario.Reset(); Battle = nullptr; World.Destroy();
	});

	It("opens passage after exactly two completed intent phases without finishing the floor", [this]()
	{
		Passage();
		if (!Start() || !ActivateBoth()) { return; }
		TestEqual("activation round", Battle->GetScenario().SecondActivationRound, 1);
		Battle->EndPlayerTurn();
		TestEqual("one of two", Battle->GetScenario().TimerProgress, 1);
		TestFalse("still closed", Battle->GetScenario().bForwardExitOpen);
		Battle->EndPlayerTurn();
		TestTrue("open", Battle->GetScenario().bForwardExitOpen);
		TestFalse("mechanism invulnerable", Battle->FindObjectById(12)->bDamageable);
		TestEqual("heroes must still evacuate", Battle->GetResult(), EBattleResult::None);
		TestEqual("no end notification", Recorder->EndedResults.Num(), 0);
	});
	It("retains activated seals when the activating hero moves or dies", [this]()
	{
		Passage();
		if (!Start()) { return; }
		AHeroUnit* Hero = Battle->GetHeroes()[0];
		TestEqual("activate", Interact(Hero, 10), EBattleActionResult::Success);
		TestTrue("move", Battle->MoveUnitInternal(Hero, FIntPoint(1, 1)));
		Hero->SetHealth(0); Hero->MarkDead();
		TestTrue("seal retained", Battle->FindObjectById(10)->bActivated);
		TestEqual("other hero activates", Interact(Battle->GetHeroes()[1], 11), EBattleActionResult::Success);
		Battle->EndPlayerTurn(); Battle->EndPlayerTurn();
		TestTrue("task completes", Battle->GetScenario().bForwardExitOpen);
	});
	It("gives final-phase mechanism destruction priority over passage completion", [this]()
	{
		Passage();
		if (!Start() || !ActivateBoth()) { return; }
		Battle->EndPlayerTurn();
		UAbilityDefinition* Smash = World.MakeAbility({AbilityTest::MakeDamage(6, EAreaPart::All, ETargetFilter::UnitsAndDestructibleObjects)}, 1, 1);
		AMonsterUnit* Monster = World.SpawnMonster(FIntPoint(4, 3), 3, Smash);
		if (!TestNotNull("monster", Monster)) { return; }
		FMonsterIntent Intent;
		Intent.bActive = true; Intent.AbilityIndex = 0; Intent.Direction = EGridDirection::Down; Intent.SelectedOffset = FIntPoint(0, 1); Intent.Order = 1;
		Monster->SetIntent(Intent);
		Battle->EndPlayerTurn();
		TestEqual("failed", Battle->GetScenario().State, EObjectiveState::Failed);
		TestEqual("no second tick", Battle->GetScenario().TimerProgress, 1);
		TestFalse("closed", Battle->GetScenario().bForwardExitOpen);
		TestEqual("retreat remains possible", Battle->GetResult(), EBattleResult::None);
	});
	It("does not advance protection before all delayed intents finish", [this]()
	{
		Scenario->Type = EScenarioType::ProtectSource; Scenario->ProtectedObjectId = 12;
		AddObject(12, EObjectiveObjectType::Source, FIntPoint(4, 4), 6);
		World.SetRules(1, 0.5f);
		if (!Start()) { return; }
		UAbilityDefinition* Strike = World.MakeAbility({AbilityTest::MakeDamage(1, EAreaPart::All, ETargetFilter::UnitsAndDestructibleObjects)}, 1, 1);
		AMonsterUnit* Monster = World.SpawnMonster(FIntPoint(4, 3), 3, Strike);
		FMonsterIntent Intent;
		Intent.bActive = true; Intent.AbilityIndex = 0; Intent.Direction = EGridDirection::Down; Intent.SelectedOffset = FIntPoint(0, 1); Intent.Order = 1;
		Monster->SetIntent(Intent);
		Battle->EndPlayerTurn();
		TestEqual("still resolving", Battle->GetCurrentPhase(), EBattlePhase::ResolveIntents);
		TestEqual("timer waits for queue end", Battle->GetScenario().TimerProgress, 0);
		World.AdvanceTime(0.8f);
		TestEqual("one completed phase", Battle->GetScenario().TimerProgress, 1);
	});
	It("protects the source until the fifth intent phase and leaves waves running", [this]()
	{
		Scenario->Type = EScenarioType::ProtectSource; Scenario->ProtectedObjectId = 12;
		AddObject(12, EObjectiveObjectType::Source, FIntPoint(4, 4), 6);
		AddWave(0, 6, {100});
		if (!Start()) { return; }
		for (int32 Phase = 0; Phase < 4; ++Phase) { Battle->EndPlayerTurn(); }
		TestEqual("four", Battle->GetScenario().TimerProgress, 4);
		TestTrue("vulnerable through four", Battle->FindObjectById(12)->bDamageable);
		Battle->EndPlayerTurn();
		TestTrue("completed", Battle->GetScenario().bForwardExitOpen);
		TestFalse("immune", Battle->FindObjectById(12)->bDamageable);
		Battle->EndPlayerTurn();
		TestEqual("scheduled wave still spawns", Battle->GetLivingMonsters().Num(), 1);
		TestEqual("not auto-finished", Battle->GetResult(), EBattleResult::None);
	});
	It("opens the guardian exit while other monsters are still alive", [this]()
	{
		Scenario->Type = EScenarioType::KillGuardian; Scenario->GuardianSpawnId = 100;
		AddWave(0, 0, {100, 101});
		if (!Start()) { return; }
		ADungeonUnit* Guardian = Battle->FindUnitById(Battle->GetScenario().GuardianUnitId);
		if (!TestNotNull("guardian mapped to unit", Guardian)) { return; }
		TestEqual("attack", Attack(Guardian), EBattleActionResult::Success);
		TestTrue("open", Battle->GetScenario().bForwardExitOpen);
		TestEqual("other monster survives", Battle->GetLivingMonsters().Num(), 1);
		TestEqual("floor continues", Battle->GetResult(), EBattleResult::None);
	});
	It("requires the finite schedule to finish for explicit clearance", [this]()
	{
		AddWave(0, 0, {100}); AddWave(1, 2, {101});
		if (!Start()) { return; }
		TestEqual("first kill", Attack(Battle->GetLivingMonsters()[0]), EBattleActionResult::Success);
		TestFalse("future wave blocks completion", Battle->GetScenario().bForwardExitOpen);
		Battle->EndPlayerTurn();
		TestEqual("not accelerated", Battle->GetLivingMonsters().Num(), 0);
		TestEqual("next wave announced", Battle->GetPendingSpawns().Num(), 1);
		Battle->EndPlayerTurn();
		TestEqual("second wave", Battle->GetLivingMonsters().Num(), 1);
		TestEqual("last kill", Attack(Battle->GetLivingMonsters()[0]), EBattleActionResult::Success);
		TestTrue("clearance opens exit", Battle->GetScenario().bForwardExitOpen);
		TestEqual("requires evacuation", Battle->GetResult(), EBattleResult::None);
	});
	It("spends one shared action to open a cache and rejects repeated opening", [this]()
	{
		Floor->CacheConfig.bForcePlacement = true; Floor->CacheConfig.ForcedPosition = FIntPoint(2, 2);
		if (!Start()) { return; }
		const int32 Id = Battle->GetCacheState().ObjectId;
		const FGuid Reward = Battle->GetCacheState().RewardId;
		AHeroUnit* Hero = Battle->GetHeroes()[0];
		TestEqual("open", Interact(Hero, Id), EBattleActionResult::Success);
		TestTrue("opened fact", Battle->GetCacheState().bOpened && Battle->FindObjectById(Id)->bOpened);
		TestFalse("action spent", Hero->CanAct());
		TestTrue("movement available", Hero->CanMove());
		Battle->EndPlayerTurn();
		TestEqual("already opened", Interact(Hero, Id), EBattleActionResult::InvalidObject);
		TestTrue("invalid interaction does not spend action", Hero->CanAct());
		TestTrue("same reward key", Battle->GetCacheState().RewardId == Reward);
	});
	It("round-trips opened cache state and reward identity without rerolling", [this]()
	{
		Floor->CacheConfig.bForcePlacement = true; Floor->CacheConfig.ForcedPosition = FIntPoint(2, 2);
		if (!Start()) { return; }
		const int32 Id = Battle->GetCacheState().ObjectId;
		if (Interact(Battle->GetHeroes()[0], Id) != EBattleActionResult::Success) { AddError("open failed"); return; }
		const FGuid Reward = Battle->GetCacheState().RewardId;
		const FGuid Instance = Battle->GetFloorInstanceId();
		const int32 Seed = Battle->GetRandom().GetCurrentSeed();
		if (!SaveToDisk()) { return; }
		Battle->StartBattle(World.GetConfig(), World.GetGrid());
		if (!LoadFromDisk()) { return; }
		TestTrue("same floor", Battle->GetFloorInstanceId() == Instance);
		TestTrue("same reward", Battle->GetCacheState().RewardId == Reward);
		TestTrue("opened", Battle->GetCacheState().bOpened);
		TestEqual("same RNG", Battle->GetRandom().GetCurrentSeed(), Seed);
		Battle->EndPlayerTurn();
		TestEqual("cannot open again after load", Interact(Battle->GetHeroes()[0], Id), EBattleActionResult::InvalidObject);
	});
	It("round-trips explicit absence even when the asset chance changes", [this]()
	{
		if (!Start() || !SaveToDisk()) { return; }
		const int32 Seed = Battle->GetRandom().GetCurrentSeed();
		Floor->CacheConfig.Chance = 1.f;
		if (!LoadFromDisk()) { return; }
		TestTrue("resolved absence retained", Battle->GetCacheState().bGenerationResolved && !Battle->GetCacheState().bExists);
		TestEqual("no reroll", Battle->GetRandom().GetCurrentSeed(), Seed);
	});
	It("restores passage timer and does not count a resolved round twice", [this]()
	{
		Passage();
		if (!Start() || !ActivateBoth()) { return; }
		Battle->EndPlayerTurn();
		if (!SaveToDisk() || !LoadFromDisk()) { return; }
		TestEqual("one of two remains", Battle->GetScenario().TimerProgress, 1);
		TestEqual("resolved round retained", Battle->GetScenario().LastResolvedRound, 1);
		TestTrue("seal activation retained", Battle->FindObjectById(10)->bActivated && Battle->FindObjectById(11)->bActivated);
		Battle->EndPlayerTurn();
		TestEqual("second phase completes", Battle->GetScenario().TimerProgress, 2);
	});
	It("retains warning assignments and the spawn queue across save/load", [this]()
	{
		AddWave(0, 2, {100, 101});
		if (!Start()) { return; }
		Battle->EndPlayerTurn();
		const TMap<FIntPoint, int32> Reservations = Battle->GetSpawnReservations();
		const int32 Seed = Battle->GetRandom().GetCurrentSeed();
		if (!SaveToDisk() || !LoadFromDisk()) { return; }
		TestTrue("same assigned tiles", Battle->GetSpawnReservations().OrderIndependentCompareEqual(Reservations));
		TestEqual("no random assignment replay", Battle->GetRandom().GetCurrentSeed(), Seed);
		Battle->EndPlayerTurn();
		TestEqual("each spawn once", Battle->GetLivingMonsters().Num(), 2);
	});
	It("does not complete clearance while a scheduled spawn is deferred by occupancy", [this]()
	{
		AddWave(0, 1, {100});
		if (!Start()) { return; }
		if (!TestEqual("one warning", Battle->GetSpawnReservations().Num(), 1)) { return; }
		FIntPoint Reserved = FIntPoint::ZeroValue;
		for (const auto& Pair : Battle->GetSpawnReservations()) { Reserved = Pair.Key; }
		ADungeonUnit* Blocker = World.SpawnHero(Reserved);
		if (!TestNotNull("occupant", Blocker)) { return; }
		Battle->EndPlayerTurn();
		TestEqual("not discarded", Battle->GetPendingSpawns().Num(), 1);
		TestEqual("no monster yet", Battle->GetLivingMonsters().Num(), 0);
		TestFalse("pending spawn prevents clearance", Battle->GetScenario().bForwardExitOpen);
		TestEqual("original blocked cell retained", Battle->GetPendingSpawns()[0].LastBlockedTile, Reserved);
		if (!SaveToDisk() || !LoadFromDisk()) { return; }
		Battle->EndPlayerTurn();
		TestEqual("deferred monster eventually appears", Battle->GetLivingMonsters().Num(), 1);
		TestEqual("queue drained", Battle->GetPendingSpawns().Num(), 0);
	});
	It("persists absence after a successful roll with no free cache candidate", [this]()
	{
		UBattlefieldConfig* Config = World.GetConfig();
		Config->Width = 5; Config->Height = 1;
		Config->HeroSpawnArea = FGridArea{2, 0, 1, 1};
		Config->MonsterSpawnArea = FGridArea{4, 0, 1, 1};
		Config->HeroPlacements[0].Position = FIntPoint(2, 0);
		Floor->EntranceTiles = {FIntPoint(0, 0), FIntPoint(1, 0)};
		Floor->ExitTiles = {FIntPoint(3, 0), FIntPoint(4, 0)};
		Floor->CacheConfig.Chance = 1.f;
		if (!Start()) { return; }
		TestTrue("resolved without candidates", Battle->GetCacheState().bGenerationResolved && !Battle->GetCacheState().bExists);
		const int32 Seed = Battle->GetRandom().GetCurrentSeed();
		if (!SaveToDisk() || !LoadFromDisk()) { return; }
		TestFalse("still no cache", Battle->GetCacheState().bExists);
		TestEqual("no second roll", Battle->GetRandom().GetCurrentSeed(), Seed);
	});
	It("rejects a damaged cache reward record before replacing the battle", [this]()
	{
		Floor->CacheConfig.bForcePlacement = true; Floor->CacheConfig.ForcedPosition = FIntPoint(2, 2);
		if (!Start()) { return; }
		TStrongObjectPtr<UDungeonSaveGame> Save(NewObject<UDungeonSaveGame>());
		FString Error;
		if (!Battle->CaptureSave(*Save, Error)) { AddError(Error); return; }
		const FGuid Reward = Battle->GetCacheState().RewardId;
		const FGuid Instance = Battle->GetFloorInstanceId();
		Save->Cache.RewardId.Invalidate();
		TestFalse("reject missing reward ID", Battle->RestoreSave(*Save, World.GetGrid(), Error));
		TestTrue("battle unchanged", Battle->GetFloorInstanceId() == Instance && Battle->GetCacheState().RewardId == Reward);
	});
	It("rejects a completed passage whose mechanism is still vulnerable", [this]()
	{
		Passage();
		if (!Start() || !ActivateBoth()) { return; }
		Battle->EndPlayerTurn(); Battle->EndPlayerTurn();
		TStrongObjectPtr<UDungeonSaveGame> Save(NewObject<UDungeonSaveGame>());
		FString Error;
		if (!Battle->CaptureSave(*Save, Error)) { AddError(Error); return; }
		Save->Objects.FindByPredicate([](const FObjectiveObjectState& Object) { return Object.ObjectId == 12; })->bDamageable = true;
		TestFalse("reject inconsistent immunity", UBattleSubsystem::ValidateSave(*Save, Error));
	});
	It("accepts legacy version 1 checkpoints and upgrades the next capture", [this]()
	{
		Battle->StartBattle(World.GetConfig(), World.GetGrid());
		TStrongObjectPtr<UDungeonSaveGame> Save(NewObject<UDungeonSaveGame>());
		FString Error;
		if (!Battle->CaptureSave(*Save, Error)) { AddError(Error); return; }
		Save->Version = 1;
		if (!TestTrue("write legacy checkpoint", FDungeonSaveStorage::Save(Slot, *Save, Error)) || !LoadFromDisk()) { return; }
		TestTrue("new capture", Battle->CaptureSave(*Save, Error));
		TestEqual("upgraded schema", Save->Version, UDungeonSaveGame::CurrentVersion);
		TestFalse("remains a legacy battle", Save->bHasObjectives);
	});
	It("rejects a forced cache on an evacuation tile", [this]()
	{
		Floor->CacheConfig.bForcePlacement = true; Floor->CacheConfig.ForcedPosition = Floor->EntranceTiles[0];
		TArray<FString> Errors;
		TestFalse("invalid forced placement", Floor->ValidateConfiguration(Errors));
	});
}

#endif
