#include "CrisisPerson.h"
#include "CrisisLanguage.h"
#include "CrisisGas.h"
#include "CrisisPersonAnim.h"

#include "AIController.h"
#include "Camera/CameraComponent.h"
#include "Components/AudioComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Components/StaticMeshComponent.h"
#include "CrisisDanger.h"
#include "CrisisDoorHandleComponent.h"
#include "CrisisEarthquake.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundBase.h"
#include "Materials/MaterialInterface.h"
#include "Navigation/PathFollowingComponent.h"

ACrisisPerson::ACrisisPerson()
{
	PrimaryActorTick.bCanEverTick = true;
	AIControllerClass = AAIController::StaticClass();
	AutoPossessAI = EAutoPossessAI::PlacedInWorldOrSpawned;
	GetCapsuleComponent()->InitCapsuleSize(28.f, 88.f);
	// people make way for each other: nobody may trap the player in a doorway
	GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
	GetCapsuleComponent()->SetCanEverAffectNavigation(false);
	GetMesh()->SetRelativeLocationAndRotation(FVector(0, 0, -89), FRotator(0, -90, 0));
	GetMesh()->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	GetMesh()->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::OnlyTickPoseWhenRendered;
	GetMesh()->SetAnimInstanceClass(UCrisisPersonAnim::StaticClass());
	bUseControllerRotationYaw = false;
	UCharacterMovementComponent* M = GetCharacterMovement();
	M->bOrientRotationToMovement = true;
	M->RotationRate = FRotator(0, 300, 0);
	M->MaxWalkSpeed = 260.f;
	M->MaxAcceleration = 700.f;
	M->MaxStepHeight = 45.f;
	M->GetNavMovementProperties()->bUseAccelerationForPaths = true;      // the walk animation reads the acceleration
}

void ACrisisPerson::BeginPlay()
{
	Super::BeginPlay();
	StartPoint = GetActorLocation();
	MeshBase = GetMesh()->GetRelativeLocation();
	bChild = State == ECrisisPersonState::Hiding;
	if (!Cast<UCrisisPersonAnim>(GetMesh()->GetAnimInstance()))
	{
		GetMesh()->SetAnimInstanceClass(UCrisisPersonAnim::StaticClass());
	}
	GetMesh()->SetCastShadow(true);
	if (State == ECrisisPersonState::Passerby)
	{
		bTakesPart = false;
		StepClock = FMath::FRandRange(2.f, 10.f);
		TalkClock = FMath::FRandRange(3.f, 12.f);
	}
	if (State == ECrisisPersonState::Wheelchair)
	{
		BuildWheelchair();
	}
	if (State == ECrisisPersonState::Trapped)
	{
		GetCharacterMovement()->DisableMovement();      // the shelf must not push them away
		if (TrapActor)
		{
			if (USceneComponent* R = TrapActor->GetRootComponent())
			{
				R->SetMobility(EComponentMobility::Movable);
			}
			TrapBase = TrapActor->GetActorLocation();
		}
		Bury(false);
	}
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
		else if (UCrisisDoorHandleComponent* H = It->FindComponentByClass<UCrisisDoorHandleComponent>())
		{
			Doors.Add(H);
		}
	}
	Speech = NewObject<UTextRenderComponent>(this);
	Speech->SetupAttachment(GetRootComponent());
	Speech->RegisterComponent();
	Speech->SetUsingAbsoluteRotation(true);
	Speech->SetRelativeLocation(FVector(0, 0, 108));
	Speech->SetHorizontalAlignment(EHTA_Center);
	Speech->SetVerticalAlignment(EVRTA_TextBottom);
	Speech->SetWorldSize(9.f);
	Speech->SetTextRenderColor(FColor(20, 22, 40));
	Speech->SetCastShadow(false);
	Speech->SetVisibility(false);
	if (SpeechMaterial)
	{
		Speech->SetTextMaterial(SpeechMaterial);
	}
	SpeechBack = NewObject<UStaticMeshComponent>(this);
	SpeechBack->SetupAttachment(Speech);
	SpeechBack->RegisterComponent();
	SpeechBack->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
	SpeechBack->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SpeechBack->SetCastShadow(false);
	SpeechBack->SetVisibility(false);
	if (UStaticMesh* Bubble = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Props/Toon/SM_Bubble.SM_Bubble")))
	{
		SpeechBack->SetStaticMesh(Bubble);
	}
	UMaterialInterface* Back = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Props/Materials/MI_Bubble.MI_Bubble"));
	if (!Back)
	{
		Back = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Props/Materials/MI_NoticePlate.MI_NoticePlate"));      // the tutorial has no danger system
	}
	if (Back)
	{
		SpeechBack->SetMaterial(0, Back);
	}
}

void ACrisisPerson::Say(const FString& Text, float Seconds)
{
	if (Speech)
	{
		UCrisisLanguage::Write(Speech, Text);
		Speech->SetVisibility(true);
		const FVector Size = Speech->GetTextLocalSize();
		SpeechBack->SetRelativeLocation(FVector(-0.8, 0, Size.Z * 0.5));
		SpeechBack->SetRelativeScale3D(FVector(0.01, (Size.Y + 9) / 100.0, (Size.Z + 7) / 100.0));
		SpeechBack->SetVisibility(true);
		SpeechLeft = Seconds;
	}
	++SpokenLines;
}

void ACrisisPerson::SetState(ECrisisPersonState New)
{
	State = New;
	Unseen = CallAgain = Touch = 0.f;
	if (New != ECrisisPersonState::Following)
	{
		if (AAIController* AI = Cast<AAIController>(GetController()))
		{
			AI->StopMovement();
		}
	}
}

void ACrisisPerson::Remember(FCrisisMomentPerson& Out) const
{
	Out.Name = GetFName();
	Out.At = GetActorTransform();
	Out.State = uint8(State);
	Out.bTakesPart = bTakesPart;
	Out.bHidden = IsHidden();
	Out.bSupported = bSupported;
	Out.LiftClock = LiftClock;
	Out.FollowDistance = FollowDistance;
}

void ACrisisPerson::Recall(const FCrisisMomentPerson& In)
{
	if (!In.bTakesPart)
	{
		return;      // the choice of this session has already taken them out
	}
	SetActorLocationAndRotation(In.At.GetLocation(), In.At.GetRotation(), false, nullptr, ETeleportType::TeleportPhysics);
	bSupported = In.bSupported;
	LiftClock = In.LiftClock;
	FollowDistance = In.FollowDistance;
	SetState(ECrisisPersonState(In.State));
	if (In.bHidden)
	{
		SetActorHiddenInGame(true);
		SetActorEnableCollision(false);
		GetCharacterMovement()->DisableMovement();
	}
}

void ACrisisPerson::Reassure()
{
	if (State == ECrisisPersonState::Injured)
	{
		SetState(ECrisisPersonState::Following);
		const bool bFirst = !bSupported;
		bSupported = true;
		FollowDistance = 95.f;
		Say(TEXT("THANK YOU. SLOWLY, PLEASE."));
		if (Danger && bFirst)
		{
			Danger->ReportPerson(TEXT("PersonSupported"));
		}
		return;
	}
	if (State == ECrisisPersonState::Hiding)
	{
		SetState(ECrisisPersonState::Following);
		FollowDistance = 110.f;
		Say(TEXT("CAN WE GO OUT NOW?"));
		if (Danger)
		{
			Danger->ReportPerson(TEXT("ChildFound"));
		}
		return;
	}
	if (State == ECrisisPersonState::Stubborn)
	{
		SetState(ECrisisPersonState::Following);
		Say(JoinLine.IsEmpty() ? TEXT("YOU ARE RIGHT. THE STAIRS.") : JoinLine);
		if (Danger)
		{
			Danger->ReportPerson(StoppedEvent);
		}
		return;
	}
	if (State == ECrisisPersonState::Frozen)
	{
		SetState(ECrisisPersonState::Following);
		Say(JoinLine.IsEmpty() ? TEXT("OKAY... I AM WITH YOU.") : JoinLine);
		if (Danger)
		{
			Danger->ReportPerson(TEXT("PersonReassured"));
		}
	}
}

bool ACrisisPerson::HandOnShoulder() const
{
	const APawn* P = UGameplayStatics::GetPlayerPawn(this, 0);
	if (!P)
	{
		return false;
	}
	const FVector Chest = GetActorLocation() + FVector(0, 0, bChild ? 10 : 45);
	TArray<USceneComponent*> Parts;
	P->GetComponents(Parts);
	for (const USceneComponent* C : Parts)
	{
		const FString N = C->GetName();
		if ((N == TEXT("MotionControllerLeftGrip") || N == TEXT("MotionControllerRightGrip")) && FVector::Dist(C->GetComponentLocation(), Chest) < 42.f)
		{
			return true;
		}
	}
	return false;
}

bool ACrisisPerson::PalmRaised(const UCameraComponent* Cam) const
{
	const FVector Eye = Cam->GetComponentLocation(), Look = Cam->GetForwardVector();
	const FVector To = (GetActorLocation() + FVector(0, 0, 60) - Eye).GetSafeNormal();
	if (FVector::DotProduct(Look, To) < 0.8f)
	{
		return false;
	}
	TArray<USceneComponent*> Parts;
	UGameplayStatics::GetPlayerPawn(this, 0)->GetComponents(Parts);
	for (const USceneComponent* C : Parts)
	{
		const FString N = C->GetName();
		if (N != TEXT("MotionControllerLeftGrip") && N != TEXT("MotionControllerRightGrip"))
		{
			continue;
		}
		const FVector H = C->GetComponentLocation() - Eye;
		// stretched out towards the person, between chest and eyes
		if (H.Z > -32.f && H.Z < 25.f && FVector::DotProduct(H, To) > 32.f)
		{
			return true;
		}
	}
	return false;
}

void ACrisisPerson::UpdateStubborn(float Dt, const UCameraComponent* Cam, float Flat, bool bLevel)
{
	const FVector Head = Cam->GetComponentLocation();
	if (LiftClock < 0.f)
	{
		if (bLevel && Flat < 750.f && SeesPlayer(Head) && ClearLine(Head))
		{
			LiftClock = 0.f;
			Say(WantLine, 5.f);
		}
		return;
	}
	const float Before = LiftClock;
	LiftClock += Dt;
	const bool bNear = bLevel && Flat < 420.f && ClearLine(Head);
	Touch = bNear && (HandOnShoulder() || PalmRaised(Cam)) ? Touch + Dt : 0.f;
	if (Touch > 0.7f)
	{
		Reassure();
		return;
	}
	if (Before < LiftSeconds * 0.5f && LiftClock >= LiftSeconds * 0.5f)
	{
		Say(AlmostLine, 4.f);
	}
	if (LiftClock > LiftSeconds && bMakesSpark)
	{
		SetState(ECrisisPersonState::Waiting);
		if (Danger)
		{
			Danger->ReportPerson(GoneEvent);
		}
		for (TActorIterator<ACrisisGasController> It(GetWorld()); It; ++It)
		{
			It->PlayAt(It->ClickSound, GetActorLocation() + FVector(0, 0, 40));
			It->Spark(GetActorLocation() + FVector(0, 0, 40), NAME_None);
		}
		return;
	}
	if (LiftClock > LiftSeconds)
	{
		SetState(ECrisisPersonState::InLift);      // still inside the building for the roll-call
		SetActorHiddenInGame(true);
		SetActorEnableCollision(false);
		GetCharacterMovement()->DisableMovement();
		if (Danger)
		{
			Danger->ReportPerson(GoneEvent);
			if (Flat < 1500.f)
			{
				Danger->ShowNotice(GoneNotice, 6.f);
			}
		}
	}
}

void ACrisisPerson::UpdateInjured(float Dt, const FVector& Head, float Flat, bool bLevel)
{
	CallAgain += Dt;
	if (bLevel && Flat < 600.f && CallAgain > (bGreeted ? 9.f : 0.f) && SeesPlayer(Head) && ClearLine(Head))
	{
		CallAgain = 0.f;
		Say(bGreeted ? TEXT("PLEASE, HOLD ME UP.") : TEXT("MY ANKLE... I CAN'T WALK ALONE."), 5.f);
		bGreeted = true;
	}
	Touch = bLevel && HandOnShoulder() ? Touch + Dt : 0.f;
	if (Touch > 0.6f)
	{
		Reassure();
	}
}

void ACrisisPerson::Bury(bool bVisible)
{
	SetActorHiddenInGame(!bVisible);
	if (TrapActor)
	{
		TrapActor->SetActorHiddenInGame(!bVisible);
		TrapActor->SetActorEnableCollision(bVisible);
	}
}

void ACrisisPerson::Free()
{
	if (State != ECrisisPersonState::Trapped)
	{
		return;
	}
	SetState(ECrisisPersonState::Injured);
	TrapLift = 0.f;
	if (TrapActor)
	{
		TrapActor->SetActorEnableCollision(false);
	}
	GetCharacterMovement()->SetMovementMode(MOVE_Walking);
	bGreeted = true;
	CallAgain = 4.f;
	Say(TEXT("I'M OUT! HELP ME UP."), 5.f);
	if (Danger)
	{
		Danger->ReportPerson(TEXT("PersonFreed"));
	}
}

/** Sits the walking figure down: a copy of the mesh with the limbs turned, and a chair made of simple shapes. */
void ACrisisPerson::BuildWheelchair()
{
	UCharacterMovementComponent* M = GetCharacterMovement();
	M->bOrientRotationToMovement = false;
	M->bCanWalkOffLedges = false;      // never down the stairs
	M->MaxStepHeight = 5.f;
	M->MaxWalkSpeed = 190.f;
	bChair = true;
	if (UStaticMesh* Chair = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Props/Toon/SM_Wheelchair_01.SM_Wheelchair_01")))
	{
		UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this);
		C->SetupAttachment(GetRootComponent());
		C->SetStaticMesh(Chair);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->RegisterComponent();
		C->SetRelativeLocation(FVector(0, 0, -88));
		return;
	}
	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	UStaticMesh* Round = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	UMaterialInterface* Dark = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Props/Materials/MI_BlackPlastic.MI_BlackPlastic"));
	UMaterialInterface* Steel = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Props/Materials/MI_BrushedAluminum.MI_BrushedAluminum"));
	const auto Part = [&](UStaticMesh* Shape, UMaterialInterface* Mat, const FVector& At, const FVector& Size, const FRotator& Rot = FRotator::ZeroRotator)
	{
		UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this);
		C->SetupAttachment(GetRootComponent());
		C->SetStaticMesh(Shape);
		C->SetMaterial(0, Mat);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetCastShadow(false);
		C->RegisterComponent();
		C->SetRelativeLocationAndRotation(At - FVector(0, 0, 88), Rot);
		C->SetRelativeScale3D(Size / 100.0);
	};
	const FRotator Axle(0, 0, 90);
	Part(Cube, Dark, FVector(0, 0, 46), FVector(44, 44, 4));
	Part(Cube, Dark, FVector(-24, 0, 70), FVector(4, 42, 46));
	for (const float Y : {-1.f, 1.f})
	{
		Part(Round, Dark, FVector(-10, Y * 28, 30), FVector(60, 60, 3.5), Axle);
		Part(Round, Steel, FVector(-10, Y * 28, 30), FVector(51, 51, 3.9), Axle);
		Part(Round, Dark, FVector(-10, Y * 28, 30), FVector(12, 12, 5.5), Axle);
		Part(Round, Dark, FVector(30, Y * 22, 9), FVector(18, 18, 4), Axle);
		Part(Cube, Steel, FVector(24, Y * 23, 32), FVector(3, 3, 30));
		Part(Cube, Dark, FVector(-3, Y * 24, 68), FVector(36, 5, 3));
		Part(Cube, Steel, FVector(-24, Y * 22, 74), FVector(3, 3, 52));
		Part(Cube, Dark, FVector(-34, Y * 22, 98), FVector(20, 4, 4));      // the grips
		Part(Cube, Steel, FVector(46, Y * 11, 12), FVector(20, 16, 2));
	}
}

void ACrisisPerson::UpdateWheelchair(float Dt, const UCameraComponent* Cam, float Flat, bool bLevel)
{
	const FVector Head = Cam->GetComponentLocation();
	CallAgain += Dt;
	const bool bNear = bLevel && Flat < 700.f && SeesPlayer(Head) && ClearLine(Head);
	if (!bPushed && bNear && CallAgain > (bGreeted ? 11.f : 0.f))
	{
		CallAgain = 0.f;
		Say(bGreeted ? TEXT("PUSH ME TO THE STAIRCASE, PLEASE.") : TEXT("THE LIFT IS OFF AND I CAN'T USE STAIRS."), 5.f);
		bGreeted = true;
	}
	TArray<USceneComponent*> Parts;
	UGameplayStatics::GetPlayerPawn(this, 0)->GetComponents(Parts);
	bool bHeld = false;
	for (const USceneComponent* C : Parts)
	{
		const FString N = C->GetName();
		const bool bRight = N == TEXT("MotionControllerRightGrip");
		if (!bRight && N != TEXT("MotionControllerLeftGrip"))
		{
			continue;
		}
		const FVector H = GetActorTransform().InverseTransformPosition(C->GetComponentLocation());
		const FVector Off(H.X + 34.f, FMath::Abs(H.Y) - 22.f, H.Z - 10.f);
		bHeld |= (bDebugGrip || UCrisisDoorHandleComponent::GripValue(GetWorld(), bRight) > 0.5f) && Off.Size() < (bPushed ? 75.f : 30.f);
	}
	bPushed = bHeld && bLevel && Flat < 170.f;
	if (bPushed)
	{
		FVector Ahead = Cam->GetForwardVector();
		Ahead.Z = 0;
		Ahead = Ahead.GetSafeNormal();
		const FVector Move = (Head + Ahead * 72.f - GetActorLocation()) * FVector(1, 1, 0);
		if (Move.Size() > 6.f)
		{
			AddMovementInput(Move.GetSafeNormal(), FMath::Clamp(float(Move.Size()) / 40.f, 0.1f, 1.f));
		}
		SetActorRotation(FMath::RInterpConstantTo(GetActorRotation(), FRotator(0, Ahead.Rotation().Yaw, 0), Dt, 110.f));
		return;
	}
	const int32 Space = Danger ? Danger->FindSpace(GetActorLocation()) : INDEX_NONE;
	if (Space == INDEX_NONE || !Danger->Spaces[Space].Name.ToString().Contains(TEXT("STAIR")))
	{
		return;
	}
	for (const UCrisisDoorHandleComponent* H : Doors)
	{
		if (H && H->IsDoorOpen() && FMath::Abs(H->GetOwner()->GetActorLocation().Z - (GetActorLocation().Z - 88.f)) < 120.f && FVector::Dist2D(H->GetOwner()->GetActorLocation(), GetActorLocation()) < 450.f)
		{
			if (Touch <= 0.f)
			{
				Say(TEXT("CLOSE THE DOOR BEHIND YOU, PLEASE."), 6.f);
			}
			Touch = Touch <= 0.f ? 9.f : Touch - Dt;
			return;
		}
	}
	SetState(ECrisisPersonState::InRefuge);
	Say(TEXT("I AM SAFE HERE.\nTELL THEM WHERE I AM."), 7.f);
	Danger->ReportPerson(TEXT("PersonInRefuge"));
}

void ACrisisPerson::UpdateHiding(float Dt, const FVector& Head, float Flat, bool bLevel)
{
	const bool bClear = bLevel && Flat < 450.f && ClearLine(Head);
	CallAgain += Dt;
	// knocking is what leads the player here; nobody knocks before the earthquake
	if (!bClear && bLevel && Flat < 1800.f && CallAgain > 6.f && Danger && Danger->KnockSound && !(Quake && Quake->Phase == ECrisisQuakePhase::Calm))
	{
		CallAgain = 0.f;
		UGameplayStatics::PlaySoundAtLocation(this, Danger->KnockSound, GetActorLocation() + FVector(0, 0, 20), 0.9f, 1.25f, 0.f, Danger->WorldAttenuation);
	}
	if (!bClear)
	{
		Touch = 0.f;
		return;
	}
	if (!bGreeted)
	{
		bGreeted = true;
		Say(TEXT("I AM SCARED. YOU ARE SO TALL."), 6.f);
	}
	// down at the child's height, close by
	const float Low = float(Head.Z - (GetActorLocation().Z - GetCapsuleComponent()->GetScaledCapsuleHalfHeight()));
	Touch = Flat < 220.f && Low < 125.f ? Touch + Dt : 0.f;
	if (Touch > 1.f || HandOnShoulder())
	{
		Reassure();
	}
}

void ACrisisPerson::UpdateBody(const FVector& Head, float PlayerFloor)
{
	UCrisisPersonAnim* A = Cast<UCrisisPersonAnim>(GetMesh()->GetAnimInstance());
	if (!A)
	{
		return;
	}
	const FVector At = GetActorLocation();
	const bool bPeril = !(Quake && Quake->Phase == ECrisisQuakePhase::Calm);
	ECrisisClip Want = ECrisisClip::Idle;
	switch (State)
	{
	case ECrisisPersonState::Trapped: Want = ECrisisClip::Lie; break;
	case ECrisisPersonState::Injured: Want = bPeril ? ECrisisClip::Hurt : ECrisisClip::Idle; break;
	case ECrisisPersonState::Hiding: Want = !bPeril ? ECrisisClip::Idle : bGreeted ? ECrisisClip::Scared : ECrisisClip::Cower; break;
	case ECrisisPersonState::Frozen: Want = bPeril && bTrembles ? ECrisisClip::Scared : ECrisisClip::Idle; break;
	case ECrisisPersonState::Stubborn: Want = bPeril ? ECrisisClip::Impatient : ECrisisClip::Idle; break;
	case ECrisisPersonState::Lost: Want = ECrisisClip::Wave; break;
	case ECrisisPersonState::Passerby: Want = Step == 1 ? ECrisisClip::Scared : Step == 3 ? ECrisisClip::Wave : ECrisisClip::Idle; break;
	default: break;
	}
	if (bChair)
	{
		Want = ECrisisClip::Sit;
	}
	else if (bDucked)
	{
		Want = ECrisisClip::Cower;
	}
	A->Stand = Want;
	A->bLimp = bSupported;
	A->bTalking = SpeechLeft > 0.f;
	// under the smoke, or like the player who leads them
	const float Smoke = Danger ? Danger->GetSmokeAt(At + FVector(0, 0, 70)) : 0.f;
	A->bLow = !bSupported && !bChair && (Smoke > (A->bLow ? 0.2f : 0.3f) || (State == ECrisisPersonState::Following && Head.Z - (PlayerFloor - 90.f) < 118.f));
	const FVector To = GetActorTransform().InverseTransformPositionNoScale(Head) - FVector(0, 0, 62);
	const float Yaw = float(FMath::RadiansToDegrees(FMath::Atan2(To.Y, To.X)));
	const bool bLook = To.Size() < 520.0 && FMath::Abs(To.Z) < 160.0 && FMath::Abs(Yaw) < 105.f && bPeril | (To.Size() < 330.0);
	A->WantYaw = bLook ? FMath::Clamp(Yaw, -68.f, 68.f) : 0.f;
	A->WantPitch = bLook ? FMath::Clamp(float(FMath::RadiansToDegrees(FMath::Atan2(To.Z, To.Size2D()))), -28.f, 28.f) : 0.f;
}

bool ACrisisPerson::SeesPlayer(const FVector& Head) const
{
	const FVector Eyes = GetActorLocation() + FVector(0, 0, 70);
	const float Dist = float(FVector::Dist(Eyes, Head));
	const float Smoke = Danger ? FMath::Max(Danger->GetSmokeAt(Eyes), Danger->GetSmokeAt(Head)) : 0.f;
	return Dist < FMath::Lerp(SightDistance, SmokeSightDistance, FMath::Clamp(Smoke * 1.6f, 0.f, 1.f));
}

bool ACrisisPerson::ClearLine(const FVector& Head) const
{
	FHitResult Hit;
	FCollisionQueryParams Q(FName(TEXT("CrisisPersonSight")), false, this);
	Q.AddIgnoredActor(UGameplayStatics::GetPlayerPawn(this, 0));
	return !GetWorld()->LineTraceSingleByChannel(Hit, GetActorLocation() + FVector(0, 0, 70), Head, ECC_Visibility, Q);
}

bool ACrisisPerson::HandleDoor(AAIController* AI)
{
	const UPathFollowingComponent* Path = AI->GetPathFollowingComponent();
	if (!Path || !Path->HasValidPath())
	{
		return false;
	}
	const FVector At = GetActorLocation();
	const FVector Dir = (Path->GetCurrentTargetLocation() - At).GetSafeNormal2D();
	for (UCrisisDoorHandleComponent* H : Doors)
	{
		if (!H || FMath::Abs(H->GetOwner()->GetActorLocation().Z - (At.Z - 90.f)) > 120.f || FMath::Abs(H->GetDoorAngle()) > 55.f)
		{
			continue;
		}
		const FVector Hinge = H->GetOwner()->GetActorLocation(), Edge = H->GetFreeEdge();
		const FVector A(Hinge.X, Hinge.Y, At.Z), B(Edge.X, Edge.Y, At.Z);
		// does the next metre of the way cross the leaf?
		FVector P1, P2;
		FMath::SegmentDistToSegmentSafe(At - Dir * 20.f, At + Dir * 110.f, A, B, P1, P2);
		if (FVector::Dist2D(P1, P2) > 6.f)
		{
			continue;
		}
		if (Opened.Get() != H)
		{
			if (!H->MoveByOther(true))
			{
				return false;
			}
			Opened = H;
			// a swinging leaf must not shove anybody into a wall
			GetCapsuleComponent()->IgnoreActorWhenMoving(H->GetOwner(), true);
		}
		return true;
	}
	return false;
}

/** Closed doors hold the smoke back: whoever opened one closes it again once everybody is through. */
void ACrisisPerson::CloseBehind()
{
	UCrisisDoorHandleComponent* H = Opened.Get();
	if (!H)
	{
		return;
	}
	const FVector Middle = (H->GetOwner()->GetActorLocation() + H->GetFreeEdge()) * 0.5;
	if (FVector::Dist2D(Middle, GetActorLocation()) < 190.f)
	{
		return;
	}
	const APawn* Player = UGameplayStatics::GetPlayerPawn(this, 0);
	bool bClear = !Player || FVector::Dist(Middle, Player->GetActorLocation()) > 200.f;
	for (TActorIterator<ACrisisPerson> It(GetWorld()); It && bClear; ++It)
	{
		bClear = *It == this || !It->bTakesPart || FVector::Dist(Middle, It->GetActorLocation()) > 190.f;
	}
	if (bClear)
	{
		H->MoveByOther(false);
		GetCapsuleComponent()->IgnoreActorWhenMoving(H->GetOwner(), false);
		Opened = nullptr;
	}
}

void ACrisisPerson::Summon()
{
	if (State == ECrisisPersonState::Waiting)
	{
		SetState(ECrisisPersonState::Following);
		Say(JoinLine.IsEmpty() ? TEXT("GAS? I AM COMING!") : JoinLine, 4.f);
	}
}

void ACrisisPerson::Withdraw()
{
	bTakesPart = false;
	SetActorHiddenInGame(true);
	SetActorEnableCollision(false);
	SetActorTickEnabled(false);
	GetCharacterMovement()->DisableMovement();
}

void ACrisisPerson::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const APawn* Player = UGameplayStatics::GetPlayerPawn(this, 0);
	const UCameraComponent* Cam = Player ? Player->FindComponentByClass<UCameraComponent>() : nullptr;
	if (!Cam)
	{
		return;
	}
	const FVector Head = Cam->GetComponentLocation();
	Age += DeltaSeconds;
	if (!bChecked)
	{
		// the scenario moves the player to the chosen start during the first moments
		if (Age < 1.5f)
		{
			return;
		}
		bChecked = true;
		if (State == ECrisisPersonState::Passerby && !Danger)
		{
			return;
		}
		if (bSameStoreyOnly && Danger && Danger->StoreyOf(float(Player->GetActorLocation().Z)) != Danger->StoreyOf(float(GetActorLocation().Z)))
		{
			Withdraw();
			return;
		}
	}
	if (Speech && SpeechLeft > 0.f)
	{
		SpeechLeft -= DeltaSeconds;
		const FVector To = Head - Speech->GetComponentLocation();
		Speech->SetWorldRotation(FRotator(0, To.Rotation().Yaw, 0));
		if (SpeechLeft <= 0.f)
		{
			Speech->SetVisibility(false);
			SpeechBack->SetVisibility(false);
		}
	}
	UpdateBody(Head, float(Player->GetActorLocation().Z));
	if (State == ECrisisPersonState::Out || State == ECrisisPersonState::InLift || State == ECrisisPersonState::InRefuge)
	{
		return;
	}
	if (TrapLift >= 0.f && TrapLift < 1.f && TrapActor)
	{
		TrapLift = FMath::Min(1.f, TrapLift + DeltaSeconds * 1.5f);
		TrapActor->SetActorLocation(TrapBase + FVector(0, 0, 70) * TrapLift - TrapActor->GetActorRightVector() * 110.f * TrapLift);
	}
	const float Flat = float(FVector::Dist2D(Head, GetActorLocation()));
	const bool bLevel = FMath::Abs(Player->GetActorLocation().Z - GetActorLocation().Z) < 220.f;
	if (State == ECrisisPersonState::Passerby && !(Quake && Quake->IsShaking()))
	{
		Duck(false);
		bDuckSaid = false;
		UpdatePasserby(DeltaSeconds, Head, Flat, bLevel);
		return;
	}
	if ((Quake && Quake->Phase == ECrisisQuakePhase::Calm) || (Danger && Danger->bCalm))
	{
		return;      // an ordinary day: nobody needs help yet
	}
	if (Quake && Quake->IsShaking())
	{
		// nobody walks during the shaking
		if (AAIController* AI = Cast<AAIController>(GetController()))
		{
			AI->StopMovement();
		}
		if (!bDuckSaid && Flat < 900.f && State != ECrisisPersonState::Trapped)
		{
			bDuckSaid = true;
			// neighbours do not all shout the same
			static const TCHAR* Shouts[] = {TEXT("GET DOWN!"), TEXT("COVER YOUR HEAD!"), TEXT("WHAT WAS THAT?")};
			Say(bChild ? Shouts[0] : Shouts[(FCrc::StrCrc32(*PersonName) / 11u) % 3u]);
		}
		Duck(true);
		return;
	}
	Duck(false);
	bDuckSaid = false;
	if (State == ECrisisPersonState::Trapped)
	{
		if (IsHidden())
		{
			if (Quake && Quake->Phase == ECrisisQuakePhase::StrongShaking)
			{
				return;
			}
			Bury(true);
		}
		CallAgain += DeltaSeconds;
		if (bLevel && Flat < 900.f && CallAgain > (bGreeted ? 10.f : 0.f))
		{
			CallAgain = 0.f;
			Say(bGreeted ? TEXT("THERE WAS A CROWBAR BY THE CHECKOUTS.") : TEXT("HELP! THE SHELF IS ON MY LEGS!"), 5.f);
			bGreeted = true;
		}
		return;
	}
	if (State == ECrisisPersonState::Frozen)
	{
		if (!bGreeted && bLevel && Flat < 380.f && SeesPlayer(Head) && ClearLine(Head))
		{
			bGreeted = true;
			Say(FirstLine.IsEmpty() ? TEXT("I... I CAN'T MOVE.") : FirstLine, 5.f);
		}
		Touch = HandOnShoulder() ? Touch + DeltaSeconds : 0.f;
		if (Touch > 0.4f)
		{
			Reassure();
		}
		return;
	}
	if (State == ECrisisPersonState::Stubborn)
	{
		UpdateStubborn(DeltaSeconds, Cam, Flat, bLevel);
		return;
	}
	if (State == ECrisisPersonState::Injured)
	{
		UpdateInjured(DeltaSeconds, Head, Flat, bLevel);
		return;
	}
	if (State == ECrisisPersonState::Wheelchair)
	{
		UpdateWheelchair(DeltaSeconds, Cam, Flat, bLevel);
		return;
	}
	if (State == ECrisisPersonState::Hiding)
	{
		UpdateHiding(DeltaSeconds, Head, Flat, bLevel);
		return;
	}
	Think += DeltaSeconds;
	if (Think < 0.35f)
	{
		return;
	}
	const float Dt = Think;
	Think = 0.f;
	const bool bSees = bSupported ? Flat < 330.f && FMath::Abs(Player->GetActorLocation().Z - GetActorLocation().Z) < 260.f : bLevel ? SeesPlayer(Head) : (State == ECrisisPersonState::Following && Flat < 700.f);      // stairs: one flight apart is still "together"
	if (State == ECrisisPersonState::Waiting)
	{
		if (bSees && bLevel && Flat < 420.f && ClearLine(Head))
		{
			SetState(ECrisisPersonState::Following);
			Say(JoinLine.IsEmpty() ? TEXT("WAIT, I AM COMING WITH YOU!") : JoinLine);
		}
		return;
	}
	if (State == ECrisisPersonState::Lost)
	{
		CallAgain += Dt;
		if (bSupported)
		{
			// left alone: needs the hand again
			SetState(ECrisisPersonState::Injured);
			CallAgain = 5.f;
			return;
		}
		if (bSees && bLevel && (Flat < 250.f || ClearLine(Head)))
		{
			SetState(ECrisisPersonState::Following);
			Say(TEXT("I SEE YOU!"));
		}
		else if (CallAgain > 7.f)
		{
			CallAgain = 0.f;
			Say(TEXT("WHERE ARE YOU?"));
		}
		return;
	}
	CloseBehind();
	Unseen = bSees ? 0.f : Unseen + Dt;
	if (Unseen > 2.5f)
	{
		SetState(ECrisisPersonState::Lost);
		Say(TEXT("WAIT! I CAN'T SEE YOU!"), 5.f);
		if (Danger)
		{
			Danger->ReportPerson(TEXT("PersonLostSight"));
		}
		return;
	}
	// bent and slower in smoke, a little faster when falling behind
	const float Smoke = Danger ? Danger->GetSmokeAt(GetActorLocation() + FVector(0, 0, 70)) : 0.f;
	GetCharacterMovement()->MaxWalkSpeed = bSupported ? 105.f : FMath::Lerp(Flat > 450.f ? 330.f : bChild ? 220.f : 260.f, bChild ? 190.f : 150.f, FMath::Clamp(Smoke * 1.5f, 0.f, 1.f));
	if (AAIController* AI = Cast<AAIController>(GetController()))
	{
		if (Flat > FollowDistance || !bLevel)
		{
			AI->MoveToActor(const_cast<APawn*>(Player), FollowDistance * 0.7f, false, true, false);
			if (HandleDoor(AI))
			{
				AI->StopMovement();      // one step back in mind: the leaf needs a moment
			}
		}
		else
		{
			AI->StopMovement();
		}
	}
}
