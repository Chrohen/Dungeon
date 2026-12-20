#include "Units/HeroUnit.h"
#include "Expedition/HeroRecord.h"
#include "Expedition/ExpeditionSubsystem.h"
#include "Battle/BattleSubsystem.h"
#include "Engine/World.h"
#include "Data/UnitDefinition.h"
#include "Progression/HeroProgressionRules.h"
#include "Components/SkeletalMeshComponent.h"
#include "Materials/MaterialInterface.h"
#include "Animation/AnimSequence.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Grid/DungeonGridActor.h"
#include "Grid/GridHighlightComponent.h"
#include "Progression/HeroProgressionConfig.h"

AHeroUnit::AHeroUnit()
{
	Team = EUnitTeam::Hero;
	for (const TCHAR* Id : {TEXT("ShieldBash"), TEXT("ForceSweep"), TEXT("HeavyStrike"),
		TEXT("Lunge"), TEXT("Hook"), TEXT("PreciseStrike"), TEXT("MagicProjectile"), TEXT("Impulse"), TEXT("Fireball")})
	{
		ConstructorHelpers::FObjectFinder<UAnimSequence> Clip(*(FString(TEXT("/Game/Art/Heroes/AS_Hero_")) + Id));
		ActionClips.Add(FName(Id), Clip.Object);
	}
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Sword(TEXT("/Game/Art/Heroes/SM_Hero_Sword"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Dagger(TEXT("/Game/Art/Heroes/SM_Hero_Dagger"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Buckler(TEXT("/Game/Art/Heroes/SM_Hero_Shield"));
	SwordMesh = Sword.Object;
	DaggerMesh = Dagger.Object;
	Blade = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Blade"));
	Shield = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Shield"));
	ContactTile = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("ContactTile"));
	for (auto* Part : {Blade.Get(), Shield.Get(), ContactTile.Get()})
	{
		Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Part->SetGenerateOverlapEvents(false);
		Part->SetCanEverAffectNavigation(false);
		Part->SetVisibility(false);
	}
	ContactTile->SetupAttachment(GetRootComponent());
	ContactTile->SetCastShadow(false);
	Blade->SetupAttachment(Mesh);
	Shield->SetupAttachment(Mesh);
	Shield->SetStaticMesh(Buckler.Object);
	// Grip offsets from the two hand slots in Idle_A.
	Blade->SetRelativeRotation(FQuat(-.455653,.297493,.641481,-.540722).GetNormalized());
	Shield->SetRelativeRotation(FQuat(-.652713,.271966,-.652713,.271966).GetNormalized());
	Blade->SetRelativeScale3D(FVector(.72));
	Shield->SetRelativeScale3D(FVector(.9));
}

void AHeroUnit::SetHeroName(const FText& InName)
{
	HeroName = InName;
	RefreshVisuals();
}

void AHeroUnit::InitializeUnit(UUnitDefinition* Def, FIntPoint Coord, int32 InUnitId)
{
	bHasProgressionBuild = false;
	Super::InitializeUnit(Def, Coord, InUnitId);
}

void AHeroUnit::RefreshEquipment()
{
	const FName ClassId = Definition && Definition->Progression ? Definition->Progression->ClassId : NAME_None;
	if (ClassId == EquippedClass || !Mesh->GetSkeletalMeshAsset()) return;
	EquippedClass = ClassId;
	const bool bKnight = ClassId == TEXT("Knight");
	const bool bArmed = bKnight || ClassId == TEXT("Rogue");
	if (bArmed)
	{
		Blade->AttachToComponent(Mesh, FAttachmentTransformRules::KeepRelativeTransform, TEXT("handslot_r"));
		Blade->SetStaticMesh(bKnight ? SwordMesh : DaggerMesh);
		if (bKnight) Shield->AttachToComponent(Mesh, FAttachmentTransformRules::KeepRelativeTransform, TEXT("handslot_l"));
	}
	Blade->SetVisibility(bArmed);
	Shield->SetVisibility(bArmed && bKnight);
}

void AHeroUnit::PlayAbilityContact(int32 Index, const FAbilityCast& Cast, ADungeonGridActor& Grid)
{
	if (!IsOnField() || !Definition || !Definition->Progression || !Abilities.IsValidIndex(Index)) return;
	const auto* Entry = Definition->Progression->Abilities.FindByPredicate([&](const FHeroAbilityCatalogEntry& Item)
	{
		return Item.Ability.Ability == Abilities[Index].Ability.Definition;
	});
	if (!Entry || !StartPresentation(ActionClips.FindRef(Entry->AbilityId), false)) return;

	// Frame zero is contact. The cast retains the pre-dash origin and the intercepted tile.
	bPlayingAbility = true;
	const FVector Target = Grid.GridToWorld(Cast.TargetPoint);
	FaceAction(Target - Grid.GridToWorld(Cast.SourcePosition));
	if (auto* Highlight = Grid.GetHighlight(); Highlight && Highlight->HoverMaterial && Highlight->PlaneMesh)
	{
		ContactTile->SetStaticMesh(Highlight->PlaneMesh);
		ContactTile->SetMaterial(0, Highlight->HoverMaterial);
		ContactTile->SetWorldLocation(Target + FVector(0, 0, 3));
		ContactTile->SetWorldScale3D(FVector(Grid.GetTileSize() / 100.f));
		ContactTile->SetVisibility(true);
	}
}

void AHeroUnit::OnPresentationFinished()
{
	bPlayingAbility = false;
	ContactTile->SetVisibility(false);
}

void AHeroUnit::SkipAbilityContact()
{
	if (bPlayingAbility) FinishPresentation();
}

FText AHeroUnit::GetDisplayName() const
{
	if (!HeroName.IsEmpty())
	{
		return HeroName;
	}
	return Definition != nullptr ? Definition->DisplayName : FText::GetEmpty();
}

void AHeroUnit::ApplyRecord(const FHeroRecord& Record, bool bRebuildAbilities)
{
	const UBattleSubsystem* Battle = GetWorld() ? GetWorld()->GetSubsystem<UBattleSubsystem>() : nullptr;
	if (bHasProgressionBuild && Battle && !Battle->IsBattleOver()) { return; }
	HeroId = Record.HeroId;
	HeroName = Record.Name;
	ExperienceSixths = Record.ExperienceSixths;
	Experience = int32(Record.ExperienceSixths / 6); // Legacy UI projection only.
	Level = Record.Level;
	UnspentPoints = Record.UnspentPoints;
	OpenAbilitySlots = Record.OpenAbilitySlots;
	ProgressionMaxHealth = Record.MaxHealth;
	ProgressionMovementBonus = Record.MovementBonus;
	if (bRebuildAbilities && Definition && Definition->Progression)
	{
		Abilities = FHeroProgressionRules::BuildLoadout(Record);
		bHasProgressionBuild = true;
	}
	Super::SetHealth(Record.Health);
}

void AHeroUnit::SetHealth(int32 NewHealth)
{
	UBattleSubsystem* Battle = GetWorld() != nullptr ? GetWorld()->GetSubsystem<UBattleSubsystem>() : nullptr;
	const FHeroRecord* Record = Battle != nullptr && Battle->GetExpedition() != nullptr ? Battle->GetExpedition()->FindHero(HeroId) : nullptr;
	Super::SetHealth(Record != nullptr && Record->bPermanentlyDead ? 0 : NewHealth);
	if (Battle != nullptr && Battle->GetExpedition() != nullptr) { Battle->GetExpedition()->UpdateBattleHealth(HeroId, Health); }
}

void AHeroUnit::RefreshVisuals()
{
	Super::RefreshVisuals();
	// Restored actors receive saved state directly, bypassing InitializeUnit.
	RefreshEquipment();

	const bool bInactive = TurnState.bHasMoved && TurnState.bHasActed;
	Mesh->SetOverlayMaterial(bInactive ? InactiveMaterial.Get() : nullptr);
}
