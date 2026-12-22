#include "Audio/DungeonAudioSubsystem.h"

#include "Components/AudioComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/Paths.h"
#include "Sound/SoundClass.h"
#include "Sound/SoundMix.h"
#include "Sound/SoundWave.h"

DEFINE_LOG_CATEGORY_STATIC(LogDungeonAudio, Log, All);

namespace DungeonAudio
{
	const TCHAR* const Section = TEXT("Dungeon.Audio");
	constexpr EDungeonAudioChannel Channels[] = {
		EDungeonAudioChannel::Master, EDungeonAudioChannel::Music, EDungeonAudioChannel::SFX,
		EDungeonAudioChannel::UI, EDungeonAudioChannel::Ambience
	};

	UDungeonAudioSubsystem* Resolve(UWorld* World)
	{
		UGameInstance* Instance = World ? World->GetGameInstance() : nullptr;
		return Instance ? Instance->GetSubsystem<UDungeonAudioSubsystem>() : nullptr;
	}

	template <typename T>
	T* Load(const FString& Path)
	{
		const FString ShortName = FPaths::GetCleanFilename(Path);
		return LoadObject<T>(nullptr, *FString::Printf(TEXT("/Game/Audio/%s.%s"), *Path, *ShortName));
	}

	float Sanitize(float Value)
	{
		return FMath::IsFinite(Value) ? FMath::Clamp(Value, 0.f, 1.f) : 1.f;
	}
}

void UDungeonAudioSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	SettingsFile = FPaths::GeneratedConfigDir() / TEXT("DungeonAudio.ini");
	LoadVolumes();
	if (IsRunningDedicatedServer() || IsRunningCommandlet()) return;

	for (const auto Channel : DungeonAudio::Channels)
	{
		const FString Name = StaticEnum<EDungeonAudioChannel>()->GetNameStringByValue(static_cast<int64>(Channel));
		Classes.Add(Channel, DungeonAudio::Load<USoundClass>(TEXT("Mix/SC_") + Name));
	}
	Mix = DungeonAudio::Load<USoundMix>(TEXT("Mix/SM_Dungeon"));
	Music = DungeonAudio::Load<USoundWave>(TEXT("Music/SW_Battle"));
	Ambience = DungeonAudio::Load<USoundWave>(TEXT("Ambience/SW_Dungeon"));
	const UEnum* Sounds = StaticEnum<EDungeonSound>();
	for (int32 Index = 0; Index < Sounds->NumEnums() - 1; ++Index)
	{
		const FString Name = Sounds->GetNameStringByIndex(Index);
		const FString Folder = Name.StartsWith(TEXT("UI")) ? TEXT("UI/SW_") : TEXT("SFX/SW_");
		Clips.Add(static_cast<EDungeonSound>(Sounds->GetValueByIndex(Index)), DungeonAudio::Load<USoundWave>(Folder + Name));
	}
	FWorldDelegates::OnWorldCleanup.AddUObject(this, &UDungeonAudioSubsystem::ReleaseWorld);
}

void UDungeonAudioSubsystem::Deinitialize()
{
	SaveVolumes();
	FWorldDelegates::OnWorldCleanup.RemoveAll(this);
	if (UWorld* World = ActiveWorld.Get()) ReleaseWorld(World, true, true);
	Super::Deinitialize();
}

void UDungeonAudioSubsystem::LoadVolumes()
{
	FConfigFile Config;
	if (FPaths::FileExists(SettingsFile)) Config.Read(SettingsFile);
	for (const auto Channel : DungeonAudio::Channels)
	{
		const FString Name = StaticEnum<EDungeonAudioChannel>()->GetNameStringByValue(static_cast<int64>(Channel));
		float Value = 1.f;
		FString Raw;
		if (Config.GetString(DungeonAudio::Section, *Name, Raw) && !LexTryParseString(Value, *Raw)) Value = 1.f;
		Volumes.Add(Channel, DungeonAudio::Sanitize(Value));
	}
	bDirty = false;
}

void UDungeonAudioSubsystem::SaveVolumes()
{
	if (!bDirty || SettingsFile.IsEmpty()) return;
	FConfigFile Config;
	for (const auto Channel : DungeonAudio::Channels)
	{
		const FString Name = StaticEnum<EDungeonAudioChannel>()->GetNameStringByValue(static_cast<int64>(Channel));
		Config.SetFloat(DungeonAudio::Section, *Name, GetVolume(Channel));
	}
	if (Config.Write(SettingsFile, false))
	{
		bDirty = false;
	}
	else
	{
		UE_LOG(LogDungeonAudio, Warning, TEXT("Could not save volume settings to %s"), *SettingsFile);
	}
}

float UDungeonAudioSubsystem::GetVolume(EDungeonAudioChannel Channel) const
{
	const float* Value = Volumes.Find(Channel);
	return Value ? *Value : 1.f;
}

void UDungeonAudioSubsystem::SetVolume(EDungeonAudioChannel Channel, float Value)
{
	float* Previous = Volumes.Find(Channel);
	const float NewValue = DungeonAudio::Sanitize(Value);
	if (!Previous || *Previous == NewValue) return;
	*Previous = NewValue;
	bDirty = true;
	ApplyMix(GetGameInstance()->GetWorld());
}

void UDungeonAudioSubsystem::ResetVolumes()
{
	for (auto& Pair : Volumes) Pair.Value = 1.f;
	bDirty = true;
	ApplyMix(GetGameInstance()->GetWorld());
}

void UDungeonAudioSubsystem::ApplyMix(UWorld* World)
{
	if (!World || !Mix || !World->bAllowAudioPlayback) return;
	const bool bFirstUse = ActiveWorld.Get() != World;
	if (bFirstUse)
	{
		if (UWorld* Old = ActiveWorld.Get()) ReleaseWorld(Old, false, false);
		ActiveWorld = World;
	}
	for (const auto& Pair : Classes)
	{
		if (!Pair.Value) continue;
		// SC_Master owns the other four classes. Its override propagates exactly once.
		UGameplayStatics::SetSoundMixClassOverride(World, Mix, Pair.Value, GetVolume(Pair.Key),
			1.f, bFirstUse ? 0.f : 0.04f, Pair.Key == EDungeonAudioChannel::Master);
	}
	if (bFirstUse) UGameplayStatics::PushSoundMixModifier(World, Mix);
}

void UDungeonAudioSubsystem::ReleaseWorld(UWorld* World, bool, bool)
{
	if (!World || ActiveWorld.Get() != World) return;
	if (IsValid(MusicLoop)) MusicLoop->Stop();
	if (IsValid(AmbienceLoop)) AmbienceLoop->Stop();
	MusicLoop = nullptr;
	AmbienceLoop = nullptr;
	LastPlayed.Reset();
	CurrentScene = EDungeonAudioScene::Silent;
	if (Mix) UGameplayStatics::PopSoundMixModifier(World, Mix);
	ActiveWorld.Reset();
}

void UDungeonAudioSubsystem::Play(const UObject* Context, EDungeonSound Sound)
{
	UWorld* World = Context ? Context->GetWorld() : nullptr;
	if (auto* Audio = DungeonAudio::Resolve(World)) Audio->PlayClip(World, Sound);
}

void UDungeonAudioSubsystem::PlayClip(UWorld* World, EDungeonSound Sound)
{
	USoundWave* Clip = Clips.FindRef(Sound);
	if (!Clip || !World->bAllowAudioPlayback || World->bIsTearingDown) return;
	if (ActiveWorld.Get() != World) ApplyMix(World);
	const double Now = World->GetRealTimeSeconds();
	const bool bUI = Sound >= EDungeonSound::UISelect;
	// Several enemies can hit the same tile in one simulation step.
	const double Gap = bUI ? 0.06 : (Clip->Duration > 1.f ? 0.32 : 0.09);
	const double* Previous = LastPlayed.Find(Sound);
	if (Previous && Now >= *Previous && Now - *Previous < Gap) return;
	LastPlayed.Add(Sound, Now);
	UGameplayStatics::PlaySound2D(World, Clip, bUI ? 0.75f : 0.63f, 1.f, 0.f, nullptr, nullptr, bUI);
	UE_LOG(LogDungeonAudio, Verbose, TEXT("Play %s"), *Clip->GetName());
}

void UDungeonAudioSubsystem::SetScene(const UObject* Context, EDungeonAudioScene Scene)
{
	UWorld* World = Context ? Context->GetWorld() : nullptr;
	if (auto* Audio = DungeonAudio::Resolve(World)) Audio->ChangeScene(World, Scene);
}

void UDungeonAudioSubsystem::ChangeScene(UWorld* World, EDungeonAudioScene Scene)
{
	if (!World->bAllowAudioPlayback || World->bIsTearingDown) return;
	if (Scene == EDungeonAudioScene::Silent && ActiveWorld.Get() != World) return;
	if (ActiveWorld.Get() != World) ApplyMix(World);
	if (Scene == CurrentScene) return;
	CurrentScene = Scene;
	const float AmbientLevel = Scene == EDungeonAudioScene::Silent ? 0.f :
		Scene == EDungeonAudioScene::Preparation ? 0.55f : 0.28f;
	UpdateLoop(World, AmbienceLoop, Ambience, AmbientLevel);
	UpdateLoop(World, MusicLoop, Music, Scene == EDungeonAudioScene::Battle ? 0.40f : 0.f);
	UE_LOG(LogDungeonAudio, Verbose, TEXT("Scene %s"), *StaticEnum<EDungeonAudioScene>()->GetNameStringByValue(static_cast<int64>(Scene)));
}

void UDungeonAudioSubsystem::UpdateLoop(UWorld* World, TObjectPtr<UAudioComponent>& Component, USoundWave* Wave, float Target)
{
	if (Target <= 0.f)
	{
		if (IsValid(Component)) Component->FadeOut(0.6f, 0.f);
		Component = nullptr;
		return;
	}
	if (IsValid(Component) && Component->IsPlaying())
	{
		Component->AdjustVolume(0.6f, Target);
		return;
	}
	Component = UGameplayStatics::CreateSound2D(World, Wave);
	if (Component)
	{
		Component->bIsUISound = false;
		Component->FadeIn(0.8f, Target);
	}
}
