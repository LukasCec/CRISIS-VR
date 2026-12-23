#include "CrisisAmbience.h"

#include "Components/AudioComponent.h"
#include "CrisisDanger.h"
#include "CrisisEarthquake.h"
#include "EngineUtils.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundBase.h"

ACrisisAmbience::ACrisisAmbience()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickInterval = 0.25f;
	Audio = CreateDefaultSubobject<UAudioComponent>(TEXT("Audio"));
	SetRootComponent(Audio);
	Audio->bAutoActivate = false;
	Audio->bOverrideAttenuation = true;
}

void ACrisisAmbience::BeginPlay()
{
	Super::BeginPlay();
	FSoundAttenuationSettings& A = Audio->AttenuationOverrides;
	A.AttenuationShapeExtents = FVector(InnerRadius, 0, 0);
	A.FalloffDistance = Falloff;
	A.DistanceAlgorithm = EAttenuationDistanceModel::NaturalSound;
	A.dBAttenuationAtMax = -45.f;
	A.bEnableOcclusion = bOccluded;
	A.OcclusionLowPassFilterFrequency = 900.f;
	A.OcclusionVolumeAttenuation = 0.45f;
	A.OcclusionInterpolationTime = 0.4f;
	for (TActorIterator<AActor> It(GetWorld()); It; ++It)
	{
		if (ACrisisDangerSystem* D = Cast<ACrisisDangerSystem>(*It))
		{
			Danger = D;
		}
		else if (ACrisisEarthquakeController* Q = Cast<ACrisisEarthquakeController>(*It))
		{
			Quake = Q;
		}
	}
	Wait = EveryMax > 0.f ? FMath::FRandRange(2.f, EveryMax) : 0.f;
}

void ACrisisAmbience::Tick(float Dt)
{
	Super::Tick(Dt);
	const bool bAlarm = Danger && Danger->bAlarmOn;
	const bool bPeril = Quake ? Quake->Phase != ECrisisQuakePhase::Calm : Danger && Danger->HasStarted();
	bOn = Time == ECrisisAmbienceTime::Always || (Time == ECrisisAmbienceTime::Before && !bPeril) || (Time == ECrisisAmbienceTime::After && bPeril) || (Time == ECrisisAmbienceTime::Alarm && bAlarm);
	if (bMains && ((Quake && (Quake->bPowerFailed || Quake->bPowerIsolated)) || (Danger && Danger->IsDark(GetActorLocation()))))
	{
		bOn = false;
	}
	if (!bOn)
	{
		if (Audio->IsPlaying())
		{
			Audio->FadeOut(bMains ? 0.25f : 1.2f, 0.f);      // electricity stops at once, people fall silent
		}
		return;
	}
	if (EveryMax <= 0.f)
	{
		if (!Audio->IsPlaying() && Sound)
		{
			Audio->SetSound(Sound);
			Audio->FadeIn(0.8f, Volume, FMath::FRandRange(0.f, 4.f));
			++Played;
		}
		return;
	}
	Wait -= Dt;
	if (Wait > 0.f || Audio->IsPlaying())
	{
		return;
	}
	Wait = FMath::FRandRange(EveryMin, EveryMax);
	if (Sound)
	{
		Audio->SetSound(Sound);
		Audio->SetVolumeMultiplier(Volume);
		Audio->Play();
		++Played;
	}
}
