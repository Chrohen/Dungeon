#pragma once

#include "CoreMinimal.h"
#include "Engine/EngineTypes.h"

// Custom trace channels, must match [/Script/Engine.CollisionProfile] in Config/DefaultEngine.ini
#define ECC_Grid ECC_GameTraceChannel1
#define ECC_Unit ECC_GameTraceChannel2
#define ECC_Objective ECC_GameTraceChannel3
