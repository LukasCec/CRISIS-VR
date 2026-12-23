#include "CrisisCrowbar.h"

#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "CrisisDanger.h"
#include "CrisisDoorHandleComponent.h"
#include "CrisisPerson.h"
#include "Engine/StaticMesh.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInterface.h"
#include "Sound/SoundBase.h"
#include "UObject/ConstructorHelpers.h"
#include "UObject/StructOnScope.h"
#include "UObject/UnrealType.h"

namespace
{
	constexpr float BarHalf = 36.f;
}

ACrisisCrowbar::ACrisisCrowbar()
{
	PrimaryActorTick.bCanEverTick = true;
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cylinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
	Plate = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Plate"));
	Plate->SetupAttachment(RootComponent);
	Plate->SetStaticMesh(Cube.Object);
	Plate->SetRelativeScale3D(FVector(0.02, 0.34, 0.95));      // the plate faces local +X
	Plate->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Label = CreateDefaultSubobject<UTextRenderComponent>(TEXT("Label"));
	Label->SetupAttachment(RootComponent);
	Label->SetRelativeLocation(FVector(1.5, 0, 41));
	Label->SetHorizontalAlignment(EHTA_Center);
	Label->SetVerticalAlignment(EVRTA_TextCenter);
	Label->SetWorldSize(6.f);
	Label->SetText(FText::FromString(TEXT("CROWBAR")));
	Bar = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Bar"));
	Bar->SetupAttachment(RootComponent);
	Bar->SetStaticMesh(Cylinder.Object);
	Bar->SetRelativeLocation(FVector(4, 0, -4));
	Bar->SetRelativeScale3D(FVector(0.026, 0.026, BarHalf * 2 / 100.0));
	Bar->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Claw = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Claw"));
	Claw->SetupAttachment(Bar);
	Claw->SetUsingAbsoluteScale(true);
	Claw->SetStaticMesh(Cube.Object);
	Claw->SetRelativeLocation(FVector(100, 0, 50));      // 2.6 cm to the side, at the upper end of the rod (the rod is scaled)
	Claw->SetRelativeRotation(FRotator(-35, 0, 0));
	Claw->SetRelativeScale3D(FVector(0.09, 0.034, 0.012));
	Claw->SetCollisionEnabled(ECollisionEnabled::NoCollision);
}

void ACrisisCrowbar::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	if (BarMaterial)
	{
		Bar->SetMaterial(0, BarMaterial);
		Claw->SetMaterial(0, BarMaterial);
	}
	if (PlateMaterial)
	{
		Plate->SetMaterial(0, PlateMaterial);
	}
	if (TextMaterial)
	{
		Label->SetTextMaterial(TextMaterial);
	}
}

void ACrisisCrowbar::BeginPlay()
{
	Super::BeginPlay();
	for (TActorIterator<AActor> It(GetWorld()); It; ++It)
	{
		if (ACrisisDangerSystem* D = Cast<ACrisisDangerSystem>(*It))
		{
			Danger = D;
		}
		else if (UCrisisDoorHandleComponent* H = It->FindComponentByClass<UCrisisDoorHandleComponent>())
		{
			Doors.Add(H);
		}
	}
}

FVector ACrisisCrowbar::GetBarLocation() const
{
	return Bar->GetComponentLocation();
}

void ACrisisCrowbar::Pulse(float Amplitude)
{
	if (APlayerController* PC = UGameplayStatics::GetPlayerController(this, 0))
	{
		PC->SetHapticsByValue(Amplitude > 0.f ? 0.6f : 0.f, Amplitude, EControllerHand::Left);
		PC->SetHapticsByValue(Amplitude > 0.f ? 0.6f : 0.f, Amplitude, EControllerHand::Right);
	}
	PulseLeft = Amplitude > 0.f ? 0.15f : 0.f;
}

/** The jammed door whose free edge is touched by either end of the bar. */
UCrisisDoorHandleComponent* ACrisisCrowbar::JammedDoorAtTip(FVector& Edge) const
{
	const FVector C = Bar->GetComponentLocation(), Up = Bar->GetUpVector();
	for (UCrisisDoorHandleComponent* H : Doors)
	{
		if (!H || !H->IsDoorLocked() || FVector::DistSquared2D(H->GetOwner()->GetActorLocation(), C) > FMath::Square(350.f))
		{
			continue;
		}
		const FVector E = H->GetFreeEdge();
		for (const FVector& Tip : {C + Up * BarHalf, C - Up * BarHalf})
		{
			if (FVector::Dist2D(Tip, E) < 20.f && Tip.Z > E.Z + 40.f && Tip.Z < E.Z + 180.f)
			{
				Edge = FVector(E.X, E.Y, Tip.Z);
				return H;
			}
		}
	}
	return nullptr;
}

ACrisisPerson* ACrisisCrowbar::TrappedAtTip() const
{
	const FVector C = Bar->GetComponentLocation(), Up = Bar->GetUpVector();
	for (TActorIterator<ACrisisPerson> It(GetWorld()); It; ++It)
	{
		if (It->State != ECrisisPersonState::Trapped || It->IsHidden())
		{
			continue;
		}
		const FVector P = It->GetActorLocation() - FVector(0, 0, 88);
		for (const FVector& Tip : {C + Up * BarHalf, C - Up * BarHalf})
		{
			if (FVector::Dist2D(Tip, P) < 75.f && Tip.Z < P.Z + 70.f && Tip.Z > P.Z - 30.f)
			{
				return *It;
			}
		}
	}
	return nullptr;
}

void ACrisisCrowbar::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (PulseLeft > 0.f && (PulseLeft -= DeltaSeconds) <= 0.f)
	{
		Pulse(0.f);
	}
	const APawn* Pawn = UGameplayStatics::GetPlayerPawn(this, 0);
	if (!Pawn)
	{
		return;
	}
	const FVector At = Bar->GetComponentLocation();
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
	bool bGrip[2], bNear[2];
	const FVector Up = Bar->GetUpVector();
	for (int32 h = 0; h < 2; ++h)
	{
		bGrip[h] = (h == 0 ? bDebugGripLeft : bDebugGripRight) || UCrisisDoorHandleComponent::GripValue(GetWorld(), h == 1) > 0.6f;
		bNear[h] = FMath::PointDistToSegment(Hand[h]->GetComponentLocation(), At - Up * BarHalf, At + Up * BarHalf) < GrabRadius;
	}
	if (HeldHand < 0)
	{
		for (int32 h = 0; h < 2; ++h)
		{
			if (HeldHand < 0 && bGrip[h] && !bPrev[h] && bNear[h])
			{
				HeldHand = h;
				Bar->SetSimulatePhysics(false);
				Bar->SetCollisionEnabled(ECollisionEnabled::NoCollision);
				Bar->AttachToComponent(Hand[h], FAttachmentTransformRules::KeepWorldTransform);
				// held near the lower end, the claw points forward and up
				Bar->SetRelativeRotation(FRotator(-60, 0, 0));
				Bar->SetWorldLocation(Hand[h]->GetComponentLocation() + Bar->GetUpVector() * 18.f);
				Pulse(0.4f);
				if (Danger && !bPushedOut)
				{
					Danger->ReportPerson(TEXT("CrowbarTaken"));
				}
				bPushedOut = true;
			}
		}
	}
	else if (!bGrip[HeldHand])
	{
		HeldHand = -1;
		bInserted = false;
		Bar->DetachFromComponent(FDetachmentTransformRules::KeepWorldTransform);
		Bar->SetCollisionProfileName(TEXT("PhysicsActor"));
		Bar->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
		Bar->SetSimulatePhysics(true);
	}
	bPrev[0] = bGrip[0];
	bPrev[1] = bGrip[1];
	if (HeldHand < 0)
	{
		return;
	}
	const FVector HandAt = Hand[HeldHand]->GetComponentLocation();
	if (bInserted && (Working.IsValid() || Rescue.IsValid()))
	{
		// the claw stays in the gap while the hands move the free end
		const FVector E = Rescue.IsValid() ? Rescue->GetActorLocation() - FVector(0, 0, 110) : Working->GetFreeEdge();
		const bool bBoth = bGrip[1 - HeldHand] && bNear[1 - HeldHand];
		if ((Rescue.IsValid() ? Rescue->State != ECrisisPersonState::Trapped : !Working->IsDoorLocked()) || FVector::Dist2D(HandAt, E) > (Rescue.IsValid() ? 170.f : 110.f))
		{
			bInserted = false;
			return;
		}
		const float Travel = float(FVector::Dist(HandAt, HeaveStart));
		if (!bBoth)
		{
			HeaveStart = HandAt;
			return;
		}
		if (Travel > HeaveTravel)
		{
			HeaveStart = HandAt;      // the next heave goes the other way
			++Heaves;
			Pulse(0.9f);
			if (Danger && Danger->CreakSound)
			{
				UGameplayStatics::PlaySoundAtLocation(this, Danger->CreakSound, E + FVector(0, 0, 110), 1.f, 1.f + 0.1f * Heaves);
			}
			if (Heaves >= HeavesNeeded)
			{
				Heaves = 0;
				bInserted = false;
				if (Rescue.IsValid())
				{
					Rescue->Free();
					Rescue = nullptr;
					return;
				}
				AActor* Door = Working->GetOwner();
				if (UFunction* F = Door->FindFunction(TEXT("SetLocked")))
				{
					FStructOnScope Args(F);      // zero initialised: SetLocked(false)
					Door->ProcessEvent(F, Args.GetStructMemory());
				}
				Working->SetDoorLocked(false);
				Working->BlowOpen(110.f);
				if (Danger)
				{
					Danger->ReportPerson(TEXT("JammedDoorPried"));
				}
			}
		}
		return;
	}
	if (ACrisisPerson* P = TrappedAtTip())
	{
		if (Rescue.Get() != P)
		{
			Heaves = 0;
		}
		Rescue = P;
		Working = nullptr;
		bInserted = true;
		HeaveStart = HandAt;
		Pulse(0.5f);
		if (Danger)
		{
			Danger->ShowNotice(TEXT("GRIP WITH BOTH HANDS\nAND LIFT THE SHELF"), 4.f);
		}
		return;
	}
	Rescue = nullptr;
	FVector Edge;
	if (UCrisisDoorHandleComponent* D = JammedDoorAtTip(Edge))
	{
		if (Working.Get() != D)
		{
			Heaves = 0;
		}
		Working = D;
		bInserted = true;
		HeaveStart = HandAt;
		Pulse(0.5f);
		if (Danger && !bHinted)
		{
			bHinted = true;
			Danger->ShowNotice(TEXT("GRIP WITH BOTH HANDS\nAND PULL BACK AND FORTH"), 4.f);
		}
	}
}
