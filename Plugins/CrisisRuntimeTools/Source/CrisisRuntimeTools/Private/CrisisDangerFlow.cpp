// Course of the scenario around the danger model: shelter and rescue, pacing, comfort setting and leaving at any time.
#include "CrisisLanguage.h"
#include "CrisisDanger.h"

#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/StaticMesh.h"
#include "CrisisEarthquake.h"
#include "CrisisFireFX.h"
#include "CrisisGas.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/SaveGame.h"
#include "GameFramework/Pawn.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInterface.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundBase.h"
#include "UObject/StructOnScope.h"
#include "UObject/UnrealType.h"

static bool WasUsed(const AActor* Device)
{
	const FBoolProperty* P = Device ? FindFProperty<FBoolProperty>(Device->GetClass(), TEXT("bAlreadyInteracted")) : nullptr;
	return P && P->GetPropertyValue_InContainer(Device);
}

static bool IsPassage(const FCrisisSpace& S)
{
	const FString Name = S.Name.ToString();
	return Name.Contains(TEXT("CORRIDOR")) || Name.Contains(TEXT("CROSS")) || Name.Contains(TEXT("STAIR")) || Name.Contains(TEXT("LOBBY"));
}

void ACrisisDangerSystem::BeginFlow()
{
	for (TActorIterator<AActor> It(GetWorld()); It; ++It)
	{
		if (It->GetClass()->GetName() == TEXT("BP_EmergencyPhone_C"))
		{
			Phones.Add(*It);
		}
		else if (ACrisisEarthquakeController* Q = Cast<ACrisisEarthquakeController>(*It))
		{
			Quake = Q;
		}
		else if (ACrisisGasController* G = Cast<ACrisisGasController>(*It))
		{
			Gas = G;
		}
		else if (It->ActorHasTag(TEXT("Window")))
		{
			Windows.Add(It->GetComponentsBoundingBox(true));
		}
	}
	NextQuiet = FMath::FRandRange(QuietMin, QuietMax);
	// comfort setting from the menu; an older save without it keeps full strength
	if (UGameplayStatics::DoesSaveGameExist(TEXT("CrisisSettings"), 0))
	{
		if (const USaveGame* Save = UGameplayStatics::LoadGameFromSlot(TEXT("CrisisSettings"), 0))
		{
			if (const FNumericProperty* P = FindFProperty<FNumericProperty>(Save->GetClass(), TEXT("SensoryIntensity")))
			{
				if (P->IsFloatingPoint())
				{
					SensoryIntensity = FMath::Clamp(float(P->GetFloatingPointPropertyValue(P->ContainerPtrToValuePtr<void>(Save))), 0.3f, 1.f);
				}
			}
		}
	}
}

void ACrisisDangerSystem::FinishScenario(bool bSuccess)
{
	const FObjectPropertyBase* Ref = Manager ? FindFProperty<FObjectPropertyBase>(Manager->GetClass(), TEXT("ScenarioManagerRef")) : nullptr;
	UObject* Scenario = Ref ? Ref->GetObjectPropertyValue_InContainer(Manager) : nullptr;
	if (UFunction* F = Scenario ? Scenario->FindFunction(TEXT("EndScenario")) : nullptr)
	{
		FStructOnScope Args(F);
		if (const FBoolProperty* P = FindFProperty<FBoolProperty>(F, TEXT("bSuccess")))
		{
			P->SetPropertyValue_InContainer(Args.GetStructMemory(), bSuccess);
		}
		Scenario->ProcessEvent(F, Args.GetStructMemory());
	}
}

void ACrisisDangerSystem::ShowNotice(const FString& Text, float Seconds)
{
	if (!Camera)
	{
		return;
	}
	if (!NoticeText)
	{
		NoticeText = NewObject<UTextRenderComponent>(this);
		NoticeText->SetupAttachment(GetRootComponent());
		NoticeText->RegisterComponent();
		NoticeText->SetHorizontalAlignment(EHTA_Center);
		NoticeText->SetVerticalAlignment(EVRTA_TextCenter);
		NoticeText->SetWorldSize(5.f);
		NoticeText->SetTextRenderColor(FColor(255, 235, 190));
		if (NoticeMaterial)
		{
			NoticeText->SetTextMaterial(NoticeMaterial);
		}
		if (NoticeBackMaterial)
		{
			NoticeBack = NewObject<UStaticMeshComponent>(this);
			NoticeBack->SetupAttachment(NoticeText);
			NoticeBack->RegisterComponent();
			NoticeBack->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
			NoticeBack->SetMaterial(0, NoticeBackMaterial);
			NoticeBack->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			NoticeBack->SetCastShadow(false);
		}
		NoticeText->SetCastShadow(false);
	}
	// placed once in the world in front of the player, never glued to the head
	const FVector Flat = Camera->GetForwardVector().GetSafeNormal2D();
	// and never inside a wall; closer to the eyes it is smaller, so it looks the same
	float Reach = 115.f;
	FHitResult Hit;
	FCollisionQueryParams Query(FName(TEXT("CrisisNotice")), false, UGameplayStatics::GetPlayerPawn(this, 0));
	const FVector Side = FVector(-Flat.Y, Flat.X, 0) * 40.f;
	for (const FVector& Off : {FVector::ZeroVector, Side, -Side})
	{
		if (GetWorld()->LineTraceSingleByChannel(Hit, HeadPoint(), HeadPoint() + Flat * 125.f + Off, ECC_Visibility, Query))
		{
			Reach = FMath::Min(Reach, FMath::Max(45.f, Hit.Distance * 0.95f - 8.f));
		}
	}
	NoticeText->SetWorldLocationAndRotation(HeadPoint() + Flat * Reach - FVector(0, 0, 14.f * Reach / 115.f), (-Flat).Rotation());
	NoticeText->SetWorldSize(5.f * Reach / 115.f);
	UCrisisLanguage::Write(NoticeText, Text);
	NoticeText->SetVisibility(true);
	if (NoticeBack)
	{
		const FVector Size = NoticeText->GetTextLocalSize();
		NoticeBack->SetRelativeLocation(FVector(-1.5, 0, 0));
		NoticeBack->SetRelativeScale3D(FVector(0.01, (Size.Y + 6.0) / 100.0, (Size.Z + 5.0) / 100.0));
		NoticeBack->SetVisibility(true);
	}
	NoticeLeft = Seconds;
}

bool ACrisisDangerSystem::IsSheltered() const
{
	const int32 Here = FindSpace(HeadPoint());
	if (Here == INDEX_NONE || IsPassage(Spaces[Here]))
	{
		return false;
	}
	for (const TWeakObjectPtr<ACrisisFireSource>& F : Fires)
	{
		if (F.IsValid() && F->IsFireActive() && FindSpace(F->GetActorLocation() + FVector(0, 0, 30)) == Here)
		{
			return false;
		}
	}
	bool bAnyDoor = false;
	for (const FCrisisSpaceLink& L : Links)
	{
		if (L.A != Here && L.B != Here)
		{
			continue;
		}
		if (DoorOpenness(L.Door) > 0.1f)
		{
			return false;      // also openings without a door
		}
		bAnyDoor = true;
	}
	return bAnyDoor;
}

void ACrisisDangerSystem::UpdateShelter(float Dt)
{
	if (!Phones.Num() || bRescued || (Gas && HelpClock >= 0.f))      // nobody waits behind a closed door while gas is escaping
	{
		return;
	}
	if (HelpClock < 0.f)
	{
		if (CallStep >= 0)
		{
			return;      // still talking to the dispatcher
		}
		for (const TWeakObjectPtr<AActor>& P : Phones)
		{
			if (WasUsed(P.Get()))
			{
				BeginCall(P.Get());
				break;
			}
		}
		return;
	}
	HelpClock += Dt;
	if (!IsSheltered())
	{
		ShelterTime = 0.f;
		KnockClock = -1.f;
		return;
	}
	ShelterTime += Dt;
	if (ShelterTime > 4.f && !bShelterReported)
	{
		bShelterReported = true;
		Report(TEXT("ShelterStarted"));
		ShowNotice(TEXT("DOOR CLOSED. STAY LOW\nAND WAIT FOR THE FIREFIGHTERS"), 7.f);
	}
	if (KnockClock >= 0.f)
	{
		KnockClock += Dt;
		if (KnockClock > 4.f)
		{
			bRescued = true;
			Report(TEXT("ShelterRescued"));
			FinishScenario(true);
		}
	}
	else if (HelpClock > HelpSeconds + HelpDelay && ShelterTime > ShelterMinSeconds)
	{
		KnockClock = 0.f;
		const int32 Here = FindSpace(HeadPoint());
		for (const FCrisisSpaceLink& L : Links)
		{
			if (L.Door && KnockSound && (L.A == Here || L.B == Here))
			{
				UGameplayStatics::PlaySoundAtLocation(this, KnockSound, L.Door->GetActorLocation() + FVector(0, 0, 120), FRotator::ZeroRotator, 1.f, 1.f, 0.f, WorldAttenuation);
				break;
			}
		}
		ShowNotice(TEXT("FIRE BRIGADE!  IS ANYONE IN THERE?"), 4.f);
	}
}

bool ACrisisDangerSystem::HasStarted() const
{
	return Gas ? Gas->bExploded : bFirstSign || bAlarmOn;
}

bool ACrisisDangerSystem::IsDark(const FVector& Point) const
{
	return DarkSpaces.Num() && DarkSpaces.Contains(FindSpace(Point));
}

bool ACrisisDangerSystem::FireWithin(const FVector& Point, float Radius) const
{
	for (const TWeakObjectPtr<ACrisisFireSource>& F : Fires)
	{
		if (F.IsValid() && F->IsFireActive() && !F->bSparks && FMath::Abs(F->GetActorLocation().Z - Point.Z) < 220.0 && FVector::Dist2D(F->GetActorLocation(), Point) < Radius)
		{
			return true;
		}
	}
	return false;
}

/** Nobody can stay inside for ever: at last the rescuers find whoever is still there. */
bool ACrisisDangerSystem::UpdateLimit(float Dt)
{
	if (LimitSeconds <= 0.f || KnockClock >= 0.f || (Quake && Quake->Phase != ECrisisQuakePhase::PostEarthquake))
	{
		return false;
	}
	RunSeconds += Dt;
	if (RunSeconds > LimitSeconds - 60.f && !bSearchNoticed)
	{
		bSearchNoticed = true;
		ShowNotice(TEXT("THE RESCUERS ARE ALREADY\nSEARCHING THE BUILDING"), 6.f);
	}
	if (RunSeconds < LimitSeconds)
	{
		return false;
	}
	Report(TEXT("FoundByRescuers"));
	FinishScenario(false);
	return true;
}

/** Pacing: only chooses WHEN a prepared event happens. Every event has a cause the player can know about. */
void ACrisisDangerSystem::UpdateDirector(float Dt)
{
	bool bFire = false;
	float FireNear = 0.f;
	for (const TWeakObjectPtr<ACrisisFireSource>& F : Fires)
	{
		if (F.IsValid() && F->IsFireActive())
		{
			bFire = true;
			const FVector D = F->GetActorLocation() - HeadPoint();
			if (FMath::Abs(D.Z) < 300.f)
			{
				FireNear = FMath::Max(FireNear, 1.f - float(D.Size2D()) / 700.f);
			}
		}
	}
	FireSeconds = bFire ? FireSeconds + Dt : 0.f;
	if (!bFirstSign && !Quake && FireSeconds > 7.f)
	{
		// the first sign is a sound: a dull thud from the direction of the closest fire
		bFirstSign = true;
		BlinkClock = 0.f;
		const int32 Here = FindSpace(HeadPoint());
		for (TActorIterator<AActor> It(GetWorld()); It && Here != INDEX_NONE; ++It)
		{
			if (It->ActorHasTag(TEXT("BuildingLight")) && FindSpace(It->GetActorLocation() - FVector(0, 0, 60)) == Here)
			{
				if (UPointLightComponent* L = It->FindComponentByClass<UPointLightComponent>())
				{
					BlinkLights.Emplace(L, L->Intensity);
				}
			}
		}
		FVector Closest = FVector::ZeroVector;
		double Best = 1.e12;
		for (const TWeakObjectPtr<ACrisisFireSource>& F : Fires)
		{
			if (F.IsValid() && F->IsFireActive() && FVector::Dist(F->GetActorLocation(), HeadPoint()) < Best)
			{
				Best = FVector::Dist(F->GetActorLocation(), HeadPoint());
				Closest = F->GetActorLocation();
			}
		}
		if (BlastSound)
		{
			UGameplayStatics::PlaySoundAtLocation(this, BlastSound, HeadPoint() + (Closest - HeadPoint()).GetSafeNormal() * FMath::Min(Best, 900.0), FRotator::ZeroRotator, 0.45f * SensoryIntensity, 0.7f, 0.f, WorldAttenuation);
		}
	}
	Recent = FMath::Max(0.f, Recent - Dt / 25.f);
	const bool bShaking = Quake && Quake->IsShaking();
	Tension = FMath::Clamp(FMath::Max3(FMath::Max(Exposure, HeadSmoke), FMath::Max(FireNear, bShaking ? 1.f : 0.f), Recent), 0.f, 1.f);
	Quiet = Tension < 0.3f ? Quiet + Dt : 0.f;
	if (!bDirector || Quiet < NextQuiet)
	{
		return;
	}
	Quiet = 0.f;
	NextQuiet = 5.f;      // nothing was ready: ask again soon
	bool bDone = false;
	if (Quake)
	{
		bDone = Quake->Phase == ECrisisQuakePhase::PostEarthquake && Quake->PhaseElapsed > 20.f && Quake->StartExtraAftershock();
	}
	else if (bFire && FireSeconds > 40.f)
	{
		bDone = StartLightFailure();
	}
	if (bDone)
	{
		Recent = 1.f;
		NextQuiet = FMath::FRandRange(QuietMin, QuietMax);
		++DirectorEvents;
	}
}

/** The wiring burns through from the fire outwards: the closest rooms that still have light go next. */
bool ACrisisDangerSystem::StartLightFailure()
{
	if (FailingSpaces.Num())
	{
		return false;
	}
	TMap<int32, float> Candidates;
	for (TActorIterator<AActor> It(GetWorld()); It; ++It)
	{
		if (!It->ActorHasTag(TEXT("BuildingLight")))
		{
			continue;
		}
		const int32 S = FindSpace(It->GetActorLocation() - FVector(0, 0, 60));
		if (S == INDEX_NONE || DarkSpaces.Contains(S) || Candidates.Contains(S))
		{
			continue;
		}
		const FVector C = (Spaces[S].Min + Spaces[S].Max) * 0.5;
		float Best = 1.e9f;
		for (const TWeakObjectPtr<ACrisisFireSource>& F : Fires)
		{
			if (F.IsValid() && F->IsFireActive() && FMath::Abs(F->GetActorLocation().Z - Spaces[S].Min.Z) < 150.f)
			{
				Best = FMath::Min(Best, float(FVector::Dist2D(F->GetActorLocation(), C)));
			}
		}
		if (Best < 1.e8f)
		{
			Candidates.Add(S, Best);
		}
	}
	Candidates.ValueSort([](float L, float R) { return L < R; });
	for (const TPair<int32, float>& C : Candidates)
	{
		if (FailingSpaces.Num() >= LightsPerFailure)
		{
			break;
		}
		FailingSpaces.Add(C.Key);
		DarkSpaces.Add(C.Key);
	}
	if (!FailingSpaces.Num())
	{
		return false;
	}
	DarkenFailing();
	return true;
}

void ACrisisDangerSystem::DarkenFailing()
{
	FailClock = 0.f;
	FailingLights.Reset();
	for (TActorIterator<AActor> It(GetWorld()); It; ++It)
	{
		if (It->ActorHasTag(TEXT("BuildingLight")) && FailingSpaces.Contains(FindSpace(It->GetActorLocation() - FVector(0, 0, 60))))
		{
			if (UPointLightComponent* L = It->FindComponentByClass<UPointLightComponent>())
			{
				FailingLights.Emplace(L, L->Intensity);
			}
		}
	}
}

void ACrisisDangerSystem::UpdateLights(float Dt)
{
	if (BlinkLights.Num())
	{
		// two soft dips, then the light comes back (never a strobe)
		BlinkClock += Dt;
		const bool bDone = BlinkClock > 1.2f || FailingSpaces.Num() > 0;
		const float K = bDone ? 1.f : 1.f - 0.8f * FMath::Square(FMath::Sin(BlinkClock / 1.2f * 2.f * PI));
		for (const TPair<TWeakObjectPtr<UPointLightComponent>, float>& L : BlinkLights)
		{
			if (L.Key.IsValid())
			{
				L.Key->SetIntensity(L.Value * K);
			}
		}
		if (bDone)
		{
			BlinkLights.Reset();
		}
	}
	if (!FailingSpaces.Num())
	{
		return;
	}
	FailClock += Dt;
	const bool bOut = FailClock > 2.6f;
	// slow, uneven dimming instead of a strobe (photosensitivity): at most about three changes per second
	const float Wave = 0.55f + 0.45f * FMath::Sin(FailClock * 7.f) * FMath::Sin(FailClock * 2.3f + 1.f);
	for (const TPair<TWeakObjectPtr<UPointLightComponent>, float>& L : FailingLights)
	{
		if (L.Key.IsValid())
		{
			L.Key->SetIntensity(L.Value * (bOut ? 0.14f : Wave));
		}
	}
	if (!bOut)
	{
		return;
	}
	if (PanelOffMaterial)
	{
		for (TActorIterator<AActor> It(GetWorld()); It; ++It)
		{
			if (It->ActorHasTag(TEXT("BuildingLamp")) && FailingSpaces.Contains(FindSpace(It->GetActorLocation() - FVector(0, 0, 60))))
			{
				if (UStaticMeshComponent* M = It->FindComponentByClass<UStaticMeshComponent>())
				{
					for (int32 i = 0; i < M->GetNumMaterials(); ++i)
					{
						M->SetMaterial(i, PanelOffMaterial);
					}
				}
			}
		}
	}
	if (!bQuietLights)
	{
		Report(TEXT("LightsFailed"));
	}
	bQuietLights = false;
	FailingSpaces.Reset();
	FailingLights.Reset();
}

void ACrisisDangerSystem::UpdateQuit(float Dt)
{
	APlayerController* PC = UGameplayStatics::GetPlayerController(this, 0);
	if (!PC || bQuitting)
	{
		return;
	}
	static const FKey Keys[] = {FKey(TEXT("OculusTouch_Left_Menu_Click")), FKey(TEXT("Vive_Left_Menu_Click")), FKey(TEXT("PICO_Left_Menu_Click")),
	                            FKey(TEXT("ValveIndex_Left_Thumbstick_Click")), EKeys::BackSpace};
	bool bHeld = false;
	for (const FKey& K : Keys)
	{
		bHeld |= K.IsValid() && PC->IsInputKeyDown(K);
	}
	const float Before = QuitClock;
	QuitClock = bHeld ? QuitClock + Dt : 0.f;
	if (QuitClock > 0.4f && Before <= 0.4f)
	{
		ShowNotice(TEXT("KEEP HOLDING TO LEAVE"), 2.f);
	}
	if (QuitClock > 2.f)
	{
		LeaveToMenu();
	}
}

void ACrisisDangerSystem::LeaveToMenu()
{
	APlayerController* PC = UGameplayStatics::GetPlayerController(this, 0);
	if (PC && !bQuitting)
	{
		bQuitting = true;
		if (PC->PlayerCameraManager)
		{
			PC->PlayerCameraManager->StartCameraFade(0.f, 1.f, 0.4f, FLinearColor::Black, true, true);
		}
		UGameplayStatics::OpenLevel(this, TEXT("/Game/MainMenu/Levels/L_MainMenu"));
	}
}

void ACrisisDangerSystem::UpdateFlow(float Dt)
{
	UpdateQuit(Dt);
	if (NoticeText && NoticeLeft > 0.f)
	{
		NoticeLeft -= Dt;
		if (NoticeLeft <= 0.f)
		{
			NoticeText->SetVisibility(false, true);
		}
	}
	if (!IsRunning() || bCollapsed)
	{
		return;
	}
	SampleAir(Dt);
	if (UpdateCalm(Dt))
	{
		return;
	}
	UpdateMoments(Dt);
	UpdateCall(Dt);
	UpdateRollCall(Dt);
	if (RollStep >= 0)
	{
		return;      // outside: nothing more happens to the player
	}
	if (UpdateLimit(Dt))
	{
		return;
	}
	UpdateShelter(Dt);
	UpdateSignal(Dt);
	UpdateDirector(Dt);
	UpdateLights(Dt);
}
