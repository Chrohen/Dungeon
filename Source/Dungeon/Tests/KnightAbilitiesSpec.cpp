#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Algo/Reverse.h"
#include "Abilities/AbilityRules.h"
#include "Battle/BattleSubsystem.h"
#include "Battle/UseAbilityAction.h"
#include "Data/UnitDefinition.h"
#include "Engine/World.h"
#include "Input/BattleSelectionComponent.h"
#include "Expedition/HeroRecord.h"
#include "Progression/HeroProgressionConfig.h"
#include "Progression/HeroProgressionRules.h"
#include "Save/DungeonSaveGame.h"
#include "Tests/AbilityTestHelpers.h"
#include "Tests/BattleTestHelpers.h"
#include "Units/HeroUnit.h"
#include "Units/MonsterUnit.h"

BEGIN_DEFINE_SPEC(FKnightAbilitiesSpec, "Dungeon.Abilities.Knight",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
	FAbilityTestBed Bed;
	TStrongObjectPtr<UHeroProgressionConfig> Catalog;
	TStrongObjectPtr<UUnitDefinition> Definition;
	FHeroRecord Hero;
	FString Error;
	void Buy(const TCHAR* Direction, int32 Count)
	{
		for (int32 Step = 1; Step <= Count; ++Step)
		{
			TestTrue(TEXT("buy direction step"), FHeroProgressionRules::Purchase(Hero,
				FName(*FString::Printf(TEXT("Knight.%s.%d"), Direction, Step)), Error));
		}
	}
	FResolvedAbility Equip(const TCHAR* Id)
	{
		TestTrue(TEXT("equip learned ability"), FHeroProgressionRules::SetLoadout(Hero, {FName(Id)}, Error));
		return FHeroProgressionRules::BuildLoadout(Hero)[0].Ability;
	}
	FAbilityOutcome Cast(const FResolvedAbility& A, FIntPoint Tile, const FAbilityUseOptions& Options = {})
	{
		FAbilityCast C; FAbilityOutcome Preview, Actual;
		if (!TestTrue(TEXT("valid cast"), FAbilityRules::MakeCast(Bed.State, 1, A, Tile, C, Options))) { return Actual; }
		TestTrue(TEXT("preview"), FAbilityRules::Preview(Bed.State, A, C, Preview));
		FAbilityRules::Simulate(Bed.State, A, C, Actual);
		TestTrue(TEXT("preview equals execution"), FAbilityOutcome::StaticStruct()->CompareScriptStruct(&Preview, &Actual, 0));
		return Actual;
	}
END_DEFINE_SPEC(FKnightAbilitiesSpec)

void FKnightAbilitiesSpec::Define()
{
	BeforeEach([this]()
	{
		Catalog.Reset(NewObject<UHeroProgressionConfig>()); Catalog->ConfigureTargetCatalog(TEXT("Knight"));
		Definition.Reset(NewObject<UUnitDefinition>()); Definition->MaxHealth = 6; Definition->UnitClass = AHeroUnit::StaticClass(); Definition->Progression = Catalog.Get();
		Hero = {}; Hero.HeroId = FGuid::NewGuid(); Hero.Definition = Definition.Get(); Hero.Health = Hero.MaxHealth = 6;
		FHeroProgressionRules::Initialize(Hero); FHeroProgressionRules::AddExperience(Hero, 336);
		Bed.Init(); Bed.AddUnit(1, EUnitTeam::Hero, FIntPoint(3, 3), 6);
	});
	AfterEach([this]() { Bed.Reset(); Definition.Reset(); Catalog.Reset(); });
	It("uses starter damage then push and never moves a target killed by the damage", [this]()
	{
		const FResolvedAbility Shield = Equip(TEXT("ShieldBash"));
		TestEqual(TEXT("CD zero"), Shield.Cooldown, 0); TestEqual(TEXT("one damage"), Shield.Effects[0].Amount, 1);
		Bed.AddUnit(2, EUnitTeam::Monster, FIntPoint(4, 3), 3);
		FAbilityOutcome O = Cast(Shield, FIntPoint(4, 3));
		TestEqual(TEXT("one damage inflicted"), O.GetDamageTo(2), 1); TestEqual(TEXT("push away one"), Bed.State.FindUnit(2)->Position, FIntPoint(5, 3));
		Bed.Init(); Bed.AddUnit(1, EUnitTeam::Hero, FIntPoint(3, 3), 6); Bed.AddUnit(2, EUnitTeam::Monster, FIntPoint(4, 3), 1);
		O = Cast(Shield, FIntPoint(4, 3)); FIntPoint End;
		TestTrue(TEXT("lethal damage"), O.IsKilled(2)); TestFalse(TEXT("dead target not pushed"), O.GetFinalPosition(2, End));
		TestFalse(TEXT("death releases tile"), Bed.State.Grid.IsOccupied(FIntPoint(4, 3)));
		FAbilityCast C; TestFalse(TEXT("diagonal target forbidden"), FAbilityRules::MakeCast(Bed.State, 1, Shield, FIntPoint(4, 4), C));
	});
	It("uses heavy strike damage two then three without displacement or object damage", [this]()
	{
		Buy(TEXT("Crusher"), 1); FResolvedAbility Heavy = Equip(TEXT("HeavyStrike"));
		TestEqual(TEXT("CD one"), Heavy.Cooldown, 1);
		Bed.AddUnit(2, EUnitTeam::Monster, FIntPoint(4, 3), 8);
		FAbilityOutcome O = Cast(Heavy, FIntPoint(4, 3)); FIntPoint End;
		TestEqual(TEXT("base heavy damage"), O.GetDamageTo(2), 2); TestFalse(TEXT("heavy has no movement"), O.GetFinalPosition(2, End));
		TestTrue(TEXT("crusher second step"), FHeroProgressionRules::Purchase(Hero, TEXT("Knight.Crusher.2"), Error));
		TestTrue(TEXT("crusher third step"), FHeroProgressionRules::Purchase(Hero, TEXT("Knight.Crusher.3"), Error));
		O = Cast(Equip(TEXT("HeavyStrike")), FIntPoint(4, 3)); TestEqual(TEXT("upgraded heavy damage"), O.GetDamageTo(2), 3);
		Bed.AddUnit(3, EUnitTeam::Hero, FIntPoint(3, 4), 6);
		FAbilityCast C; TestFalse(TEXT("ally cannot be struck"), FAbilityRules::MakeCast(Bed.State, 1, Heavy, FIntPoint(3, 4), C));
		FObjectiveObjectState Object; Object.ObjectId = 12; Object.Type = EObjectiveObjectType::Mechanism; Object.Position = FIntPoint(3, 2); Object.Health = Object.MaxHealth = 6; Object.bDamageable = true;
		Bed.State.Objects.Add(Object); FGridObjectOccupant Occupant; Occupant.ObjectId = 12; Bed.State.Grid.PlaceObject(Occupant, Object.Position);
		TestFalse(TEXT("object cannot be selected"), FAbilityRules::MakeCast(Bed.State, 1, Heavy, Object.Position, C));
		TestEqual(TEXT("object unchanged"), Bed.State.FindObject(12)->Health, 6);
	});
	It("sweeps exactly three front tiles including allies in all four directions", [this]()
	{
		Buy(TEXT("Warden"), 1); const FResolvedAbility Sweep = Equip(TEXT("ForceSweep"));
		TestEqual(TEXT("sweep CD one"), Sweep.Cooldown, 1);
		for (EGridDirection Direction : {EGridDirection::Right, EGridDirection::Down, EGridDirection::Left, EGridDirection::Up})
		{
			Bed.Init(); const FIntPoint Source(3, 3), Step = FAbilityRules::DirectionToOffset(Direction), Side(-Step.Y, Step.X);
			Bed.AddUnit(1, EUnitTeam::Hero, Source, 6); Bed.AddUnit(2, EUnitTeam::Monster, Source + Step, 6);
			Bed.AddUnit(3, EUnitTeam::Hero, Source + Step + Side, 6); Bed.AddUnit(4, EUnitTeam::Monster, Source + Step - Side, 6);
			Bed.AddUnit(5, EUnitTeam::Monster, Source - Side, 6);
			const FAbilityOutcome O = Cast(Sweep, Source + Step);
			TestEqual(TEXT("front enemy pushed"), Bed.State.FindUnit(2)->Position, Source + Step * 2);
			TestEqual(TEXT("front ally pushed"), Bed.State.FindUnit(3)->Position, Source + Step * 2 + Side);
			TestEqual(TEXT("other front enemy pushed"), Bed.State.FindUnit(4)->Position, Source + Step * 2 - Side);
			TestEqual(TEXT("outside unit unchanged"), Bed.State.FindUnit(5)->Position, Source - Side);
			TestEqual(TEXT("no direct or collision damage in free space"), O.GetDamageTo(2) + O.GetDamageTo(3) + O.GetDamageTo(4), 0);
		}
	});
	It("rotates selected sweep offsets and rejects duplicates outside cells and integer extremes", [this]()
	{
		Buy(TEXT("Warden"), 3); const FResolvedAbility Sweep = Equip(TEXT("ForceSweep"));
		FAbilityUseOptions Options; Options.bSelectAreaSubset = true; Options.SelectedAreaOffsets = {FIntPoint(0, 1)};
		for (EGridDirection Direction : {EGridDirection::Right, EGridDirection::Down, EGridDirection::Left, EGridDirection::Up})
		{
			Bed.Init(); const FIntPoint Source(3, 3), Step = FAbilityRules::DirectionToOffset(Direction);
			const FIntPoint SelectedTile = Source + Step + FAbilityRules::RotateOffset(FIntPoint(0, 1), Direction);
			Bed.AddUnit(1, EUnitTeam::Hero, Source, 6); Bed.AddUnit(2, EUnitTeam::Monster, SelectedTile, 6); Bed.AddUnit(3, EUnitTeam::Hero, Source + Step, 6);
			Cast(Sweep, Source + Step, Options);
			TestEqual(TEXT("selected edge pushed"), Bed.State.FindUnit(2)->Position, SelectedTile + Step);
			TestEqual(TEXT("excluded center ally unchanged"), Bed.State.FindUnit(3)->Position, Source + Step);
		}
		for (const TArray<FIntPoint>& Bad : {TArray<FIntPoint>{FIntPoint(0, 1), FIntPoint(0, 1)}, {FIntPoint(2, 0)}, {FIntPoint(MIN_int32, MAX_int32)}})
		{
			Options.SelectedAreaOffsets = Bad; FAbilityCast C; C.SourceId = 777; EAbilityCastFailure Failure;
			TestFalse(TEXT("invalid subset rejected"), FAbilityRules::MakeCast(Bed.State, 1, Sweep, FIntPoint(3, 2), C, Options, &Failure));
			TestEqual(TEXT("options failure classified"), Failure, EAbilityCastFailure::InvalidUseOptions); TestEqual(TEXT("output unchanged"), C.SourceId, 777);
		}
	});
	It("rejects all unused options on the base shield and accepts only unlocked distances", [this]()
	{
		Bed.AddUnit(2, EUnitTeam::Monster, FIntPoint(4, 3), 6); const FResolvedAbility Shield = Equip(TEXT("ShieldBash"));
		TArray<FAbilityUseOptions> Invalid; Invalid.AddDefaulted_GetRef().ModeId = TEXT("Push"); Invalid.AddDefaulted_GetRef().PushDistance = 1;
		Invalid.AddDefaulted_GetRef().DashStopDistance = 1; Invalid.AddDefaulted_GetRef().bSelectAreaSubset = true;
		Invalid.AddDefaulted_GetRef().SelectedAreaOffsets = {FIntPoint::ZeroValue}; Invalid.AddDefaulted_GetRef().FollowUpTile = FIntPoint(1, 1);
		Invalid.AddDefaulted_GetRef().bHasFollowUpTile = true;
		for (const FAbilityUseOptions& Options : Invalid)
		{
			FAbilityCast C; EAbilityCastFailure Failure;
			TestFalse(TEXT("unused option forbidden"), FAbilityRules::MakeCast(Bed.State, 1, Shield, FIntPoint(4, 3), C, Options, &Failure));
			TestEqual(TEXT("specific error"), Failure, EAbilityCastFailure::InvalidUseOptions);
		}
		Buy(TEXT("Warden"), 2); const FResolvedAbility Upgraded = Equip(TEXT("ShieldBash"));
		for (int32 Distance : {-1, 3, MAX_int32})
		{
			FAbilityUseOptions Options; Options.PushDistance = Distance; FAbilityCast C;
			TestFalse(TEXT("invalid distance"), FAbilityRules::MakeCast(Bed.State, 1, Upgraded, FIntPoint(4, 3), C, Options));
		}
		for (int32 Distance : {0, 1, 2})
		{
			FAbilityUseOptions Options; Options.PushDistance = Distance; TArray<FIntPoint> Tiles;
			FAbilityRules::GetSelectableTiles(Bed.State, 1, Upgraded, Tiles, Options); TestTrue(TEXT("targeting accepts unlocked choice"), Tiles.Contains(FIntPoint(4, 3)));
		}
	});
	It("combines shield upgrades and applies crusher collision bonus only to the displaced target", [this]()
	{
		Buy(TEXT("Warden"), 2); Buy(TEXT("Crusher"), 4); const FResolvedAbility Shield = Equip(TEXT("ShieldBash"));
		FAbilityUseOptions Options; Options.PushDistance = 2;
		Bed.AddUnit(2, EUnitTeam::Monster, FIntPoint(4, 3), 8); Bed.AddUnit(3, EUnitTeam::Hero, FIntPoint(6, 3), 6);
		FAbilityOutcome O = Cast(Shield, FIntPoint(4, 3), Options);
		TestEqual(TEXT("two direct plus two collision damage"), O.GetDamageTo(2), 4); TestEqual(TEXT("other participant gets usual one"), O.GetDamageTo(3), 1);
		TestEqual(TEXT("stops at collision"), Bed.State.FindUnit(2)->Position, FIntPoint(5, 3));
		Bed.Init({FIntPoint(5, 3)}); Bed.AddUnit(1, EUnitTeam::Hero, FIntPoint(3, 3), 6); Bed.AddUnit(2, EUnitTeam::Monster, FIntPoint(4, 3), 8);
		O = Cast(Shield, FIntPoint(4, 3), Options); TestEqual(TEXT("wall collision bonus once"), O.GetDamageTo(2), 4);
		Bed.Init(); Bed.AddUnit(1, EUnitTeam::Hero, FIntPoint(6, 3), 6); Bed.AddUnit(2, EUnitTeam::Monster, FIntPoint(7, 3), 8);
		O = Cast(Shield, FIntPoint(7, 3), Options); TestEqual(TEXT("boundary collision bonus once"), O.GetDamageTo(2), 4);
	});
	It("resolves owned stable upgrade IDs after overrides and levels and rejects unrelated IDs", [this]()
	{
		Buy(TEXT("Crusher"), 2); Buy(TEXT("Warden"), 2);
		FHeroAbilityCatalogEntry& Entry = Catalog->Abilities[0];
		Entry.Ability.Overrides = {AbilityTest::MakeParam(EAbilityParam::EffectAmount, 5, 0)};
		FAbilityLevel L; L.Changes = {AbilityTest::MakeParam(EAbilityParam::EffectAmount, 2, 0)};
		Entry.Ability.Ability->Levels = {L}; Entry.Ability.Level = 2;
		FLearnedAbilityRecord Learned = Hero.LearnedAbilities[0]; FResolvedAbility A;
		TestTrue(TEXT("resolve learned upgrades"), FAbilityParams::ResolveLearned(*Catalog, Learned, A, Error));
		TestEqual(TEXT("base override then level then acquisition"), A.Effects[0].Amount, 8); TestTrue(TEXT("independent push choice"), A.Traits.bChoosePushDistance);
		Algo::Reverse(Learned.UpgradeIds); FResolvedAbility B;
		TestTrue(TEXT("resolve reversed IDs"), FAbilityParams::ResolveLearned(*Catalog, Learned, B, Error));
		TestTrue(TEXT("order independent"), FResolvedAbility::StaticStruct()->CompareScriptStruct(&A, &B, 0));
		for (FName Id : {FName(TEXT("Missing")), FName(TEXT("Knight.Crusher.3")), FName(TEXT("Knight.Warden.1")), FName(TEXT("Stat.Health")), Learned.UpgradeIds[0]})
		{
			FLearnedAbilityRecord Bad = Learned; Bad.UpgradeIds.Add(Id); B.Cooldown = 777;
			TestFalse(TEXT("bad upgrade rejected"), FAbilityParams::ResolveLearned(*Catalog, Bad, B, Error)); TestEqual(TEXT("no partial resolution"), B.Cooldown, 777);
		}
	});
	It("rejects upgrade features incompatible with the underlying effects", [this]()
	{
		FAbilityUpgrade WrongEffect; WrongEffect.Traits.bChoosePushDistance = true;
		TestFalse(TEXT("push option cannot be granted to a damage-only ability"), FAbilityParams::ValidateUpgrade(Catalog->FindAbility(TEXT("HeavyStrike"))->Ability.Ability, WrongEffect, Error));
	});
	It("grants only sweep cooldown zero for warden specialization without passive damage or extra actions", [this]()
	{
		Buy(TEXT("Warden"), 4); Buy(TEXT("Crusher"), 3);
		TestEqual(TEXT("warden sweep cooldown zero"), Equip(TEXT("ForceSweep")).Cooldown, 0);
		TestEqual(TEXT("heavy remains cooldown one"), Equip(TEXT("HeavyStrike")).Cooldown, 1);
		TestEqual(TEXT("heavy upgrade independent"), Equip(TEXT("HeavyStrike")).Effects[0].Amount, 3);
		const FResolvedAbility Shield = Equip(TEXT("ShieldBash")); TestEqual(TEXT("shield upgraded damage"), Shield.Effects[0].Amount, 2);
		TestEqual(TEXT("no unbought collision specialization"), Shield.Traits.CollisionDamageBonus, 0);
		TestEqual(TEXT("no HP passive"), Hero.MaxHealth, 6); TestEqual(TEXT("only two slots"), Hero.OpenAbilitySlots, 2);
	});
}

BEGIN_DEFINE_SPEC(FKnightBattleSpec, "Dungeon.Battle.Knight",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
	FBattleTestWorld World;
	TStrongObjectPtr<UHeroProgressionConfig> Catalog;
	UBattleSubsystem* Battle = nullptr;
	AHeroUnit* Actor = nullptr;
	FHeroRecord Hero;
	FString Error;
	void Start(bool bWarden = false)
	{
		if (bWarden)
		{
			FHeroProgressionRules::Purchase(Hero, TEXT("Knight.Warden.1"), Error); FHeroProgressionRules::Purchase(Hero, TEXT("Knight.Warden.2"), Error);
		}
		Battle->StartBattle(World.GetConfig(), World.GetGrid()); Actor = Battle->GetHeroes()[0]; Actor->ApplyRecord(Hero);
	}
	UUseAbilityAction* Action(FIntPoint Tile, int32 Distance = 0)
	{
		UUseAbilityAction* A = NewObject<UUseAbilityAction>(); A->Unit = Actor; A->AbilityIndex = 0; A->SelectedTile = Tile; A->Options.PushDistance = Distance; return A;
	}
END_DEFINE_SPEC(FKnightBattleSpec)

void FKnightBattleSpec::Define()
{
	BeforeEach([this]()
	{
		World.Create(); World.SetRules(1, 0.f); Battle = World.GetBattle();
		Catalog.Reset(NewObject<UHeroProgressionConfig>()); Catalog->ConfigureTargetCatalog(TEXT("Knight"));
		UUnitDefinition* Def = World.MakeHeroDefinition(6, {}); Def->Progression = Catalog.Get(); World.SetSingleHero(Def, FIntPoint(3, 3));
		Hero = {}; Hero.HeroId = FGuid::NewGuid(); Hero.Definition = Def; Hero.Health = Hero.MaxHealth = 6;
		FHeroProgressionRules::Initialize(Hero); FHeroProgressionRules::AddExperience(Hero, 336);
	});
	AfterEach([this]() { World.Destroy(); Catalog.Reset(); Battle = nullptr; Actor = nullptr; });
	It("rejects locked options without spending action HP movement or cooldown", [this]()
	{
		Start(); AMonsterUnit* Target = World.SpawnMonster(FIntPoint(4, 3), 8);
		TestEqual(TEXT("locked distance has options error"), Battle->TryExecute(Action(Target->GridPosition, 2)), EBattleActionResult::InvalidUseOptions);
		TestFalse(TEXT("action intact"), Actor->TurnState.bHasActed); TestFalse(TEXT("movement intact"), Actor->TurnState.bHasMoved);
		TestEqual(TEXT("cooldown intact"), Actor->GetAbilities()[0].RemainingCooldown, 0); TestEqual(TEXT("target HP intact"), Target->Health, 8);
	});
	It("executes the previewed unlocked shield and shares one action between equipped abilities", [this]()
	{
		FHeroProgressionRules::Purchase(Hero, TEXT("Knight.Warden.1"), Error); FHeroProgressionRules::Purchase(Hero, TEXT("Knight.Warden.2"), Error);
		FHeroProgressionRules::SetLoadout(Hero, {TEXT("ShieldBash"), TEXT("ForceSweep")}, Error);
		Start(); AMonsterUnit* Target = World.SpawnMonster(FIntPoint(4, 3), 8); FAbilityUseOptions Options; Options.PushDistance = 2; FAbilityOutcome Preview;
		TestTrue(TEXT("preview with options"), Battle->PreviewAbility(Actor, 0, Target->GridPosition, Preview, Options));
		TestEqual(TEXT("execute"), Battle->TryExecute(Action(Target->GridPosition, 2)), EBattleActionResult::Success);
		TestEqual(TEXT("preview HP applied"), Target->Health, 8 - Preview.GetDamageTo(Target->UnitId));
		FIntPoint End; Preview.GetFinalPosition(Target->UnitId, End); TestEqual(TEXT("preview movement applied"), Target->GridPosition, End);
		UUseAbilityAction* Sweep = Action(FIntPoint(4, 3)); Sweep->AbilityIndex = 1;
		TestEqual(TEXT("second slot gives no extra action"), Battle->TryExecute(Sweep), EBattleActionResult::AlreadyActed);
		TestFalse(TEXT("ability push does not spend ordinary movement"), Actor->TurnState.bHasMoved);
	});
	It("keeps the battle build fixed when catalogs or records change and preserves cooldown through save restore", [this]()
	{
		FHeroProgressionRules::Purchase(Hero, TEXT("Knight.Crusher.1"), Error); FHeroProgressionRules::SetLoadout(Hero, {TEXT("HeavyStrike")}, Error);
		Start(); AMonsterUnit* Target = World.SpawnMonster(FIntPoint(4, 3), 8);
		TestEqual(TEXT("heavy strike executes"), Battle->TryExecute(Action(Target->GridPosition)), EBattleActionResult::Success);
		TestEqual(TEXT("heavy cooldown starts"), Actor->GetAbilities()[0].RemainingCooldown, 1);
		Catalog->FindAbility(TEXT("HeavyStrike"))->Ability.Ability->Effects[0].Amount = 99;
		FHeroProgressionRules::SetLoadout(Hero, {TEXT("ShieldBash")}, Error); Actor->ApplyRecord(Hero);
		TestEqual(TEXT("fixed heavy damage"), Actor->GetAbilities()[0].Ability.Effects[0].Amount, 2);
		TestEqual(TEXT("cooldown not reset by record projection"), Actor->GetAbilities()[0].RemainingCooldown, 1);
		TStrongObjectPtr<UDungeonSaveGame> Saved(NewObject<UDungeonSaveGame>());
		TestTrue(TEXT("capture resolved build"), Battle->CaptureSave(*Saved, Error)); TestTrue(TEXT("restore resolved build"), Battle->RestoreSave(*Saved, World.GetGrid(), Error));
		Actor = Battle->GetHeroes()[0]; Actor->ApplyRecord(Hero);
		TestEqual(TEXT("restore keeps fixed damage"), Actor->GetAbilities()[0].Ability.Effects[0].Amount, 2);
		TestEqual(TEXT("restore keeps cooldown"), Actor->GetAbilities()[0].RemainingCooldown, 1);
		Battle->EndPlayerTurn(); TestEqual(TEXT("cooldown one blocks following turn"), Actor->GetAbilities()[0].RemainingCooldown, 1);
		Battle->EndPlayerTurn(); TestEqual(TEXT("cooldown available after skipped turn"), Actor->GetAbilities()[0].RemainingCooldown, 0);
	});
	It("carries validated aiming options into confirmation and clears them after the action", [this]()
	{
		AActor* Owner = World.GetWorld()->SpawnActor<AActor>();
		if (!Owner->HasActorBegunPlay()) { Owner->DispatchBeginPlay(); }
		UBattleSelectionComponent* Selection = NewObject<UBattleSelectionComponent>(Owner); Selection->RegisterComponent();
		Start(true); AMonsterUnit* Target = World.SpawnMonster(FIntPoint(4, 3), 8);
		Selection->SelectHero(Actor); Selection->SelectAbility(0);
		FAbilityUseOptions Options; Options.ModeId = TEXT("Pull");
		TestFalse(TEXT("inapplicable aiming options rejected"), Selection->SetAbilityUseOptions(Options));
		Options = {}; Options.PushDistance = 2;
		TestTrue(TEXT("unlocked aiming choice accepted"), Selection->SetAbilityUseOptions(Options));
		TestEqual(TEXT("same option stored for preview and action"), Selection->GetAbilityUseOptions().PushDistance, 2);
		FCursorTarget Cursor; Cursor.bOnGrid = true; Cursor.Tile = Target->GridPosition; Cursor.Unit = Target;
		Selection->HandleHover(Cursor); Selection->HandleConfirm(Cursor);
		TestTrue(TEXT("target locked for options"), Selection->HasAbilityTarget());
		TestFalse(TEXT("target selection spends no action"), Actor->TurnState.bHasActed);
		Selection->ConfirmAbilityTarget();
		TestEqual(TEXT("confirmation uses selected distance"), Target->GridPosition, FIntPoint(6, 3));
		TestEqual(TEXT("choice cleared after action"), Selection->GetAbilityUseOptions().PushDistance, 0);
	});
	It("chooses area cells at a fixed target and rechecks action resources on confirmation", [this]()
	{
		for (int32 Step = 1; Step <= 3; ++Step)
		{ TestTrue(TEXT("purchase sweep upgrade"), FHeroProgressionRules::Purchase(Hero, FName(*FString::Printf(TEXT("Knight.Warden.%d"), Step)), Error)); }
		TestTrue(TEXT("equip sweep"), FHeroProgressionRules::SetLoadout(Hero, {TEXT("ForceSweep")}, Error));
		Start();
		AMonsterUnit* Center = World.SpawnMonster(FIntPoint(4,3), 8);
		AMonsterUnit* Edge = World.SpawnMonster(FIntPoint(4,4), 8);
		AActor* Owner = World.GetWorld()->SpawnActor<AActor>(); Owner->DispatchBeginPlay();
		auto* Selection = NewObject<UBattleSelectionComponent>(Owner); Selection->RegisterComponent();
		Selection->SelectHero(Actor); Selection->SelectAbility(0);
		FCursorTarget Cursor; Cursor.bOnGrid = true; Cursor.Tile = Center->GridPosition;
		Selection->HandleConfirm(Cursor);
		TestTrue(TEXT("target staged"), Selection->HasAbilityTarget());
		TestTrue(TEXT("edge offered by model"), Selection->GetAbilityChoiceTiles(false).Contains(Edge->GridPosition));
		TestTrue(TEXT("remove edge"), Selection->ChooseAbilityTile(Edge->GridPosition, false));
		TestFalse(TEXT("outside area rejected"), Selection->ChooseAbilityTile(FIntPoint(0,0), false));
		FAbilityOutcome Preview;
		TestTrue(TEXT("preview chosen subset"), Battle->PreviewAbility(Actor, 0, Cursor.Tile, Preview, Selection->GetAbilityUseOptions()));
		Selection->ConfirmAbilityTarget();
		TestEqual(TEXT("excluded edge untouched"), Edge->Health, 8);
		TestEqual(TEXT("excluded edge is not pushed"), Edge->GridPosition, FIntPoint(4,4));
		TestEqual(TEXT("center matches preview"), Center->Health, 8 - Preview.GetDamageTo(Center->UnitId));
		FIntPoint PredictedEnd;
		TestTrue(TEXT("center push preview exists"), Preview.GetFinalPosition(Center->UnitId, PredictedEnd));
		TestEqual(TEXT("selected center push matches preview"), Center->GridPosition, PredictedEnd);
		TestFalse(TEXT("target cleared"), Selection->HasAbilityTarget());
	});
	It("cancels target and choices without spending resources", [this]()
	{
		Start(true); auto* Target = World.SpawnMonster(FIntPoint(4,3),8);
		AActor* Owner = World.GetWorld()->SpawnActor<AActor>(); Owner->DispatchBeginPlay();
		auto* Selection = NewObject<UBattleSelectionComponent>(Owner); Selection->RegisterComponent();
		Selection->SelectHero(Actor); Selection->SelectAbility(0);
		FCursorTarget Cursor; Cursor.bOnGrid = true; Cursor.Tile = Target->GridPosition;
		Selection->HandleConfirm(Cursor); Selection->HandleCancel(); Selection->ConfirmAbilityTarget();
		TestFalse(TEXT("target discarded"), Selection->HasAbilityTarget());
		TestEqual(TEXT("hero remains selected"), Selection->GetState(), ESelectionState::HeroSelected);
		TestFalse(TEXT("action unspent"), Actor->TurnState.bHasActed);
		TestEqual(TEXT("target unchanged"), Target->Health, 8);
		Selection->SelectAbility(0); Selection->HandleConfirm(Cursor); Actor->MarkActed();
		Selection->ConfirmAbilityTarget();
		TestEqual(TEXT("stale confirmation cannot damage"), Target->Health, 8);
	});

}
#endif
