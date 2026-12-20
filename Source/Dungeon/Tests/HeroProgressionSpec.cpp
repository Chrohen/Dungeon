#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Progression/HeroProgressionConfig.h"
#include "Progression/HeroProgressionRules.h"
#include "Abilities/AbilityRules.h"
#include "Data/BattlefieldConfig.h"
#include "Data/ExpeditionDefinition.h"
#include "Data/FloorDefinition.h"
#include "Data/ScenarioDefinition.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Expedition/ExpeditionSubsystem.h"
#include "Battle/BattleSubsystem.h"
#include "Battle/EvacuateAction.h"
#include "Battle/MoveAction.h"
#include "Save/DungeonSaveGame.h"
#include "Save/DungeonSaveStorage.h"
#include "Tests/AbilityTestHelpers.h"
#include "Tests/BattleTestHelpers.h"
#include "Units/HeroUnit.h"
#include "UI/AbilityButtonWidget.h"
#include "UI/HeroProgressionWidget.h"
#include "Engine/LocalPlayer.h"
#include "Engine/Engine.h"
#include "GameFramework/PlayerController.h"

BEGIN_DEFINE_SPEC(FHeroProgressionSpec, "Dungeon.Progression",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
	FBattleTestWorld World;
	TStrongObjectPtr<UGameInstance> Instance;
	TStrongObjectPtr<UHeroProgressionConfig> Catalog;
	UExpeditionSubsystem* Expedition = nullptr;
	FHeroRecord Hero;
	FString Error, Slot;
	void Purchase(FHeroRecord& H, const TCHAR* Id) { TestTrue(Id, FHeroProgressionRules::Purchase(H, Id, Error)); }
	void Steps(FHeroRecord& H, const TCHAR* Direction, int32 Count)
	{ for (int32 Step = 1; Step <= Count; ++Step) { Purchase(H, *FString::Printf(TEXT("%s.%d"), Direction, Step)); } }
	void SetClass(const TCHAR* ClassId)
	{
		Catalog.Reset(NewObject<UHeroProgressionConfig>()); Catalog->ConfigureTargetCatalog(ClassId);
		UUnitDefinition* Def = World.MakeHeroDefinition(6, {}); Def->Progression = Catalog.Get();
		Hero = FHeroRecord(); Hero.HeroId = FGuid::NewGuid(); Hero.Definition = Def; Hero.Health = Hero.MaxHealth = 6;
		FHeroProgressionRules::Initialize(Hero); FHeroProgressionRules::AddExperience(Hero, 56 * 6);
	}
	void RestoreHero(int64 Gold = 200)
	{
		FExpeditionSaveState S = Expedition->CaptureState(); S.Heroes = {Hero}; S.SelectedHeroIds = {Hero.HeroId}; S.TownGold = Gold;
		TestTrue(TEXT("restore valid hero"), Expedition->RestoreState(S, Error));
	}
END_DEFINE_SPEC(FHeroProgressionSpec)

void FHeroProgressionSpec::Define()
{
	BeforeEach([this]()
	{
		World.Create(); World.SetRules(1, 0.f);
		Instance.Reset(NewObject<UGameInstance>()); Instance->Init(); World.GetWorld()->SetGameInstance(Instance.Get());
		Expedition = Instance->GetSubsystem<UExpeditionSubsystem>();
		TestTrue(TEXT("new game"), Expedition->StartNewGame(*World.GetConfig(), Error));
		Slot = TEXT("Progression_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
		SetClass(TEXT("Mage"));
	});
	AfterEach([this]()
	{
		UGameplayStatics::DeleteGameInSlot(Slot + TEXT("_A"), 0); UGameplayStatics::DeleteGameInSlot(Slot + TEXT("_B"), 0); Expedition = nullptr;
		World.Destroy(); Instance->Shutdown(); Instance.Reset(); Catalog.Reset();
	});
	It("routes native progression screens through checked purchase loadout and respec operations", [this]()
	{
		RestoreHero();
		auto* PC = World.GetWorld()->SpawnActorDeferred<APlayerController>(APlayerController::StaticClass(), FTransform::Identity);
		TStrongObjectPtr<ULocalPlayer> Player(NewObject<ULocalPlayer>(GEngine));
		PC->Player = Player.Get(); Player->PlayerController = PC; PC->SetAsLocalPlayerController(); World.GetWorld()->AddController(PC);
		TStrongObjectPtr<UHeroProgressionWidget> UI(CreateWidget<UHeroProgressionWidget>(PC, UHeroProgressionWidget::StaticClass()));
		if (TestNotNull(TEXT("native progression screen"), UI.Get()))
		{
			UI->Execute(EProgressionCommand::Hero, Hero.HeroId, NAME_None, 0);
			UI->Execute(EProgressionCommand::Purchase, Hero.HeroId, TEXT("Mage.Kinetic.1"), 0);
			TestEqual(TEXT("purchase spends one point"), Expedition->FindHero(Hero.HeroId)->UnspentPoints, 6);
			UI->Execute(EProgressionCommand::Purchase, Hero.HeroId, TEXT("Mage.Kinetic.1"), 0);
			TestEqual(TEXT("repeated command is rechecked"), Expedition->FindHero(Hero.HeroId)->UnspentPoints, 6);
			UI->Execute(EProgressionCommand::Loadout, Hero.HeroId, NAME_None, 0);
			UI->Execute(EProgressionCommand::Equip, Hero.HeroId, TEXT("Impulse"), 0);
			UI->Execute(EProgressionCommand::Swap, Hero.HeroId, NAME_None, 0);
			TestEqual(TEXT("chosen slot order stored"), Expedition->FindHero(Hero.HeroId)->AbilitySlots[1], FName(TEXT("Impulse")));
			UI->Execute(EProgressionCommand::Preview, Hero.HeroId, NAME_None, 0);
			TestEqual(TEXT("preview spends no gold"), Expedition->GetTownGold(), int64(200));
			TestEqual(TEXT("preview keeps purchases"), Expedition->FindHero(Hero.HeroId)->AcquisitionIds.Num(), 1);
			UI->Execute(EProgressionCommand::Confirm, Hero.HeroId, NAME_None, 0);
			TestEqual(TEXT("confirmed price recomputed"), Expedition->GetTownGold(), int64(180));
			TestEqual(TEXT("all points returned"), Expedition->FindHero(Hero.HeroId)->UnspentPoints, 7);
			UI->Execute(EProgressionCommand::Confirm, Hero.HeroId, NAME_None, 0);
			TestEqual(TEXT("repeated confirm cannot debit again"), Expedition->GetTownGold(), int64(180));
			UI->Execute(EProgressionCommand::Specialization, Hero.HeroId, NAME_None, 0);
		}
		UI.Reset(); World.GetWorld()->RemoveController(PC); Player->PlayerController = nullptr; PC->Player = nullptr; PC->Destroy();
	});

	It("authors all six complete directions and their class-specific starters", [this]()
	{
		for (const TCHAR* Class : {TEXT("Knight"), TEXT("Rogue"), TEXT("Mage")})
		{
			SetClass(Class); TArray<FString> Errors;
			TestTrue(TEXT("valid target catalog"), Catalog->ValidateConfiguration(Errors));
			TestEqual(TEXT("two four-step directions and two stat purchases"), Catalog->Acquisitions.Num(), 10);
			TestEqual(TEXT("only starter learned"), Hero.LearnedAbilities.Num(), 1);
			TestTrue(TEXT("valid initial projection"), FHeroProgressionRules::IsValid(Hero));
		}
	});
	It("loads the authored target assets and validates their persisted ability references", [this]()
	{
		for (const TCHAR* Class : {TEXT("Knight"), TEXT("Rogue"), TEXT("Mage")})
		{
			UUnitDefinition* Def = LoadObject<UUnitDefinition>(nullptr, *FString::Printf(TEXT("/Game/Data/Progression/DA_Hero_%s_Target.DA_Hero_%s_Target"), Class, Class));
			if (!TestNotNull(TEXT("target hero asset"), Def)) { continue; }
			TArray<FString> Errors; TestTrue(TEXT("persisted class catalog valid"), Def->ValidateConfiguration(Errors));
			FHeroRecord Loaded; Loaded.HeroId = FGuid::NewGuid(); Loaded.Definition = Def; Loaded.Health = Loaded.MaxHealth = Def->MaxHealth;
			FHeroProgressionRules::Initialize(Loaded);
			TestTrue(TEXT("persisted starter valid"), FHeroProgressionRules::IsValid(Loaded));
			TestEqual(TEXT("one persisted starter"), FHeroProgressionRules::BuildLoadout(Loaded).Num(), 1);
		}
	});
	It("enforces sequence, class, points, duplicate purchases and one specialization", [this]()
	{
		TestFalse(TEXT("cannot skip step"), FHeroProgressionRules::Purchase(Hero, TEXT("Mage.Kinetic.2"), Error));
		TestEqual(TEXT("Rank reason"), Error, FString(TEXT("Требуется предыдущий ранг")));
		TestFalse(TEXT("cannot buy another class"), FHeroProgressionRules::Purchase(Hero, TEXT("Knight.Warden.1"), Error));
		Steps(Hero, TEXT("Mage.Kinetic"), 4); Steps(Hero, TEXT("Mage.Pyromancer"), 3);
		TestFalse(TEXT("cannot repeat learning"), FHeroProgressionRules::Purchase(Hero, TEXT("Mage.Kinetic.1"), Error));
		TestFalse(TEXT("cannot buy second specialization"), FHeroProgressionRules::Purchase(Hero, TEXT("Mage.Pyromancer.4"), Error));
		TestEqual(TEXT("seven points spent"), Hero.UnspentPoints, 0);
		FHeroRecord Forged = Hero; Forged.AcquisitionIds.Last() = TEXT("Mage.Pyromancer.4");
		TestFalse(TEXT("forged ledger rejected"), FHeroProgressionRules::IsValid(Forged));
	});
	It("combines independent starter upgrades in either purchase order", [this]()
	{
		FHeroRecord Other = Hero;
		Steps(Hero, TEXT("Mage.Kinetic"), 2); Steps(Hero, TEXT("Mage.Pyromancer"), 2);
		Steps(Other, TEXT("Mage.Pyromancer"), 2); Steps(Other, TEXT("Mage.Kinetic"), 2);
		const FResolvedAbility A = FHeroProgressionRules::BuildLoadout(Hero)[0].Ability;
		const FResolvedAbility B = FHeroProgressionRules::BuildLoadout(Other)[0].Ability;
		TestTrue(TEXT("stable resolved parameters"), FResolvedAbility::StaticStruct()->CompareScriptStruct(&A, &B, 0));
		TestEqual(TEXT("damage two"), A.Effects[0].Amount, 2); TestTrue(TEXT("independent push mode"), A.Traits.bChooseDamageOrPush);
	});
	It("allows replacing the starter at level two and two new abilities at level three", [this]()
	{
		Hero.ExperienceSixths = 0; Hero.Level = 1; Hero.OpenAbilitySlots = 1; FHeroProgressionRules::Initialize(Hero);
		TestFalse(TEXT("no points at level one"), FHeroProgressionRules::Purchase(Hero, TEXT("Mage.Kinetic.1"), Error));
		TestEqual(TEXT("Point reason"), Error, FString(TEXT("Недостаточно очков развития")));
		FHeroProgressionRules::AddExperience(Hero, 4 * 6); Purchase(Hero, TEXT("Mage.Kinetic.1"));
		TestTrue(TEXT("replace starter"), FHeroProgressionRules::SetLoadout(Hero, {TEXT("Impulse")}, Error));
		TestFalse(TEXT("second slot locked"), FHeroProgressionRules::SetLoadout(Hero, {TEXT("Impulse"), TEXT("MagicProjectile")}, Error));
		TestEqual(TEXT("Locked reason"), Error, FString(FHeroProgressionRules::LockedSlotReason));
		FHeroProgressionRules::AddExperience(Hero, 5 * 6); Purchase(Hero, TEXT("Mage.Pyromancer.1"));
		TestTrue(TEXT("two new abilities"), FHeroProgressionRules::SetLoadout(Hero, {TEXT("Fireball"), TEXT("Impulse")}, Error));
		TestFalse(TEXT("duplicate forbidden"), FHeroProgressionRules::SetLoadout(Hero, {TEXT("Impulse"), TEXT("Impulse")}, Error));
		TestFalse(TEXT("unlearned or foreign forbidden"), FHeroProgressionRules::SetLoadout(Hero, {TEXT("ShieldBash")}, Error));
		TestFalse(TEXT("no third slot"), FHeroProgressionRules::SetLoadout(Hero, {TEXT("Fireball"), TEXT("Impulse"), TEXT("MagicProjectile")}, Error));
	});
	It("caps stats without healing and preserves spent points on level gain", [this]()
	{
		Hero.Health = 3; Purchase(Hero, TEXT("Stat.Health")); Purchase(Hero, TEXT("Stat.Health")); Purchase(Hero, TEXT("Stat.Movement"));
		TestEqual(TEXT("health cap"), Hero.MaxHealth, 8); TestEqual(TEXT("no healing"), Hero.Health, 3);
		TestFalse(TEXT("third HP forbidden"), FHeroProgressionRules::Purchase(Hero, TEXT("Stat.Health"), Error));
		TestFalse(TEXT("second movement forbidden"), FHeroProgressionRules::Purchase(Hero, TEXT("Stat.Movement"), Error));
		TestTrue(TEXT("derived fields valid"), FHeroProgressionRules::IsValid(Hero));
		FHeroProgressionRules::AddExperience(Hero, MAX_int64);
		TestEqual(TEXT("XP cap"), Hero.ExperienceSixths, int64(336)); TestEqual(TEXT("points preserved"), Hero.UnspentPoints, 4);
		Hero.ExperienceSixths = 0; Hero.Level = 1; Hero.OpenAbilitySlots = 1; FHeroProgressionRules::Initialize(Hero);
		FHeroProgressionRules::AddExperience(Hero, 4 * 6); Purchase(Hero, TEXT("Stat.Health"));
		FHeroProgressionRules::AddExperience(Hero, 5 * 6);
		TestEqual(TEXT("new point added after purchase"), Hero.UnspentPoints, 1); TestTrue(TEXT("purchase survives level gain"), FHeroProgressionRules::IsValid(Hero));
	});
	It("quotes and commits a complete town respec with holes, clamping and existing free points", [this]()
	{
		Steps(Hero, TEXT("Mage.Kinetic"), 4); Purchase(Hero, TEXT("Stat.Health")); Purchase(Hero, TEXT("Stat.Movement"));
		FHeroProgressionRules::SetLoadout(Hero, {TEXT("Impulse"), TEXT("MagicProjectile")}, Error);
		Hero.Health = 7; RestoreHero(); Expedition->ConfigureTownSaveSlot(Slot);
		FHeroRespecPreview Preview;
		TestTrue(TEXT("preview"), Expedition->PreviewRespec(Hero.HeroId, Preview, Error));
		TestEqual(TEXT("price"), Preview.Price, int64(120)); TestEqual(TEXT("refund"), Preview.ReturnedPoints, 6);
		TestEqual(TEXT("existing free points retained"), Preview.ResultingUnspentPoints, 7);
		TestTrue(TEXT("atomic respec"), Expedition->RespecHero(Hero.HeroId, Error));
		const FHeroRecord& Reset = *Expedition->FindHero(Hero.HeroId);
		TestEqual(TEXT("gold charged"), Expedition->GetTownGold(), int64(80)); TestEqual(TEXT("all points available"), Reset.UnspentPoints, 7);
		TestEqual(TEXT("HP clamped"), Reset.Health, 6); TestEqual(TEXT("movement removed"), Reset.MovementBonus, 0);
		TestTrue(TEXT("specialization removed"), Reset.SpecializationId.IsNone()); TestEqual(TEXT("starter retained"), Reset.LearnedAbilities.Num(), 1);
		TestTrue(TEXT("purchased slot cleared in place"), Reset.AbilitySlots[0].IsNone()); TestEqual(TEXT("starter slot retained"), Reset.AbilitySlots[1], FName(TEXT("MagicProjectile")));
		TestFalse(TEXT("cannot charge twice"), Expedition->RespecHero(Hero.HeroId, Error));
		TestTrue(TEXT("load complete transaction"), Expedition->LoadTown(Slot, Error)); TestEqual(TEXT("saved gold"), Expedition->GetTownGold(), int64(80));
	});
	It("leaves gold and progression intact on insufficient funds and failed persistence", [this]()
	{
		Purchase(Hero, TEXT("Stat.Health")); RestoreHero(19);
		TestFalse(TEXT("insufficient gold"), Expedition->RespecHero(Hero.HeroId, Error));
		TestEqual(TEXT("gold unchanged"), Expedition->GetTownGold(), int64(19));
		RestoreHero(200); Expedition->ConfigureTownSaveSlot(TEXT("../InvalidProgressionSlot"));
		TestFalse(TEXT("save failure rolls back"), Expedition->RespecHero(Hero.HeroId, Error));
		TestEqual(TEXT("gold rolled back"), Expedition->GetTownGold(), int64(200)); TestEqual(TEXT("purchase retained"), Expedition->FindHero(Hero.HeroId)->AcquisitionIds.Num(), 1);
	});
	It("validates options from independent upgrades and previews the same damage or push", [this]()
	{
		using namespace AbilityTest;
		FAbilityTestBed Bed; Bed.Init(); Bed.AddUnit(1, EUnitTeam::Hero, FIntPoint(1, 1), 6); Bed.AddUnit(2, EUnitTeam::Monster, FIntPoint(3, 1), 6);
		Steps(Hero, TEXT("Mage.Kinetic"), 2); Steps(Hero, TEXT("Mage.Pyromancer"), 2);
		const FResolvedAbility A = FHeroProgressionRules::BuildLoadout(Hero)[0].Ability;
		FAbilityCast Cast; FAbilityUseOptions Options; Options.ModeId = TEXT("Push");
		TestTrue(TEXT("push unlocked"), FAbilityRules::MakeCast(Bed.State, 1, A, FIntPoint(3, 1), Cast, Options));
		FAbilityOutcome Preview; FAbilityRules::Preview(Bed.State, A, Cast, Preview);
		TestEqual(TEXT("push does no direct damage"), Preview.GetDamageTo(2), 0);
		FIntPoint Position; TestTrue(TEXT("push preview"), Preview.GetFinalPosition(2, Position)); TestEqual(TEXT("push one"), Position, FIntPoint(4, 1));
		Options.ModeId = TEXT("Damage"); TestTrue(TEXT("damage unlocked"), FAbilityRules::MakeCast(Bed.State, 1, A, FIntPoint(3, 1), Cast, Options));
		FAbilityRules::Preview(Bed.State, A, Cast, Preview); TestEqual(TEXT("pyromancer damage retained"), Preview.GetDamageTo(2), 2);
		Options.PushDistance = 2; TestFalse(TEXT("unrelated option forbidden"), FAbilityRules::MakeCast(Bed.State, 1, A, FIntPoint(3, 1), Cast, Options));
		Bed.Reset();
	});
	It("supports sweep subsets and combined shield distance and damage", [this]()
	{
		SetClass(TEXT("Knight")); Steps(Hero, TEXT("Knight.Warden"), 3); Steps(Hero, TEXT("Knight.Crusher"), 2);
		FAbilityTestBed Bed; Bed.Init(); Bed.AddUnit(1, EUnitTeam::Hero, FIntPoint(1, 2), 6);
		Bed.AddUnit(2, EUnitTeam::Monster, FIntPoint(2, 2), 6); Bed.AddUnit(3, EUnitTeam::Hero, FIntPoint(2, 3), 6);
		FAbilityUseOptions Options; Options.PushDistance = 2; FAbilityCast Cast; FAbilityOutcome Preview;
		TestTrue(TEXT("shield distance two unlocked"), FAbilityRules::MakeCast(Bed.State, 1, FHeroProgressionRules::BuildLoadout(Hero)[0].Ability, FIntPoint(2, 2), Cast, Options));
		FAbilityRules::Preview(Bed.State, FHeroProgressionRules::BuildLoadout(Hero)[0].Ability, Cast, Preview);
		TestEqual(TEXT("crusher damage combined"), Preview.GetDamageTo(2), 2);
		FIntPoint End; Preview.GetFinalPosition(2, End); TestEqual(TEXT("warden distance combined"), End, FIntPoint(4, 2));
		FHeroProgressionRules::SetLoadout(Hero, {TEXT("ForceSweep")}, Error);
		const FResolvedAbility Sweep = FHeroProgressionRules::BuildLoadout(Hero)[0].Ability;
		Options = {}; Options.bSelectAreaSubset = true; Options.SelectedAreaOffsets = {FIntPoint::ZeroValue};
		TestTrue(TEXT("sweep selection"), FAbilityRules::MakeCast(Bed.State, 1, Sweep, FIntPoint(2, 2), Cast, Options));
		FAbilityRules::Preview(Bed.State, Sweep, Cast, Preview);
		TestFalse(TEXT("ally excluded"), Preview.GetFinalPosition(3, End)); TestTrue(TEXT("enemy included"), Preview.GetFinalPosition(2, End));
		Options.SelectedAreaOffsets = {FIntPoint(2, 0)};
		TestFalse(TEXT("selection cannot extend area"), FAbilityRules::MakeCast(Bed.State, 1, Sweep, FIntPoint(2, 2), Cast, Options));
	});
	It("keeps safe ally pull separate from collision damage to the other participant", [this]()
	{
		SetClass(TEXT("Rogue")); Steps(Hero, TEXT("Rogue.Trickster"), 3);
		FHeroProgressionRules::SetLoadout(Hero, {TEXT("Hook")}, Error);
		FAbilityTestBed Bed; Bed.Init(); Bed.AddUnit(1, EUnitTeam::Hero, FIntPoint(1, 1), 6); Bed.AddUnit(2, EUnitTeam::Hero, FIntPoint(2, 1), 6);
		FAbilityUseOptions Options; Options.PushDistance = 2; FAbilityCast Cast; FAbilityOutcome Preview;
		const FResolvedAbility Hook = FHeroProgressionRules::BuildLoadout(Hero)[0].Ability;
		TestTrue(TEXT("hook ally"), FAbilityRules::MakeCast(Bed.State, 1, Hook, FIntPoint(2, 1), Cast, Options));
		FAbilityRules::Preview(Bed.State, Hook, Cast, Preview);
		TestEqual(TEXT("pulled ally safe"), Preview.GetDamageTo(2), 0); TestEqual(TEXT("other collision participant damaged"), Preview.GetDamageTo(1), Bed.State.CollisionDamage);
	});
	It("checks wounded targets before damage and performs optional duelist retreat atomically", [this]()
	{
		SetClass(TEXT("Rogue")); Steps(Hero, TEXT("Rogue.Duelist"), 4);
		FHeroProgressionRules::SetLoadout(Hero, {TEXT("PreciseStrike")}, Error);
		FAbilityTestBed Bed; Bed.Init(); Bed.AddUnit(1, EUnitTeam::Hero, FIntPoint(1, 1), 6); Bed.AddUnit(2, EUnitTeam::Monster, FIntPoint(2, 1), 3, 4);
		const FResolvedAbility Precise = FHeroProgressionRules::BuildLoadout(Hero)[0].Ability;
		FAbilityUseOptions Options; Options.bHasFollowUpTile = true; Options.FollowUpTile = FIntPoint(2, 1);
		FAbilityCast Cast; FAbilityOutcome Preview;
		TestTrue(TEXT("retreat into newly freed tile"), FAbilityRules::MakeCast(Bed.State, 1, Precise, FIntPoint(2, 1), Cast, Options));
		FAbilityRules::Preview(Bed.State, Precise, Cast, Preview);
		TestTrue(TEXT("kill preview"), Preview.IsKilled(2)); FIntPoint End;
		TestTrue(TEXT("retreat preview"), Preview.GetFinalPosition(1, End)); TestEqual(TEXT("selected retreat tile"), End, Options.FollowUpTile);
		FAbilityOutcome Actual; FAbilityRules::Simulate(Bed.State, Precise, Cast, Actual);
		TestTrue(TEXT("same preview and execution"), FAbilityOutcome::StaticStruct()->CompareScriptStruct(&Preview, &Actual, 0));
		Bed.Init(); Bed.AddUnit(1, EUnitTeam::Hero, FIntPoint(1, 1), 6); Bed.AddUnit(2, EUnitTeam::Monster, FIntPoint(2, 1), 3, 3);
		TestFalse(TEXT("full health target survives; retreat unavailable"), FAbilityRules::MakeCast(Bed.State, 1, Precise, FIntPoint(2, 1), Cast, Options));
		Options = {}; TestTrue(TEXT("retreat optional"), FAbilityRules::MakeCast(Bed.State, 1, Precise, FIntPoint(2, 1), Cast, Options));
		FAbilityRules::Preview(Bed.State, Precise, Cast, Preview); TestEqual(TEXT("full health damage two"), Preview.GetDamageTo(2), 2);
	});
	It("validates longer lunge stops and does no damage when stopping two tiles away", [this]()
	{
		SetClass(TEXT("Rogue")); Steps(Hero, TEXT("Rogue.Trickster"), 4); Steps(Hero, TEXT("Rogue.Duelist"), 2);
		const FResolvedAbility Lunge = FHeroProgressionRules::BuildLoadout(Hero)[0].Ability;
		FAbilityTestBed Bed; Bed.Init(); Bed.AddUnit(1, EUnitTeam::Hero, FIntPoint(1, 1), 6); Bed.AddUnit(2, EUnitTeam::Monster, FIntPoint(5, 1), 4, 6);
		FAbilityUseOptions Options; Options.DashStopDistance = 2; FAbilityCast Cast; FAbilityOutcome Preview;
		TestTrue(TEXT("range four and stop two"), FAbilityRules::MakeCast(Bed.State, 1, Lunge, FIntPoint(5, 1), Cast, Options));
		FAbilityRules::Preview(Bed.State, Lunge, Cast, Preview); TestEqual(TEXT("no damage at stop two"), Preview.GetDamageTo(2), 0);
		FIntPoint End; Preview.GetFinalPosition(1, End); TestEqual(TEXT("two tiles before target"), End, FIntPoint(3, 1));
		Options.DashStopDistance = 1; FAbilityRules::MakeCast(Bed.State, 1, Lunge, FIntPoint(5, 1), Cast, Options);
		FAbilityRules::Preview(Bed.State, Lunge, Cast, Preview); TestEqual(TEXT("wounded lunge bonus"), Preview.GetDamageTo(2), 2);
		Bed.AddUnit(3, EUnitTeam::Hero, FIntPoint(2, 1), 6);
		TestFalse(TEXT("unreachable stop rejected"), FAbilityRules::MakeCast(Bed.State, 1, Lunge, FIntPoint(5, 1), Cast, Options));
	});
	It("projects stats and loadout into battle saves and commits between-floor purchases durably", [this]()
	{
		Purchase(Hero, TEXT("Stat.Health")); Purchase(Hero, TEXT("Stat.Movement")); Hero.Health = 4; RestoreHero();
		TStrongObjectPtr<UScenarioDefinition> Scenario(NewObject<UScenarioDefinition>()); Scenario->Type = EScenarioType::ProtectSource; Scenario->ProtectedObjectId = 12;
		TStrongObjectPtr<UFloorDefinition> Floor(NewObject<UFloorDefinition>()); Floor->Profile = EDungeonDataProfile::TargetProgression;
		Floor->Battlefield = World.GetConfig(); Floor->Scenario = Scenario.Get(); Floor->CacheConfig.Chance = 0.f;
		Floor->EntranceTiles = {FIntPoint(1, 2), FIntPoint(2, 1), FIntPoint(3, 1)}; Floor->ExitTiles = {FIntPoint(1, 3), FIntPoint(2, 3)};
		FObjectiveObjectDefinition Source; Source.ObjectId = 12; Source.Type = EObjectiveObjectType::Source; Source.Position = FIntPoint(4, 4); Source.MaxHealth = 6; Floor->Objects = {Source};
		TStrongObjectPtr<UExpeditionDefinition> Route(NewObject<UExpeditionDefinition>());
		UBattleSubsystem* Battle = World.GetBattle();
		TestTrue(TEXT("depart"), Expedition->StartExpedition({Hero.HeroId}, *Route, Error));
		TestFalse(TEXT("cannot buy in preparation"), Expedition->PurchaseUpgrade(Hero.HeroId, TEXT("Mage.Kinetic.1"), Error));
		TestTrue(TEXT("start target floor"), Expedition->StartFloor(*Battle, Floor.Get(), World.GetGrid(), Error));
		AHeroUnit* Actor = Battle->GetHeroes()[0];
		TestEqual(TEXT("battle max HP"), Actor->GetMaxHealth(), 7); TestEqual(TEXT("battle movement"), Actor->GetMovePoints(), 6); TestEqual(TEXT("no heal on level/stat"), Actor->Health, 4);
		TestEqual(TEXT("one equipped ability"), Actor->GetAbilities().Num(), 1);
		TestFalse(TEXT("loadout fixed in battle"), Expedition->SetLoadout(Hero.HeroId, {}, Error));
		TestFalse(TEXT("respec forbidden outside town"), Expedition->RespecHero(Hero.HeroId, Error));
		for (int32 Round = 0; Round < 5; ++Round) { Battle->EndPlayerTurn(); }
		UMoveAction* Move = NewObject<UMoveAction>(); Move->Unit = Actor; Move->Target = FIntPoint(1, 3);
		TestEqual(TEXT("move to exit"), Battle->TryExecute(Move), EBattleActionResult::Success);
		UEvacuateAction* Exit = NewObject<UEvacuateAction>(); Exit->Unit = Actor; Exit->Direction = EEvacuationDirection::Forward; Exit->bConfirmDirection = true;
		Battle->BuildEvacuationConfirmation(Actor, Exit->Direction, Exit->Confirmation);
		TestEqual(TEXT("forward exit"), Battle->TryExecute(Exit), EBattleActionResult::Success);
		Battle->ConfigureAutoSave(Slot, true);
		bool bSuccess = Expedition->PurchaseUpgrade(Hero.HeroId, TEXT("Mage.Kinetic.1"), Error);
		TestTrue(FString::Printf(TEXT("buy between floors: %s"), *Error), bSuccess);
		bSuccess = Expedition->SetLoadout(Hero.HeroId, {TEXT("Impulse"), NAME_None}, Error);
		TestTrue(FString::Printf(TEXT("equip learned ability: %s"), *Error), bSuccess);
		bSuccess = Expedition->PurchaseUpgrade(Hero.HeroId, TEXT("Stat.Health"), Error);
		TestTrue(FString::Printf(TEXT("increase HP between floors: %s"), *Error), bSuccess);
		TestFalse(TEXT("respec still town only"), Expedition->RespecHero(Hero.HeroId, Error));
		TStrongObjectPtr<UDungeonSaveGame> Saved(FDungeonSaveStorage::Load(Slot, Error));
		if (TestNotNull(TEXT("durable progression checkpoint"), Saved.Get()))
		{
			TestTrue(TEXT("restore battle"), Battle->RestoreSave(*Saved, World.GetGrid(), Error));
			Actor = Battle->GetHeroes()[0]; TestEqual(TEXT("restored max HP"), Actor->GetMaxHealth(), 8); TestEqual(TEXT("restored movement"), Actor->GetMovePoints(), 6);
			TestTrue(TEXT("ordered empty second slot"), !Actor->GetAbilities()[1].Ability.Definition);
			TestEqual(TEXT("empty slot button disabled"), UAbilityButtonWidget::GetButtonState(*Actor, 1, INDEX_NONE, true), EAbilityButtonState::Unavailable);
			TestTrue(TEXT("No stale hint after loading empty slot"), UAbilityButtonWidget::MakeTooltipText(Actor->GetAbilities()[1].Ability).IsEmpty());
			TestEqual(TEXT("result retains historical max HP"), Saved->FloorResult.GetHeroes()[0].MaxHealth, 7);
			Saved->Units[0].Abilities[0].Ability.Cooldown = 99;
			TestFalse(TEXT("tampered acquired parameters rejected"), UBattleSubsystem::ValidateSave(*Saved, Error));
		}
		const int32 PointsBeforeFailure = Expedition->FindHero(Hero.HeroId)->UnspentPoints;
		Battle->ConfigureAutoSave(TEXT("../InvalidProgressionSlot"), true);
		TestFalse(TEXT("failed checkpoint rejects purchase"), Expedition->PurchaseUpgrade(Hero.HeroId, TEXT("Mage.Kinetic.2"), Error));
		TestEqual(TEXT("points rolled back"), Expedition->FindHero(Hero.HeroId)->UnspentPoints, PointsBeforeFailure);
	});
}
#endif
