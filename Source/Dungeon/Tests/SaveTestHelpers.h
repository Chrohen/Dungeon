#pragma once

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Save/DungeonSaveGame.h"
#include "UObject/UnrealType.h"

namespace SaveTest
{
	// Include every persisted property, including nested arrays/maps and future schema additions.
	// A recapture has a new timestamp and no storage sequence; transport comparisons include both.
	inline bool Compare(FAutomationTestBase& Test, const UDungeonSaveGame& Expected,
		const UDungeonSaveGame& Actual, bool bIncludeStorageMetadata = false)
	{
		bool bEqual = true;
		for (TFieldIterator<FProperty> It(UDungeonSaveGame::StaticClass()); It; ++It)
		{
			if (!It->HasAnyPropertyFlags(CPF_SaveGame)) { continue; }
			if (!bIncludeStorageMetadata && (It->GetFName() == GET_MEMBER_NAME_CHECKED(UDungeonSaveGame, Sequence)
				|| It->GetFName() == GET_MEMBER_NAME_CHECKED(UDungeonSaveGame, CheckpointUtcTicks))) { continue; }
			bEqual &= Test.TestTrue(TEXT("saved property: ") + It->GetName(), It->Identical_InContainer(&Expected, &Actual));
		}
		return bEqual;
	}
}
#endif
