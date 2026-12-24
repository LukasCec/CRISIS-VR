#include "CrisisGas.h"

#include "Camera/CameraComponent.h"
#include "Components/AudioComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "CrisisDanger.h"
#include "CrisisDoorHandleComponent.h"
#include "CrisisFireFX.h"
#include "CrisisMoment.h"
#include "CrisisPerson.h"
#include "CrisisProfile.h"
#include "Engine/GameInstance.h"
#include "Engine/StaticMesh.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerStart.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInterface.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundBase.h"
#include "UObject/UnrealType.h"

namespace
{
	constexpr float SmellLimit = 0.3f;       // per cent: the odour is noticed long before the mixture gets dangerous
	constexpr float ClosedAngle = 80.f;

	int32 ReadNumber(const UObject* O, const TCHAR* Name, int32 Default = 0)
	{
		const FProperty* P = O ? FindFProperty<FProperty>(O->GetClass(), Name) : nullptr;
		if (const FEnumProperty* E = CastField<FEnumProperty>(P))
		{
			return int32(E->GetUnderlyingProperty()->GetSignedIntPropertyValue(E->ContainerPtrToValuePtr<void>(O)));
		}
		const FNumericProperty* N = CastField<FNumericProperty>(P);
		return N ? int32(N->GetSignedIntPropertyValue(N->ContainerPtrToValuePtr<void>(O))) : Default;
	}

	void WriteNumber(UObject* O, const TCHAR* Name, int32 Value)
	{
		const FProperty* P = O ? FindFProperty<FProperty>(O->GetClass(), Name) : nullptr;
		if (const FEnumProperty* E = CastField<FEnumProperty>(P))
		{
			E->GetUnderlyingProperty()->SetIntPropertyValue(E->ContainerPtrToValuePtr<void>(O), int64(Value));
		}
		else if (const FNumericProperty* N = CastField<FNumericProperty>(P))
		{
			N->SetIntPropertyValue(N->ContainerPtrToValuePtr<void>(O), int64(Value));
		}
	}

	bool ReadFlag(const UObject* O, const TCHAR* Name)
	{
		const FBoolProperty* P = O ? FindFProperty<FBoolProperty>(O->GetClass(), Name) : nullptr;
		return P && P->GetPropertyValue_InContainer(O);
	}

	void WriteFlag(UObject* O, const TCHAR* Name, bool bValue)
	{
		if (const FBoolProperty* P = O ? FindFProperty<FBoolProperty>(O->GetClass(), Name) : nullptr)
		{
			P->SetPropertyValue_InContainer(O, bValue);
		}
	}

	float RoomVolume(const FCrisisSpace& S)
	{
		const FVector D = (S.Max - S.Min) / 100.0;
		return FMath::Max(8.f, float(D.X * D.Y * D.Z));
	}

	void FindHands(const APawn* Pawn, USceneComponent* (&Out)[2])
	{
		TArray<USceneComponent*> Parts;
		Pawn->GetComponents(Parts);
		for (USceneComponent* S : Parts)
		{
			if (S->GetName() == TEXT("MotionControllerLeftGrip")) { Out[0] = S; }
			if (S->GetName() == TEXT("MotionControllerRightGrip")) { Out[1] = S; }
		}
	}

	void Buzz(const UObject* Context, int32 Hand, float Strength, float Seconds = 0.12f)
	{
		if (APlayerController* PC = UGameplayStatics::GetPlayerController(Context, 0))
		{
			PC->PlayDynamicForceFeedback(Strength, Seconds, Hand == 0, Hand == 0, Hand == 1, Hand == 1);
		}
	}
}

// ------------------------------------------------------------------ points
ACrisisGasPoint::ACrisisGasPoint()
{
	PrimaryActorTick.bCanEverTick = true;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
	Base = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Base"));
	Base->SetupAttachment(RootComponent);
	Base->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Pivot = CreateDefaultSubobject<USceneComponent>(TEXT("Pivot"));
	Pivot->SetupAttachment(RootComponent);
	Moving = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Moving"));
	Moving->SetupAttachment(Pivot);
	Moving->SetCollisionEnabled(ECollisionEnabled::NoCollision);
}

void ACrisisGasPoint::Shape()
{
	Base->SetStaticMesh(BaseMesh);
	Base->SetRelativeTransform(BaseOffset);
	Moving->SetStaticMesh(MoveMesh);
	Moving->SetRelativeTransform(MoveOffset);
	if (BaseMaterial)
	{
		for (int32 i = 0; i < Base->GetNumMaterials(); ++i) { Base->SetMaterial(i, BaseMaterial); }
	}
	if (MoveMaterial)
	{
		for (int32 i = 0; i < Moving->GetNumMaterials(); ++i) { Moving->SetMaterial(i, MoveMaterial); }
	}
}

void ACrisisGasPoint::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	Shape();
}

void ACrisisGasPoint::BeginPlay()
{
	Super::BeginPlay();
	Shape();
	SparkDelay = FMath::FRandRange(0.9f, 1.2f);
	for (TActorIterator<ACrisisGasController> It(GetWorld()); It; ++It)
	{
		Gas = *It;
		break;
	}
}

float ACrisisGasPoint::HandAngle(const USceneComponent* H) const
{
	const FVector Up = GetActorTransform().InverseTransformVectorNoScale(H->GetUpVector());
	return FMath::RadiansToDegrees(FMath::Atan2(float(Up.Z), float(Up.Y)));
}

void ACrisisGasPoint::TurnBy(float Degrees)
{
	if (bDone || (Kind != ECrisisGasPointKind::StoveTap && Kind != ECrisisGasPointKind::MainValve))
	{
		return;
	}
	Turned = FMath::Clamp(Turned + FMath::Abs(Degrees), 0.f, 90.f);
	if (Turned >= ClosedAngle)
	{
		Turned = 90.f;
		bDone = true;
		if (Gas)
		{
			Kind == ECrisisGasPointKind::StoveTap ? Gas->CloseTap() : Gas->CloseMain();
			Gas->PlayAt(Gas->ValveSound, GripPoint(), 0.8f);
		}
	}
}

void ACrisisGasPoint::Knock()
{
	if (bDone || !Gas || !Gas->GetDanger())
	{
		return;
	}
	++Knocks;
	Gas->PlayAt(Gas->KnockSound, GripPoint(), 0.7f, 1.1f);
	if (Knocks < 2)
	{
		return;
	}
	bDone = true;
	const bool bHears = Resident && Resident->bTakesPart && Resident->State == ECrisisPersonState::Waiting;
	if (!bHears)
	{
		if (Resident && Resident->bTakesPart)
		{
			Gas->GetDanger()->ShowNotice(TEXT("NO ANSWER.\nSOMEBODY MAY NOT HEAR YOU"), 5.f);
		}
		return;
	}
	Gas->GetDanger()->ReportPerson(TEXT("NeighbourWarned"));
	if (UCrisisDoorHandleComponent* H = Door ? Door->FindComponentByClass<UCrisisDoorHandleComponent>() : nullptr)
	{
		H->MoveByOther(true);
	}
	Resident->Summon();
}

void ACrisisGasPoint::Use()
{
	if (!Gas || !bLive)
	{
		return;
	}
	switch (Kind)
	{
	case ECrisisGasPointKind::StoveTap:
	case ECrisisGasPointKind::MainValve:
		TurnBy(90.f);
		break;
	case ECrisisGasPointKind::Window:
		bDone = !bDone;
		Turned = bDone ? 90.f : 0.f;
		if (bDone)
		{
			Gas->WindowOpened();
		}
		break;
	case ECrisisGasPointKind::KnockDoor:
		Knock();
		break;
	case ECrisisGasPointKind::Thermostat:
		Gas->PlayAt(Gas->ClickSound, GetActorLocation(), 1.f, 0.7f);
		Gas->Spark(GetActorLocation(), TEXT("IgnitionSourceActivated"));
		break;
	default:
		bDone = !bDone;
		Pressed = 0.25f;
		Gas->PlayAt(Kind == ECrisisGasPointKind::Doorbell ? Gas->BellSound : Gas->ClickSound, GripPoint(), 0.8f);
		if (!Gas->Spark(GripPoint(), Kind == ECrisisGasPointKind::Doorbell ? TEXT("DoorbellNearGas") : TEXT("ElectricalSwitchUsedNearGas")) && Kind == ECrisisGasPointKind::LightSwitch && Gas->GetDanger())
		{
			SwitchLight();
		}
		break;
	}
}

void ACrisisGasPoint::SwitchLight()
{
	if (!Gas || !Gas->GetDanger())
	{
		return;
	}
	const ACrisisDangerSystem* D = Gas->GetDanger();
	const int32 Here = D->FindSpace(GripPoint() + GetActorForwardVector() * 30.f);
	for (TActorIterator<AActor> It(GetWorld()); It; ++It)
	{
		if (It->ActorHasTag(TEXT("BuildingLight")) && Here != INDEX_NONE && D->FindSpace(It->GetActorLocation() - FVector(0, 0, 30)) == Here)
		{
			if (UPointLightComponent* L = It->FindComponentByClass<UPointLightComponent>())
			{
				L->SetVisibility(!bDone);
			}
		}
	}
}

void ACrisisGasPoint::Tick(float Dt)
{
	Super::Tick(Dt);
	Shown = FMath::FInterpTo(Shown, Turned, Dt, Kind == ECrisisGasPointKind::Window ? 3.f : 14.f);
	Pivot->SetRelativeRotation(Kind == ECrisisGasPointKind::Window ? FRotator(0, Shown / 90.f * OpenYaw, 0) : FRotator(0, 0, Shown));
	if (Pressed > 0.f)
	{
		Pressed -= Dt;
		Moving->SetRelativeLocation(MoveOffset.GetLocation() - FVector(Pressed > 0.f ? 0.8f : 0.f, 0, 0));
	}
	KnockPause -= Dt;
	if (!Gas || !bLive || !Gas->GetDanger() || Gas->bExploded)
	{
		return;
	}
	ACrisisDangerSystem* Danger = Gas->GetDanger();
	const float Here = Gas->GetGasAt(GripPoint() + GetActorForwardVector() * 20.f);
	if (Kind == ECrisisGasPointKind::Thermostat)
	{
		SparkClock = Here >= Gas->ExplosiveLimit ? SparkClock + Dt : 0.f;
		if (SparkClock > Gas->ThermostatSeconds * SparkDelay)
		{
			Use();
		}
		return;
	}
	const APawn* Pawn = UGameplayStatics::GetPlayerPawn(this, 0);
	if (!Pawn || FVector::DistSquared(Pawn->GetActorLocation(), GetActorLocation()) > FMath::Square(320.f))
	{
		Hand = -1;
		return;
	}
	USceneComponent* Hands[2] = {nullptr, nullptr};
	FindHands(Pawn, Hands);
	if (!Hands[0] || !Hands[1])
	{
		return;
	}
	const bool bSparks = Kind == ECrisisGasPointKind::LightSwitch || Kind == ECrisisGasPointKind::Doorbell;
	bool bAny = false;
	for (int32 h = 0; h < 2; ++h)
	{
		const FVector P = Hands[h]->GetComponentLocation();
		const double Dist = FVector::Dist(P, GripPoint());
		const bool bGrip = bDebugGrip || UCrisisDoorHandleComponent::GripValue(GetWorld(), h == 1) > 0.6f;
		if (bSparks)
		{
			if (Here > SmellLimit && Dist < 24.0 && !bWarned)
			{
				bWarned = true;
				Buzz(this, h, 0.9f, 0.35f);
				Danger->ShowNotice(Kind == ECrisisGasPointKind::Doorbell ? TEXT("GAS! A BELL CAN MAKE A SPARK.\nKNOCK INSTEAD") : TEXT("GAS! A SWITCH CAN MAKE A SPARK.\nDO NOT TOUCH IT"), 4.f);
			}
			bAny |= Dist < 6.5;
		}
		else if (Kind == ECrisisGasPointKind::KnockDoor)
		{
			// quick knuckles at the leaf, anywhere at a comfortable height
			const FVector L = GetActorTransform().InverseTransformPosition(P);
			const FVector Old = GetActorTransform().InverseTransformPosition(LastHand[h]);
			const float Speed = LastHand[h].IsZero() || Dt <= 0.f ? 0.f : float(Old.X - L.X) / Dt;
			if (KnockPause <= 0.f && L.X < 12.0 && L.X > -12.0 && FMath::Abs(L.Y) < 42.0 && FMath::Abs(L.Z) < 45.0 && Speed > 45.f && !bGrip)
			{
				KnockPause = 0.22f;
				Buzz(this, h, 0.7f, 0.06f);
				Knock();
			}
			LastHand[h] = P;
		}
		else if (Kind == ECrisisGasPointKind::Window)
		{
			if (bGrip && Dist < Radius)
			{
				bAny = true;
				HoldTime += Dt;
				if (HoldTime > 0.35f && HoldTime < 100.f)
				{
					HoldTime = 100.f;      // once per grip
					Buzz(this, h, 0.5f);
					Use();
				}
			}
		}
		else if (Kind == ECrisisGasPointKind::StoveTap && !bDone)
		{
			if (Hand == h && (!bGrip || Dist > Radius * 2.f))
			{
				Hand = -1;
			}
			else if (Hand < 0 && bGrip && Dist < Radius)
			{
				Hand = h;
				LastAngle = HandAngle(Hands[h]);
				Buzz(this, h, 0.4f);
			}
			else if (Hand == h)
			{
				const float Now = HandAngle(Hands[h]);
				const float D = FMath::FindDeltaAngleDegrees(LastAngle, Now);
				LastAngle = Now;
				// turning the wrist is enough; a firm hold also turns it slowly
				TurnBy(FMath::Min(FMath::Abs(D), 12.f) + 25.f * Dt);
				if (bDone)
				{
					Buzz(this, h, 0.9f);
				}
			}
		}
	}
	if (bSparks)
	{
		if (bAny && !bTouching)
		{
			Use();
		}
		bTouching = bAny;
	}
	else if (Kind == ECrisisGasPointKind::Window && !bAny)
	{
		HoldTime = 0.f;
	}
}

// ------------------------------------------------------------------ controller
ACrisisGasController::ACrisisGasController()
{
	PrimaryActorTick.bCanEverTick = true;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
}

void ACrisisGasController::PostInitializeComponents()
{
	Super::PostInitializeComponents();
	if (!GetWorld() || !GetWorld()->IsGameWorld())
	{
		return;
	}
	UGameInstance* GI = GetGameInstance();
	WriteNumber(GI, TEXT("SelectedScenario"), 2);
	WriteFlag(GI, TEXT("bScenarioSelectionValid"), true);
	UCrisisProfile::ApplyGroupMode(GI);
	if (ReadNumber(GI, TEXT("SelectedMode")) == 0)
	{
		WriteNumber(GI, TEXT("SelectedMode"), 1);
	}
	WriteFlag(GI, TEXT("bModeSelectionValid"), true);
	int32 I = 0;
	if (ReadNumber(GI, TEXT("SelectedMode")) == 2)
	{
		const UCrisisProfile* Profile = GI ? GI->GetSubsystem<UCrisisProfile>() : nullptr;
		I = Profile ? UCrisisProfile::PresetForLevel(2, Profile->GetLevel(2)) : 2;
	}
	if (ReadFlag(GI, TEXT("bRetryPresetValid")))
	{
		I = ReadNumber(GI, TEXT("RetryPresetIndex"), I);
		WriteFlag(GI, TEXT("bRetryPresetValid"), false);
	}
	if (const UCrisisProfile* Test = GI ? GI->GetSubsystem<UCrisisProfile>() : nullptr; Test && Test->IsFinalTest())
	{
		I = UCrisisProfile::PresetForLevel(2, 3);
	}
	ActivePresetIndex = FMath::Clamp(ForcePresetIndex >= 0 ? ForcePresetIndex : I, 0, FMath::Max(0, Presets.Num() - 1));
	// only the start of this preset stays, so the game mode has nothing to choose
	TArray<AActor*> Others;
	bool bFound = false;
	for (TActorIterator<APlayerStart> It(GetWorld()); It; ++It)
	{
		if (It->PlayerStartTag == GetSpawnId())
		{
			bFound = true;
		}
		else
		{
			Others.Add(*It);
		}
	}
	for (AActor* A : Others)
	{
		if (bFound)
		{
			A->Destroy();
		}
	}
}

void ACrisisGasController::BeginPlay()
{
	Super::BeginPlay();
	for (TActorIterator<AActor> It(GetWorld()); It; ++It)
	{
		bool bUse = true;
		for (const FName& Tag : It->Tags)
		{
			FString List = Tag.ToString();
			if (List.RemoveFromStart(TEXT("Gas:")))
			{
				TArray<FString> Parts;
				List.ParseIntoArray(Parts, TEXT(","));
				bUse = Parts.Contains(FString::FromInt(ActivePresetIndex));
			}
		}
		if (ACrisisDangerSystem* D = Cast<ACrisisDangerSystem>(*It))
		{
			Danger = D;
		}
		ACrisisGasPoint* P = Cast<ACrisisGasPoint>(*It);
		if (P && bUse)
		{
			Points.Add(P);
		}
		if (bUse)
		{
			continue;
		}
		if (ACrisisPerson* Person = Cast<ACrisisPerson>(*It))
		{
			Person->Withdraw();
		}
		else if (ACrisisFireSource* Fire = Cast<ACrisisFireSource>(*It))
		{
			Fire->Withdraw();
		}
		else
		{
			if (P)
			{
				P->bLive = false;
			}
			It->SetActorHiddenInGame(true);
			It->SetActorEnableCollision(false);
		}
	}
	if (Danger)
	{
		Gas.SetNumZeroed(Danger->Spaces.Num());
	}
}

FName ACrisisGasController::GetPresetId() const
{
	return Presets.IsValidIndex(ActivePresetIndex) ? Presets[ActivePresetIndex].PresetId : NAME_None;
}

FName ACrisisGasController::GetSpawnId() const
{
	return Presets.IsValidIndex(ActivePresetIndex) ? Presets[ActivePresetIndex].SpawnId : NAME_None;
}

TArray<FName> ACrisisGasController::GetActiveHazards() const
{
	TArray<FName> Out;
	for (int32 i = 0; Presets.IsValidIndex(ActivePresetIndex) && i < Presets[ActivePresetIndex].Leaks.Num(); ++i)
	{
		const FName Id(*FString::Printf(TEXT("Gas_%s_%d"), *GetPresetId().ToString(), i));
		Out.Add(Id);
	}
	return Out;
}

bool ACrisisGasController::IsLeaking() const
{
	if (bMainClosed || !Presets.IsValidIndex(ActivePresetIndex))
	{
		return false;
	}
	return Presets[ActivePresetIndex].Leaks.ContainsByPredicate([this](const FCrisisGasLeak& L) { return !(L.bTap && bTapClosed); });
}

int32 ACrisisGasController::LeakStorey() const
{
	const bool bAny = Danger && Presets.IsValidIndex(ActivePresetIndex) && Presets[ActivePresetIndex].Leaks.Num();
	return bAny ? Danger->StoreyOf(float(Presets[ActivePresetIndex].Leaks[0].At.Z)) : 0;
}

float ACrisisGasController::GetGasAt(FVector Point) const
{
	const int32 I = Danger ? Danger->FindSpace(Point) : INDEX_NONE;
	if (!Gas.IsValidIndex(I))
	{
		return 0.f;
	}
	const FCrisisSpace& S = Danger->Spaces[I];
	// lighter than air: richer under the ceiling
	const float High = FMath::Clamp(float((Point.Z - S.Min.Z) / FMath::Max(1.0, S.Max.Z - S.Min.Z)), 0.f, 1.f);
	float C = Gas[I] * FMath::Lerp(0.8f, 1.25f, High);
	if (!bMainClosed && Presets.IsValidIndex(ActivePresetIndex))
	{
		for (const FCrisisGasLeak& L : Presets[ActivePresetIndex].Leaks)
		{
			if (!(L.bTap && bTapClosed) && Danger->FindSpace(L.At) == I)
			{
				C += FMath::Clamp(1.f - float(FVector::Dist(L.At, Point)) / 130.f, 0.f, 1.f) * 4.f;      // the plume itself
			}
		}
	}
	return C;
}

void ACrisisGasController::Step(float Dt)
{
	if (!Danger || Gas.Num() != Danger->Spaces.Num())
	{
		return;
	}
	TArray<float> Change;      // cubic metres of pure gas
	Change.SetNumZeroed(Gas.Num());
	if (!bMainClosed && Presets.IsValidIndex(ActivePresetIndex))
	{
		for (const FCrisisGasLeak& L : Presets[ActivePresetIndex].Leaks)
		{
			const int32 I = Danger->FindSpace(L.At);
			if (Gas.IsValidIndex(I) && !(L.bTap && bTapClosed))
			{
				Change[I] += L.Rate * RateScale * Dt;
			}
		}
	}
	for (const FCrisisSpaceLink& L : Danger->Links)
	{
		if (!Gas.IsValidIndex(L.A))
		{
			continue;
		}
		const float Open = L.Area * FMath::Lerp(ClosedLeak, 1.f, Danger->DoorOpenness(L.Door)) * Exchange;
		const float VA = RoomVolume(Danger->Spaces[L.A]);
		if (!Gas.IsValidIndex(L.B))
		{
			Change[L.A] -= FMath::Min(Open * 1.6f * Dt, VA * 0.2f) * Gas[L.A] / 100.f;
			continue;
		}
		const float Diff = Gas[L.A] - Gas[L.B];
		float Move = Open * Dt * (L.bVertical ? (Diff > 0.f ? 2.f : 0.25f) : 1.f);
		Move = FMath::Min(Move, FMath::Min(VA, RoomVolume(Danger->Spaces[L.B])) * 0.12f) * Diff / 100.f;
		Change[L.A] -= Move;
		Change[L.B] += Move;
	}
	for (const TWeakObjectPtr<ACrisisGasPoint>& P : Points)
	{
		if (P.IsValid() && P->Kind == ECrisisGasPointKind::Window && P->bDone)
		{
			const int32 I = Danger->FindSpace(P->GetActorLocation() + P->GetActorForwardVector() * 40.f);
			if (Gas.IsValidIndex(I))
			{
				Change[I] -= FMath::Min(P->Area * Exchange * 1.6f * Dt, RoomVolume(Danger->Spaces[I]) * 0.2f) * Gas[I] / 100.f;
			}
		}
	}
	for (int32 i = 0; i < Gas.Num(); ++i)
	{
		Gas[i] = FMath::Clamp(Gas[i] + Change[i] / RoomVolume(Danger->Spaces[i]) * 100.f, 0.f, 60.f);
	}
}

void ACrisisGasController::Simulate(float Seconds)
{
	for (float T = 0.f; T < FMath::Min(Seconds, 1800.f); T += 0.25f)
	{
		Step(0.25f);
	}
}

void ACrisisGasController::PlayAt(USoundBase* Sound, const FVector& At, float Volume, float Pitch) const
{
	if (Sound)
	{
		UGameplayStatics::PlaySoundAtLocation(this, Sound, At, FRotator::ZeroRotator, Volume, Pitch, 0.f, Attenuation);
	}
}

void ACrisisGasController::CloseTap()
{
	bTapClosed = true;
	if (Danger)
	{
		Danger->ReportPerson(TEXT("StoveTapClosed"));
		Danger->ShowNotice(IsLeaking() ? TEXT("THE TAP IS CLOSED.\nBUT YOU STILL HEAR HISSING") : TEXT("THE TAP IS CLOSED. THE HISSING STOPPED"), 5.f);
	}
}

void ACrisisGasController::CloseMain()
{
	bMainClosed = true;
	if (Danger)
	{
		Danger->ReportPerson(ValveInFire() ? TEXT("GasValveApproachedInFire") : TEXT("GasValveClosedSafely"));
		Danger->ShowNotice(TEXT("THE MAIN VALVE IS CLOSED.\nTHE GAS INSIDE IS STILL DANGEROUS"), 6.f);
	}
}

void ACrisisGasController::WindowOpened()
{
	if (Danger && !bVented)
	{
		bVented = true;
		Danger->ReportPerson(TEXT("VentilationOpened"));
	}
}

void ACrisisGasController::Remember(FCrisisMoment& Out) const
{
	Out.Gas = Gas;
	Out.bTap = bTapClosed;
	Out.bMain = bMainClosed;
	Out.bVented = bVented;
	Out.bValveWarned = bValveWarned;
	Out.Smell = SmellStage;
	for (const TWeakObjectPtr<ACrisisGasPoint>& P : Points)
	{
		if (P.IsValid())
		{
			FCrisisMomentPoint& K = Out.Points.Add(P->GetFName());
			K.bDone = P->bDone;
			K.bWarned = P->bWarned;
			K.Turned = P->Turned;
			K.SparkClock = P->SparkClock;
			K.Knocks = P->Knocks;
		}
	}
}

void ACrisisGasController::Recall(const FCrisisMoment& In)
{
	if (In.Gas.Num() == Gas.Num())
	{
		Gas = In.Gas;
	}
	bTapClosed = In.bTap;
	bMainClosed = In.bMain;
	bVented = In.bVented;
	bValveWarned = In.bValveWarned;
	SmellStage = In.Smell;
	IntroClock = 2.f;      // the player already knows why they are here
	for (const TWeakObjectPtr<ACrisisGasPoint>& P : Points)
	{
		if (const FCrisisMomentPoint* K = P.IsValid() ? In.Points.Find(P->GetFName()) : nullptr)
		{
			P->bDone = K->bDone;
			P->bWarned = K->bWarned;
			P->Turned = K->Turned;
			P->SparkClock = K->SparkClock;
			P->Knocks = K->Knocks;
			if (K->bDone && P->Kind == ECrisisGasPointKind::LightSwitch)
			{
				P->SwitchLight();
			}
		}
	}
}

bool ACrisisGasController::Spark(FVector At, FName EventId)
{
	const float C = GetGasAt(At);
	if (bExploded || !Danger || C <= SmellLimit)
	{
		return false;      // clean air: nobody has to be afraid of a switch
	}
	// what an appliance or somebody else did counts against the player only when it had consequences
	if (!EventId.IsNone() && (C >= ExplosiveLimit || EventId != TEXT("IgnitionSourceActivated")))
	{
		Danger->ReportPerson(EventId);
	}
	if (C < ExplosiveLimit)
	{
		if (FVector::Dist(At, Danger->HeadPoint()) < 900.0)
		{
			Danger->ShowNotice(TEXT("A SPARK! THIS TIME THERE WAS\nTOO LITTLE GAS IN THE AIR"), 5.f);
		}
		return false;
	}
	Explode(Danger->FindSpace(At), At);
	return true;
}

void ACrisisGasController::Explode(int32 Space, const FVector& At)
{
	bExploded = true;
	Danger->ReportPerson(TEXT("GasExplosion"));
	const FVector Head = Danger->HeadPoint();
	const int32 Mine = Danger->FindSpace(Head);
	UGameplayStatics::PlaySoundAtLocation(this, ExplosionSound, Head + (At - Head).GetSafeNormal() * FMath::Min(FVector::Dist(At, Head), 700.0), FRotator::ZeroRotator, Danger->SensoryIntensity, 0.62f, 0.f, Attenuation);
	// one soft flash that fades, never a strobe
	Flash = NewObject<UPointLightComponent>(this);
	Flash->SetMobility(EComponentMobility::Movable);
	Flash->SetCastShadows(false);
	Flash->SetIntensityUnits(ELightUnits::Candelas);
	Flash->SetLightColor(FLinearColor(1.f, 0.5f, 0.16f));
	Flash->SetAttenuationRadius(1600.f);
	Flash->SetIntensity(0.f);
	Flash->RegisterComponent();
	Flash->SetWorldLocation(At + FVector(0, 0, 40));
	FlashLeft = 1.4f;
	if (ExplosionEffect)
	{
		UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, ExplosionEffect, At);
	}
	// every room with a rich mixture takes part
	bool bCaught = Gas.IsValidIndex(Mine) && (Mine == Space || Gas[Mine] >= ExplosiveLimit);
	for (const FCrisisSpaceLink& L : Danger->Links)
	{
		const bool bA = L.A == Space || (Gas.IsValidIndex(L.A) && Gas[L.A] >= ExplosiveLimit), bB = L.B == Space || (Gas.IsValidIndex(L.B) && Gas[L.B] >= ExplosiveLimit);
		if (!bA && !bB)
		{
			continue;
		}
		if (UCrisisDoorHandleComponent* H = L.Door ? L.Door->FindComponentByClass<UCrisisDoorHandleComponent>() : nullptr)
		{
			H->BlowOpen();
		}
		bCaught |= Mine != INDEX_NONE && (L.A == Mine || L.B == Mine);
	}
	for (int32 i = 0; i < Gas.Num(); ++i)
	{
		if (i == Space || Gas[i] >= ExplosiveLimit)
		{
			Gas[i] = 0.f;
			Danger->Spaces[i].Smoke = 0.9f;
			Danger->Spaces[i].Heat = 0.8f;
		}
	}
	const float Dist = float(FVector::Dist(At, Head));
	if (bCaught)
	{
		Danger->Hurt(1.f);
	}
	else
	{
		Danger->Hurt(FMath::Clamp(1.1f - Dist / 1500.f, 0.f, 0.85f));
		Danger->ShowNotice(TEXT("THE GAS EXPLODED. GET AWAY FROM THE HOUSE"), 6.f);
	}
}

void ACrisisGasController::UpdateSigns(float Dt)
{
	const FVector Head = Danger->HeadPoint();
	HeadGas = GetGasAt(Head);
	const int32 Stage = HeadGas >= ExplosiveLimit ? 3 : HeadGas > 1.6f ? 2 : HeadGas > SmellLimit ? 1 : 0;
	if (Stage > SmellStage)
	{
		SmellStage = Stage;
		static const TCHAR* Lines[] = {TEXT(""), TEXT("IT SMELLS OF GAS HERE"), TEXT("THE SMELL OF GAS IS STRONG"), TEXT("THE AIR HERE CAN EXPLODE.\nGET OUT NOW, TOUCH NOTHING ELECTRICAL")};
		Danger->ShowNotice(Lines[Stage], Stage == 3 ? 6.f : 3.5f);
		if (Stage == 1)
		{
			Danger->ReportPerson(TEXT("GasSmelled"));
		}
	}
	// the hissing and the trembling air show where it escapes
	const TArray<FCrisisGasLeak>& Leaks = Presets[ActivePresetIndex].Leaks;
	for (int32 i = 0; i < Leaks.Num(); ++i)
	{
		const bool bOn = !bMainClosed && !bExploded && !(Leaks[i].bTap && bTapClosed);
		if (!Hiss.IsValidIndex(i))
		{
			Hiss.Add(HissSound ? UGameplayStatics::SpawnSoundAtLocation(this, HissSound, Leaks[i].At, FRotator::ZeroRotator, 0.7f, 1.f, 0.7f * i, Attenuation, nullptr, false) : nullptr);
			Shimmer.Add(ShimmerEffect ? UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, ShimmerEffect, Leaks[i].At, FRotator::ZeroRotator, FVector::OneVector, false, true) : nullptr);
		}
		if (Hiss[i] && !bOn && Hiss[i]->IsPlaying())
		{
			Hiss[i]->FadeOut(0.6f, 0.f);
		}
		if (Shimmer[i] && Shimmer[i]->IsActive() != bOn)
		{
			bOn ? Shimmer[i]->Activate() : Shimmer[i]->Deactivate();
		}
	}
	if (ValveInFire() && !bValveWarned)
	{
		for (const TWeakObjectPtr<ACrisisGasPoint>& P : Points)
		{
			if (P.IsValid() && P->Kind == ECrisisGasPointKind::MainValve && FVector::Dist(P->GetActorLocation(), Head) < 260.0)
			{
				bValveWarned = true;
				Danger->ShowNotice(TEXT("TOO HOT. IT BURNS RIGHT NEXT TO THE VALVE.\nLEAVE IT TO THE FIREFIGHTERS"), 6.f);
			}
		}
	}
}

void ACrisisGasController::Tick(float Dt)
{
	Super::Tick(Dt);
	if (Flash)
	{
		FlashLeft -= Dt;
		if (FlashLeft <= 0.f)
		{
			Flash->DestroyComponent();
			Flash = nullptr;
		}
		else
		{
			const float T = 1.4f - FlashLeft;
			Flash->SetIntensity(900.f * FMath::Min(1.f, T / 0.12f) * FMath::Square(FlashLeft / 1.4f));
		}
	}
	if (!Danger || !Danger->IsRunning() || Danger->bCollapsed || Danger->RollStep >= 0 || !Presets.IsValidIndex(ActivePresetIndex))
	{
		return;
	}
	Clock = FMath::Min(Clock + Dt, 2.f);
	while (Clock >= 0.25f)
	{
		Clock -= 0.25f;
		Step(0.25f);
	}
	// first the reason, then the smells
	const FString& Intro = Presets[ActivePresetIndex].Intro;
	if (!Intro.IsEmpty() && IntroClock < 2.f)
	{
		if (IntroClock < 1.f && Danger->IsNoticeShown())
		{
			return;      // the adaptive mode first says which level this is
		}
		const bool bShow = IntroClock < 1.f && IntroClock + Dt >= 1.f;
		IntroClock += Dt;
		if (bShow)
		{
			Danger->ShowNotice(Intro, 6.f);
		}
		return;
	}
	SignClock += Dt;
	if (SignClock > 0.3f)
	{
		UpdateSigns(SignClock);
		SignClock = 0.f;
	}
}
