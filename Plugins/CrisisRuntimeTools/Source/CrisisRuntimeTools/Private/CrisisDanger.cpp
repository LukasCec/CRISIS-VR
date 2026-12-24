#include "CrisisDanger.h"

#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/AudioComponent.h"
#include "CrisisDoorHandleComponent.h"
#include "CrisisFireFX.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundBase.h"
#include "TimerManager.h"
#include "HAL/IConsoleManager.h"
#include "UObject/StructOnScope.h"
#include "UObject/UnrealType.h"

/** Measuring aid: which smoke layers run. 1 ceiling, 2 dense, 4 corridor haze. */
static TAutoConsoleVariable<int32> CVarSmokeLayers(TEXT("crisis.SmokeLayers"), 7, TEXT("Smoke layers driven by the simulation: 1 ceiling, 2 dense, 4 corridor haze"));

namespace
{
	bool ReadBool(const UObject* Object, const TCHAR* Name)
	{
		const FBoolProperty* P = Object ? FindFProperty<FBoolProperty>(Object->GetClass(), Name) : nullptr;
		return P && P->GetPropertyValue_InContainer(Object);
	}

	bool ZoneContains(const AActor* Zone, const FVector& Point)
	{
		const FStructProperty* P = FindFProperty<FStructProperty>(Zone->GetClass(), TEXT("ZoneExtent"));
		if (!P || P->Struct != TBaseStructure<FVector>::Get())
		{
			return false;
		}
		const FVector E = *P->ContainerPtrToValuePtr<FVector>(Zone);
		const FVector L = Zone->GetActorTransform().InverseTransformPosition(Point).GetAbs();
		return L.X <= E.X && L.Y <= E.Y && L.Z <= E.Z;
	}

	/** Cubic metres of smoke per second. */
	float SmokeOf(ECrisisFireSize Size)
	{
		switch (Size)
		{
		case ECrisisFireSize::Small: return 0.35f;
		case ECrisisFireSize::Medium: return 0.9f;
		case ECrisisFireSize::Large: return 1.8f;
		default: return 2.6f;
		}
	}

	float VolumeOf(const FCrisisSpace& S)
	{
		const FVector D = (S.Max - S.Min) / 100.0;
		return FMath::Max(8.f, float(D.X * D.Y * D.Z));
	}
}

ACrisisDangerSystem::ACrisisDangerSystem()
{
	PrimaryActorTick.bCanEverTick = true;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
}

void ACrisisDangerSystem::BeginPlay()
{
	Super::BeginPlay();
	for (TActorIterator<AActor> It(GetWorld()); It; ++It)
	{
		const FString Name = It->GetClass()->GetName();
		if (It->ActorHasTag(TEXT("FX_Base")))
		{
			Haze.Add(*It);
			continue;
		}
		if (ACrisisFireSource* F = Cast<ACrisisFireSource>(*It))
		{
			if (!F->bSparks)
			{
				Fires.Add(F);
			}
		}
		else if (Name == TEXT("BP_SmokeHazard_C"))
		{
			SmokeZones.Add(*It);
		}
		else if (Name == TEXT("BP_FireAlarmButton_C") || Name == TEXT("BP_QuakeAlarmPoint_C"))
		{
			Alarms.Add(*It);
		}
	}
	BeginFlow();
}

void ACrisisDangerSystem::EndPlay(const EEndPlayReason::Type Reason)
{
	GetWorldTimerManager().ClearTimer(CollapseTimer);
	Super::EndPlay(Reason);
}

bool ACrisisDangerSystem::IsRunning() const
{
	return Manager && ReadBool(Manager, TEXT("bScenarioRunning"));
}

FVector ACrisisDangerSystem::HeadPoint() const
{
	return Camera ? Camera->GetComponentLocation() : FVector(0, 0, -100000);
}

int32 ACrisisDangerSystem::FindSpace(FVector Point) const
{
	for (int32 i = 0; i < Spaces.Num(); ++i)
	{
		const FCrisisSpace& S = Spaces[i];
		if (Point.X >= S.Min.X && Point.X < S.Max.X && Point.Y >= S.Min.Y && Point.Y < S.Max.Y && Point.Z >= S.Min.Z && Point.Z < S.Max.Z)
		{
			return i;
		}
	}
	return INDEX_NONE;
}

float ACrisisDangerSystem::GetSmokeLayerZ(int32 Index) const
{
	if (!Spaces.IsValidIndex(Index))
	{
		return 1.e6f;
	}
	const FCrisisSpace& S = Spaces[Index];
	return FMath::Lerp(float(S.Max.Z), float(S.Min.Z) + 50.f, FMath::Clamp(S.Smoke, 0.f, 1.f));
}

float ACrisisDangerSystem::GetSmokeAt(FVector Point) const
{
	const int32 I = FindSpace(Point);
	float Result = 0.f;
	if (I != INDEX_NONE)
	{
		// thin air below the layer, full concentration above it, soft 30 cm transition
		const float Above = FMath::Clamp((float(Point.Z) - GetSmokeLayerZ(I) + 15.f) / 30.f, 0.f, 1.f);
		Result = FMath::Lerp(Spaces[I].Smoke * 0.1f, FMath::Clamp(0.35f + Spaces[I].Smoke * 0.75f, 0.f, 1.f), Above);
	}
	for (const TWeakObjectPtr<AActor>& Zone : SmokeZones)
	{
		if (Zone.IsValid() && ReadBool(Zone.Get(), TEXT("bIsActive")) && ZoneContains(Zone.Get(), Point))
		{
			const float Floor = I != INDEX_NONE ? float(Spaces[I].Min.Z) : float(Zone->GetActorLocation().Z) - 170.f;
			Result = FMath::Max(Result, Point.Z - Floor > 115.f ? 0.6f : 0.15f);
		}
	}
	return Result;
}

float ACrisisDangerSystem::DoorOpenness(const AActor* Door) const
{
	if (!Door || BlownDoors.Contains(Door))
	{
		return 1.f;
	}
	if (const UCrisisDoorHandleComponent* Handle = Door->FindComponentByClass<UCrisisDoorHandleComponent>())
	{
		return FMath::Clamp(FMath::Abs(Handle->GetDoorAngle()) / 60.f, 0.f, 1.f);
	}
	return ReadBool(Door, TEXT("bIsOpen")) ? 1.f : 0.f;
}

void ACrisisDangerSystem::StepSpread(float Dt)
{
	TArray<float> Change;
	Change.SetNumZeroed(Spaces.Num());
	TArray<bool> Burning;
	Burning.SetNumZeroed(Spaces.Num());
	CriticalTime.SetNumZeroed(Spaces.Num());
	FlashedOver.SetNumZeroed(Spaces.Num());
	for (const TWeakObjectPtr<ACrisisFireSource>& F : Fires)
	{
		if (!F.IsValid() || !F->IsFireActive())
		{
			continue;
		}
		const int32 I = FindSpace(F->GetActorLocation() + FVector(0, 0, 30));
		if (I != INDEX_NONE)
		{
			Change[I] += SmokeOf(F->Size) * F->VisualFireStrength * SmokeRate * (FlashedOver[I] ? FlashoverSmoke : 1.f) * Dt;
			Burning[I] = true;
		}
	}
	for (const FCrisisSpaceLink& L : Links)
	{
		if (!Spaces.IsValidIndex(L.A))
		{
			continue;
		}
		const float Open = L.Area * FMath::Lerp(L.Door && SealedDoors.Contains(L.Door) ? ClosedLeak * 0.15f : ClosedLeak, 1.f, DoorOpenness(L.Door));
		const FCrisisSpace& A = Spaces[L.A];
		if (!Spaces.IsValidIndex(L.B))
		{
			Change[L.A] -= FMath::Min(A.Smoke * Open * 0.7f * Dt, A.Smoke * VolumeOf(A) * 0.2f);
			continue;
		}
		const FCrisisSpace& B = Spaces[L.B];
		const float Diff = A.Smoke - B.Smoke;
		// the layer has to reach the lintel before much smoke passes through a door
		const float Source = FMath::Max(A.Smoke, B.Smoke);
		const float Lintel = L.Door ? FMath::Clamp(Source / 0.35f, 0.15f, 1.f) : 1.f;
		float Flow = Diff * Open * (L.Door ? 2.2f : 0.9f) * Lintel * Dt;     // hot gas is pushed through a door faster than it drifts along a corridor
		if (L.bVertical)
		{
			Flow *= Diff > 0.f ? 1.8f : 0.12f;
		}
		const float Limit = FMath::Abs(Diff) * FMath::Min(VolumeOf(A), VolumeOf(B)) * 0.12f;
		Flow = FMath::Clamp(Flow, -Limit, Limit);
		Change[L.A] -= Flow;
		Change[L.B] += Flow;
	}
	for (int32 i = 0; i < Spaces.Num(); ++i)
	{
		FCrisisSpace& S = Spaces[i];
		S.Smoke = FMath::Clamp(S.Smoke + Change[i] / VolumeOf(S), 0.f, 1.f);
		S.Heat = FMath::FInterpTo(S.Heat, Burning[i] ? 1.f : S.Smoke * 0.35f, Dt, Burning[i] ? 0.05f : 0.02f);
		CriticalTime[i] = Burning[i] && S.Heat > 0.9f ? CriticalTime[i] + Dt : 0.f;
		if (FlashoverSeconds > 0.f && !FlashedOver[i] && CriticalTime[i] > FlashoverSeconds)
		{
			Flashover(i);
		}
	}
}

void ACrisisDangerSystem::Flashover(int32 Index)
{
	const FString Name = Spaces[Index].Name.ToString();
	if (Name.Contains(TEXT("CORRIDOR")) || Name.Contains(TEXT("CROSS")) || Name.Contains(TEXT("STAIR")) || Name.Contains(TEXT("LOBBY")))
	{
		return;     // open spaces do not build up pressure
	}
	FlashedOver[Index] = true;
	const FCrisisSpaceLink* Best = nullptr;
	for (const FCrisisSpaceLink& L : Links)
	{
		if ((L.A == Index || L.B == Index) && L.B >= 0 && !L.bVertical && L.Door && (!Best || L.Area > Best->Area))
		{
			Best = &L;
		}
	}
	if (!Best || DoorOpenness(Best->Door) > 0.5f)
	{
		return;
	}
	if (bSimulating)
	{
		BlownDoors.Add(Best->Door);     // the leaf does not move here; in the game its real angle counts, so it can be closed again
		return;
	}
	const FVector At = Best->Door->GetActorLocation() + FVector(0, 0, 110);
	if (UCrisisDoorHandleComponent* Handle = Best->Door->FindComponentByClass<UCrisisDoorHandleComponent>())
	{
		Handle->BlowOpen();
	}
	if (BlastSound)
	{
		UGameplayStatics::PlaySoundAtLocation(this, BlastSound, At, FRotator::ZeroRotator, SensoryIntensity, 1.f, 0.f, WorldAttenuation);
	}
	Report(TEXT("DoorBurnedThrough"));
	if (FVector::Dist(At, HeadPoint()) < 170.f)
	{
		Hurt(0.3f);     // stood right at the hot door
	}
}

void ACrisisDangerSystem::ResetSpread()
{
	for (FCrisisSpace& S : Spaces)
	{
		S.Smoke = 0.f;
		S.Heat = 0.f;
	}
	CriticalTime.Reset();
	FlashedOver.Reset();
	BlownDoors.Reset();
}

void ACrisisDangerSystem::Simulate(float Seconds)
{
	TGuardValue<bool> Guard(bSimulating, true);
	for (float T = 0.f; T < FMath::Min(Seconds, 1200.f); T += 0.25f)
	{
		StepSpread(0.25f);
	}
}

void ACrisisDangerSystem::Report(FName EventId)
{
	UFunction* F = IsRunning() ? Manager->FindFunction(TEXT("ReportInteractionEvent")) : nullptr;
	if (!F)
	{
		return;
	}
	FStructOnScope Args(F);
	for (TFieldIterator<FProperty> P(F); P; ++P)
	{
		if (!P->HasAnyPropertyFlags(CPF_Parm))
		{
			continue;
		}
		if (const FNameProperty* N = CastField<FNameProperty>(*P))
		{
			N->SetPropertyValue_InContainer(Args.GetStructMemory(), EventId);
		}
		else if (const FObjectPropertyBase* O = CastField<FObjectPropertyBase>(*P))
		{
			O->SetObjectPropertyValue_InContainer(Args.GetStructMemory(), P->GetName() == TEXT("SourceActor") ? static_cast<AActor*>(this) : UGameplayStatics::GetPlayerPawn(this, 0));
		}
	}
	Manager->ProcessEvent(F, Args.GetStructMemory());
}

void ACrisisDangerSystem::Hurt(float Amount)
{
	if (IsRunning() && !bCollapsed)
	{
		Exposure = FMath::Clamp(Exposure + Amount, 0.f, 1.f);
		CoughClock = FMath::Max(CoughClock, 3.f);
		if (Exposure >= 1.f)
		{
			Collapse();
		}
	}
}

UAudioComponent* ACrisisDangerSystem::Loop2D(TObjectPtr<UAudioComponent>& Slot, USoundBase* Sound, float Volume)
{
	Volume *= SensoryIntensity;
	if (!Slot && Sound && Volume > 0.02f)
	{
		Slot = UGameplayStatics::SpawnSound2D(this, Sound, 0.01f, 1.f, 0.f, nullptr, false, false);
	}
	if (Slot)
	{
		if (Volume > 0.02f && !Slot->IsPlaying())
		{
			Slot->Play();
		}
		Slot->SetVolumeMultiplier(FMath::Max(Volume, 0.001f));
		if (Volume <= 0.02f && Slot->IsPlaying())
		{
			Slot->Stop();
		}
	}
	return Slot;
}

void ACrisisDangerSystem::WearHood(float Seconds)
{
	HoodLeft = Seconds;
	Report(TEXT("EscapeHoodUsed"));
	ShowNotice(FString::Printf(TEXT("HOOD ON: ABOUT %d SECONDS OF CLEAN AIR"), FMath::RoundToInt(Seconds)), 4.f);
}

void ACrisisDangerSystem::SealDoor(const AActor* Door, bool bSealed)
{
	if (bSealed)
	{
		SealedDoors.Add(Door);
	}
	else
	{
		SealedDoors.Remove(Door);
	}
}

void ACrisisDangerSystem::UpdateBody(float Dt)
{
	HeadSmoke = GetSmokeAt(HeadPoint());
	UpdateSmokeView(Dt);
	float Gain = HeadSmoke > 0.08f ? FMath::Pow(HeadSmoke, 1.3f) / FMath::Max(5.f, SecondsToCollapse) : -1.f / FMath::Max(5.f, SecondsToRecover);
	if (HoodLeft > 0.f)
	{
		Gain = FMath::Min(Gain, 0.f);      // filtered air: the view stays bad, the lungs do not
		HoodLeft -= Dt;
		if (HoodLeft <= 0.f)
		{
			ShowNotice(TEXT("THE HOOD NO LONGER PROTECTS YOU"), 4.f);
		}
	}
	for (const TWeakObjectPtr<ACrisisFireSource>& F : Fires)
	{
		if (F.IsValid() && F->IsFireActive() && F->VisualFireStrength > 0.25f)
		{
			const float Reach = F->Size == ECrisisFireSize::Small ? 70.f : F->Size == ECrisisFireSize::Medium ? 110.f : 160.f;
			const FVector D = HeadPoint() - F->GetActorLocation();
			if (D.Size2D() < Reach && FMath::Abs(D.Z) < 250.f)
			{
				Gain = FMath::Max(Gain, 0.f) + 1.f / 14.f;
			}
		}
	}
	Exposure = FMath::Clamp(Exposure + Gain * Dt, 0.f, 1.f);

	const float X = Exposure;
	Loop2D(Breath, BreathSound, FMath::GetMappedRangeValueClamped(FVector2f(0.08f, 0.5f), FVector2f(0.f, 0.85f), X));
	Loop2D(Heart, HeartSound, FMath::GetMappedRangeValueClamped(FVector2f(0.35f, 0.8f), FVector2f(0.f, 1.f), X));
	Loop2D(Ringing, RingingSound, FMath::GetMappedRangeValueClamped(FVector2f(0.65f, 1.f), FVector2f(0.f, 0.5f), X));

	CoughClock -= Dt * (HeadSmoke > 0.25f ? 1.6f : 1.f);
	if (CoughClock <= 0.f)
	{
		CoughClock = FMath::FRandRange(5.f, 9.f) * FMath::Lerp(1.6f, 0.55f, X);
		if (X > 0.1f && HeadSmoke > 0.08f && CoughSound)
		{
			UGameplayStatics::PlaySound2D(this, CoughSound, FMath::Lerp(0.35f, 1.f, X) * SensoryIntensity, FMath::FRandRange(0.93f, 1.06f));
		}
	}

	if (X > 0.35f)
	{
		PulseClock += Dt;
		const float Period = FMath::Lerp(0.95f, 0.5f, X);
		if (PulseClock > Period)
		{
			PulseClock = 0.f;
		}
		if (APlayerController* PC = UGameplayStatics::GetPlayerController(this, 0))
		{
			const float A = PulseClock < 0.1f ? 0.55f * X * SensoryIntensity : 0.f;
			PC->SetHapticsByValue(0.2f, A, EControllerHand::Left);
			PC->SetHapticsByValue(0.2f, A, EControllerHand::Right);
		}
	}

	if (Camera && (X > 0.3f || bVisionTouched))
	{
		// darkening edges and fading colours; the camera itself is never shaken
		const float V = FMath::Clamp((X - 0.3f) / 0.7f, 0.f, 1.f) * SensoryIntensity;
		FPostProcessSettings& PP = Camera->PostProcessSettings;
		bVisionTouched = V > 0.f;
		PP.bOverride_VignetteIntensity = bVisionTouched;
		PP.VignetteIntensity = 0.4f + V * 2.2f;
		PP.bOverride_ColorSaturation = bVisionTouched;
		PP.ColorSaturation = FVector4(1.0 - 0.75 * V, 1.0 - 0.75 * V, 1.0 - 0.75 * V, 1.0);
	}

	if (X >= 0.7f && !bSevereReported)
	{
		bSevereReported = true;
		Report(TEXT("SevereExposure"));
	}
	if (X >= 1.f)
	{
		Collapse();
	}
}

void ACrisisDangerSystem::Collapse()
{
	if (bCollapsed)
	{
		return;
	}
	bCollapsed = true;
	if (APlayerController* PC = UGameplayStatics::GetPlayerController(this, 0))
	{
		if (PC->PlayerCameraManager)
		{
			PC->PlayerCameraManager->StartCameraFade(0.f, 1.f, 3.f, FLinearColor::Black, false, true);
		}
		PC->SetHapticsByValue(0.f, 0.f, EControllerHand::Left);
		PC->SetHapticsByValue(0.f, 0.f, EControllerHand::Right);
	}
	GetWorldTimerManager().SetTimer(CollapseTimer, this, &ACrisisDangerSystem::FinishCollapse, 4.f, false);
}

void ACrisisDangerSystem::FinishCollapse()
{
	Report(TEXT("PlayerCollapsed"));
	for (TObjectPtr<UAudioComponent>* Slot : {&Breath, &Heart, &Ringing})
	{
		if (*Slot)
		{
			(*Slot)->FadeOut(1.5f, 0.f);
		}
	}
	FinishScenario(false);
	if (Camera)
	{
		Camera->PostProcessSettings.bOverride_VignetteIntensity = false;
		Camera->PostProcessSettings.bOverride_ColorSaturation = false;
	}
	// the result panel has to be readable, so the picture comes back
	if (APlayerController* PC = UGameplayStatics::GetPlayerController(this, 0))
	{
		if (PC->PlayerCameraManager)
		{
			PC->PlayerCameraManager->StartCameraFade(1.f, 0.f, 2.5f, FLinearColor::Black, false, false);
		}
	}
}

void ACrisisDangerSystem::UpdateDoorHeat()
{
	APawn* Pawn = UGameplayStatics::GetPlayerPawn(this, 0);
	APlayerController* PC = UGameplayStatics::GetPlayerController(this, 0);
	if (!Pawn || !PC || Exposure > 0.35f)
	{
		return;
	}
	const int32 Here = FindSpace(HeadPoint());
	TArray<USceneComponent*> Parts;
	Pawn->GetComponents(Parts);
	for (const FCrisisSpaceLink& L : Links)
	{
		if (!L.Door || !Spaces.IsValidIndex(L.A) || !Spaces.IsValidIndex(L.B) || (L.A != Here && L.B != Here) || DoorOpenness(L.Door) > 0.15f)
		{
			continue;
		}
		const float Heat = Spaces[L.A == Here ? L.B : L.A].Heat;
		if (Heat < 0.3f || FVector::Dist2D(L.Door->GetActorLocation(), HeadPoint()) > 220.f)
		{
			continue;
		}
		const FBox Leaf = L.Door->GetComponentsBoundingBox(true).ExpandBy(10.f);
		for (const USceneComponent* C : Parts)
		{
			const FString Name = C->GetName();
			const bool bLeft = Name == TEXT("MotionControllerLeftGrip");
			if ((bLeft || Name == TEXT("MotionControllerRightGrip")) && Leaf.IsInsideOrOn(C->GetComponentLocation()))
			{
				PC->SetHapticsByValue(0.9f, 0.7f * Heat * SensoryIntensity, bLeft ? EControllerHand::Left : EControllerHand::Right);
				if (!bDoorHeatReported)
				{
					bDoorHeatReported = true;
					Report(TEXT("DoorHeatChecked"));
				}
			}
		}
	}
}

void ACrisisDangerSystem::UpdateSmokeView(float Dt)
{
	// fog follows the smoke at the head: no overdraw, and crouching under the layer really opens the view
	ViewSmoke = FMath::FInterpTo(ViewSmoke, HeadSmoke > 0.08f ? HeadSmoke : 0.f, Dt, 3.f);
	if (!ViewFog)
	{
		if (ViewSmoke < 0.02f)
		{
			return;
		}
		ViewFog = NewObject<UExponentialHeightFogComponent>(this);
		ViewFog->SetupAttachment(GetRootComponent());
		ViewFog->RegisterComponent();
		ViewFog->SetFogHeightFalloff(0.001f);
		ViewFog->SetStartDistance(0.f);
		ViewFog->SetFogMaxOpacity(0.97f);
	}
	const bool bOn = ViewSmoke > 0.02f;
	if (ViewFog->IsVisible() != bOn)
	{
		ViewFog->SetVisibility(bOn);
	}
	if (bOn)
	{
		// half of the light is lost at SmokeViewDistance when the smoke is full
		ViewFog->SetFogDensity(1000.f / FMath::Max(50.f, SmokeViewDistance) * FMath::Pow(ViewSmoke, 1.5f));
		ViewFog->SetFogInscatteringColor(SmokeViewColor);
	}
}

void ACrisisDangerSystem::UpdateSmokeEffects()
{
	const FVector Head = HeadPoint();
	TArray<TPair<double, int32>> Near;
	for (int32 i = 0; i < Spaces.Num(); ++i)
	{
		const FCrisisSpace& S = Spaces[i];
		if (S.Smoke < 0.06f || Head.Z < S.Min.Z - 60.f || Head.Z > S.Max.Z + 60.f)
		{
			continue;
		}
		const double D = FMath::Sqrt(FBox(S.Min, S.Max).ComputeSquaredDistanceToPoint(Head));
		if (D < 2600.0)
		{
			Near.Emplace(D, i);
		}
	}
	Near.Sort([](const TPair<double, int32>& L, const TPair<double, int32>& R) { return L.Key < R.Key; });
	if (Near.Num() > MaxSmokeEffects)
	{
		Near.SetNum(MaxSmokeEffects);
	}
	auto Place = [this](TMap<int32, TObjectPtr<UNiagaraComponent>>& Pool, UNiagaraSystem* System, int32 Index, float Z, bool bOn)
	{
		TObjectPtr<UNiagaraComponent>* Found = Pool.Find(Index);
		if (!bOn || !System)
		{
			if (Found && *Found && (*Found)->IsActive())
			{
				(*Found)->Deactivate();
			}
			return;
		}
		const FCrisisSpace& S = Spaces[Index];
		const FVector Size = S.Max - S.Min;
		// particles are up to 2 m wide: keep the emitter away from the walls so smoke never shows on the other side
		const bool bAlongX = Size.X >= Size.Y;
		const float Long = FMath::Max(60.f, float(bAlongX ? Size.X : Size.Y) - 260.f), Wide = FMath::Max(40.f, float(bAlongX ? Size.Y : Size.X) - 260.f);
		const FVector Loc((S.Min.X + S.Max.X) * 0.5, (S.Min.Y + S.Max.Y) * 0.5, Z);
		const FVector Scale(Long / 600.f, Wide / 260.f, 1.f);
		if (!Found || !*Found)
		{
			UNiagaraComponent* C = UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, System, Loc, FRotator(0, bAlongX ? 0 : 90, 0), Scale, false, true);
			Pool.Add(Index, C);
			return;
		}
		(*Found)->SetWorldLocation(Loc);
		if (!(*Found)->IsActive())
		{
			(*Found)->Activate();
		}
	};
	for (const TWeakObjectPtr<AActor>& A : Haze)
	{
		UNiagaraComponent* C = A.IsValid() ? A->FindComponentByClass<UNiagaraComponent>() : nullptr;
		if (!C)
		{
			continue;
		}
		const FVector At = A->GetActorLocation() + FVector(0, 0, 60);
		const int32 Space = FindSpace(At);
		const bool bOn = (CVarSmokeLayers.GetValueOnGameThread() & 4) && Spaces.IsValidIndex(Space) && Spaces[Space].Smoke > (C->IsActive() ? 0.09f : 0.13f)
			&& FMath::Abs(At.Z - Head.Z) < 300.f && FVector::Dist2D(At, Head) < 2000.f;
		if (bOn != C->IsActive())
		{
			bOn ? C->Activate() : C->Deactivate();
		}
	}
	TSet<int32> Wanted;
	for (const TPair<double, int32>& N : Near)
	{
		Wanted.Add(N.Value);
		const FCrisisSpace& S = Spaces[N.Value];
		Place(CeilingFX, CeilingSmoke, N.Value, FMath::Min(float(S.Max.Z) - 60.f, GetSmokeLayerZ(N.Value) + 70.f), (CVarSmokeLayers.GetValueOnGameThread() & 1) != 0);
		Place(DenseFX, DenseSmoke, N.Value, S.Min.Z, S.Smoke > 0.6f && (CVarSmokeLayers.GetValueOnGameThread() & 2));
	}
	for (int32 i = 0; i < Spaces.Num(); ++i)
	{
		if (!Wanted.Contains(i))
		{
			Place(CeilingFX, CeilingSmoke, i, 0.f, false);
			Place(DenseFX, DenseSmoke, i, 0.f, false);
		}
	}
}

void ACrisisDangerSystem::UpdateWorldSound(float Dt)
{
	const FVector Head = HeadPoint();
	auto Drive = [this, &Head](AActor* Source, USoundBase* Sound, float Volume, bool bOn)
	{
		TObjectPtr<UAudioComponent>* Found = WorldLoops.Find(Source);
		if (bOn && Sound && !Found)
		{
			WorldLoops.Add(Source, UGameplayStatics::SpawnSoundAtLocation(this, Sound, Source->GetActorLocation() + FVector(0, 0, 60), FRotator::ZeroRotator, Volume, 1.f, FMath::FRandRange(0.f, 2.f), WorldAttenuation, nullptr, false));
		}
		else if (Found && *Found)
		{
			if (bOn && !(*Found)->IsPlaying())
			{
				(*Found)->Play();
			}
			else if (!bOn && (*Found)->IsPlaying())
			{
				(*Found)->FadeOut(1.f, 0.f);
			}
			(*Found)->SetVolumeMultiplier(Volume);
		}
	};
	const bool bRun = IsRunning() && !bCalm;
	TArray<TPair<double, ACrisisFireSource*>> Burning;
	for (const TWeakObjectPtr<ACrisisFireSource>& F : Fires)
	{
		if (F.IsValid())
		{
			Burning.Emplace(bRun && F->IsFireActive() ? FVector::Dist(F->GetActorLocation(), Head) : 1.e9, F.Get());
		}
	}
	Burning.Sort([](const TPair<double, ACrisisFireSource*>& L, const TPair<double, ACrisisFireSource*>& R) { return L.Key < R.Key; });
	for (int32 i = 0; i < Burning.Num(); ++i)
	{
		ACrisisFireSource* F = Burning[i].Value;
		Drive(F, FireSound, (F->Size == ECrisisFireSize::Small ? 0.35f : F->Size == ECrisisFireSize::Medium ? 0.6f : 1.f) * F->VisualFireStrength, i < 4 && Burning[i].Key < 2600.0);
	}
	bool bAlarm = false;
	TArray<TPair<double, AActor*>> Horns;
	for (const TWeakObjectPtr<AActor>& A : Alarms)
	{
		if (A.IsValid())
		{
			bAlarm |= ReadBool(A.Get(), TEXT("bAlreadyInteracted"));
			Horns.Emplace(FVector::Dist(A->GetActorLocation(), Head), A.Get());
		}
	}
	bAlarmOn = bRun && bAlarm;
	Horns.Sort([](const TPair<double, AActor*>& L, const TPair<double, AActor*>& R) { return L.Key < R.Key; });
	for (int32 i = 0; i < Horns.Num(); ++i)
	{
		Drive(Horns[i].Value, SirenSound, 0.4f, bRun && bAlarm && i < 2);
	}
	// a building under stress: creaks from somewhere out of sight, only while something burns
	CreakClock -= Dt;
	if (bRun && CreakClock <= 0.f)
	{
		CreakClock = FMath::FRandRange(18.f, 38.f);
		if (CreakSound && Burning.Num() && Burning[0].Key < 1.e8)
		{
			const FVector Dir = FVector(FMath::VRand().GetSafeNormal2D()) * 700.0;
			UGameplayStatics::PlaySoundAtLocation(this, CreakSound, Head + Dir + FVector(0, 0, 220), 0.55f * SensoryIntensity, FMath::FRandRange(0.8f, 1.1f), 0.f, WorldAttenuation);
		}
	}
}

void ACrisisDangerSystem::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!Manager)
	{
		for (TActorIterator<AActor> It(GetWorld()); It; ++It)
		{
			if (It->GetClass()->GetName() == TEXT("BP_GameManager_C"))
			{
				Manager = *It;
				break;
			}
		}
	}
	if (!Camera)
	{
		if (const APawn* P = UGameplayStatics::GetPlayerPawn(this, 0))
		{
			Camera = P->FindComponentByClass<UCameraComponent>();
		}
	}
	UpdateFlow(FMath::Min(DeltaSeconds, 0.5f));
	SlowClock += DeltaSeconds;
	const bool bSlow = SlowClock >= 0.3f;
	if (IsRunning() && !bCollapsed)
	{
		SpreadClock = bCalm ? 0.f : FMath::Min(SpreadClock + DeltaSeconds, 2.f);
		while (SpreadClock >= 0.25f)
		{
			SpreadClock -= 0.25f;
			StepSpread(0.25f);
		}
		UpdateBody(FMath::Min(DeltaSeconds, 0.5f));
		UpdateDoorHeat();
		if (bSlow)
		{
			UpdateSmokeEffects();
		}
	}
	else if (!bCollapsed)
	{
		Loop2D(Breath, BreathSound, 0.f);
		Loop2D(Heart, HeartSound, 0.f);
		Loop2D(Ringing, RingingSound, 0.f);
	}
	if (bSlow)
	{
		UpdateWorldSound(SlowClock);
		SlowClock = 0.f;
	}
}
