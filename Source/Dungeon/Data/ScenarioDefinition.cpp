#include "Data/ScenarioDefinition.h"
#include "Misc/DataValidation.h"

bool UScenarioDefinition::ValidateConfiguration(TArray<FString>& Errors) const
{
	const int32 InitialErrors = Errors.Num();
	if (Type == EScenarioType::OpenPassage)
	{
		if (SealIds.Num() != 2 || SealIds[0] < 0 || SealIds[1] < 0 || SealIds[0] == SealIds[1])
		{
			Errors.Add(TEXT("OpenPassage requires two different nonnegative SealIds."));
		}
		if (ProtectedObjectId < 0 || PassageIntentPhases <= 0)
		{
			Errors.Add(TEXT("OpenPassage requires a mechanism and positive PassageIntentPhases."));
		}
	}
	else if (Type == EScenarioType::ProtectSource && (ProtectedObjectId < 0 || ProtectionIntentPhases <= 0))
	{
		Errors.Add(TEXT("ProtectSource requires a source and positive ProtectionIntentPhases."));
	}
	else if (Type == EScenarioType::KillGuardian && GuardianSpawnId < 0)
	{
		Errors.Add(TEXT("KillGuardian requires a GuardianSpawnId."));
	}
	return Errors.Num() == InitialErrors;
}

FScenarioState UScenarioDefinition::MakeInitialState() const
{
	FScenarioState State;
	State.Type = Type;
	State.MainObjective = MainObjective;
	State.SealIds = SealIds;
	State.ProtectedObjectId = ProtectedObjectId;
	State.PassageIntentPhases = PassageIntentPhases;
	State.ProtectionIntentPhases = ProtectionIntentPhases;
	return State;
}

#if WITH_EDITOR
EDataValidationResult UScenarioDefinition::IsDataValid(FDataValidationContext& Context) const
{
	const EDataValidationResult Parent = Super::IsDataValid(Context);
	TArray<FString> Errors;
	ValidateConfiguration(Errors);
	for (const FString& Error : Errors) { Context.AddError(FText::FromString(Error)); }
	return Errors.IsEmpty() && Parent != EDataValidationResult::Invalid ? EDataValidationResult::Valid : EDataValidationResult::Invalid;
}
#endif
