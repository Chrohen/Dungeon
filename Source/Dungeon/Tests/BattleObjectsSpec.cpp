#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Abilities/AbilityRules.h"
#include "Battle/BattleSubsystem.h"
#include "Battle/UseAbilityAction.h"
#include "Data/AbilityDefinition.h"
#include "Grid/BattleOverlayComponent.h"
#include "Grid/DungeonGridActor.h"
#include "Save/DungeonSaveGame.h"
#include "Tests/AbilityTestHelpers.h"
#include "Tests/BattleTestHelpers.h"
#include "Units/HeroUnit.h"
#include "Units/MonsterUnit.h"

BEGIN_DEFINE_SPEC(FBattleObjectsSpec, "Dungeon.Battle.Objects",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
	FBattleTestWorld World;
	UBattleSubsystem* Battle = nullptr;
	AHeroUnit* Hero = nullptr;
	FObjectiveObjectState Object;
	FScenarioState Scenario;

	bool Start(const TArray<FAbilityEffect>& Effects)
	{
		UAbilityDefinition* Ability = World.MakeAbility(Effects, 1, 7);
		Ability->Targeting.Shape = ETargetingShape::Cross;
		World.SetSingleHero(World.MakeHeroDefinition(6, {Ability}), FIntPoint(1, 2));
		Battle->StartBattle(World.GetConfig(), World.GetGrid());
		Hero = Battle->GetHeroes().Num() > 0 ? Battle->GetHeroes()[0] : nullptr;
		return TestNotNull("hero", Hero);
	}
	bool Initialize() { return Battle->InitializeObjectives({Object}, Scenario); }
	EBattleActionResult Use(FIntPoint Tile)
	{
		UUseAbilityAction* Action = NewObject<UUseAbilityAction>();
		Action->Unit = Hero;
		Action->AbilityIndex = 0;
		Action->SelectedTile = Tile;
		return Battle->TryExecute(Action);
	}
	static FAbilityEffect Damage(int32 Amount)
	{
		return AbilityTest::MakeDamage(Amount, EAreaPart::All, ETargetFilter::UnitsAndDestructibleObjects);
	}
END_DEFINE_SPEC(FBattleObjectsSpec)

void FBattleObjectsSpec::Define()
{
	BeforeEach([this]()
	{
		World.Create();
		Battle = World.GetBattle();
		Hero = nullptr;
		Object = FObjectiveObjectState();
		Object.ObjectId = 0;
		Object.Position = FIntPoint(2, 2);
		Object.Type = EObjectiveObjectType::Mechanism;
		Object.Health = Object.MaxHealth = 2;
		Object.bDamageable = true;
		Scenario = FScenarioState();
		Scenario.State = EObjectiveState::Active;
		Scenario.ProtectedObjectId = Object.ObjectId;
	});
	AfterEach([this]() { Hero = nullptr; Battle = nullptr; World.Destroy(); });

	It("copies live objects into snapshots and keeps preview independent of the world", [this]()
	{
		if (!Start({Damage(2)}) || !TestTrue("setup", Initialize())) { return; }
		const int32 ActorsBefore = World.CountUnitActors();
		FBattleSimState Snapshot = Battle->MakeSimState();
		TestEqual("live snapshot", Snapshot.Objects.Num(), 1);
		Snapshot.FindObject(0)->Health = 1;
		TestEqual("copy only", Battle->FindObjectById(0)->Health, 2);
		FAbilityOutcome Preview;
		TestTrue("preview", Battle->PreviewAbility(Hero, 0, Object.Position, Preview));
		TestTrue("predicted destruction", Preview.IsObjectDestroyed(0));
		TestTrue("predicted failure", Preview.WillFailObjective());
		TestEqual("still alive before execute", Battle->FindObjectById(0)->Health, 2);
		TestEqual("execute", Use(Object.Position), EBattleActionResult::Success);
		TestTrue("destroyed", Battle->FindObjectById(0)->bDestroyed);
		TestEqual("scenario failed", Battle->GetScenario().State, EObjectiveState::Failed);
		TestTrue("tile freed", World.GetGrid()->GetModel().IsPassable(Object.Position));
		TestEqual("no object actor disguised as unit", World.CountUnitActors(), ActorsBefore);
		TestEqual("same numeric ID did not damage hero", Hero->GetHealth(), 6);
		TestEqual("destroyed objects omitted", Battle->MakeSimState().Objects.Num(), 0);
	});
	It("applies destruction before moving the source onto the freed tile", [this]()
	{
		if (!Start({Damage(2), AbilityTest::MakeMoveSource(ESourceMoveMode::Dash)}) || !Initialize()) { return; }
		FAbilityOutcome Preview;
		TestTrue("preview", Battle->PreviewAbility(Hero, 0, Object.Position, Preview));
		FIntPoint Predicted;
		TestTrue("predicted movement", Preview.GetFinalPosition(Hero->UnitId, Predicted));
		TestEqual("execute", Use(Object.Position), EBattleActionResult::Success);
		TestEqual("same destination", Hero->GridPosition, Predicted);
		TestEqual("stood on object tile", Hero->GridPosition, Object.Position);
		TestTrue("object gone", Battle->FindObjectById(0)->bDestroyed);
	});
	It("uses the same vulnerability in the preview and execution", [this]()
	{
		if (!Start({Damage(2)}) || !Initialize()) { return; }
		TestTrue("disable damage", Battle->SetObjectDamageable(0, false));
		FAbilityOutcome Preview;
		TestTrue("preview", Battle->PreviewAbility(Hero, 0, Object.Position, Preview));
		TestEqual("no loss", Preview.GetDamageTo(FBattleTargetRef::Object(0)), 0);
		TestEqual("execute", Use(Object.Position), EBattleActionResult::Success);
		TestEqual("HP retained", Battle->FindObjectById(0)->Health, 2);
		TestEqual("scenario active", Battle->GetScenario().State, EObjectiveState::Active);
		TestFalse("object still blocks", World.GetGrid()->GetModel().IsPassable(Object.Position));
	});
	It("keeps setup atomic when an object would overlap a unit", [this]()
	{
		if (!Start({Damage(1)})) { return; }
		FObjectiveObjectState Invalid = Object;
		Invalid.ObjectId = 1;
		Invalid.Position = Hero->GridPosition;
		TestFalse("reject", Battle->InitializeObjectives({Object, Invalid}, Scenario));
		TestEqual("nothing installed", Battle->GetObjects().Num(), 0);
		TestEqual("no partial grid changes", World.GetGrid()->GetModel().ObjectOccupants.Num(), 0);
		TestTrue("valid retry", Initialize());
	});
	It("clears object and scenario state when the battle restarts", [this]()
	{
		if (!Start({Damage(1)}) || !Initialize()) { return; }
		Battle->StartBattle(World.GetConfig(), World.GetGrid());
		TestEqual("objects reset", Battle->GetObjects().Num(), 0);
		TestEqual("occupancy reset", World.GetGrid()->GetModel().ObjectOccupants.Num(), 0);
		TestEqual("scenario reset", Battle->GetScenario().State, EObjectiveState::Pending);
	});
	It("captures objective state in the current save schema", [this]()
	{
		if (!Start({Damage(1)}) || !Initialize()) { return; }
		TStrongObjectPtr<UDungeonSaveGame> Save(NewObject<UDungeonSaveGame>());
		FString Error;
		TestTrue("capture", Battle->CaptureSave(*Save, Error));
		TestEqual("schema", Save->Version, UDungeonSaveGame::CurrentVersion);
		TestTrue("objective state included", Save->bHasObjectives);
		TestEqual("objects included", Save->Objects.Num(), 1);
		TestTrue("cache absence recorded", Save->Cache.bGenerationResolved && !Save->Cache.bExists);
	});
	It("excludes a living unit removed from grid occupancy from the snapshot", [this]()
	{
		if (!Start({Damage(1)})) { return; }
		World.GetGrid()->BuildFromConfig(World.GetConfig());
		TestNull("off-field unit", Battle->MakeSimState().FindUnit(Hero->UnitId));
	});
	It("shows object loss and task failure without applying unit HP preview to an object ID", [this]()
	{
		if (!Start({Damage(2)}) || !Initialize()) { return; }
		FAbilityOutcome Preview;
		Battle->PreviewAbility(Hero, 0, Object.Position, Preview);
		UBattleOverlayComponent* Overlay = World.GetGrid()->GetOverlay();
		Overlay->ShowAbilityPreview(Preview);
		int32 Lost = 0;
		bool bDestroyed = false;
		TestTrue("object preview", Overlay->GetShownObjectPreview(0, Lost, bDestroyed));
		TestEqual("loss", Lost, 2);
		TestTrue("destruction", bDestroyed);
		TestTrue("task failure", Overlay->WillFailObjective());
		TestFalse("no false unit damage", Overlay->GetShownPreview(Hero, Lost, bDestroyed));
		TestTrue("typed object label", Overlay->GetLabels().ContainsByPredicate([](const FOverlayTileLabel& Label)
		{
			return Label.Target == FBattleTargetRef::Object(0) && Label.bDestroyed && Label.bObjectiveFailed && Label.Value == 2;
		}));
		Overlay->ClearAbilityPreview();
		TestFalse("preview cleared", Overlay->GetShownObjectPreview(0, Lost, bDestroyed));
		TestFalse("failure cleared", Overlay->WillFailObjective());
	});
	It("forecasts the same shifted projectile intent that execution rebuilds", [this]()
	{
		if (!Start({AbilityTest::MakePush(EPushDirection::AbilityDirection, 1)})) { return; }
		UAbilityDefinition* Shot = World.MakeAbility({Damage(1)}, 1, 6);
		Shot->Targeting.Shape = ETargetingShape::Cross;
		Shot->Targeting.Trajectory = ETrajectory::Projectile;
		AMonsterUnit* Monster = World.SpawnMonster(FIntPoint(3, 2), 5, Shot);
		if (!TestNotNull("monster", Monster)) { return; }
		FMonsterIntent Intent;
		Intent.bActive = true;
		Intent.AbilityIndex = 0;
		Intent.SelectedOffset = FIntPoint(-2, 0);
		Intent.Direction = EGridDirection::Left;
		Intent.Order = 1;
		Monster->SetIntent(Intent);
		if (!Initialize()) { return; }
		FAbilityOutcome Preview;
		if (!Battle->PreviewAbility(Hero, 0, Monster->GridPosition, Preview)) { AddError("preview failed"); return; }
		if (!TestEqual("one forecast", Preview.IntentPreviews.Num(), 1)) { return; }
		const FAbilityCast Forecast = Preview.IntentPreviews[0].Cast;
		TestEqual("shifted source", Forecast.SourcePosition, FIntPoint(4, 2));
		TestEqual("relative selection", Forecast.SelectedTile, FIntPoint(2, 2));
		TestEqual("impact on object", Forecast.TargetPoint, Object.Position);
		UBattleOverlayComponent* Overlay = World.GetGrid()->GetOverlay();
		Overlay->ShowIntents(Battle->GetIntentViews());
		Overlay->ShowAbilityPreview(Preview);
		TestEqual("shown forecast", Overlay->GetShownIntents()[0].Cast.SourcePosition, Forecast.SourcePosition);
		Overlay->ClearAbilityPreview();
		TestEqual("real source restored", Overlay->GetShownIntents()[0].Cast.SourcePosition, FIntPoint(3, 2));
		TestEqual("execute", Use(Monster->GridPosition), EBattleActionResult::Success);
		if (!TestEqual("one live intent", Battle->GetIntentViews().Num(), 1)) { return; }
		const FIntentView& View = Battle->GetIntentViews()[0];
		TestEqual("same source", View.Cast.SourcePosition, Forecast.SourcePosition);
		TestEqual("same direction", View.Cast.Direction, Forecast.Direction);
		TestEqual("same impact", View.Cast.TargetPoint, Forecast.TargetPoint);
		TestEqual("object HP forecast", View.Preview.GetDamageTo(FBattleTargetRef::Object(0)), 1);
		TestEqual("intent not executed yet", Battle->FindObjectById(0)->Health, 2);
	});
	It("removes a killed monster's intent from the ability forecast and the battle", [this]()
	{
		if (!Start({Damage(2)})) { return; }
		AMonsterUnit* Monster = World.SpawnMonster(FIntPoint(3, 2), 1, World.MakeAbility({Damage(1)}, 1, 6));
		if (!TestNotNull("monster", Monster)) { return; }
		FMonsterIntent Intent;
		Intent.bActive = true;
		Intent.AbilityIndex = 0;
		Intent.SelectedOffset = FIntPoint(-2, 0);
		Intent.Direction = EGridDirection::Left;
		Intent.Order = 1;
		Monster->SetIntent(Intent);
		if (!Initialize()) { return; }
		FAbilityOutcome Preview;
		Battle->PreviewAbility(Hero, 0, Monster->GridPosition, Preview);
		if (!TestEqual("one forecast", Preview.IntentPreviews.Num(), 1)) { return; }
		TestFalse("inactive forecast", Preview.IntentPreviews[0].bActive);
		TestEqual("execute", Use(Monster->GridPosition), EBattleActionResult::Success);
		TestEqual("no remaining intent", Battle->GetIntentViews().Num(), 0);
	});
}

#endif
