#include "CrisisTool.h"
#include "CrisisLanguage.h"

#include "Camera/CameraComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "CrisisDanger.h"
#include "CrisisDoorHandleComponent.h"
#include "CrisisEarthquake.h"
#include "CrisisFireFX.h"
#include "CrisisMoment.h"
#include "CrisisGas.h"
#include "Sound/SoundBase.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInterface.h"
#include "UObject/ConstructorHelpers.h"

ACrisisTool::ACrisisTool()
{
	PrimaryActorTick.bCanEverTick = true;
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
	Plate = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Plate"));
	Plate->SetupAttachment(RootComponent);
	Plate->SetStaticMesh(Cube.Object);
	Plate->SetRelativeScale3D(FVector(0.02, 0.34, 0.46));      // the plate faces local +X
	Plate->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Label = CreateDefaultSubobject<UTextRenderComponent>(TEXT("Label"));
	Label->SetupAttachment(RootComponent);
	Label->SetRelativeLocation(FVector(1.5, 0, 17));
	Label->SetHorizontalAlignment(EHTA_Center);
	Label->SetVerticalAlignment(EVRTA_TextCenter);
	Label->SetWorldSize(5.f);
	Body = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Body"));
	Body->SetupAttachment(RootComponent);
	Body->SetRelativeLocation(FVector(10, 0, -5));
	Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Detail = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Detail"));
	Detail->SetupAttachment(Body);
	Detail->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Screen = CreateDefaultSubobject<UTextRenderComponent>(TEXT("Screen"));
	Screen->SetupAttachment(Body);
	Screen->SetUsingAbsoluteScale(true);
	Screen->SetRelativeLocationAndRotation(FVector(-56, 0, 18), FRotator(0, 180, 0));      // towards whoever holds it
	Screen->SetHorizontalAlignment(EHTA_Center);
	Screen->SetVerticalAlignment(EVRTA_TextCenter);
	Screen->SetWorldSize(2.6f);
	Screen->SetVisibility(false);
}

FVector ACrisisTool::BodySize() const
{
	switch (Kind)
	{
	case ECrisisToolKind::Hood: return FVector(0.17, 0.17, 0.23);
	case ECrisisToolKind::Towel: return FVector(0.12, 0.26, 0.08);
	case ECrisisToolKind::GasDetector: return FVector(0.035, 0.08, 0.16);
	case ECrisisToolKind::FireBlanket: return FVector(0.07, 0.24, 0.3);
	case ECrisisToolKind::EmergencyHammer: return FVector(0.26, 0.032, 0.032);
	default: return FVector(0.03, 0.24, 0.03);
	}
}

void ACrisisTool::Shape()
{
	const bool bHood = Kind == ECrisisToolKind::Hood;
	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	UStaticMesh* Sphere = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	Body->SetStaticMesh(bHood ? Sphere : Cube);
	Body->SetRelativeScale3D(BodySize());
	Detail->SetStaticMesh(Cube);
	Detail->SetRelativeLocation(bHood ? FVector(38, 0, 12) : FVector(0, 0, 0));
	Detail->SetRelativeScale3D(bHood ? FVector(0.3, 0.7, 0.3) : FVector(1.02, 0.12, 1.02));
	UCrisisLanguage::Write(Label, bHood ? TEXT("ESCAPE HOOD") : TEXT("TOWEL"));
	if (Kind == ECrisisToolKind::GasDetector)
	{
		Detail->SetRelativeLocation(FVector(-8, 0, 18));
		Detail->SetRelativeScale3D(FVector(0.9, 0.8, 0.34));
		UCrisisLanguage::Write(Label, TEXT("GAS DETECTOR"));
		Label->SetWorldSize(3.6f);
		UCrisisLanguage::Write(Screen, TEXT("0.0 %"));
		Screen->SetVisibility(true);
		if (TextMaterial) { Screen->SetTextMaterial(TextMaterial); }
	}
	else if (Kind == ECrisisToolKind::ValveKey)
	{
		Detail->SetRelativeLocation(FVector(330, 0, 0));      // the stem points forward out of the hand
		Detail->SetRelativeScale3D(FVector(6.6, 0.1, 0.8));
		UCrisisLanguage::Write(Label, TEXT("GAS VALVE KEY"));
		Label->SetWorldSize(3.6f);
	}
	else if (Kind == ECrisisToolKind::FireBlanket)
	{
		Detail->SetRelativeLocation(FVector(0, 0, -42));      // the two straps
		Detail->SetRelativeScale3D(FVector(1.1, 0.7, 0.16));
		UCrisisLanguage::Write(Label, TEXT("FIRE BLANKET"));
		Label->SetWorldSize(4.2f);
	}
	else if (Kind == ECrisisToolKind::EmergencyHammer)
	{
		Detail->SetRelativeLocation(FVector(46, 0, 0));      // the head across the front end
		Detail->SetRelativeScale3D(FVector(0.13, 1.5, 4.2));
		UCrisisLanguage::Write(Label, TEXT("EMERGENCY HAMMER"));
		Label->SetWorldSize(3.5f);
		Label->SetTextRenderColor(FColor(90, 20, 20));
	}
	if (BodyMaterial) { Body->SetMaterial(0, BodyMaterial); }
	if (DetailMaterial) { Detail->SetMaterial(0, DetailMaterial); }
	if (PlateMaterial) { Plate->SetMaterial(0, PlateMaterial); }
	if (TextMaterial) { Label->SetTextMaterial(TextMaterial); }
}

void ACrisisTool::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	Shape();
}

void ACrisisTool::BeginPlay()
{
	Super::BeginPlay();
	Shape();
	for (TActorIterator<AActor> It(GetWorld()); It; ++It)
	{
		if (ACrisisDangerSystem* D = Cast<ACrisisDangerSystem>(*It))
		{
			Danger = D;
		}
		else if (ACrisisGasController* G = Cast<ACrisisGasController>(*It))
		{
			Gas = G;
		}
		else if (ACrisisGasPoint* P = Cast<ACrisisGasPoint>(*It))
		{
			if (P->Kind == ECrisisGasPointKind::MainValve)
			{
				Valves.Add(P);
			}
		}
		else if (ACrisisBreakGlass* B = Cast<ACrisisBreakGlass>(*It))
		{
			Panes.Add(B);
		}
		else if (UCrisisDoorHandleComponent* H = It->FindComponentByClass<UCrisisDoorHandleComponent>())
		{
			Doors.Add(H);
		}
		if (Kind == ECrisisToolKind::Towel)
		{
			TArray<UStaticMeshComponent*> Ms;
			It->GetComponents(Ms);
			for (const UStaticMeshComponent* M : Ms)
			{
				const FString N = M->GetStaticMesh() ? M->GetStaticMesh()->GetName() : FString();
				if (N.Contains(TEXT("Sink")) || N.Contains(TEXT("Washbasin")))
				{
					if (const UInstancedStaticMeshComponent* I = Cast<UInstancedStaticMeshComponent>(M))
					{
						for (int32 i = 0; i < I->GetInstanceCount(); ++i)
						{
							FTransform T;
							I->GetInstanceTransform(i, T, true);
							Sinks.Add(T.TransformPosition(M->GetStaticMesh()->GetBounds().Origin));
						}
						continue;
					}
					Sinks.Add(M->Bounds.Origin);
				}
			}
		}
	}
}

FVector ACrisisTool::GetToolLocation() const
{
	return Body->GetComponentLocation();
}

void ACrisisTool::Pulse(int32 Hand, float Amplitude)
{
	if (APlayerController* PC = UGameplayStatics::GetPlayerController(this, 0))
	{
		PC->SetHapticsByValue(Amplitude > 0.f ? 0.5f : 0.f, Amplitude, Hand == 0 ? EControllerHand::Left : EControllerHand::Right);
	}
	PulseHand = Hand;
	PulseLeft = Amplitude > 0.f ? 0.12f : 0.f;
}

/** Speaks up on its own too: it already beeps on the wall when gas reaches it. */
void ACrisisTool::UpdateDetector(float Dt)
{
	const float C = Gas ? Gas->GetGasAt(Body->GetComponentLocation()) : 0.f;
	const float Limit = Gas ? Gas->ExplosiveLimit : 5.f;
	BeepClock -= Dt;
	if (BeepClock > 0.f)
	{
		return;
	}
	const float K = FMath::Clamp(C / Limit, 0.f, 1.f);
	UCrisisLanguage::Write(Screen, C >= Limit ? FString::Printf(TEXT("%.1f %%\nDANGER"), C) : FString::Printf(TEXT("%.1f %%"), C));
	Screen->SetTextRenderColor(K >= 0.8f ? FColor(255, 70, 50) : K > 0.1f ? FColor(255, 200, 60) : FColor(120, 255, 140));
	if (C < 0.15f)
	{
		BeepClock = 0.5f;      // clean air: only the display
		return;
	}
	BeepClock = FMath::Lerp(1.3f, 0.16f, FMath::Sqrt(K));
	if (BeepSound && Danger && Danger->IsRunning())
	{
		UGameplayStatics::PlaySoundAtLocation(this, BeepSound, Body->GetComponentLocation(), FRotator::ZeroRotator, HeldHand >= 0 ? 0.35f : 0.6f, K >= 1.f ? 1.25f : 1.f, 0.f, Danger->WorldAttenuation);
	}
	if (HeldHand >= 0)
	{
		Pulse(HeldHand, 0.15f + 0.5f * K);
	}
}

/** Put on the square of the valve; the wrist turns it. */
void ACrisisTool::UpdateKey(const USceneComponent* Hand)
{
	const FVector Tip = Body->GetComponentLocation() + Body->GetForwardVector() * 18.f;
	bool bOn = false;
	for (ACrisisGasPoint* V : Valves)
	{
		if (V->bDone || FVector::Dist(Tip, V->GripPoint()) > (bEngaged ? 26.f : 13.f))
		{
			continue;
		}
		bOn = true;
		const float Now = V->HandAngle(Hand);
		if (!bEngaged)
		{
			KeyAngle = Now;
			Pulse(HeldHand, 0.8f);
			if (Danger)
			{
				Danger->ShowNotice(TEXT("TURN THE KEY A QUARTER"), 3.f);
			}
		}
		const float D = FMath::Abs(FMath::FindDeltaAngleDegrees(KeyAngle, Now));
		if (D > 0.5f)
		{
			KeyAngle = Now;
			V->TurnBy(FMath::Min(D, 12.f));
			Pulse(HeldHand, V->bDone ? 1.f : 0.25f);
		}
		bUsed |= V->bDone;
		break;
	}
	bEngaged = bOn;
}

/** A wet towel let go low at a closed door is laid along the gap. */
bool ACrisisTool::SealDoor(const FVector& At)
{
	for (UCrisisDoorHandleComponent* H : Doors)
	{
		if (!H || FMath::Abs(H->GetDoorAngle()) > 3.f)
		{
			continue;
		}
		const FVector Hinge = H->GetOwner()->GetActorLocation(), Edge = H->GetFreeEdge();
		const FVector A(Hinge.X, Hinge.Y, Edge.Z), B(Edge.X, Edge.Y, Edge.Z);
		const float Height = At.Z - Edge.Z;
		if (Height < -20.f || Height > 60.f || FMath::PointDistToSegment(FVector(At.X, At.Y, Edge.Z), A, B) > 60.f)
		{
			continue;
		}
		const FVector Along = (B - A).GetSafeNormal2D();
		FVector Side(-Along.Y, Along.X, 0);
		if (FVector::DotProduct(At - A, Side) < 0.f)
		{
			Side = -Side;
		}
		Body->SetWorldLocationAndRotation((A + B) * 0.5 + Side * 11.f + FVector(0, 0, 4), Along.ToOrientationRotator());
		Body->SetWorldScale3D(FVector(FVector::Dist2D(A, B) / 100.0, 0.13, 0.06));
		Detail->SetVisibility(false);
		Sealed = H;
		if (Danger)
		{
			Danger->SealDoor(H->GetOwner(), true);
			if (!bUsed)
			{
				Danger->ReportPerson(TEXT("DoorGapSealed"));
			}
			Danger->ShowNotice(TEXT("THE GAP IS SEALED"), 3.f);
		}
		bUsed = true;
		return true;
	}
	return false;
}

void ACrisisTool::LetGo()
{
	const FVector At = Body->GetComponentLocation();
	HeldHand = -1;
	if (bSpread)
	{
		bSpread = false;
		Body->SetWorldScale3D(BodySize());
		Detail->SetVisibility(true);
	}
	if (Kind == ECrisisToolKind::Towel && bWet && SealDoor(At))
	{
		return;
	}
	FHitResult Hit;
	FCollisionQueryParams Q(NAME_None, false, this);
	Q.AddIgnoredActor(UGameplayStatics::GetPlayerPawn(this, 0));
	const bool bFloor = GetWorld()->LineTraceSingleByChannel(Hit, At, At - FVector(0, 0, 400), ECC_Visibility, Q);
	Body->SetWorldLocationAndRotation((bFloor ? Hit.ImpactPoint : At) + FVector(0, 0, Kind == ECrisisToolKind::Hood ? 11 : 4), FRotator(0, Body->GetComponentRotation().Yaw, 0));
}

void ACrisisTool::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (PulseLeft > 0.f && (PulseLeft -= DeltaSeconds) <= 0.f)
	{
		Pulse(PulseHand, 0.f);
	}
	if (Sealed.IsValid() && FMath::Abs(Sealed->GetDoorAngle()) > 6.f)
	{
		// the opening door pushes the towel away
		if (Danger)
		{
			Danger->SealDoor(Sealed->GetOwner(), false);
		}
		Sealed = nullptr;
	}
	const APawn* Pawn = UGameplayStatics::GetPlayerPawn(this, 0);
	if (!Pawn || (bUsed && (Kind == ECrisisToolKind::Hood || Kind == ECrisisToolKind::FireBlanket)))
	{
		return;
	}
	if (Kind == ECrisisToolKind::GasDetector)
	{
		UpdateDetector(DeltaSeconds);
	}
	const FVector At = Body->GetComponentLocation();
	if (HeldHand < 0 && FVector::DistSquared(At, Pawn->GetActorLocation()) > FMath::Square(400.f))
	{
		return;
	}
	USceneComponent* Hand[2] = {nullptr, nullptr};
	TArray<USceneComponent*> Parts;
	Pawn->GetComponents(Parts);
	for (USceneComponent* S : Parts)
	{
		if (S->GetName() == TEXT("MotionControllerLeftGrip")) { Hand[0] = S; }
		if (S->GetName() == TEXT("MotionControllerRightGrip")) { Hand[1] = S; }
	}
	if (!Hand[0] || !Hand[1])
	{
		return;
	}
	bool bGrips[2] = {false, false};
	for (int32 h = 0; h < 2; ++h)
	{
		const bool bGrip = (h == 0 ? bDebugGripLeft : bDebugGripRight) || UCrisisDoorHandleComponent::GripValue(GetWorld(), h == 1) > 0.6f;
		if (HeldHand < 0 && bGrip && !bPrev[h])
		{
			const FVector H = Hand[h]->GetComponentLocation();
			const bool bNear = Sealed.IsValid() ? FVector::Dist2D(H, At) < 45.f && FMath::Abs(H.Z - At.Z) < 25.f : FVector::Dist(H, At) < GrabRadius;
			if (bNear)
			{
				HeldHand = h;
				bMoved = true;
				LastTip = FVector::ZeroVector;
				if (Sealed.IsValid())
				{
					if (Danger)
					{
						Danger->SealDoor(Sealed->GetOwner(), false);
					}
					Sealed = nullptr;
				}
				Body->SetWorldScale3D(BodySize());
				Detail->SetVisibility(true);
				Pulse(h, 0.5f);
				if (!bHinted && Danger)
				{
					bHinted = true;
					if (Kind == ECrisisToolKind::GasDetector || Kind == ECrisisToolKind::ValveKey)
					{
						Danger->ReportPerson(Kind == ECrisisToolKind::GasDetector ? TEXT("GasDetectorUsed") : TEXT("ValveKeyTaken"));
					}
					Danger->ShowNotice(Kind == ECrisisToolKind::GasDetector ? TEXT("THE FASTER IT BEEPS,\nTHE MORE GAS IS IN THE AIR") : Kind == ECrisisToolKind::ValveKey ? TEXT("THE MAIN GAS VALVE IS OUTSIDE,\nNEXT TO THE FRONT DOOR") : Kind == ECrisisToolKind::FireBlanket ? TEXT("TAKE IT WITH BOTH HANDS, SPREAD IT\nAND COVER A SMALL FIRE") : Kind == ECrisisToolKind::EmergencyHammer ? TEXT("HIT THE MARKED GLASS\nNEAR ITS EDGE, NOT IN THE MIDDLE") : Kind == ECrisisToolKind::Hood ? TEXT("PULL THE HOOD OVER YOUR HEAD") : TEXT("SOAK IT AT A SINK, THEN LAY IT\nAT THE FOOT OF A CLOSED DOOR"), 5.f);
				}
			}
		}
		else if (HeldHand == h && !bGrip)
		{
			LetGo();
		}
		bPrev[h] = bGrips[h] = bGrip;
	}
	if (HeldHand < 0)
	{
		return;
	}
	Body->SetWorldLocationAndRotation(Hand[HeldHand]->GetComponentLocation(), Hand[HeldHand]->GetComponentRotation());
	const FVector Now = Body->GetComponentLocation();
	if (Kind == ECrisisToolKind::FireBlanket)
	{
		UpdateBlanket(Hand[HeldHand]->GetComponentLocation(), Hand[1 - HeldHand]->GetComponentLocation(), bGrips[1 - HeldHand], DeltaSeconds);
		return;
	}
	if (Kind == ECrisisToolKind::EmergencyHammer)
	{
		UpdateHammer(DeltaSeconds);
		return;
	}
	if (Kind == ECrisisToolKind::Hood)
	{
		const UCameraComponent* Cam = Pawn->FindComponentByClass<UCameraComponent>();
		if (Cam && Danger && FVector::Dist(Cam->GetComponentLocation(), Now) < 24.f)
		{
			Pulse(HeldHand, 0.7f);
			HeldHand = -1;
			bUsed = true;
			Body->SetVisibility(false, true);
			Danger->WearHood(HoodSeconds);
		}
		return;
	}
	if (Kind == ECrisisToolKind::GasDetector)
	{
		return;
	}
	if (Kind == ECrisisToolKind::ValveKey)
	{
		UpdateKey(Hand[HeldHand]);
		return;
	}
	bool bAtSink = false;
	for (const FVector& S : Sinks)
	{
		bAtSink |= FVector::Dist2D(S, Now) < 50.f && FMath::Abs(S.Z - Now.Z) < 60.f;
	}
	SoakClock = bAtSink ? SoakClock + DeltaSeconds : 0.f;
	if (!bWet && SoakClock > 1.5f)
	{
		bWet = true;
		if (WetMaterial)
		{
			Body->SetMaterial(0, WetMaterial);
		}
		Pulse(HeldHand, 0.4f);
		if (Danger)
		{
			Danger->ShowNotice(TEXT("THE TOWEL IS WET"), 2.5f);
		}
	}
}

void ACrisisTool::Drape(const FTransform& At)
{
	bUsed = bMoved = true;
	bSpread = false;
	HeldHand = -1;
	Body->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere")));
	if (BodyMaterial)
	{
		Body->SetMaterial(0, BodyMaterial);
	}
	Detail->SetVisibility(false);
	Body->SetWorldTransform(At);
}

/** Both hands hold the upper edge; lowered over a small fire it takes away the air. */
void ACrisisTool::UpdateBlanket(const FVector& Own, const FVector& Other, bool bBoth, float Dt)
{
	const FVector Across = Other - Own;
	const double Wide = Across.Size();
	const bool bOpen = bBoth && Wide > 18.0 && Wide < 170.0;
	if (bOpen != bSpread)
	{
		bSpread = bOpen;
		Detail->SetVisibility(!bOpen);
		Pulse(HeldHand, 0.4f);
	}
	if (!bOpen)
	{
		CoverClock = 0.f;
		Body->SetWorldScale3D(BodySize());
		return;
	}
	const FVector Along = Across.GetSafeNormal2D(), Middle = (Own + Other) * 0.5;
	Body->SetWorldScale3D(FVector(0.008, FMath::Clamp(Wide, 55.0, 125.0) / 100.0 + 0.1, 0.85));
	Body->SetWorldLocationAndRotation(Middle - FVector(0, 0, 40), FRotator(0, FVector(-Along.Y, Along.X, 0).Rotation().Yaw + 180.0, 0));
	ACrisisFireSource* Under = nullptr;
	for (TActorIterator<ACrisisFireSource> It(GetWorld()); It; ++It)
	{
		const FVector D = Middle - It->GetActorLocation();
		if (!It->IsFireActive() || It->bSparks || It->bExtinguished || FMath::Abs(D.Z) > 220.0)
		{
			continue;
		}
		if (It->Size != ECrisisFireSize::Small)
		{
			if (D.Size2D() < 190.0 && !bTooBig && Danger)
			{
				bTooBig = true;
				Danger->ShowNotice(TEXT("THIS FIRE IS TOO BIG FOR A BLANKET.\nGET AWAY AND CLOSE THE DOOR"), 5.f);
			}
			continue;
		}
		if (D.Size2D() < 75.0 && D.Z > -30.0 && D.Z < 125.0)
		{
			Under = *It;
		}
	}
	CoverClock = Under ? CoverClock + Dt : 0.f;
	if (CoverClock < 0.7f)
	{
		return;
	}
	Pulse(0, 0.8f);
	Pulse(1, 0.8f);
	Drape(FTransform(FRotator(0, Body->GetComponentRotation().Yaw, 0), Under->GetActorLocation() + FVector(0, 0, 4), FVector(1.15, 1.0, 0.3)));
	Under->ApplyExtinguisherDose(1.f);
	if (Danger)
	{
		Danger->ReportPerson(TEXT("FireBlanketUsed"));
		Danger->ReportPerson(TEXT("FireSuppressed"));
		Danger->ShowNotice(TEXT("THE FIRE IS OUT OF AIR.\nLEAVE THE BLANKET ON IT"), 5.f);
	}
}

void ACrisisTool::UpdateHammer(float Dt)
{
	const FVector Tip = Body->GetComponentLocation() + Body->GetForwardVector() * 14.f;
	if (!LastTip.IsZero())
	{
		for (ACrisisBreakGlass* P : Panes)
		{
			if (P && P->Strike(LastTip, Tip, Dt))
			{
				Pulse(HeldHand, 1.f);
				bUsed |= P->bBroken;
			}
		}
	}
	LastTip = Tip;
}

void ACrisisTool::Remember(FCrisisMoment& Out) const
{
	if (!bMoved && !bUsed)
	{
		return;
	}
	FCrisisMomentTool& T = Out.Tools.Add(GetFName());
	T.At = Body->GetComponentTransform();
	T.bUsed = bUsed;
	T.bWet = bWet;
	T.bHinted = bHinted;
	T.bLaid = Sealed.IsValid();
	if (bSpread)
	{
		T.At.SetScale3D(BodySize());
	}
}

/** What was in the hand lies at the feet of the player. */
void ACrisisTool::Recall(const FCrisisMoment& In)
{
	const FCrisisMomentTool* T = In.Tools.Find(GetFName());
	if (!T)
	{
		return;
	}
	bMoved = true;
	bUsed = T->bUsed;
	bWet = T->bWet;
	bHinted = T->bHinted;
	if (bWet && WetMaterial)
	{
		Body->SetMaterial(0, WetMaterial);
	}
	if (Kind == ECrisisToolKind::FireBlanket && bUsed)
	{
		Drape(T->At);
		return;
	}
	Body->SetWorldTransform(T->At);
	if (Kind == ECrisisToolKind::Hood && bUsed)
	{
		Body->SetVisibility(false, true);
	}
	else if (!T->bLaid || !SealDoor(T->At.GetLocation()))
	{
		LetGo();
	}
}

// ------------------------------------------------------------------ emergency glass
ACrisisBreakGlass::ACrisisBreakGlass()
{
	PrimaryActorTick.bCanEverTick = false;
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
	Pane = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Pane"));
	Pane->SetupAttachment(RootComponent);
	Pane->SetStaticMesh(Cube.Object);
	Pane->SetCollisionProfileName(TEXT("BlockAll"));
	Pane->SetCastShadow(false);
	Label = CreateDefaultSubobject<UTextRenderComponent>(TEXT("Label"));
	Label->SetupAttachment(RootComponent);
	Label->SetHorizontalAlignment(EHTA_Center);
	Label->SetVerticalAlignment(EVRTA_TextCenter);
	Label->SetTextRenderColor(FColor(200, 40, 40));
	Label->SetWorldSize(11.f);
	ShardsIn = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("ShardsIn"));
	ShardsOut = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("ShardsOut"));
	for (UStaticMeshComponent* S : {ShardsIn.Get(), ShardsOut.Get()})
	{
		S->SetupAttachment(RootComponent);
		S->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		S->SetHiddenInGame(true);
		S->SetVisibility(false);
	}
}

void ACrisisBreakGlass::Shape()
{
	Pane->SetRelativeLocation(FVector(0, 0, Size.Y * 0.5));
	Pane->SetRelativeScale3D(FVector(0.03, Size.X / 100.0, Size.Y / 100.0));
	if (GlassMaterial)
	{
		Pane->SetMaterial(0, GlassMaterial);
	}
	Label->SetRelativeLocation(FVector(3, 0, 175));
	if (TextMaterial)
	{
		Label->SetTextMaterial(TextMaterial);
	}
	UCrisisLanguage::Write(Label, TEXT("EMERGENCY EXIT\nBREAK THE GLASS NEAR THE EDGE"));
	for (UStaticMeshComponent* S : {ShardsIn.Get(), ShardsOut.Get()})
	{
		S->SetStaticMesh(ShardMesh);
		S->SetRelativeLocation(FVector(S == ShardsIn ? 65 : -65, 0, 1));
		S->SetRelativeScale3D(FVector(1, FMath::Min(2.5, Size.X / 100.0), 1));
	}
}

void ACrisisBreakGlass::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	Shape();
}

void ACrisisBreakGlass::BeginPlay()
{
	Super::BeginPlay();
	Shape();
}

bool ACrisisBreakGlass::Strike(const FVector& From, const FVector& To, float Dt)
{
	const double Now = GetWorld()->GetTimeSeconds();
	if (bBroken || Dt <= 0.f || Now - LastHit < 0.25)
	{
		return false;
	}
	const FVector A = GetActorTransform().InverseTransformPosition(From), B = GetActorTransform().InverseTransformPosition(To);
	const bool bThere = FMath::Abs(B.X) < 7.0 || A.X * B.X < 0.0;
	if (!bThere || FMath::Abs(B.X) >= FMath::Abs(A.X) + 4.0 || FMath::Abs(B.X - A.X) / Dt < 110.0 || FMath::Abs(B.Y) > Size.X * 0.5 || B.Z < 0.0 || B.Z > Size.Y)
	{
		return false;
	}
	LastHit = Now;
	ACrisisDangerSystem* Danger = nullptr;
	const ACrisisEarthquakeController* Quake = nullptr;
	for (TActorIterator<AActor> It(GetWorld()); It; ++It)
	{
		Danger = Danger ? Danger : Cast<ACrisisDangerSystem>(*It);
		Quake = Quake ? Quake : Cast<ACrisisEarthquakeController>(*It);
	}
	if (HitSound)
	{
		UGameplayStatics::PlaySoundAtLocation(this, HitSound, To, FRotator::ZeroRotator, 0.9f, 1.5f, 0.f, Danger ? Danger->WorldAttenuation : nullptr);
	}
	if (Quake && Quake->Phase == ECrisisQuakePhase::Calm)
	{
		if (Danger)
		{
			Danger->ShowNotice(TEXT("ONLY IN AN EMERGENCY"), 3.f);
		}
		return true;
	}
	const bool bEdge = Size.X * 0.5 - FMath::Abs(B.Y) < 55.0 || B.Z < 45.0;
	Damage += bEdge ? 0.5f : 0.12f;
	if (Damage >= 1.f)
	{
		Shatter();
		return true;
	}
	if (CrackMaterial)
	{
		// a small star where it was hit
		for (int32 i = 0; i < 4; ++i)
		{
			UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this);
			C->SetupAttachment(RootComponent);
			C->SetStaticMesh(Pane->GetStaticMesh());
			C->SetMaterial(0, CrackMaterial);
			C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			C->SetCastShadow(false);
			C->SetRelativeLocationAndRotation(FVector(0, B.Y, B.Z), FRotator(0, 0, i * 45.f + 17.f));
			C->SetRelativeScale3D(FVector(0.036, bEdge ? 0.5 : 0.22, 0.004));
			C->RegisterComponent();
			Cracks.Add(C);
		}
	}
	if (!bEdge && Danger)
	{
		Danger->ShowNotice(TEXT("THE MIDDLE IS THE STRONGEST PART.\nHIT IT NEAR THE EDGE"), 4.f);
	}
	return true;
}

void ACrisisBreakGlass::Shatter(bool bQuiet)
{
	if (bBroken)
	{
		return;
	}
	bBroken = true;
	Damage = 1.f;
	Pane->SetVisibility(false);
	Pane->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Label->SetVisibility(false);
	for (UStaticMeshComponent* C : Cracks)
	{
		C->DestroyComponent();
	}
	Cracks.Reset();
	for (UStaticMeshComponent* S : {ShardsIn.Get(), ShardsOut.Get()})
	{
		S->SetHiddenInGame(false);
		S->SetVisibility(true);
	}
	if (bQuiet)
	{
		return;
	}
	for (TActorIterator<ACrisisDangerSystem> It(GetWorld()); It; ++It)
	{
		if (BreakSound)
		{
			UGameplayStatics::PlaySoundAtLocation(this, BreakSound, Pane->GetComponentLocation(), FRotator::ZeroRotator, 1.f, 1.f, 0.f, It->WorldAttenuation);
		}
		It->ReportPerson(TEXT("EmergencyGlassBroken"));
		It->ShowNotice(TEXT("THE WAY OUT IS OPEN.\nMIND THE SHARDS"), 4.f);
		break;
	}
}
