#include "Units/MonsterUnit.h"
#include "Animation/AnimSequence.h"
#include "Data/AbilityDefinition.h"
#include "Data/MonsterDefinition.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"

AMonsterUnit::AMonsterUnit()
{
	Team = EUnitTeam::Monster;
	static ConstructorHelpers::FObjectFinder<UAnimSequence> Stab(TEXT("/Game/Art/Heroes/AS_Hero_PreciseStrike"));
	static ConstructorHelpers::FObjectFinder<UAnimSequence> Chop(TEXT("/Game/Art/Heroes/AS_Hero_HeavyStrike"));
	static ConstructorHelpers::FObjectFinder<UAnimSequence> CastSpell(TEXT("/Game/Art/Heroes/AS_Hero_MagicProjectile"));
	Strikes.Add(TEXT("DA_Ability_Strike_Minion_Target"), Stab.Object);
	Strikes.Add(TEXT("DA_Ability_Strike_Warrior_Target"), Chop.Object);
	Strikes.Add(TEXT("DA_Ability_Strike_Mage_Target"), CastSpell.Object);
	Weapon = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Weapon"));
	Weapon->SetupAttachment(Mesh, TEXT("handslot_r"));
	Weapon->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Weapon->SetGenerateOverlapEvents(false);
	Weapon->SetCanEverAffectNavigation(false);
}

const UMonsterDefinition* AMonsterUnit::GetMonsterDefinition() const
{
	return Cast<UMonsterDefinition>(Definition);
}

int32 AMonsterUnit::GetExperienceReward() const
{
	const UMonsterDefinition* MonsterDefinition = GetMonsterDefinition();
	return MonsterDefinition != nullptr ? MonsterDefinition->ExperienceReward : 0;
}

FMonsterBehaviorProfile AMonsterUnit::GetBehaviorProfile() const
{
	const UMonsterDefinition* MonsterDefinition = GetMonsterDefinition();
	return MonsterDefinition != nullptr ? MonsterDefinition->BehaviorProfile : FMonsterBehaviorProfile();
}

void AMonsterUnit::SetIntent(const FMonsterIntent& InIntent)
{
	PrepareStrike(FVector::ZeroVector);
	Intent = InIntent;
	RefreshVisuals();
}

void AMonsterUnit::ClearIntent()
{
	SetIntent(FMonsterIntent());
}

bool AMonsterUnit::HasIntent() const
{
	return Intent.bActive;
}

UAnimSequence* AMonsterUnit::StrikeClip(int32 Index) const
{
	if (!Abilities.IsValidIndex(Index)) return nullptr;
	const auto* Ability = Abilities[Index].Ability.Definition.Get();
	return Ability ? Strikes.FindRef(Ability->GetFName()).Get() : nullptr;
}

void AMonsterUnit::PrepareStrike(const FVector& Direction)
{
	Aim = Direction;
	SetIdlePose(!IsPresenting());
}

void AMonsterUnit::SetIdlePose(bool bIdle)
{
	if (bPrepared)
	{
		Mesh->SetRelativeRotation(IdleRotation);
		Weapon->SetRelativeRotation(WeaponRotation);
		bPrepared = false;
	}
	if (!bIdle || Aim.IsNearlyZero() || !IsOnField() || !HasIntent() || !StrikeClip(Intent.AbilityIndex)) return;

	IdleRotation = Mesh->GetRelativeRotation().Quaternion();
	WeaponRotation = Weapon->GetRelativeRotation().Quaternion();
	const float Yaw = GetActorTransform().InverseTransformVector(Aim).Rotation().Yaw;
	Mesh->SetRelativeRotation(FRotator(0, Yaw - 90, 0));
	// Raise the weapon around the grip while the idle clip continues breathing.
	Weapon->SetRelativeRotation(WeaponRotation * FQuat(FVector::ForwardVector, FMath::DegreesToRadians(35.f)));
	bPrepared = true;
}

void AMonsterUnit::PlayStrike(int32 Index, const FVector& Direction)
{
	if (!HasIntent() || !IsOnField() || Index != Intent.AbilityIndex) return;
	if (StartPresentation(StrikeClip(Index), false))
	{
		// Contact is frame zero. Recovery fits inside the standard 0.4 s queue step.
		FaceAction(Direction, .35f);
	}
}
