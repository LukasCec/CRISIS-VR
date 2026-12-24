#include "CrisisLightDirector.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/SkyLightComponent.h"
#include "Components/SpotLightComponent.h"
#include "CrisisDanger.h"
#include "CrisisEarthquake.h"
#include "EngineUtils.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetMaterialLibrary.h"
#include "Materials/MaterialParameterCollection.h"

ACrisisLightDirector::ACrisisLightDirector()
{
	PrimaryActorTick.bCanEverTick = true;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
}

void ACrisisLightDirector::BeginPlay()
{
	Super::BeginPlay();
	for (TActorIterator<AActor> It(GetWorld()); It; ++It)
	{
		if (It->ActorHasTag(TEXT("BuildingLight")) || It->ActorHasTag(TEXT("MainPower")) || It->ActorHasTag(TEXT("EmergencyPower")) || It->ActorHasTag(TEXT("ToonLight")))
		{
			TArray<USpotLightComponent*> Found;
			It->GetComponents(Found);
			for (USpotLightComponent* L : Found)
			{
				L->SetCastShadows(false);
				Lamps.Add(L);
			}
		}
		if (!Sky)
		{
			Sky = It->FindComponentByClass<USkyLightComponent>();
		}
		if (ACrisisDangerSystem* D = Cast<ACrisisDangerSystem>(*It))
		{
			Danger = D;
		}
		else if (ACrisisEarthquakeController* Q = Cast<ACrisisEarthquakeController>(*It))
		{
			Quake = Q;
		}
	}
	SkyFull = Sky ? Sky->Intensity : 1.f;
	Shades = LoadObject<UMaterialParameterCollection>(nullptr, TEXT("/Game/Core/MPC_Toon.MPC_Toon"));
	Ambient = Shades ? UKismetMaterialLibrary::GetScalarParameterValue(this, Shades, TEXT("Ambient")) : 0.f;
}

void ACrisisLightDirector::Tick(float Dt)
{
	Super::Tick(Dt);
	const APlayerCameraManager* Cam = UGameplayStatics::GetPlayerCameraManager(this, 0);
	if (!Cam)
	{
		return;
	}
	const FVector Eye = Cam->GetCameraLocation(), Look = Cam->GetCameraRotation().Vector();
	if (Sky)
	{
		const bool bDark = (Quake && Quake->bPowerFailed) || (Danger && Danger->IsDark(Eye - FVector(0, 0, 40)));
		const float Next = FMath::FInterpConstantTo(SkyNow, bDark ? DarkAmbient : 1.f, Dt, 1.2f);
		if (Next != SkyNow)
		{
			SkyNow = Next;
			Sky->SetIntensity(SkyFull * SkyNow);
			if (Shades)
			{
				UKismetMaterialLibrary::SetScalarParameterValue(this, Shades, TEXT("Ambient"), Ambient * SkyNow);
			}
		}
	}
	Think -= Dt;
	if (Think > 0.f)
	{
		return;
	}
	Think = 0.2f;
	// in thick smoke nobody sees the shadows of a second lamp or of a far one
	bSmoky = Danger && Danger->HeadSmoke > (bSmoky ? 0.15f : 0.25f);
	const int32 Most = bSmoky ? FMath::Min(1, Casters) : Casters;
	const float Range = bSmoky ? Reach * 0.6f : Reach;
	TArray<TPair<float, USpotLightComponent*>, TInlineAllocator<32>> Near;
	for (USpotLightComponent* L : Lamps)
	{
		if (!L)
		{
			continue;
		}
		const FVector D = L->GetComponentLocation() - Eye;
		const bool bUsable = L->IsVisible() && L->Intensity > 1.f && D.Z > -20.f && D.Z < 420.f && D.Size2D() < Range;
		if (bUsable)
		{
			// the lamps in front of the eyes first; whoever casts a shadow now keeps it a little longer
			Near.Emplace(float(D.Size2D() - 0.3 * FVector::DotProduct(D, Look)) - (L->CastShadows ? 110.f : 0.f), L);
		}
		else if (L->CastShadows)
		{
			L->SetCastShadows(false);
		}
	}
	Near.Sort([](const TPair<float, USpotLightComponent*>& A, const TPair<float, USpotLightComponent*>& B) { return A.Key < B.Key; });
	CastingNow = FMath::Min(Most, Near.Num());
	for (int32 i = 0; i < Near.Num(); ++i)
	{
		const bool bCast = i < Most;
		if (bool(Near[i].Value->CastShadows) != bCast)
		{
			Near[i].Value->SetCastShadows(bCast);
		}
	}
}
