#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Objectives/ScenarioRules.h"
#include "Tests/AbilityTestHelpers.h"

BEGIN_DEFINE_SPEC(FScenarioRulesSpec, "Dungeon.Scenarios.Rules",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
	FAbilityTestBed Bed;
	FScenarioState State;
	TArray<FObjectiveObjectState> Objects;
	FCacheState Cache;
	FRandomStream Random;
	FCacheGenerationConfig CacheConfig;
	TArray<FIntPoint> Starts;
	TArray<FIntPoint> Entrance;
	TArray<FIntPoint> Exit;
END_DEFINE_SPEC(FScenarioRulesSpec)

void FScenarioRulesSpec::Define()
{
	BeforeEach([this]()
	{
		Bed.Init();
		State = FScenarioState();
		State.SealIds = {0, 1};
		State.ProtectedObjectId = 2;
		Objects.Reset();
		for (int32 Id = 0; Id < 3; ++Id)
		{
			FObjectiveObjectState Object;
			Object.ObjectId = Id;
			Object.Type = Id == 2 ? EObjectiveObjectType::Mechanism : EObjectiveObjectType::Seal;
			Object.Health = Object.MaxHealth = Id == 2 ? 6 : 0;
			Object.bDamageable = Id == 2;
			Objects.Add(Object);
		}
		Cache = FCacheState();
		CacheConfig = FCacheGenerationConfig();
		Random.Initialize(42);
		Starts = {FIntPoint(0, 0)};
		Entrance = {FIntPoint(0, 1), FIntPoint(0, 2)};
		Exit = {FIntPoint(7, 6), FIntPoint(7, 7)};
	});
	AfterEach([this]() { Bed.Reset(); });

	It("counts passage phases starting with the second activation round", [this]()
	{
		TestTrue("first seal", FScenarioRules::ActivateSeal(State, Objects, 0, 2));
		FScenarioRules::CompleteIntentPhase(State, Objects, 2);
		TestEqual("not started", State.TimerProgress, 0);
		TestTrue("second seal", FScenarioRules::ActivateSeal(State, Objects, 1, 4));
		TestEqual("recorded round", State.SecondActivationRound, 4);
		TestTrue("resolve that round", FScenarioRules::CompleteIntentPhase(State, Objects, 4));
		TestEqual("one of two", State.TimerProgress, 1);
		TestFalse("not open", State.bForwardExitOpen);
		TestFalse("same round cannot count twice", FScenarioRules::CompleteIntentPhase(State, Objects, 4));
		FScenarioRules::CompleteIntentPhase(State, Objects, 5);
		TestEqual("completed", State.State, EObjectiveState::Completed);
		TestTrue("open", State.bForwardExitOpen);
		TestFalse("mechanism immune", Objects[2].bDamageable);
		FScenarioRules::CompleteIntentPhase(State, Objects, 6);
		TestEqual("terminal progress", State.TimerProgress, 2);
	});
	It("does not reset seal activations or allow a second activation", [this]()
	{
		FScenarioRules::ActivateSeal(State, Objects, 0, 1);
		TestFalse("used seal", FScenarioRules::ActivateSeal(State, Objects, 0, 2));
		TestTrue("flag remains", Objects[0].bActivated);
		TestEqual("second activation not recorded", State.SecondActivationRound, int32(INDEX_NONE));
	});
	It("gives destruction priority over the final passage phase", [this]()
	{
		FScenarioRules::ActivateSeal(State, Objects, 0, 1);
		FScenarioRules::ActivateSeal(State, Objects, 1, 1);
		FScenarioRules::CompleteIntentPhase(State, Objects, 1);
		Objects[2].Health = 0;
		Objects[2].bDestroyed = true;
		FScenarioRules::CompleteIntentPhase(State, Objects, 2);
		TestEqual("failed", State.State, EObjectiveState::Failed);
		TestEqual("no final tick", State.TimerProgress, 1);
		TestFalse("closed", State.bForwardExitOpen);
		TestFalse("cannot restart failed task", FScenarioRules::ActivateSeal(State, Objects, 0, 3));
	});
	It("protects the source through five fully resolved phases", [this]()
	{
		State.Type = EScenarioType::ProtectSource;
		Objects[2].Type = EObjectiveObjectType::Source;
		FScenarioRules::Initialize(State, Objects);
		for (int32 Round = 1; Round <= 4; ++Round) { FScenarioRules::CompleteIntentPhase(State, Objects, Round); }
		TestEqual("active after four", State.State, EObjectiveState::Active);
		TestTrue("still vulnerable", Objects[2].bDamageable);
		FScenarioRules::CompleteIntentPhase(State, Objects, 5);
		TestEqual("completed after five", State.State, EObjectiveState::Completed);
		TestFalse("immune", Objects[2].bDamageable);
		TestTrue("forward exit", State.bForwardExitOpen);
	});
	It("fails source protection if destruction occurs in the fifth phase", [this]()
	{
		State.Type = EScenarioType::ProtectSource;
		FScenarioRules::Initialize(State, Objects);
		for (int32 Round = 1; Round <= 4; ++Round) { FScenarioRules::CompleteIntentPhase(State, Objects, Round); }
		Objects[2].Health = 0;
		FScenarioRules::CompleteIntentPhase(State, Objects, 5);
		TestEqual("failure first", State.State, EObjectiveState::Failed);
		TestFalse("closed", State.bForwardExitOpen);
	});
	It("requires guardian death rather than absence of other monsters", [this]()
	{
		State.Type = EScenarioType::KillGuardian;
		FScenarioRules::Initialize(State, Objects);
		FScenarioRules::Refresh(State, Objects, false, true, true);
		TestEqual("guardian still required", State.State, EObjectiveState::Active);
		FScenarioRules::Refresh(State, Objects, true, false, false);
		TestEqual("completed with other monsters and waves", State.State, EObjectiveState::Completed);
	});
	It("completes only explicit clearance with no living or future monsters", [this]()
	{
		State.Type = EScenarioType::Clearance;
		FScenarioRules::Initialize(State, Objects);
		FScenarioRules::Refresh(State, Objects, false, true, false);
		TestFalse("pending spawns prevent completion", State.bForwardExitOpen);
		FScenarioRules::Refresh(State, Objects, false, false, true);
		TestFalse("living monsters prevent completion", State.bForwardExitOpen);
		FScenarioRules::Refresh(State, Objects, false, true, true);
		TestTrue("clearance opens exit", State.bForwardExitOpen);
		State = FScenarioState();
		FScenarioRules::Refresh(State, Objects, false, true, true);
		TestFalse("passage is not clearance", State.bForwardExitOpen);
	});
	It("saves a failed cache roll as resolved and never consumes RNG again", [this]()
	{
		Objects.Reset();
		CacheConfig.Chance = 0.f;
		TestTrue("roll", FScenarioRules::GenerateCache(Bed.State.Grid, Objects, Cache, Random, CacheConfig, Starts, Entrance, Exit));
		TestTrue("resolved absence", Cache.bGenerationResolved && !Cache.bExists);
		const int32 Seed = Random.GetCurrentSeed();
		CacheConfig.Chance = 1.f;
		TestFalse("no retry", FScenarioRules::GenerateCache(Bed.State.Grid, Objects, Cache, Random, CacheConfig, Starts, Entrance, Exit));
		TestEqual("RNG unchanged", Random.GetCurrentSeed(), Seed);
		TestEqual("no object", Objects.Num(), 0);
		TestFalse("no reward", Cache.RewardId.IsValid());
	});
	It("records absence when there are no candidates", [this]()
	{
		Objects.Reset();
		Bed.Init({}, 2, 1);
		Starts = {FIntPoint(0, 0)};
		Entrance = {FIntPoint(1, 0)};
		CacheConfig.Chance = 1.f;
		FScenarioRules::GenerateCache(Bed.State.Grid, Objects, Cache, Random, CacheConfig, Starts, Entrance, {});
		TestTrue("resolved", Cache.bGenerationResolved);
		TestFalse("absent", Cache.bExists);
	});
	It("checks an orthogonal approach after blocking the cache's own tile", [this]()
	{
		Bed.Init({FIntPoint(1, 0), FIntPoint(0, 1)});
		TestFalse("diagonal is insufficient", FScenarioRules::CanPlaceCache(Bed.State.Grid, FIntPoint(1, 1), Starts, {}, {}));
		Bed.Init();
		TestTrue("reachable side", FScenarioRules::CanPlaceCache(Bed.State.Grid, FIntPoint(1, 0), Starts, {}, {}));
		TestFalse("start excluded", FScenarioRules::CanPlaceCache(Bed.State.Grid, Starts[0], Starts, {}, {}));
		TestFalse("entrance excluded", FScenarioRules::CanPlaceCache(Bed.State.Grid, Entrance[0], Starts, Entrance, Exit));
	});
	It("generates a deterministic position with a stable unique reward ID", [this]()
	{
		Objects.Reset();
		CacheConfig.Chance = 1.f;
		FScenarioRules::GenerateCache(Bed.State.Grid, Objects, Cache, Random, CacheConfig, Starts, Entrance, Exit);
		TestTrue("exists", Cache.bExists);
		TestTrue("ID exists", Cache.RewardId.IsValid());
		const FGuid Reward = Cache.RewardId;
		const FIntPoint Position = Cache.Position;
		const int32 Seed = Random.GetCurrentSeed();
		TestFalse("already generated", FScenarioRules::GenerateCache(Bed.State.Grid, Objects, Cache, Random, CacheConfig, Starts, Entrance, Exit));
		TestTrue("same reward", Cache.RewardId == Reward);
		TestEqual("same RNG", Random.GetCurrentSeed(), Seed);
		Bed.Init(); Objects.Reset(); Cache = FCacheState(); Random.Initialize(42);
		FScenarioRules::GenerateCache(Bed.State.Grid, Objects, Cache, Random, CacheConfig, Starts, Entrance, Exit);
		TestEqual("same seeded position", Cache.Position, Position);
		TestTrue("another floor has another reward", Cache.RewardId != Reward);
	});
	It("forces the control cache independently of the chance", [this]()
	{
		Objects.Reset();
		CacheConfig.Chance = 0.f;
		CacheConfig.bForcePlacement = true;
		CacheConfig.ForcedPosition = FIntPoint(6, 2);
		FScenarioRules::GenerateCache(Bed.State.Grid, Objects, Cache, Random, CacheConfig, Starts, Entrance, Exit);
		TestTrue("exists", Cache.bExists);
		TestEqual("control tile", Cache.Position, FIntPoint(6, 2));
	});
	It("records cache opening once and retains its reward key without issuing currency", [this]()
	{
		Objects.Reset();
		CacheConfig.Chance = 1.f;
		FScenarioRules::GenerateCache(Bed.State.Grid, Objects, Cache, Random, CacheConfig, Starts, Entrance, Exit);
		const FGuid Reward = Cache.RewardId;
		TestTrue("open", FScenarioRules::OpenCache(Objects, Cache, Cache.ObjectId));
		TestTrue("both flags", Cache.bOpened && Objects[0].bOpened);
		TestFalse("no repeated opening", FScenarioRules::OpenCache(Objects, Cache, Cache.ObjectId));
		TestTrue("same transaction key", Cache.RewardId == Reward);
		TestEqual("scenario unaffected", State.State, EObjectiveState::Pending);
	});
}

#endif
