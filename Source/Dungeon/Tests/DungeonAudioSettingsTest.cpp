#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Audio/DungeonAudioSubsystem.h"
#include "Engine/GameInstance.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Sound/SoundClass.h"
#include "Sound/SoundMix.h"
#include "Sound/SoundWave.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDungeonAudioSettingsTest, "Dungeon.Audio.Settings.PersistAndReset",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FDungeonAudioSettingsTest::RunTest(const FString& Parameters)
{
	// Use a fresh file and two independent instances. Do not modify the player's settings.
	UGameInstance* Instance = NewObject<UGameInstance>();
	auto* First = NewObject<UDungeonAudioSubsystem>(Instance);
	auto* Second = NewObject<UDungeonAudioSubsystem>(Instance);
	const FString Path = FPaths::ProjectSavedDir() / (TEXT("AudioTest_") + FGuid::NewGuid().ToString() + TEXT(".ini"));
	First->SettingsFile = Second->SettingsFile = Path;
	First->LoadVolumes();
	using Channel = EDungeonAudioChannel;
	TestEqual(TEXT("first launch"), First->GetVolume(Channel::Master), 1.f);
	First->SetVolume(Channel::Master, .65f);
	First->SetVolume(Channel::SFX, .25f);
	First->SetVolume(Channel::UI, -.5f);
	First->SetVolume(Channel::Music, .4f);
	First->SetVolume(Channel::Ambience, .8f);
	TestFalse(TEXT("drag does not write a file"), FPaths::FileExists(Path));
	First->SaveVolumes();
	Second->LoadVolumes();
	TestEqual(TEXT("master"), Second->GetVolume(Channel::Master), .65f);
	TestEqual(TEXT("music"), Second->GetVolume(Channel::Music), .4f);
	TestEqual(TEXT("SFX"), Second->GetVolume(Channel::SFX), .25f);
	TestEqual(TEXT("UI clamps to mute"), Second->GetVolume(Channel::UI), 0.f);
	TestEqual(TEXT("ambience"), Second->GetVolume(Channel::Ambience), .8f);
	Second->ResetVolumes();
	Second->SaveVolumes();
	First->LoadVolumes();
	for (auto Pair : First->Volumes) TestEqual(TEXT("reset persists"), Pair.Value, 1.f);
	FFileHelper::SaveStringToFile(TEXT("[Dungeon.Audio]\nSFX=invalid\nUI=2.5\nMusic=0\n"), *Path);
	Second->LoadVolumes();
	TestEqual(TEXT("malformed field uses default"), Second->GetVolume(Channel::SFX), 1.f);
	TestEqual(TEXT("high value clamps"), Second->GetVolume(Channel::UI), 1.f);
	TestEqual(TEXT("valid mute survives"), Second->GetVolume(Channel::Music), 0.f);
	TestEqual(TEXT("missing field resets"), Second->GetVolume(Channel::Master), 1.f);
	IFileManager::Get().Delete(*Path);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDungeonAudioAssetsTest, "Dungeon.Audio.Assets.SoundRouting",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FDungeonAudioAssetsTest::RunTest(const FString& Parameters)
{
	USoundClass* Master = LoadObject<USoundClass>(nullptr, TEXT("/Game/Audio/Mix/SC_Master.SC_Master"));
	if (!TestNotNull(TEXT("master sound class"), Master)) return false;
	TestEqual(TEXT("master has four channels"), Master->ChildClasses.Num(), 4);
	USoundMix* Mix = LoadObject<USoundMix>(nullptr, TEXT("/Game/Audio/Mix/SM_Dungeon.SM_Dungeon"));
	if (!TestNotNull(TEXT("player volume mix"), Mix)) return false;
	TestTrue(TEXT("mix remains active"), Mix->Duration < 0.f);
	auto Check = [this, Master](const FString& Folder, const FString& Name, bool bLoop)
	{
		const FString Path = FString::Printf(TEXT("/Game/Audio/%s/SW_%s.SW_%s"), *Folder, *Name, *Name);
		USoundWave* Wave = LoadObject<USoundWave>(nullptr, *Path);
		if (!TestNotNull(Path, Wave)) return;
		TestTrue(Name + TEXT(" has audio"), Wave->Duration > 0.f);
		TestEqual(Name + TEXT(" loops only in the background"), bool(Wave->bLooping), bLoop);
		USoundClass* Category = Wave->GetSoundClass();
		if (!TestNotNull(Name + TEXT(" routes to a class"), Category)) return;
		TestEqual(Name + TEXT(" category"), Category->GetName(), TEXT("SC_") + Folder);
		TestTrue(Name + TEXT(" follows Master"), Category->ParentClass == Master && Master->ChildClasses.Contains(Category));
	};
	Check(TEXT("Music"), TEXT("Battle"), true);
	Check(TEXT("Ambience"), TEXT("Dungeon"), true);
	const UEnum* Events = StaticEnum<EDungeonSound>();
	for (int32 Index = 0; Index < Events->NumEnums() - 1; ++Index)
	{
		const FString Name = Events->GetNameStringByIndex(Index);
		Check(Name.StartsWith(TEXT("UI")) ? TEXT("UI") : TEXT("SFX"), Name, false);
	}
	return true;
}
#endif
