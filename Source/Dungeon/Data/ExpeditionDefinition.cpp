#include "Data/ExpeditionDefinition.h"
#include "Misc/DataValidation.h"

#if WITH_EDITOR
EDataValidationResult UExpeditionDefinition::IsDataValid(FDataValidationContext& Context) const
{
	const EDataValidationResult Parent = Super::IsDataValid(Context);
	if (TargetDepth < 1 || DeliveryRewardGold < 0)
	{
		Context.AddError(FText::FromString(TEXT("TargetDepth must be positive and DeliveryRewardGold nonnegative.")));
		return EDataValidationResult::Invalid;
	}
	return Parent == EDataValidationResult::Invalid ? Parent : EDataValidationResult::Valid;
}
#endif
