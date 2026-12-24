#include "CrisisDoorHandleComponent.h"

#include "Camera/CameraComponent.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"
#include "Materials/MaterialInterface.h"
#include "Kismet/GameplayStatics.h"
#include "HAL/IConsoleManager.h"
#include "Components/SkeletalMeshComponent.h"
#include "Animation/AnimInstance.h"
#include "UObject/UnrealType.h"
#include "EnhancedInputSubsystems.h"
#include "EnhancedPlayerInput.h"
#include "InputAction.h"
#include "Engine/LocalPlayer.h"

static TAutoConsoleVariable<bool> CVarDoorDebug(TEXT("crisis.DoorDebug"), false, TEXT("Log door handle state once per second"));

namespace
{
	constexpr float LatchDownAlpha = 0.78f;
	constexpr float LatchUpAlpha = 0.5f;
	constexpr float LockedMaxAlpha = 0.28f;
}

UCrisisDoorHandleComponent::UCrisisDoorHandleComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickGroup = TG_PostUpdateWork;
	bAutoActivate = true;
}

void UCrisisDoorHandleComponent::BeginPlay()
{
	Super::BeginPlay();
	if (AActor* Owner = GetOwner())
	{
		ClosedYaw = Owner->GetActorRotation().Yaw;
	}
	BuildVisuals();
}

void UCrisisDoorHandleComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (HeldHand >= 0)
	{
		EndHold();
	}
	Super::EndPlay(EndPlayReason);
}

void UCrisisDoorHandleComponent::Setup(float InOpenAngle, bool bStartOpen)
{
	OpenAngle = InOpenAngle;
	bPinned = !bStartOpen;
	if (bStartOpen)
	{
		DoorAngle = OpenAngle;
		bOpenReported = true;
	}
	bSetupDone = true;
	ApplyAngle();
}

void UCrisisDoorHandleComponent::SetDoorLocked(bool bNewLocked)
{
	bLocked = bNewLocked;
}

void UCrisisDoorHandleComponent::BuildVisuals()
{
	if (bVisualsBuilt)
	{
		return;
	}
	AActor* Owner = GetOwner();
	USceneComponent* Root = Owner ? Owner->GetRootComponent() : nullptr;
	if (!Root)
	{
		return;
	}
	bVisualsBuilt = true;

	TArray<UStaticMeshComponent*> Existing;
	Owner->GetComponents<UStaticMeshComponent>(Existing);
	for (UStaticMeshComponent* Leaf : Existing)
	{
		if (Leaf->GetName() == TEXT("InteractableMesh"))
		{
			const FVector S = Leaf->GetRelativeScale3D();
			DoorWidth = FMath::Max(40.f, S.Y * 100.f + 2.f);
			Thickness = FMath::Max(2.f, S.X * 100.f);
		}
	}

	UStaticMesh* Cyl = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));

	auto MakeMesh = [&](const TCHAR* Name, UStaticMesh* Mesh, USceneComponent* Parent, const FVector& Loc, const FRotator& Rot, const FVector& Scale)
	{
		UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(Owner, FName(Name));
		C->SetMobility(EComponentMobility::Movable);
		C->SetStaticMesh(Mesh);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetCastShadow(false);
		C->SetCanEverAffectNavigation(false);
		if (HandleMaterial)
		{
			C->SetMaterial(0, HandleMaterial);
		}
		C->RegisterComponent();
		C->AttachToComponent(Parent, FAttachmentTransformRules::KeepRelativeTransform);
		C->SetRelativeLocationAndRotation(Loc, Rot);
		C->SetRelativeScale3D(Scale);
		return C;
	};

	for (int32 Side = 0; Side < 2; ++Side)
	{
		const float Sign = Side == 0 ? 1.f : -1.f;
		const FVector PivotLoc(Sign * (Thickness * 0.5f + 1.6f), DoorWidth - HandleInset, HandleHeight);

		USceneComponent* P = NewObject<USceneComponent>(Owner, *FString::Printf(TEXT("HandlePivot%d"), Side));
		P->SetMobility(EComponentMobility::Movable);
		P->RegisterComponent();
		P->AttachToComponent(Root, FAttachmentTransformRules::KeepRelativeTransform);
		P->SetRelativeLocation(PivotLoc);
		Pivot[Side] = P;

		// rosette (fixed to the leaf) + lever (rotates with the pivot, tip drops when the roll grows)
		UStaticMeshComponent* Rose = MakeMesh(*FString::Printf(TEXT("HandleRosette%d"), Side), Cyl, Root,
			PivotLoc - FVector(Sign * 0.8f, 0.f, 0.f), FRotator(90.f, 0.f, 0.f), FVector(0.07f, 0.07f, 0.016f));
		LeverMeshes.Add(Rose);
		UStaticMeshComponent* Lever = MakeMesh(*FString::Printf(TEXT("HandleLever%d"), Side), Cube, P,
			FVector(Sign * 2.2f, -LeverLength * 0.5f, 0.f), FRotator::ZeroRotator, FVector(0.024f, LeverLength / 100.f, 0.024f));
		LeverMeshes.Add(Lever);
		UStaticMeshComponent* Knob = MakeMesh(*FString::Printf(TEXT("HandleKnob%d"), Side), Cyl, P,
			FVector(Sign * 1.1f, 0.f, 0.f), FRotator(90.f, 0.f, 0.f), FVector(0.03f, 0.03f, 0.022f));
		LeverMeshes.Add(Knob);

		USceneComponent* G = NewObject<USceneComponent>(Owner, *FString::Printf(TEXT("HandleGrabPoint%d"), Side));
		G->SetMobility(EComponentMobility::Movable);
		G->RegisterComponent();
		G->AttachToComponent(P, FAttachmentTransformRules::KeepRelativeTransform);
		// grab frame == controller grip frame (X = forearm, Y = right, Z = up): the hand reaches towards the door, palm down on the lever
		G->SetRelativeLocationAndRotation(FVector(Sign * 2.2f, -LeverLength * 0.5f, 0.f), FRotator(0.f, Side == 0 ? 180.f : 0.f, 0.f));
		GrabPoint[Side] = G;
	}
}

void UCrisisDoorHandleComponent::ResolvePawn()
{
	UWorld* W = GetWorld();
	APlayerController* PC = W ? UGameplayStatics::GetPlayerController(W, 0) : nullptr;
	APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	if (!Pawn)
	{
		CachedPawn.Reset();
		return;
	}
	if (CachedPawn.Get() == Pawn)
	{
		return;
	}
	CachedPawn = Pawn;
	Camera = Pawn->FindComponentByClass<UCameraComponent>();
	for (FHandRef& H : Hands)
	{
		H = FHandRef();
	}
	TArray<USceneComponent*> Comps;
	Pawn->GetComponents<USceneComponent>(Comps);
	for (USceneComponent* C : Comps)
	{
		const FString N = C->GetName();
		if (N == TEXT("MotionControllerLeftGrip")) { Hands[0].Grip = C; }
		else if (N == TEXT("MotionControllerRightGrip")) { Hands[1].Grip = C; }
		else if (N == TEXT("HandLeft")) { Hands[0].Mesh = C; }
		else if (N == TEXT("HandRight")) { Hands[1].Mesh = C; }
	}
}

float UCrisisDoorHandleComponent::ReadGrip(bool bRight) const
{
	return ((bRight && bDebugGripRight) || (!bRight && bDebugGripLeft)) ? 1.f : GripValue(GetWorld(), bRight);
}

float UCrisisDoorHandleComponent::GripValue(UWorld* W, bool bRight)
{
	float V = 0.f;
	APlayerController* PC = W ? UGameplayStatics::GetPlayerController(W, 0) : nullptr;
	if (PC)
	{
		const TCHAR* Side = bRight ? TEXT("Right") : TEXT("Left");
		const FString Names[] = {
			FString::Printf(TEXT("OculusTouch_%s_Grip_Axis"), Side), FString::Printf(TEXT("ValveIndex_%s_Grip_Axis"), Side),
			FString::Printf(TEXT("PICO_%s_Grip_Axis"), Side), FString::Printf(TEXT("Vive_%s_Grip_Click"), Side)};
		for (const FString& N : Names)
		{
			V = FMath::Max(V, PC->GetInputAnalogKeyState(FKey(*N)));
		}
		// the trigger grabs the handle as well (squeezing the grip or pulling the trigger both feel natural on a door lever)
		const FString Trig[] = {
			FString::Printf(TEXT("OculusTouch_%s_Trigger_Axis"), Side), FString::Printf(TEXT("ValveIndex_%s_Trigger_Click"), Side),
			FString::Printf(TEXT("PICO_%s_Trigger_Click"), Side), FString::Printf(TEXT("Vive_%s_Trigger_Click"), Side)};
		for (const FString& N : Trig)
		{
			V = FMath::Max(V, PC->GetInputAnalogKeyState(FKey(*N)));
		}
		// project input actions (same ones the pawn uses for grabbing / interacting)
		if (ULocalPlayer* LP = PC->GetLocalPlayer())
		{
			if (UEnhancedInputLocalPlayerSubsystem* Sub = LP->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>())
			{
				if (UEnhancedPlayerInput* EInput = Sub->GetPlayerInput())
				{
					const FString Paths[] = {
						FString::Printf(TEXT("/Game/Scenarios/Fire/Equipment/IA_Extinguisher%d.IA_Extinguisher%d"), bRight ? 1 : 0, bRight ? 1 : 0),
						FString::Printf(TEXT("/Game/XRFramework/Input/Actions/IA_Grab_%s_Pressed.IA_Grab_%s_Pressed"), Side, Side),
						FString::Printf(TEXT("/Game/VR/Input/IA_Interact_%s.IA_Interact_%s"), Side, Side)};
					for (const FString& AP : Paths)
					{
						if (const UInputAction* IA = LoadObject<UInputAction>(nullptr, *AP))
						{
							V = FMath::Max(V, EInput->GetActionValue(IA).GetMagnitude());
						}
					}
				}
			}
		}
	}
	return V;
}

FVector UCrisisDoorHandleComponent::LeverWorld(int32 Side) const
{
	return GrabPoint[Side] ? GrabPoint[Side]->GetComponentLocation() : GetOwner()->GetActorLocation();
}

void UCrisisDoorHandleComponent::Pulse(int32 Hand, float Amplitude, float Seconds)
{
	UWorld* W = GetWorld();
	APlayerController* PC = W ? UGameplayStatics::GetPlayerController(W, 0) : nullptr;
	if (!PC)
	{
		return;
	}
	PC->SetHapticsByValue(0.7f, Amplitude, Hand == 0 ? EControllerHand::Left : EControllerHand::Right);
	PulseEnd[Hand] = W->GetTimeSeconds() + Seconds;
}

void UCrisisDoorHandleComponent::BlowOpen(float Speed)
{
	if (HeldHand >= 0)
	{
		EndHold();
	}
	const float Side = OpenAngle >= 0.f ? 1.f : -1.f;
	bLocked = false;
	bPinned = false;
	bOpenReported = true;
	if (FMath::Abs(DoorAngle) < SnapCloseAngle + 1.f)
	{
		DoorAngle = Side * (SnapCloseAngle + 1.f);
	}
	Omega = Side * Speed;
	StopRestitution = 0.05f;     // slams into the wall and stays there instead of swinging back
}

void UCrisisDoorHandleComponent::PlaceAt(float Angle)
{
	DoorAngle = Angle;
	Omega = 0.f;
	bPinned = FMath::Abs(Angle) < 0.5f;
	bOpenReported = !bPinned;
	ApplyAngle();
}

bool UCrisisDoorHandleComponent::MoveByOther(bool bOpen)
{
	if (bLocked || HeldHand >= 0)
	{
		return false;
	}
	const float Side = OpenAngle >= 0.f ? 1.f : -1.f;
	bByOther = true;
	bPinned = false;
	if (bOpen)
	{
		if (FMath::Abs(DoorAngle) < SnapCloseAngle + 1.f)
		{
			DoorAngle = Side * (SnapCloseAngle + 1.f);
		}
		Omega = Side * 190.f;
	}
	else
	{
		Omega = -Side * 130.f;
	}
	return true;
}

FVector UCrisisDoorHandleComponent::GetFreeEdge() const
{
	const AActor* Owner = GetOwner();
	return Owner->GetActorLocation() + Owner->GetActorRotation().RotateVector(FVector(0, DoorWidth, 0));
}

void UCrisisDoorHandleComponent::FireEvent(int32 Kind)
{
	if (bByOther && Kind < 2)
	{
		bByOther = Kind == 0;      // a closed door is the player's again
		return;
	}
	AActor* Owner = GetOwner();
	if (UFunction* F = Owner ? Owner->FindFunction(TEXT("DoorHandleEvent")) : nullptr)
	{
		struct FParams { int32 Kind; } P{Kind};
		Owner->ProcessEvent(F, &P);
	}
}

static void SetGraspPose(USceneComponent* Mesh, float Alpha)
{
	if (USkeletalMeshComponent* Skel = Cast<USkeletalMeshComponent>(Mesh))
	{
		if (UAnimInstance* AI = Skel->GetAnimInstance())
		{
			if (FNumericProperty* P = CastField<FNumericProperty>(AI->GetClass()->FindPropertyByName(TEXT("PoseAlphaGrasp"))))
			{
				P->SetFloatingPointPropertyValue(P->ContainerPtrToValuePtr<void>(AI), (double)Alpha);
			}
		}
	}
}

void UCrisisDoorHandleComponent::BeginHold(int32 Hand, int32 Side)
{
	bByOther = false;
	FHandRef& H = Hands[Hand];
	HeldHand = Hand;
	HeldSide = Side;
	GrabHandZ = H.Grip->GetComponentLocation().Z;
	GrabRelQuat = GetOwner()->GetActorQuat().Inverse() * H.Grip->GetComponentQuat();
	bUnlatched = false;
	bLockedReportedThisGrab = false;
	H.SavedParent = H.Mesh->GetAttachParent();
	H.SavedRelative = H.Mesh->GetRelativeTransform();
	H.Mesh->AttachToComponent(GrabPoint[Side], FAttachmentTransformRules::SnapToTargetNotIncludingScale);
	// the grab point is aligned to the controller grip frame; HandOffset / HandRotation place the mannequin hand (palm down on the lever,
	// forearm pointing at the door). Offsets are authored for the right hand, the left one is mirrored in Y.
	const FVector Loc(HandOffset.X, Hand == 1 ? HandOffset.Y : -HandOffset.Y, HandOffset.Z);
	const FQuat Rot = HandRotation.Quaternion();
	H.Mesh->SetRelativeLocationAndRotation(Loc, Rot);
	Pulse(Hand, 0.35f, 0.05f);
}

void UCrisisDoorHandleComponent::EndHold()
{
	if (HeldHand < 0)
	{
		return;
	}
	FHandRef& H = Hands[HeldHand];
	if (H.Mesh && H.SavedParent)
	{
		H.Mesh->AttachToComponent(H.SavedParent, FAttachmentTransformRules::KeepRelativeTransform);
		H.Mesh->SetRelativeTransform(H.SavedRelative);
	}
	H.SavedParent = nullptr;
	SetGraspPose(H.Mesh, 0.f);
	Pulse(HeldHand, 0.2f, 0.04f);
	HeldHand = -1;
	bUnlatched = false;
}

void UCrisisDoorHandleComponent::ApplyAngle()
{
	if (AActor* Owner = GetOwner())
	{
		const FRotator Want(0.f, ClosedYaw + DoorAngle, 0.f);
		if (!Owner->GetActorRotation().Equals(Want, 0.01f))
		{
			Owner->SetActorRotation(Want, ETeleportType::TeleportPhysics);
		}
	}
}

void UCrisisDoorHandleComponent::StepDoor(float Dt, bool bDrive, float Want, APawn* Pawn)
{
	AActor* Owner = GetOwner();
	const float Lo = FMath::Min(0.f, OpenAngle), Hi = FMath::Max(0.f, OpenAngle);
	const bool bOpensPositive = OpenAngle >= 0.f;

	// samples of things that can push the door: camera + both hands
	FVector Pts[3] = {FVector::ZeroVector, FVector::ZeroVector, FVector::ZeroVector};
	const bool bPts = Pawn && Camera.IsValid() && Hands[0].Grip && Hands[1].Grip;
	if (bPts)
	{
		Pts[0] = Camera->GetComponentLocation();
		Pts[1] = Hands[0].Grip->GetComponentLocation();
		Pts[2] = Hands[1].Grip->GetComponentLocation();
	}
	const float SafeDt = FMath::Max(Dt, 1e-4f);
	const float TargetOmega = bWasDriven && bDrive ? FMath::Clamp(FMath::FindDeltaAngleDegrees(PreviousDriveWant, Want) / SafeDt, -MaxSwingSpeed, MaxSwingSpeed) : 0.f;
	PreviousDriveWant = Want;
	bWasDriven = bDrive;

	if (bPinned)
	{
		if (bUnlatched && !bLocked)
		{
			bPinned = false;   // lever pressed: the latch lets go
		}
		else
		{
			DoorAngle = 0.f;
			Omega = 0.f;
			if (bPts) { for (int32 i = 0; i < 3; ++i) { PrevPts[i] = Pts[i]; } bHavePrev = true; }
			return;
		}
	}

	// body / hand push (needs the door unlatched)
	if (bPts && bHavePrev && !(bLocked && FMath::Abs(DoorAngle) < 0.5f))
	{
		const FRotator DoorRot(0.f, ClosedYaw + DoorAngle, 0.f);
		const FVector Hinge = Owner->GetActorLocation();
		const FVector Dir = DoorRot.RotateVector(FVector(0, 1, 0));
		const FVector Nrm = DoorRot.RotateVector(FVector(1, 0, 0));
		for (int32 i = 0; i < 3; ++i)
		{
			if (i > 0 && HeldHand == i - 1) { continue; }   // the hand that holds the lever drives the door through the joint instead
			const FVector Rel = Pts[i] - Hinge;
			const float Along = FVector::DotProduct(Rel, Dir), Across = FVector::DotProduct(Rel, Nrm);
			if (Along > 8.f && Along < DoorWidth + 6.f && FMath::Abs(Across) < (i == 0 ? BodyPushRadius : HandPushRadius) && Rel.Z > -20.f && Rel.Z < DoorHeight)
			{
				const FVector V = (Pts[i] - PrevPts[i]) / SafeDt;
				if (V.SizeSquared() > 450.f * 450.f) { continue; }   // teleport / tracking jump, not a push
				const float Vn = FVector::DotProduct(V, Nrm);
				const bool bToward = (Across > 0.f && Vn < 0.f) || (Across < 0.f && Vn > 0.f);
				if (bToward)
				{
					const float WPush = FMath::Clamp(-Vn / FMath::Max(Along, 20.f) * 57.2958f, -200.f, 200.f);
					Omega = WPush > 0.f ? FMath::Max(Omega, WPush) : FMath::Min(Omega, WPush);
				}
			}
		}
	}
	if (bPts) { for (int32 i = 0; i < 3; ++i) { PrevPts[i] = Pts[i]; } bHavePrev = true; }

	// integrate with small fixed sub-steps
	float Remaining = FMath::Min(Dt, 0.1f);
	while (Remaining > 1e-5f)
	{
		const float H = FMath::Min(Remaining, 1.f / 90.f);
		Remaining -= H;
		float Alpha = 0.f;
		if (bDrive)
		{
			// Damped hand joint with tracked target velocity: follows a push/pull without the old slow spring lag.
			Alpha += HandSpring * (Want - DoorAngle) + HandDamping * (TargetOmega - Omega);
			Alpha = FMath::Clamp(Alpha, -18000.f, 18000.f);
		}
		else
		{
			Alpha += -FreeDamping * Omega;
			if (!bUnlatched && FMath::Abs(DoorAngle) < SnapCloseAngle)
			{
				Alpha += -LatchPull * DoorAngle - 0.1f * LatchPull * 0.2f * Omega;   // latch ramp pulls the door shut
			}
			const float Fr = HingeFriction * H;
			Omega = FMath::Abs(Omega) <= Fr ? 0.f : Omega - FMath::Sign(Omega) * Fr;
		}
		Omega += Alpha * H;
		if (bDrive) Omega = FMath::Clamp(Omega, -MaxSwingSpeed, MaxSwingSpeed);
		DoorAngle += Omega * H;

		// hard stops: closed (frame) and fully open (wall)
		const bool bBelowClosed = bOpensPositive ? (DoorAngle <= 0.f && Omega <= 0.f) : (DoorAngle >= 0.f && Omega >= 0.f);
		const bool bHitOpen = bOpensPositive ? (DoorAngle >= Hi && Omega >= 0.f) : (DoorAngle <= Lo && Omega <= 0.f);
		if (bBelowClosed)
		{
			DoorAngle = 0.f;
			if (!bUnlatched && FMath::Abs(Omega) < LatchSpeed)
			{
				Omega = 0.f;
				bPinned = true;
				Pulse(HeldHand >= 0 ? HeldHand : 1, 0.25f, 0.04f);
				break;
			}
			Omega = FMath::Abs(Omega) < 25.f ? 0.f : -Omega * StopRestitution;
		}
		else if (bHitOpen)
		{
			DoorAngle = bOpensPositive ? Hi : Lo;
			Omega = FMath::Abs(Omega) < 25.f ? 0.f : -Omega * StopRestitution;
		}
	}
}

void UCrisisDoorHandleComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	AActor* Owner = GetOwner();
	UWorld* W = GetWorld();
	if (!Owner || !W || !bVisualsBuilt)
	{
		return;
	}
	const double Now = W->GetTimeSeconds();
	for (int32 i = 0; i < 2; ++i)
	{
		if (PulseEnd[i] > 0.0 && Now > PulseEnd[i])
		{
			PulseEnd[i] = 0.0;
			if (APlayerController* PC = UGameplayStatics::GetPlayerController(W, 0))
			{
				PC->SetHapticsByValue(0.f, 0.f, i == 0 ? EControllerHand::Left : EControllerHand::Right);
			}
		}
	}

	ResolvePawn();
	APawn* Pawn = CachedPawn.Get();
	const bool bHaveHands = Pawn && Hands[0].Grip && Hands[1].Grip && Hands[0].Mesh && Hands[1].Mesh;

	// cheap early-out: nothing to do when the player is far away and the door is idle
	if (HeldHand < 0)
	{
		const bool bSettling = FMath::Abs(Omega) > 0.01f || (!bPinned && !bUnlatched && FMath::Abs(DoorAngle) > 0.01f && FMath::Abs(DoorAngle) < SnapCloseAngle);
		const bool bLeverMoving = HandleAlpha > 0.001f;
		const bool bNear = bHaveHands && FVector::DistSquared(Owner->GetActorLocation(), Pawn->GetActorLocation()) < FMath::Square(DoorWidth + 700.f);
		if (!bSettling && !bLeverMoving && !bNear)
		{
			return;
		}
	}

	float GripVal[2] = {0.f, 0.f};
	bool bEdge[2] = {false, false};
	if (bHaveHands)
	{
		for (int32 h = 0; h < 2; ++h)
		{
			GripVal[h] = ReadGrip(h == 1);
			const bool bDown = GripVal[h] > GripThreshold;
			bEdge[h] = bDown && !Hands[h].bPrevGrip;
			Hands[h].bPrevGrip = bDown;
		}
	}

	bool bWantHover = false;
	bool bDrive = false;
	float DriveWant = DoorAngle;
	if (CVarDoorDebug.GetValueOnGameThread() && bHaveHands && W->GetTimeSeconds() - LastDebugLog > 1.0)
	{
		LastDebugLog = W->GetTimeSeconds();
		UE_LOG(LogTemp, Log, TEXT("[DoorHandle %s] held=%d grip L=%.2f R=%.2f alpha=%.2f unlatched=%d angle=%.1f dist0R=%.1f dist1R=%.1f"), *Owner->GetName(), HeldHand,
			GripVal[0], GripVal[1], HandleAlpha, bUnlatched ? 1 : 0, DoorAngle,
			FVector::Dist(Hands[1].Grip->GetComponentLocation(), LeverWorld(0)), FVector::Dist(Hands[1].Grip->GetComponentLocation(), LeverWorld(1)));
	}
	if (HeldHand < 0)
	{
		if (bHaveHands)
		{
			for (int32 h = 0; h < 2 && HeldHand < 0; ++h)
			{
				const FVector P = Hands[h].Grip->GetComponentLocation();
				float Best = TNumericLimits<float>::Max();
				int32 BestSide = 0;
				for (int32 s = 0; s < 2; ++s)
				{
					const float D = FVector::Dist(P, LeverWorld(s));
					if (D < Best) { Best = D; BestSide = s; }
				}
				if (Best < HoverRadius) { bWantHover = true; }
				// only a free hand (mesh still on its controller) can grab, and only on a fresh squeeze
				if (bEdge[h] && Best < GrabRadius && Hands[h].Mesh->GetAttachParent() == Hands[h].Grip)
				{
					BeginHold(h, BestSide);
				}
			}
		}
	}
	else
	{
		bWantHover = true;
		SetGraspPose(Hands[HeldHand].Mesh, 1.f);
		const FVector RealHand = Hands[HeldHand].Grip->GetComponentLocation();
		const FVector Lever = LeverWorld(HeldSide);
		float CamDist = 0.f;
		if (Camera.IsValid())
		{
			const FVector C = Camera->GetComponentLocation();
			const FVector D = FVector(C.X - Lever.X, C.Y - Lever.Y, 0.f);
			CamDist = D.Size();
		}
		if (GripVal[HeldHand] < GripThreshold * 0.7f || FVector::Dist(RealHand, Lever) > MaxHandDistance || CamDist > TeleportReleaseDistance)
		{
			EndHold();
		}
		else
		{
			// lever follows the real hand going down
			float Raw = FMath::Clamp((GrabHandZ - RealHand.Z) / FMath::Max(1.f, DownTravel), 0.f, 1.f);
			{
				// wrist twist about the lever axis (door X) also presses the lever, in either direction
				const FQuat GripRel = Owner->GetActorQuat().Inverse() * Hands[HeldHand].Grip->GetComponentQuat();
				const FQuat Dq = GripRel * GrabRelQuat.Inverse();
				float Tw = FMath::RadiansToDegrees(2.f * FMath::Atan2(Dq.X, FMath::Abs(Dq.W)));
				Raw = FMath::Max(Raw, FMath::Clamp(FMath::Abs(Tw) / FMath::Max(1.f, TwistTravel), 0.f, 1.f));
			}
			float Target = Raw;
			if (bLocked)
			{
				Target = FMath::Min(Raw, LockedMaxAlpha);
				if (Raw >= LockedMaxAlpha && !bLockedReportedThisGrab)
				{
					bLockedReportedThisGrab = true;
					FireEvent(2);
					Pulse(HeldHand, 1.f, 0.25f);
				}
			}
			HandleAlpha = FMath::FInterpTo(HandleAlpha, Target, DeltaTime, 22.f);
			if (!bUnlatched && HandleAlpha > LatchDownAlpha && !bLocked)
			{
				bUnlatched = true;
				Pulse(HeldHand, 0.6f, 0.07f);
			}
			else if (bUnlatched && HandleAlpha < LatchUpAlpha)
			{
				bUnlatched = false;
				Pulse(HeldHand, 0.3f, 0.05f);
			}

			if ((bUnlatched && !bLocked) || !bPinned)
			{
				bDrive = true;
				const FVector Rel = FRotator(0.f, -ClosedYaw, 0.f).RotateVector(RealHand - Owner->GetActorLocation());
				if (FVector2D(Rel.X, Rel.Y).Size() > 15.f)
				{
					DriveWant = FMath::Clamp(FMath::RadiansToDegrees(FMath::Atan2(-Rel.X, Rel.Y)), FMath::Min(0.f, OpenAngle), FMath::Max(0.f, OpenAngle));
				}
			}

			// body tether: the player can't walk away from the hand that is stuck on the handle
			if (Camera.IsValid() && CamDist > TetherRadius && Pawn)
			{
				const FVector C = Camera->GetComponentLocation();
				const FVector Dir = FVector(C.X - Lever.X, C.Y - Lever.Y, 0.f).GetSafeNormal();
				Pawn->AddActorWorldOffset(-Dir * (CamDist - TetherRadius), false);
			}
		}
	}

	if (HeldHand < 0)
	{
		HandleAlpha = FMath::FInterpTo(HandleAlpha, 0.f, DeltaTime, 12.f);
		if (HandleAlpha < 0.002f) { HandleAlpha = 0.f; }
	}
	StepDoor(DeltaTime, bDrive, DriveWant, Pawn);

	// lever pose + hover colour
	for (int32 s = 0; s < 2; ++s)
	{
		if (Pivot[s])
		{
				// the lever tip (local -Y) must drop: pick the rotation direction numerically instead of trusting FRotator's roll sign
				const float Probe = FQuat(FVector(1, 0, 0), 0.1f).RotateVector(FVector(0, -1, 0)).Z;
				const float Sign = Probe < 0.f ? 1.f : -1.f;
				Pivot[s]->SetRelativeRotation(FQuat(FVector(1, 0, 0), Sign * FMath::DegreesToRadians(HandleAlpha * MaxLeverAngle)));
		}
	}
	if (bWantHover != bHover)
	{
		bHover = bWantHover;
		UMaterialInterface* M = bHover && HandleHoverMaterial ? HandleHoverMaterial.Get() : HandleMaterial.Get();
		if (M)
		{
			for (UStaticMeshComponent* C : LeverMeshes)
			{
				C->SetMaterial(0, M);
			}
		}
	}

	ApplyAngle();
	if (!bOpenReported && FMath::Abs(DoorAngle) > 5.f)
	{
		bOpenReported = true;
		FireEvent(0);
	}
	else if (bOpenReported && bPinned)
	{
		bOpenReported = false;
		FireEvent(1);
	}
}
