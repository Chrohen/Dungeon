#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Battle/BattleSubsystem.h"
#include "Battle/EvacuateAction.h"
#include "Battle/InteractAction.h"
#include "Battle/MoveAction.h"
#include "Battle/UseAbilityAction.h"
#include "Data/ExpeditionDefinition.h"
#include "Data/FloorDefinition.h"
#include "Data/MonsterDefinition.h"
#include "Data/ScenarioDefinition.h"
#include "Engine/GameInstance.h"
#include "Expedition/ExpeditionSubsystem.h"
#include "Grid/DungeonGridActor.h"
#include "HAL/FileManager.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Misc/SecureHash.h"
#include "Progression/HeroProgressionConfig.h"
#include "Progression/HeroProgressionRules.h"
#include "Save/DungeonSaveStorage.h"
#include "Tests/AbilityTestHelpers.h"
#include "Tests/BattleTestHelpers.h"
#include "Tests/SaveTestHelpers.h"
#include "Units/HeroUnit.h"
#include "Units/MonsterUnit.h"

BEGIN_DEFINE_SPEC(FSaveIntegrationSpec, "Dungeon.Save.Integration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
	FBattleTestWorld World;
	TStrongObjectPtr<UGameInstance> Instance;
	TStrongObjectPtr<UFloorDefinition> Floor;
	TStrongObjectPtr<UScenarioDefinition> Scenario;
	TStrongObjectPtr<UExpeditionDefinition> Route;
	TStrongObjectPtr<UHeroProgressionConfig> Catalog;
	UExpeditionSubsystem* Expedition = nullptr;
	UBattleSubsystem* Battle = nullptr;
	FString Slot, Error;
	int64 LastSequence = 0;

	void NewSession()
	{
		Battle = nullptr; Expedition = nullptr;
		World.Destroy();
		if (Instance.IsValid()) { Instance->Shutdown(); Instance.Reset(); }
		World.Create(); World.SetRules(1, 0.f);
		Instance.Reset(NewObject<UGameInstance>()); Instance->Init();
		World.GetWorld()->SetGameInstance(Instance.Get());
		Battle = World.GetBattle(); Expedition = Instance->GetSubsystem<UExpeditionSubsystem>();
		Battle->ConfigureAutoSave(Slot, true); Expedition->ConfigureTownSaveSlot(Slot);
	}
	bool Check(bool bSuccess, const TCHAR* Operation)
	{
		return TestTrue(FString::Printf(TEXT("%s: %s"), Operation, *Error), bSuccess);
	}
	TArray<FGuid> Party() const { return Expedition->CaptureState().SelectedHeroIds; }
	bool Start()
	{
		return Check(Expedition->StartExpedition(Party(), *Route, Error), TEXT("depart"))
			&& Check(Expedition->StartFloor(*Battle, Floor.Get(), World.GetGrid(), Error), TEXT("start floor"));
	}
	EBattleActionResult Interact(int32 Hero, int32 Object)
	{
		UInteractAction* Action = NewObject<UInteractAction>();
		Action->Unit = Battle->GetHeroes()[Hero]; Action->ObjectId = Object;
		return Battle->TryExecute(Action);
	}
	EBattleActionResult Move(int32 Hero, FIntPoint Tile)
	{
		UMoveAction* Action = NewObject<UMoveAction>(); Action->Unit = Battle->GetHeroes()[Hero]; Action->Target = Tile;
		return Battle->TryExecute(Action);
	}
	EBattleActionResult Exit(int32 Hero, EEvacuationDirection Direction)
	{
		UEvacuateAction* Action = NewObject<UEvacuateAction>(); Action->Unit = Battle->GetHeroes()[Hero];
		Action->Direction = Direction; Action->bConfirmDirection = true;
		Battle->BuildEvacuationConfirmation(Action->Unit, Direction, Action->Confirmation);
		return Battle->TryExecute(Action);
	}
	bool RoundTrip(const TCHAR* Boundary, bool bTown = false)
	{
		AddInfo(FString(TEXT("Fresh-session round-trip: ")) + Boundary);
		TStrongObjectPtr<UDungeonSaveGame> Disk(FDungeonSaveStorage::Load(Slot, Error));
		if (!TestNotNull(TEXT("automatic checkpoint exists"), Disk.Get())) { AddError(Error); return false; }
		if (!TestTrue(TEXT("boundary wrote a new generation"), Disk->Sequence > LastSequence)) { return false; }
		LastSequence = Disk->Sequence;
		TestTrue(TEXT("checkpoint has a timestamp"), Disk->CheckpointUtcTicks > 0);
		TStrongObjectPtr<UDungeonSaveGame> Live(NewObject<UDungeonSaveGame>());
		if (bTown)
		{
			Live->bTownOnly = true; Live->bHasExpedition = true; Live->ExpeditionState = Expedition->CaptureState();
		}
		else if (!Check(Battle->CaptureSave(*Live, Error), TEXT("capture live boundary"))) { return false; }
		if (!SaveTest::Compare(*this, *Live, *Disk)) { return false; }
		// Also compare storage metadata through Unreal's serialization, not only live recaptures.
		TArray<uint8> Bytes;
		if (!Check(UGameplayStatics::SaveGameToMemory(Disk.Get(), Bytes), TEXT("serialize snapshot"))) { return false; }
		TStrongObjectPtr<UDungeonSaveGame> Decoded(Cast<UDungeonSaveGame>(UGameplayStatics::LoadGameFromMemory(Bytes)));
		if (!TestNotNull(TEXT("deserialize snapshot"), Decoded.Get()) || !SaveTest::Compare(*this, *Disk, *Decoded, true)) { return false; }
		// Simulate an interrupted write at every boundary, including town/result transactions.
		const FString NewestSlot = Slot + (Disk->Sequence % 2 ? TEXT("_A") : TEXT("_B"));
		const FString OlderSlot = Slot + (Disk->Sequence % 2 ? TEXT("_B") : TEXT("_A"));
		if (UGameplayStatics::DoesSaveGameExist(OlderSlot, 0))
		{
			TArray<uint8> NewestBytes, OlderBytes;
			if (!Check(UGameplayStatics::LoadDataFromSlot(NewestBytes, NewestSlot, 0), TEXT("read newest envelope"))
				|| !Check(UGameplayStatics::LoadDataFromSlot(OlderBytes, OlderSlot, 0), TEXT("read older envelope"))) { return false; }
			TArray<uint8> OlderPayload; OlderPayload.Append(OlderBytes.GetData() + 20, OlderBytes.Num() - 40);
			TStrongObjectPtr<UDungeonSaveGame> Older(Cast<UDungeonSaveGame>(UGameplayStatics::LoadGameFromMemory(OlderPayload)));
			if (!TestNotNull(TEXT("older snapshot"), Older.Get())) { return false; }
			const TArray<uint8> TornWrite = {0x44, 0x4e, 0x47};
			if (!Check(UGameplayStatics::SaveDataToSlot(TornWrite, NewestSlot, 0), TEXT("interrupt boundary write"))) { return false; }
			TStrongObjectPtr<UDungeonSaveGame> Fallback(FDungeonSaveStorage::Load(Slot, Error));
			// Restore the test file before any assertion/early return so subsequent steps use the latest boundary.
			if (!Check(UGameplayStatics::SaveDataToSlot(NewestBytes, NewestSlot, 0), TEXT("restore test envelope"))
				|| !TestNotNull(TEXT("boundary fallback"), Fallback.Get()) || !SaveTest::Compare(*this, *Older, *Fallback, true)) { return false; }
			NewSession();
			if (Fallback->bTownOnly)
			{
				if (!Check(Expedition->RestoreState(Fallback->ExpeditionState, Error), TEXT("restore fallback town"))) { return false; }
				TestTrue(TEXT("fallback town resources and receipts"), FExpeditionSaveState::StaticStruct()->CompareScriptStruct(
					&Fallback->ExpeditionState, &Expedition->CaptureState(), 0));
			}
			else
			{
				Fallback->MapPackage = UGameplayStatics::GetCurrentLevelName(World.GetWorld(), true);
				if (!Check(Battle->RestoreSave(*Fallback, World.GetGrid(), Error), TEXT("restore boundary fallback"))
					|| !Check(Battle->CaptureSave(*Live, Error), TEXT("recapture boundary fallback"))
					|| !SaveTest::Compare(*this, *Fallback, *Live)) { return false; }
			}
		}
		NewSession();
		TestTrue(TEXT("new GameInstance has no roster"), Expedition->GetHeroes().IsEmpty());
		TStrongObjectPtr<UBattleEventRecorder> Events(NewObject<UBattleEventRecorder>()); Events->Subscribe(*Battle);
		for (int32 Attempt = 0; Attempt < 2; ++Attempt)
		{
			if (bTown)
			{
				if (!Check(Expedition->LoadTown(Slot, Error), TEXT("restore town"))) { return false; }
				TestTrue(TEXT("entire town state restored"), FExpeditionSaveState::StaticStruct()->CompareScriptStruct(
					&Disk->ExpeditionState, &Expedition->CaptureState(), 0));
			}
			else
			{
				// Only synthetic test-world package names change; production loads require the same map.
				Disk->MapPackage = UGameplayStatics::GetCurrentLevelName(World.GetWorld(), true);
				if (!Check(Battle->RestoreSave(*Disk, World.GetGrid(), Error), TEXT("restore battle"))
					|| !Check(Battle->CaptureSave(*Live, Error), TEXT("recapture restored battle"))
					|| !SaveTest::Compare(*this, *Disk, *Live)) { return false; }
				for (const FDungeonUnitSaveState& Unit : Disk->Units)
				{
					if (Unit.Presence != EHeroBattlePresence::OnField) { continue; }
					const FGridOccupant* Cell = World.GetGrid()->GetModel().GetOccupant(Unit.GridPosition);
					if (TestNotNull(TEXT("restored grid occupancy"), Cell)) { TestEqual(TEXT("occupant identity"), Cell->UnitId, Unit.UnitId); }
				}
				for (const FObjectiveObjectState& Object : Disk->Objects)
				{
					TestEqual(TEXT("restored object occupancy"), World.GetGrid()->GetModel().GetObjectOccupant(Object.Position) != nullptr, !Object.bDestroyed);
				}
			}
		}
		TestEqual(TEXT("load does not execute movement"), Events->UnitMovedCount, 0);
		TestEqual(TEXT("load does not execute abilities"), Events->AbilitySources.Num(), 0);
		TestEqual(TEXT("load does not execute deaths"), Events->DiedUnits.Num(), 0);
		TStrongObjectPtr<UDungeonSaveGame> Unchanged(FDungeonSaveStorage::Load(Slot, Error));
		return TestNotNull(TEXT("checkpoint still readable"), Unchanged.Get())
			&& TestEqual(TEXT("loading never writes"), Unchanged->Sequence, LastSequence);
	}
	void UpgradeFixture()
	{
		Catalog.Reset(NewObject<UHeroProgressionConfig>()); Catalog->ConfigureTargetCatalog(TEXT("Mage"));
		for (FHeroPlacement& Placement : Floor->Battlefield->HeroPlacements) { Placement.Hero->Progression = Catalog.Get(); }
		Check(Expedition->StartNewGame(*Floor->Battlefield, Error), TEXT("progression roster"));
		FExpeditionSaveState State = Expedition->CaptureState(); State.TownGold = 400;
		for (FHeroRecord& Hero : State.Heroes) { FHeroProgressionRules::AddExperience(Hero, 56 * 6); }
		Check(Expedition->RestoreState(State, Error), TEXT("progression setup"));
	}
	void Resign(TArray<uint8>& Bytes)
	{
		uint8 Digest[20]; FSHA1::HashBuffer(Bytes.GetData(), Bytes.Num() - 20, Digest);
		FMemory::Memcpy(Bytes.GetData() + Bytes.Num() - 20, Digest, 20);
	}
	bool ReplacePayload(TArray<uint8>& Bytes, UDungeonSaveGame& Save)
	{
		TArray<uint8> Payload;
		if (!Check(UGameplayStatics::SaveGameToMemory(&Save, Payload), TEXT("encode damaged record"))) { return false; }
		Bytes.SetNum(20);
		for (int32 Index = 0; Index < 4; ++Index) { Bytes[16 + Index] = uint8(uint32(Payload.Num()) >> (8 * Index)); }
		Bytes.Append(Payload); Bytes.AddZeroed(20); Resign(Bytes); return true;
	}
END_DEFINE_SPEC(FSaveIntegrationSpec)

void FSaveIntegrationSpec::Define()
{
	BeforeEach([this]()
	{
		Slot = TEXT("SaveIntegration_") + FGuid::NewGuid().ToString(EGuidFormats::Digits); LastSequence = 0; Error.Reset();
		NewSession(); World.SetSeed(94731);
		UAbilityDefinition* Strike = World.MakeAbility({AbilityTest::MakeDamage(99, EAreaPart::All, ETargetFilter::UnitsAndDestructibleObjects)}, 0, 14);
		for (FHeroPlacement& Placement : World.GetConfig()->HeroPlacements)
		{
			Placement.Hero = World.MakeHeroDefinition(6, {Strike}); Placement.Hero->MovePoints = 20;
		}
		Scenario.Reset(NewObject<UScenarioDefinition>()); Scenario->Type = EScenarioType::OpenPassage;
		Scenario->SealIds = {10, 11}; Scenario->ProtectedObjectId = 12;
		Floor.Reset(NewObject<UFloorDefinition>()); Floor->Profile = EDungeonDataProfile::TargetProgression;
		Floor->Battlefield = World.GetConfig(); Floor->Scenario = Scenario.Get(); Floor->bRequirePreparationConfirmation = true;
		Floor->MainRewardGold = 60;
		Floor->EntranceTiles = {FIntPoint(1, 2), FIntPoint(2, 1), FIntPoint(3, 1)};
		Floor->ExitTiles = {FIntPoint(2, 3), FIntPoint(3, 3), FIntPoint(4, 3)};
		for (int32 Id : {10, 11, 12})
		{
			FObjectiveObjectDefinition Object; Object.ObjectId = Id;
			Object.Type = Id == 12 ? EObjectiveObjectType::Mechanism : EObjectiveObjectType::Seal;
			Object.Position = Id == 12 ? FIntPoint(4, 4) : FIntPoint(Id - 8, 2); Object.MaxHealth = Id == 12 ? 6 : 0;
			Floor->Objects.Add(Object);
		}
		Floor->CacheConfig.Chance = 0.f;
		Route.Reset(NewObject<UExpeditionDefinition>()); Route->Floors = {Floor.Get(), Floor.Get()};
		Route->TargetDepth = 2; Route->RelicId = TEXT("IntegrationRelic"); Route->UnlockMilestoneId = TEXT("IntegrationGoal");
		Route->Goal = FText::FromString(TEXT("Integration route"));
		Check(Expedition->StartNewGame(*World.GetConfig(), Error), TEXT("initial roster"));
	});
	AfterEach([this]()
	{
		World.Destroy(); Battle = nullptr; Expedition = nullptr;
		Instance->Shutdown(); Instance.Reset(); Floor.Reset(); Scenario.Reset(); Route.Reset(); Catalog.Reset();
		UGameplayStatics::DeleteGameInSlot(Slot + TEXT("_A"), 0); UGameplayStatics::DeleteGameInSlot(Slot + TEXT("_B"), 0);
	});

	It("restores every scenario expedition boundary and retries operations after restart", [this]()
	{
		Floor->CacheConfig.bForcePlacement = true; Floor->CacheConfig.ForcedPosition = FIntPoint(1, 3);
		FWaveDefinition Wave; Wave.WaveId = 0; Wave.SpawnRound = 0;
		FWaveMonsterDefinition Spawn; Spawn.SpawnId = 100; Spawn.Monster = World.MakeMonsterDefinition(1, 0); Spawn.Monster->ExperienceReward = 1;
		Wave.Monsters.Add(Spawn); Floor->Waves.Add(Wave);
		if (!Start() || !RoundTrip(TEXT("preparation"))) { return; }
		if (!TestTrue(TEXT("confirm preparation"), Battle->ConfirmPreparation()) || !RoundTrip(TEXT("first player turn"))) { return; }
		const int32 CacheId = Battle->GetCacheState().ObjectId;
		if (!TestEqual(TEXT("open cache"), Interact(0, CacheId), EBattleActionResult::Success) || !RoundTrip(TEXT("cache interaction and reward"))) { return; }
		Battle->EndPlayerTurn();
		if (!RoundTrip(TEXT("complete enemy turn"))) { return; }
		TestEqual(TEXT("cache retry rejected"), Interact(0, CacheId), EBattleActionResult::InvalidObject);
		TestEqual(TEXT("single cache payment"), Expedition->GetExpedition().LootGold, int64(30));
		UUseAbilityAction* Hit = NewObject<UUseAbilityAction>(); Hit->Unit = Battle->GetHeroes()[0]; Hit->AbilityIndex = 0;
		Hit->SelectedTile = Battle->GetLivingMonsters()[0]->GridPosition;
		if (!TestEqual(TEXT("earn shared XP"), Battle->TryExecute(Hit), EBattleActionResult::Success) || !RoundTrip(TEXT("ability and unallocated XP"))) { return; }
		Battle->EndPlayerTurn();
		if (!TestEqual(TEXT("first seal"), Interact(0, 10), EBattleActionResult::Success) || !RoundTrip(TEXT("first seal interaction"))) { return; }
		if (!TestEqual(TEXT("second seal"), Interact(2, 11), EBattleActionResult::Success) || !RoundTrip(TEXT("second seal interaction"))) { return; }
		Battle->EndPlayerTurn();
		if (!RoundTrip(TEXT("scenario timer"))) { return; }
		Battle->EndPlayerTurn();
		if (!RoundTrip(TEXT("forward exit opens"))) { return; }
		for (int32 Index = 0; Index < 3; ++Index)
		{
			if (!TestEqual(TEXT("move to exit"), Move(Index, Floor->ExitTiles[Index]), EBattleActionResult::Success)
				|| !RoundTrip(TEXT("movement before evacuation"))) { return; }
			if (!TestEqual(TEXT("forward evacuation"), Exit(Index, EEvacuationDirection::Forward), EBattleActionResult::Success)
				|| !RoundTrip(Index == 2 ? TEXT("final evacuation and committed result") : TEXT("evacuation and direction"))) { return; }
			TestTrue(TEXT("evacuated hero cannot act twice"), Exit(Index, EEvacuationDirection::Forward) != EBattleActionResult::Success);
		}
		FFloorResult Retry = *Battle->GetFloorResult();
		const FExpeditionSaveState BeforeRetry = Expedition->CaptureState();
		Check(Expedition->CommitFloorResult(Retry, Error), TEXT("repeat result commit"));
		TestTrue(TEXT("commit retry is a read"), FExpeditionSaveState::StaticStruct()->CompareScriptStruct(&BeforeRetry, &Expedition->CaptureState(), 0));
		for (const FHeroRecord& Hero : Expedition->GetHeroes()) { TestEqual(TEXT("exact thirds"), Hero.ExperienceSixths, int64(2)); }
		if (!TestTrue(TEXT("show transition"), Battle->BeginFloorTransition()) || !RoundTrip(TEXT("transition screen"))) { return; }
		if (!TestTrue(TEXT("continue"), Battle->RequestFloorTransition(EFloorTransitionRequest::Continue)) || !RoundTrip(TEXT("next floor preparation"))) { return; }
		const FGuid NewFloor = Battle->GetFloorInstanceId();
		TestFalse(TEXT("repeat continuation rejected"), Battle->RequestFloorTransition(EFloorTransitionRequest::Continue));
		TestEqual(TEXT("one new floor"), Battle->GetFloorInstanceId(), NewFloor);
		Battle->ConfirmPreparation();
		TestEqual(TEXT("retreat first hero"), Exit(0, EEvacuationDirection::Entrance), EBattleActionResult::Success);
		if (!RoundTrip(TEXT("entrance direction"))) { return; }
		for (int32 Index = 1; Index < 3; ++Index) { TestEqual(TEXT("retreat"), Exit(Index, EEvacuationDirection::Entrance), EBattleActionResult::Success); }
		if (!RoundTrip(TEXT("retreat result"))) { return; }
		if (!TestTrue(TEXT("return to town"), Battle->RequestFloorTransition(EFloorTransitionRequest::ReturnToTown)) || !RoundTrip(TEXT("town transition and payout"))) { return; }
		const FExpeditionSaveState Town = Expedition->CaptureState();
		Check(Expedition->ReturnToTown(Error), TEXT("repeat return"));
		TestEqual(TEXT("single payout"), Expedition->GetTownGold(), int64(90));
		TestTrue(TEXT("return preserves visit and resources"), FExpeditionSaveState::StaticStruct()->CompareScriptStruct(&Town, &Expedition->CaptureState(), 0));
	});

	It("restores hiring purchases ordered slots and respec at each town commit", [this]()
	{
		UpgradeFixture();
		if (!Check(Expedition->SaveTown(Slot, Error), TEXT("initial town")) || !RoundTrip(TEXT("initial town"), true)) { return; }
		const FGuid HeroId = Party()[0], Visit = Expedition->CaptureState().TownVisitId, Operation = FGuid::NewGuid();
		FGuid Hired, Retried;
		UUnitDefinition* Definition = Floor->Battlefield->HeroPlacements[0].Hero;
		if (!Check(Expedition->HireHero(Definition, FText::FromString(TEXT("Recruit")), Visit, Operation, Hired, Error), TEXT("hire"))
			|| !RoundTrip(TEXT("paid hire and receipt"), true)) { return; }
		Check(Expedition->HireHero(Definition, FText::FromString(TEXT("Recruit")), Visit, Operation, Retried, Error), TEXT("repeat hire"));
		TestEqual(TEXT("same hire identity"), Retried, Hired); TestEqual(TEXT("charged once"), Expedition->GetTownGold(), int64(300));
		TestFalse(TEXT("conflicting hire rejected"), Expedition->HireHero(Definition, FText::FromString(TEXT("Different")), Visit, Operation, Retried, Error));
		TestFalse(TEXT("stale visit rejected"), Expedition->HireHero(Definition, FText(), FGuid::NewGuid(), Operation, Retried, Error));
		if (!Check(Expedition->SelectTownParty({HeroId, Hired}, Error), TEXT("selection")) || !RoundTrip(TEXT("party selection"), true)) { return; }
		for (const TCHAR* Purchase : {TEXT("Mage.Kinetic.1"), TEXT("Stat.Health"), TEXT("Stat.Health"), TEXT("Stat.Movement"),
			TEXT("Mage.Kinetic.2"), TEXT("Mage.Kinetic.3"), TEXT("Mage.Kinetic.4")})
		{
			if (!Check(Expedition->PurchaseUpgrade(HeroId, Purchase, Error), TEXT("purchase")) || !RoundTrip(Purchase, true)) { return; }
			// HP has two separately purchasable increments with the same acquisition ID.
			if (FName(Purchase) == TEXT("Stat.Health") && Expedition->FindHero(HeroId)->MaxHealth == 7) { continue; }
			const FExpeditionSaveState Before = Expedition->CaptureState();
			TestFalse(TEXT("duplicate purchase rejected"), Expedition->PurchaseUpgrade(HeroId, Purchase, Error));
			TestTrue(TEXT("no duplicate point spending"), FExpeditionSaveState::StaticStruct()->CompareScriptStruct(&Before, &Expedition->CaptureState(), 0));
		}
		if (!Check(Expedition->SetLoadout(HeroId, {NAME_None, TEXT("Impulse")}, Error), TEXT("ordered loadout"))
			|| !RoundTrip(TEXT("ordered loadout with empty slot"), true)) { return; }
		Check(Expedition->SetLoadout(HeroId, {NAME_None, TEXT("Impulse")}, Error), TEXT("repeat loadout"));
		if (!RoundTrip(TEXT("repeat assignment preserves loadout"), true)) { return; }
		if (!Check(Expedition->RespecHero(HeroId, Error), TEXT("respec")) || !RoundTrip(TEXT("respec refund and debit"), true)) { return; }
		const FExpeditionSaveState Before = Expedition->CaptureState();
		TestFalse(TEXT("repeat respec rejected"), Expedition->RespecHero(HeroId, Error));
		TestTrue(TEXT("no repeated respec charge"), FExpeditionSaveState::StaticStruct()->CompareScriptStruct(&Before, &Expedition->CaptureState(), 0));
	});

	It("restores purchases between floors with the frozen result and actor projection", [this]()
	{
		UpgradeFixture(); Scenario->Type = EScenarioType::ProtectSource; Floor->Objects.Last().Type = EObjectiveObjectType::Source;
		if (!Start()) { return; } Battle->ConfirmPreparation();
		for (int32 Round = 0; Round < 5; ++Round) { Battle->EndPlayerTurn(); }
		for (int32 Index = 0; Index < 3; ++Index)
		{
			if (!TestEqual(TEXT("move to exit"), Move(Index, Floor->ExitTiles[Index]), EBattleActionResult::Success)
				|| !TestEqual(TEXT("evacuate"), Exit(Index, EEvacuationDirection::Forward), EBattleActionResult::Success)) { return; }
		}
		if (!RoundTrip(TEXT("successful result before progression"))) { return; }
		const FGuid HeroId = Party()[0];
		for (const TCHAR* Purchase : {TEXT("Mage.Kinetic.1"), TEXT("Stat.Health"), TEXT("Stat.Health"), TEXT("Stat.Movement"),
			TEXT("Mage.Kinetic.2"), TEXT("Mage.Kinetic.3"), TEXT("Mage.Kinetic.4")})
		{
			if (!Check(Expedition->PurchaseUpgrade(HeroId, Purchase, Error), TEXT("between-floor purchase"))
				|| !RoundTrip(Purchase)) { return; }
			if (FName(Purchase) != TEXT("Stat.Health") || Expedition->FindHero(HeroId)->MaxHealth == 8)
			{ TestFalse(TEXT("duplicate between-floor purchase rejected"), Expedition->PurchaseUpgrade(HeroId, Purchase, Error)); }
		}
		if (!Check(Expedition->SetLoadout(HeroId, {NAME_None, TEXT("Impulse")}, Error), TEXT("between-floor loadout"))
			|| !RoundTrip(TEXT("between-floor empty and learned slots"))) { return; }
		TestEqual(TEXT("frozen result retains historical HP"), Battle->GetFloorResult()->GetHeroes()[0].MaxHealth, 6);
		TestEqual(TEXT("actor uses acquired HP"), Battle->GetHeroes()[0]->GetMaxHealth(), 8);
	});

	It("restores warnings reservations and a blocked spawn queue without rerolling", [this]()
	{
		Scenario->Type = EScenarioType::ProtectSource; Floor->Objects.Last().Type = EObjectiveObjectType::Source;
		Floor->Battlefield->MonsterSpawnArea = FGridArea{6, 6, 1, 1};
		FWaveDefinition Wave; Wave.WaveId = 0; Wave.SpawnRound = 1;
		for (int32 Id : {100, 101})
		{
			FWaveMonsterDefinition Spawn; Spawn.SpawnId = Id; Spawn.Monster = World.MakeMonsterDefinition(2, 0); Wave.Monsters.Add(Spawn);
		}
		Floor->Waves.Add(Wave);
		if (!Start()) { return; } Battle->ConfirmPreparation();
		if (!TestEqual(TEXT("one assigned warning"), Battle->GetSpawnReservations().Num(), 1)
			|| !TestEqual(TEXT("both spawn entries retained"), Battle->GetPendingSpawns().Num(), 2)
			|| !RoundTrip(TEXT("warning reservation and unassigned entry"))) { return; }
		Battle->EndPlayerTurn();
		if (!RoundTrip(TEXT("occupied spawn and waiting queue"))) { return; }
		TestEqual(TEXT("one monster spawned"), Battle->GetLivingMonsters().Num(), 1);
		TestEqual(TEXT("second entry waits"), Battle->GetPendingSpawns().Num(), 1);
	});

	const TCHAR* DamageCases[] = {TEXT("magic"), TEXT("envelope version"), TEXT("zero sequence"), TEXT("payload length"),
		TEXT("payload checksum"), TEXT("digest"), TEXT("truncated prefix"), TEXT("truncated payload"), TEXT("truncated digest"),
		TEXT("trailing bytes"), TEXT("future schema"), TEXT("payload sequence mismatch"), TEXT("invalid persistent gold"), TEXT("missing asset")};
	for (int32 Damage = 0; Damage < UE_ARRAY_COUNT(DamageCases); ++Damage)
	{
		It(FString(TEXT("recovers the prior complete expedition after damaged ")) + DamageCases[Damage], [this, Damage]()
		{
			if (!Start()) { return; }
			TStrongObjectPtr<UDungeonSaveGame> Prior(FDungeonSaveStorage::Load(Slot, Error));
			if (!TestNotNull(TEXT("prior preparation"), Prior.Get())) { return; }
			Battle->ConfirmPreparation();
			TStrongObjectPtr<UDungeonSaveGame> Latest(FDungeonSaveStorage::Load(Slot, Error));
			if (!TestNotNull(TEXT("latest player turn"), Latest.Get())) { return; }
			TArray<uint8> OriginalA, Bytes;
			if (!Check(UGameplayStatics::LoadDataFromSlot(OriginalA, Slot + TEXT("_A"), 0), TEXT("read prior bytes"))
				|| !Check(UGameplayStatics::LoadDataFromSlot(Bytes, Slot + TEXT("_B"), 0), TEXT("read latest bytes"))) { return; }
			switch (Damage)
			{
			case 0: Bytes[0] ^= 0x80; break;
			case 1: Bytes[4] = 2; break;
			case 2: FMemory::Memzero(Bytes.GetData() + 8, 8); Resign(Bytes); break;
			case 3: Bytes[16] ^= 1; Resign(Bytes); break;
			case 4: Bytes[20] ^= 1; break;
			case 5: Bytes.Last() ^= 1; break;
			case 6: Bytes.SetNum(10); break;
			case 7: Bytes.SetNum(20 + (Bytes.Num() - 40) / 2); break;
			case 8: Bytes.SetNum(Bytes.Num() - 1); break;
			case 9: Bytes.Add(0); break;
			case 10: Latest->Version = UDungeonSaveGame::CurrentVersion + 1; if (!ReplacePayload(Bytes, *Latest)) { return; } break;
			case 11: ++Latest->Sequence; if (!ReplacePayload(Bytes, *Latest)) { return; } break;
			case 12: Latest->ExpeditionState.TownGold = -1; if (!ReplacePayload(Bytes, *Latest)) { return; } break;
			case 13: Latest->Units[0].Definition = TSoftObjectPtr<UUnitDefinition>(FSoftObjectPath(TEXT("/Game/Tests/MissingSaveHero.MissingSaveHero"))); if (!ReplacePayload(Bytes, *Latest)) { return; } break;
			}
			if (!Check(UGameplayStatics::SaveDataToSlot(Bytes, Slot + TEXT("_B"), 0), TEXT("inject damaged write"))) { return; }
			TStrongObjectPtr<UDungeonSaveGame> Recovered(FDungeonSaveStorage::Load(Slot, Error));
			if (!TestNotNull(TEXT("fallback checkpoint"), Recovered.Get()) || !SaveTest::Compare(*this, *Prior, *Recovered, true)) { return; }
			TArray<uint8> Preserved;
			Check(UGameplayStatics::LoadDataFromSlot(Preserved, Slot + TEXT("_A"), 0), TEXT("read preserved generation"));
			TestTrue(TEXT("prior file unchanged"), Preserved == OriginalA);
			NewSession(); Recovered->MapPackage = UGameplayStatics::GetCurrentLevelName(World.GetWorld(), true);
			if (!Check(Battle->RestoreSave(*Recovered, World.GetGrid(), Error), TEXT("restore fallback in fresh session"))) { return; }
			TStrongObjectPtr<UDungeonSaveGame> Live(NewObject<UDungeonSaveGame>());
			if (!Check(Battle->CaptureSave(*Live, Error), TEXT("recapture fallback")) || !SaveTest::Compare(*this, *Recovered, *Live)) { return; }
			TestTrue(TEXT("continue after recovery"), Battle->ConfirmPreparation());
			TStrongObjectPtr<UDungeonSaveGame> Repaired(FDungeonSaveStorage::Load(Slot, Error));
			if (TestNotNull(TEXT("new generation replaces damage"), Repaired.Get()))
			{
				TestEqual(TEXT("sequence derives from last valid generation"), Repaired->Sequence, Prior->Sequence + 1);
				Check(Battle->CaptureSave(*Live, Error), TEXT("capture continued state")); SaveTest::Compare(*this, *Live, *Repaired);
			}
		});
	}

	It("preserves both damaged files and the running state when neither checkpoint is valid", [this]()
	{
		if (!Start()) { return; }
		TStrongObjectPtr<UDungeonSaveGame> Before(NewObject<UDungeonSaveGame>());
		if (!Check(Battle->CaptureSave(*Before, Error), TEXT("baseline"))) { return; }
		const TArray<uint8> Damaged = {0x44, 0x4e, 0x47};
		for (const TCHAR* Suffix : {TEXT("_A"), TEXT("_B")}) { Check(UGameplayStatics::SaveDataToSlot(Damaged, Slot + Suffix, 0), TEXT("damage slot")); }
		TestNull(TEXT("both invalid fail clearly"), FDungeonSaveStorage::Load(Slot, Error));
		TestTrue(TEXT("error describes both slots"), Error.Contains(TEXT("A:")) && Error.Contains(TEXT("B:")));
		TestFalse(TEXT("battle load fails"), Battle->LoadBattle(World.GetGrid()));
		TStrongObjectPtr<UDungeonSaveGame> After(NewObject<UDungeonSaveGame>());
		Check(Battle->CaptureSave(*After, Error), TEXT("state after failed load")); SaveTest::Compare(*this, *Before, *After);
		for (const TCHAR* Suffix : {TEXT("_A"), TEXT("_B")})
		{
			TArray<uint8> Bytes; Check(UGameplayStatics::LoadDataFromSlot(Bytes, Slot + Suffix, 0), TEXT("damaged file retained"));
			TestTrue(TEXT("failed load never overwrites damage"), Bytes == Damaged);
		}
	});

	It("rolls back every town mutation if its checkpoint cannot be written", [this]()
	{
		UpgradeFixture(); const FGuid HeroId = Party()[0];
		Check(Expedition->PurchaseUpgrade(HeroId, TEXT("Mage.Kinetic.1"), Error), TEXT("setup learned ability"));
		if (!RoundTrip(TEXT("baseline purchase"), true)) { return; }
		const FExpeditionSaveState Before = Expedition->CaptureState();
		Expedition->ConfigureTownSaveSlot(TEXT("../InvalidSaveIntegration"));
		FGuid Hired;
		const TArray<TFunction<bool()>> Operations = {
			[this]() { return Expedition->SelectTownParty({}, Error); },
			[this, &Hired]() { return Expedition->HireHero(Floor->Battlefield->HeroPlacements[0].Hero, FText(), Expedition->CaptureState().TownVisitId, FGuid::NewGuid(), Hired, Error); },
			[this, HeroId]() { return Expedition->PurchaseUpgrade(HeroId, TEXT("Mage.Kinetic.2"), Error); },
			[this, HeroId]() { return Expedition->SetLoadout(HeroId, {NAME_None, TEXT("Impulse")}, Error); },
			[this, HeroId]() { return Expedition->RespecHero(HeroId, Error); }
		};
		for (const auto& Operation : Operations)
		{
			TestFalse(TEXT("failed write rejects operation"), Operation()); TestFalse(TEXT("write error is reported"), Error.IsEmpty());
			TestTrue(TEXT("all resources and markers unchanged"), FExpeditionSaveState::StaticStruct()->CompareScriptStruct(&Before, &Expedition->CaptureState(), 0));
			TStrongObjectPtr<UDungeonSaveGame> Disk(FDungeonSaveStorage::Load(Slot, Error));
			if (TestNotNull(TEXT("previous checkpoint retained"), Disk.Get()))
			{
				TestEqual(TEXT("failed operation does not advance generation"), Disk->Sequence, LastSequence);
				TestTrue(TEXT("disk state unchanged"), FExpeditionSaveState::StaticStruct()->CompareScriptStruct(&Before, &Disk->ExpeditionState, 0));
			}
		}
	});

	It("round-trips the authored route using persistent asset paths", [this]()
	{
		Route.Reset(LoadObject<UExpeditionDefinition>(nullptr, TEXT("/Game/Tests/ExpeditionRoute/DA_TEST_Route.DA_TEST_Route")));
		if (!TestNotNull(TEXT("authored route"), Route.Get())) { return; }
		Floor.Reset(Route->Floors[0].LoadSynchronous());
		if (!TestNotNull(TEXT("authored first floor"), Floor.Get())) { return; }
		Check(Expedition->StartNewGame(*Floor->Battlefield, Error), TEXT("authored roster"));
		if (!Start() || !RoundTrip(TEXT("authored initial boundary"))) { return; }
		TestTrue(TEXT("persistent floor path"), Floor->GetPathName().StartsWith(TEXT("/Game/")));
		for (const FHeroRecord& Hero : Expedition->GetHeroes()) { TestTrue(TEXT("persistent hero asset path"), Hero.Definition.ToString().StartsWith(TEXT("/Game/"))); }
		if (Battle->GetCurrentPhase() == EBattlePhase::Preparation) { Battle->ConfirmPreparation(); }
		else { Battle->EndPlayerTurn(); }
		World.AdvanceTime(30.f); // Authored rules can delay the first monster movement/intent phase too.
		if (!TestTrue(TEXT("authored phase chain completed"), Battle->IsPlayerTurn() || Battle->IsBattleOver())) { return; }
		RoundTrip(TEXT("authored next player boundary"));
	});

	It("restores relic delivery healing and milestone exactly once", [this]()
	{
		Scenario->Type = EScenarioType::ProtectSource; Floor->Objects.Last().Type = EObjectiveObjectType::Source; Route->TargetDepth = 1;
		if (!Start()) { return; } Battle->ConfirmPreparation(); Battle->GetHeroes()[0]->SetHealth(2);
		for (int32 Round = 0; Round < 5; ++Round) { Battle->EndPlayerTurn(); }
		for (int32 Index = 0; Index < 3; ++Index)
		{
			if (!TestEqual(TEXT("move to exit"), Move(Index, Floor->ExitTiles[Index]), EBattleActionResult::Success)
				|| !TestEqual(TEXT("evacuate"), Exit(Index, EEvacuationDirection::Forward), EBattleActionResult::Success)) { return; }
		}
		if (!RoundTrip(TEXT("relic acquired before delivery"))) { return; }
		TestTrue(TEXT("relic retained"), Expedition->GetExpedition().bHasRelic); TestEqual(TEXT("no premature delivery"), Expedition->GetTownGold(), int64(0));
		if (!TestTrue(TEXT("return"), Battle->RequestFloorTransition(EFloorTransitionRequest::ReturnToTown))
			|| !RoundTrip(TEXT("relic delivery town checkpoint"))) { return; }
		const FExpeditionSaveState Paid = Expedition->CaptureState();
		TestEqual(TEXT("main reward plus delivery once"), Paid.TownGold, int64(160)); TestTrue(TEXT("goal completed"), Paid.Expedition.bGoalCompleted);
		TestTrue(TEXT("milestone saved"), Paid.UnlockedMilestones.Contains(Route->UnlockMilestoneId)); TestEqual(TEXT("town healing saved"), Paid.Heroes[0].Health, 6);
		Check(Expedition->ReturnToTown(Error), TEXT("repeat delivery"));
		TestTrue(TEXT("no repeated payment healing or visit"), FExpeditionSaveState::StaticStruct()->CompareScriptStruct(&Paid, &Expedition->CaptureState(), 0));
		if (!Check(Expedition->SaveTown(Slot, Error), TEXT("standalone paid town")) || !RoundTrip(TEXT("standalone delivered town"), true)) { return; }
		Check(Expedition->ReturnToTown(Error), TEXT("repeat return from standalone save"));
		TestEqual(TEXT("still paid once"), Expedition->GetTownGold(), int64(160));
	});

	It("restores a destroyed objective and explicit cache absence from the snapshot", [this]()
	{
		Scenario->Type = EScenarioType::ProtectSource; Floor->Objects.Last().Type = EObjectiveObjectType::Source;
		if (!Start()) { return; } Battle->ConfirmPreparation();
		UUseAbilityAction* Hit = NewObject<UUseAbilityAction>(); Hit->Unit = Battle->GetHeroes()[0]; Hit->AbilityIndex = 0; Hit->SelectedTile = FIntPoint(4, 4);
		if (!TestEqual(TEXT("destroy source"), Battle->TryExecute(Hit), EBattleActionResult::Success)
			|| !RoundTrip(TEXT("object destruction and failed scenario"))) { return; }
		TestTrue(TEXT("destroyed source remains absent"), Battle->FindObjectById(12)->bDestroyed);
		TestNull(TEXT("destroyed source does not block grid"), World.GetGrid()->GetModel().GetObjectOccupant(FIntPoint(4, 4)));
		TestTrue(TEXT("cache absence was resolved"), Battle->GetCacheState().bGenerationResolved && !Battle->GetCacheState().bExists);
		Floor->CacheConfig.Chance = 1.f;
		TStrongObjectPtr<UDungeonSaveGame> Saved(FDungeonSaveStorage::Load(Slot, Error));
		if (!TestNotNull(TEXT("load after cache config changes"), Saved.Get())) { return; }
		Saved->MapPackage = UGameplayStatics::GetCurrentLevelName(World.GetWorld(), true);
		Check(Battle->RestoreSave(*Saved, World.GetGrid(), Error), TEXT("restore after cache config changes"));
		TestFalse(TEXT("absence does not reroll from changed asset"), Battle->GetCacheState().bExists);
	});

	It("restores defeat with permanent loss reserves and unchanged town gold", [this]()
	{
		const FGuid HeroId = Party()[0]; Check(Expedition->SelectTownParty({HeroId}, Error), TEXT("single participant"));
		FExpeditionSaveState State = Expedition->CaptureState(); State.TownGold = 200; Check(Expedition->RestoreState(State, Error), TEXT("town funds"));
		UAbilityDefinition* Strike = World.MakeAbility({AbilityTest::MakeDamage(99)}, 1, 14);
		FWaveDefinition Wave; Wave.WaveId = 0; Wave.SpawnRound = 0;
		FWaveMonsterDefinition Spawn; Spawn.SpawnId = 100; Spawn.Monster = World.MakeMonsterDefinition(10, 0, {Strike}); Wave.Monsters.Add(Spawn); Floor->Waves.Add(Wave);
		if (!Start()) { return; } Battle->ConfirmPreparation();
		if (!RoundTrip(TEXT("before lethal enemy turn"))) { return; }
		Battle->EndPlayerTurn();
		if (!TestEqual(TEXT("defeat"), Battle->GetResult(), EBattleResult::Defeat) || !RoundTrip(TEXT("defeat committed during enemy turn"))) { return; }
		TestTrue(TEXT("permanent loss restored"), Expedition->FindHero(HeroId)->bPermanentlyDead);
		TestEqual(TEXT("town gold retained"), Expedition->GetTownGold(), int64(200));
		TestFalse(TEXT("reserve survives"), Expedition->GetHeroes()[1].bPermanentlyDead);
		TestEqual(TEXT("reserve receives no XP"), Expedition->GetHeroes()[1].ExperienceSixths, int64(0));
		if (TestTrue(TEXT("town after defeat"), Battle->RequestFloorTransition(EFloorTransitionRequest::ReturnToTown))) { RoundTrip(TEXT("town after defeat")); }
	});

	It("preserves the previous file and town transaction on a platform write failure", [this]()
	{
		UpgradeFixture();
		if (!Check(Expedition->SaveTown(Slot, Error), TEXT("baseline town"))) { return; }
		const FExpeditionSaveState Before = Expedition->CaptureState(); const FGuid HeroId = Party()[0];
		TArray<uint8> Original;
		if (!Check(UGameplayStatics::LoadDataFromSlot(Original, Slot + TEXT("_A"), 0), TEXT("baseline envelope"))) { return; }
		// A directory at the generated test target forces the desktop raw backend's file write to fail.
		const FString BlockedPath = FPaths::ProjectSavedDir() / TEXT("SaveGames") / (Slot + TEXT("_B.sav"));
		if (!TestTrue(TEXT("block the target file"), IFileManager::Get().MakeDirectory(*BlockedPath))) { return; }
		ON_SCOPE_EXIT { IFileManager::Get().DeleteDirectory(*BlockedPath, false, false); };
		TestFalse(TEXT("failed physical write rejects purchase"), Expedition->PurchaseUpgrade(HeroId, TEXT("Stat.Health"), Error));
		TestTrue(TEXT("platform failure is reported"), Error.Contains(TEXT("Could not write checkpoint")));
		TestTrue(TEXT("failed write leaves all state intact"), FExpeditionSaveState::StaticStruct()->CompareScriptStruct(&Before, &Expedition->CaptureState(), 0));
		TArray<uint8> Preserved; Check(UGameplayStatics::LoadDataFromSlot(Preserved, Slot + TEXT("_A"), 0), TEXT("preserved envelope"));
		TestTrue(TEXT("prior file is byte-identical"), Original == Preserved);
		TStrongObjectPtr<UDungeonSaveGame> Valid(FDungeonSaveStorage::Load(Slot, Error));
		if (!TestNotNull(TEXT("prior still loads"), Valid.Get())) { return; }
		TestEqual(TEXT("failed write kept generation"), Valid->Sequence, int64(1));
		if (!TestTrue(TEXT("unblock test destination"), IFileManager::Get().DeleteDirectory(*BlockedPath, false, false))) { return; }
		if (Check(Expedition->PurchaseUpgrade(HeroId, TEXT("Stat.Health"), Error), TEXT("retry after storage recovery")))
		{ RoundTrip(TEXT("successful retry after platform write failure"), true); }
	});
}
#endif
