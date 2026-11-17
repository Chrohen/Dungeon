#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Abilities/AbilityRules.h"
#include "Tests/AbilityTestHelpers.h"

BEGIN_DEFINE_SPEC(FAbilityObjectsSpec, "Dungeon.Abilities.Objects",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
	FAbilityTestBed Bed;
	FResolvedAbility Ability;
	FAbilityOutcome Outcome;

	bool AddObject(int32 Id, FIntPoint Tile, int32 HP = 6, EObjectiveObjectType Type = EObjectiveObjectType::Mechanism, bool bDamageable = true)
	{
		FGridObjectOccupant Occupant;
		Occupant.ObjectId = Id;
		if (!Bed.State.Grid.PlaceObject(Occupant, Tile)) { return false; }
		FObjectiveObjectState Object;
		Object.ObjectId = Id;
		Object.Position = Tile;
		Object.Type = Type;
		Object.Health = Object.MaxHealth = HP;
		Object.bDamageable = bDamageable;
		Bed.State.Objects.Add(Object);
		return true;
	}
	bool Run(FIntPoint Tile)
	{
		FAbilityCast Cast;
		if (!FAbilityRules::MakeCast(Bed.State, 1, Ability, Tile, Cast)) { return false; }
		FAbilityRules::Simulate(Bed.State, Ability, Cast, Outcome);
		return true;
	}
	void Protect(int32 Id = 7)
	{
		Bed.State.Scenario.Type = EScenarioType::OpenPassage;
		Bed.State.Scenario.State = EObjectiveState::Active;
		Bed.State.Scenario.ProtectedObjectId = Id;
	}
	void Announce(int32 UnitId, const FResolvedAbility& IntentAbility, FIntPoint Offset, EGridDirection Direction)
	{
		FSimUnit* Unit = Bed.State.FindUnit(UnitId);
		FUnitAbilityState State;
		State.Ability = IntentAbility;
		Unit->Abilities.Add(State);
		Unit->Intent.bActive = true;
		Unit->Intent.AbilityIndex = 0;
		Unit->Intent.SelectedOffset = Offset;
		Unit->Intent.Direction = Direction;
		Unit->Intent.Order = 1;
	}
END_DEFINE_SPEC(FAbilityObjectsSpec)

void FAbilityObjectsSpec::Define()
{
	BeforeEach([this]()
	{
		Bed.Init();
		Bed.AddUnit(1, EUnitTeam::Hero, FIntPoint(1, 1), 5);
		Ability = AbilityTest::MakeTargeting(ETargetingShape::Cross, 1, 6);
		Ability.Effects = { AbilityTest::MakeDamage(2, EAreaPart::All, ETargetFilter::UnitsAndDestructibleObjects) };
		Outcome = FAbilityOutcome();
	});
	AfterEach([this]() { Bed.Reset(); });

	It("damages an object sharing the source UnitId without damaging the source", [this]()
	{
		AddObject(1, FIntPoint(3, 1));
		TestTrue("cast", Run(FIntPoint(3, 1)));
		TestEqual("object HP", Bed.State.FindObject(1)->Health, 4);
		TestEqual("source HP", Bed.State.FindUnit(1)->Health, 5);
		TestEqual("object damage", Outcome.GetDamageTo(FBattleTargetRef::Object(1)), 2);
		TestEqual("unit damage", Outcome.GetDamageTo(1), 0);
		TestEqual("no unit alias", Outcome.Events[0].UnitId, int32(INDEX_NONE));
		TestTrue("typed source", Outcome.Events[0].GetOtherTarget() == FBattleTargetRef::Unit(1));
	});
	It("keeps all three unit-only filters off objects", [this]()
	{
		AddObject(7, FIntPoint(3, 1));
		for (ETargetFilter Filter : {ETargetFilter::AllUnits, ETargetFilter::Enemies, ETargetFilter::Allies})
		{
			Ability.Effects[0].Filter = Filter;
			TestTrue("cast", Run(FIntPoint(3, 1)));
			TestEqual("no events", Outcome.Events.Num(), 0);
		}
		TestEqual("intact HP", Bed.State.FindObject(7)->Health, 6);
	});
	It("uses the mixed filter for both unit teams and objects", [this]()
	{
		AddObject(7, FIntPoint(3, 1));
		Bed.AddUnit(2, EUnitTeam::Hero, FIntPoint(3, 2), 5);
		Bed.AddUnit(3, EUnitTeam::Monster, FIntPoint(4, 1), 5);
		Ability.Area.Type = EAreaType::Diamond;
		Ability.Area.Size = 1;
		Run(FIntPoint(3, 1));
		TestEqual("ally", Outcome.GetDamageTo(2), 2);
		TestEqual("enemy", Outcome.GetDamageTo(3), 2);
		TestEqual("object", Outcome.GetDamageTo(FBattleTargetRef::Object(7)), 2);
	});
	It("uses edge damage for an object on the edge", [this]()
	{
		AddObject(7, FIntPoint(3, 1));
		AddObject(8, FIntPoint(2, 1), 6, EObjectiveObjectType::Source);
		Ability.Area.Type = EAreaType::Diamond;
		Ability.Area.Size = 1;
		Ability.Effects = {AbilityTest::MakeDamage(3, EAreaPart::Center, ETargetFilter::UnitsAndDestructibleObjects),
			AbilityTest::MakeDamage(1, EAreaPart::Edge, ETargetFilter::UnitsAndDestructibleObjects)};
		Run(FIntPoint(3, 1));
		TestEqual("center", Bed.State.FindObject(7)->Health, 3);
		TestEqual("edge", Bed.State.FindObject(8)->Health, 5);
	});
	It("does not damage invulnerable objects or seals and caches even with a bad damageable flag", [this]()
	{
		AddObject(7, FIntPoint(3, 1), 6, EObjectiveObjectType::Mechanism, false);
		Run(FIntPoint(3, 1));
		TestEqual("invulnerable", Outcome.Events.Num(), 0);
		Bed.State.FindObject(7)->bDamageable = true;
		for (EObjectiveObjectType Type : {EObjectiveObjectType::Seal, EObjectiveObjectType::Cache})
		{
			Bed.State.FindObject(7)->Type = Type;
			Run(FIntPoint(3, 1));
			TestEqual("indestructible", Outcome.Events.Num(), 0);
		}
	});
	It("clamps HP loss and emits destruction immediately after the lethal effect", [this]()
	{
		AddObject(7, FIntPoint(3, 1), 1);
		const FAbilityEffect SecondDamage = Ability.Effects[0];
		Ability.Effects.Add(SecondDamage);
		Run(FIntPoint(3, 1));
		TestEqual("only damage and destruction", Outcome.Events.Num(), 2);
		TestEqual("real damage", Outcome.Events[0].Amount, 1);
		TestEqual("destroyed", Outcome.Events[1].Type, EAbilityEventType::ObjectDestroyed);
		TestEqual("same effect", Outcome.Events[1].EffectIndex, 0);
		TestTrue("irreversible state", Bed.State.FindObject(7)->bDestroyed);
		TestFalse("no damageable corpse", Bed.State.FindObject(7)->bDamageable);
		TestNull("not a live object", Bed.State.FindObjectAt(FIntPoint(3, 1)));
		TestTrue("freed tile", Bed.State.Grid.IsPassable(FIntPoint(3, 1)));
		TestFalse("not a unit death", Outcome.IsKilled(7));
	});
	It("frees a destroyed obstacle before a later dash without moving the original area", [this]()
	{
		AddObject(7, FIntPoint(2, 1), 2);
		Ability.Area.Type = EAreaType::Path;
		Ability.Effects.Add(AbilityTest::MakeMoveSource(ESourceMoveMode::Dash));
		TestTrue("cast", Run(FIntPoint(4, 1)));
		TestEqual("dash crossed freed tile", Bed.State.FindUnit(1)->Position, FIntPoint(4, 1));
		TestTrue("original path", Outcome.Cast.Area.Contains(FIntPoint(2, 1), EAreaPart::All));
		TestEqual("destruction before movement", Outcome.Events[1].Type, EAbilityEventType::ObjectDestroyed);
		TestEqual("last effect", Outcome.Events.Last().Type, EAbilityEventType::SourceMove);
	});
	It("keeps a dash blocked when destruction is a later effect", [this]()
	{
		AddObject(7, FIntPoint(2, 1), 2);
		Ability.Area.Type = EAreaType::Path;
		Ability.Effects.Insert(AbilityTest::MakeMoveSource(ESourceMoveMode::Dash), 0);
		Run(FIntPoint(4, 1));
		TestEqual("stayed before object", Bed.State.FindUnit(1)->Position, FIntPoint(1, 1));
		TestTrue("later destroyed", Outcome.IsObjectDestroyed(7));
	});
	It("does not heal or move objects", [this]()
	{
		AddObject(7, FIntPoint(3, 1));
		Bed.State.FindObject(7)->Health = 3;
		Ability.Effects = {AbilityTest::MakeHeal(5, EAreaPart::All, ETargetFilter::UnitsAndDestructibleObjects),
			AbilityTest::MakePush(EPushDirection::AbilityDirection, 2, EAreaPart::All, ETargetFilter::UnitsAndDestructibleObjects)};
		Run(FIntPoint(3, 1));
		TestEqual("no effects", Outcome.Events.Num(), 0);
		TestEqual("no healing", Bed.State.FindObject(7)->Health, 3);
		TestEqual("no movement", Bed.State.FindObject(7)->Position, FIntPoint(3, 1));
	});
	It("damages only the pushed unit when it collides with an object", [this]()
	{
		Bed.AddUnit(2, EUnitTeam::Monster, FIntPoint(2, 1), 5);
		AddObject(7, FIntPoint(3, 1));
		Ability.Effects = {AbilityTest::MakePush(EPushDirection::AbilityDirection, 2, EAreaPart::All, ETargetFilter::UnitsAndDestructibleObjects)};
		Run(FIntPoint(2, 1));
		TestEqual("unit collision", Bed.State.FindUnit(2)->Health, 4);
		TestEqual("object untouched", Bed.State.FindObject(7)->Health, 6);
		TestTrue("typed obstacle", Outcome.Events[0].GetOtherTarget() == FBattleTargetRef::Object(7));
		TestEqual("no object damage", Outcome.GetDamageTo(FBattleTargetRef::Object(7)), 0);
	});
	It("stops a projectile on an indestructible object and checks the actual impact requirement", [this]()
	{
		AddObject(7, FIntPoint(2, 1), 0, EObjectiveObjectType::Seal, false);
		Bed.AddUnit(2, EUnitTeam::Monster, FIntPoint(4, 1), 5);
		Ability.Targeting.Trajectory = ETrajectory::Projectile;
		Run(FIntPoint(4, 1));
		TestEqual("intercepted", Outcome.Cast.TargetPoint, FIntPoint(2, 1));
		TestEqual("no damage", Outcome.Events.Num(), 0);
		Ability.Targeting.Requirement = ETargetRequirement::Enemy;
		FAbilityCast Cast;
		TestFalse("impact is not enemy", FAbilityRules::MakeCast(Bed.State, 1, Ability, FIntPoint(4, 1), Cast));
	});
	It("stops a projectile on an invulnerable object without damaging it", [this]()
	{
		AddObject(7, FIntPoint(2, 1), 6, EObjectiveObjectType::Source, false);
		Ability.Targeting.Trajectory = ETrajectory::Projectile;
		Run(FIntPoint(5, 1));
		TestEqual("impact", Outcome.Cast.TargetPoint, FIntPoint(2, 1));
		TestEqual("HP", Bed.State.FindObject(7)->Health, 6);
	});
	It("preserves Instant and ClearLine trajectory rules", [this]()
	{
		AddObject(7, FIntPoint(2, 1));
		Bed.AddUnit(2, EUnitTeam::Monster, FIntPoint(4, 1), 5);
		TestTrue("instant ignores intermediate object", Run(FIntPoint(4, 1)));
		Ability.Targeting.Trajectory = ETrajectory::ClearLine;
		FAbilityCast Cast;
		TestFalse("clear line blocked", FAbilityRules::MakeCast(Bed.State, 1, Ability, FIntPoint(4, 1), Cast));
	});
	It("finishes remaining effects even when the source dies earlier", [this]()
	{
		AddObject(7, FIntPoint(2, 1));
		Bed.State.FindUnit(1)->Health = 1;
		Ability.Area.Type = EAreaType::Diamond;
		Ability.Area.Size = 1;
		Ability.Area.bAffectsSource = true;
		Ability.Effects = {AbilityTest::MakeDamage(1), AbilityTest::MakeDamage(3, EAreaPart::All, ETargetFilter::UnitsAndDestructibleObjects)};
		Run(FIntPoint(2, 1));
		TestTrue("source died", Outcome.IsKilled(1));
		TestEqual("later object damage still applied", Bed.State.FindObject(7)->Health, 3);
	});
	It("previews destruction and objective failure without changing the original snapshot", [this]()
	{
		AddObject(7, FIntPoint(3, 1), 2);
		Protect();
		FAbilityCast Cast;
		FAbilityRules::MakeCast(Bed.State, 1, Ability, FIntPoint(3, 1), Cast);
		FAbilityOutcome Preview;
		TestTrue("preview", FAbilityRules::Preview(Bed.State, Ability, Cast, Preview));
		TestEqual("HP unchanged", Bed.State.FindObject(7)->Health, 2);
		TestFalse("occupancy unchanged", Bed.State.Grid.IsPassable(FIntPoint(3, 1)));
		TestEqual("scenario unchanged", Bed.State.Scenario.State, EObjectiveState::Active);
		FAbilityRules::Simulate(Bed.State, Ability, Cast, Outcome);
		TestTrue("preview failure", Preview.WillFailObjective());
		TestTrue("same failure", Outcome.WillFailObjective());
		TestEqual("same events", Outcome.Events.Num(), Preview.Events.Num());
		for (int32 Index = 0; Index < Outcome.Events.Num(); ++Index)
		{
			TestEqual("event type", Outcome.Events[Index].Type, Preview.Events[Index].Type);
			TestTrue("event target", Outcome.Events[Index].GetTarget() == Preview.Events[Index].GetTarget());
			TestEqual("event amount", Outcome.Events[Index].Amount, Preview.Events[Index].Amount);
		}
		TestEqual("failed", Bed.State.Scenario.State, EObjectiveState::Failed);
		TestFalse("exit closed", Bed.State.Scenario.bForwardExitOpen);
	});
	It("does not undo a completed protected objective when its object is invulnerable", [this]()
	{
		AddObject(7, FIntPoint(3, 1), 6, EObjectiveObjectType::Source, false);
		Protect();
		Bed.State.Scenario.Type = EScenarioType::ProtectSource;
		Bed.State.Scenario.State = EObjectiveState::Completed;
		Bed.State.Scenario.bForwardExitOpen = true;
		Run(FIntPoint(3, 1));
		TestFalse("no failure", Outcome.WillFailObjective());
		TestTrue("exit remains open", Bed.State.Scenario.bForwardExitOpen);
	});
	It("opens the guardian exit after all effects including subsequent movement", [this]()
	{
		Bed.AddUnit(2, EUnitTeam::Monster, FIntPoint(2, 1), 1);
		Bed.State.Scenario.Type = EScenarioType::KillGuardian;
		Bed.State.Scenario.State = EObjectiveState::Active;
		Bed.State.Scenario.GuardianUnitId = 2;
		Ability.Effects.Add(AbilityTest::MakeMoveSource(ESourceMoveMode::Jump));
		Run(FIntPoint(2, 1));
		TestEqual("movement after kill", Outcome.Events.Last().Type, EAbilityEventType::SourceMove);
		TestEqual("jump landed", Bed.State.FindUnit(1)->Position, FIntPoint(2, 1));
		TestEqual("objective complete", Outcome.ScenarioAfter.State, EObjectiveState::Completed);
		TestTrue("exit", Outcome.ScenarioAfter.bForwardExitOpen);
	});
	It("excludes evacuated heroes as recipients and sources", [this]()
	{
		Bed.AddUnit(2, EUnitTeam::Hero, FIntPoint(3, 1), 5);
		Bed.State.FindUnit(2)->Presence = EHeroBattlePresence::Evacuated;
		Bed.State.Grid.RemoveUnit(FIntPoint(3, 1));
		Run(FIntPoint(3, 1));
		TestEqual("no damage", Outcome.GetDamageTo(2), 0);
		FAbilityCast Cast;
		TestFalse("cannot cast", FAbilityRules::MakeCast(Bed.State, 2, Ability, FIntPoint(4, 1), Cast));
	});
	It("forecasts shifted intents with the same direction and a new projectile trace", [this]()
	{
		Bed.AddUnit(2, EUnitTeam::Monster, FIntPoint(3, 1), 5);
		AddObject(7, FIntPoint(2, 1));
		FResolvedAbility Shot = AbilityTest::MakeTargeting(ETargetingShape::Cross, 1, 6, ETrajectory::Projectile);
		Shot.Effects = {AbilityTest::MakeDamage(1, EAreaPart::All, ETargetFilter::UnitsAndDestructibleObjects)};
		Announce(2, Shot, FIntPoint(-2, 0), EGridDirection::Left);
		Ability.Effects = {AbilityTest::MakePush(EPushDirection::AbilityDirection, 1)};
		Run(FIntPoint(3, 1));
		if (!TestEqual("one forecast", Outcome.IntentPreviews.Num(), 1)) { return; }
		const auto& Forecast = Outcome.IntentPreviews[0];
		TestTrue("active", Forecast.bActive);
		TestEqual("shifted origin", Forecast.Cast.SourcePosition, FIntPoint(4, 1));
		TestEqual("same direction", Forecast.Cast.Direction, EGridDirection::Left);
		TestEqual("relative selection shifted", Forecast.Cast.SelectedTile, FIntPoint(2, 1));
		TestEqual("object intercepts", Forecast.Cast.TargetPoint, FIntPoint(2, 1));
		TestTrue("object damage in forecast", Forecast.Events[0].GetTarget() == FBattleTargetRef::Object(7));
		TestEqual("forecast is not execution", Bed.State.FindObject(7)->Health, 6);
	});
	It("re-traces announced projectiles through an object destroyed by the previewed ability", [this]()
	{
		Bed.AddUnit(2, EUnitTeam::Monster, FIntPoint(5, 1), 5);
		AddObject(7, FIntPoint(3, 1), 1);
		FResolvedAbility Shot = AbilityTest::MakeTargeting(ETargetingShape::Cross, 1, 6, ETrajectory::Projectile);
		Shot.Effects = {AbilityTest::MakeDamage(1)};
		Announce(2, Shot, FIntPoint(-4, 0), EGridDirection::Left);
		Run(FIntPoint(3, 1));
		if (!TestEqual("one forecast", Outcome.IntentPreviews.Num(), 1)) { return; }
		TestEqual("freed trajectory hits hero", Outcome.IntentPreviews[0].Cast.TargetPoint, FIntPoint(1, 1));
	});
}

#endif
