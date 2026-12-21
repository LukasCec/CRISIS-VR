#include "CrisisHandColliderComponent.h"

#include "Components/SceneComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "CollisionQueryParams.h"
#include "CollisionShape.h"
#include "Components/SkeletalMeshComponent.h"
#include "Animation/AnimInstance.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "EnhancedPlayerInput.h"
#include "InputAction.h"
#include "InputCoreTypes.h"
#include "UObject/UnrealType.h"

namespace {
 float CurrentHandGrip(AActor* Owner, int32 Hand) {
  APawn* Pawn=Cast<APawn>(Owner);
  APlayerController* PC=Pawn?Cast<APlayerController>(Pawn->GetController()):nullptr;
  if(!PC) return 0.f;
  const TCHAR* Side=Hand==0?TEXT("Left"):TEXT("Right");
  float V=PC->GetInputAnalogKeyState(FKey(*FString::Printf(TEXT("OculusTouch_%s_Grip_Axis"),Side)));
  if(auto* EI=Cast<UEnhancedPlayerInput>(PC->PlayerInput)) {
   const FString Paths[]={FString::Printf(TEXT("/Game/Scenarios/Fire/Equipment/IA_Extinguisher%d.IA_Extinguisher%d"),Hand,Hand),FString::Printf(TEXT("/Game/XRFramework/Input/Actions/IA_Grab_%s_Pressed.IA_Grab_%s_Pressed"),Side,Side)};
   for(const FString& P:Paths) if(const UInputAction* A=LoadObject<UInputAction>(nullptr,*P)) V=FMath::Max(V,EI->GetActionValue(A).GetMagnitude());
  }
  return FMath::Clamp(V,0.f,1.f);
 }
}

UCrisisHandColliderComponent::UCrisisHandColliderComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickGroup = TG_PostUpdateWork;
}

void UCrisisHandColliderComponent::BeginPlay()
{
	Super::BeginPlay();
	Resolve();
}

void UCrisisHandColliderComponent::Resolve()
{
	AActor* Owner = GetOwner();
	if (!Owner)
	{
		return;
	}
	TArray<USceneComponent*> Comps;
	Owner->GetComponents<USceneComponent>(Comps);
	for (USceneComponent* C : Comps)
	{
		const FString N = C->GetName();
		if (N == TEXT("MotionControllerLeftGrip")) { Hands[0].Grip = C; }
		else if (N == TEXT("MotionControllerRightGrip")) { Hands[1].Grip = C; }
		else if (N == TEXT("HandLeft")) { Hands[0].Mesh = C; }
		else if (N == TEXT("HandRight")) { Hands[1].Mesh = C; }
	}
	for (FHand& H : Hands)
	{
		if (H.Mesh)
		{
			H.BaseRelLoc = H.Mesh->GetRelativeLocation();
		}
	}
	bResolved = Hands[0].Grip && Hands[1].Grip && Hands[0].Mesh && Hands[1].Mesh;
}

void UCrisisHandColliderComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	UWorld* W = GetWorld();
	AActor* Owner = GetOwner();
	if (!W || !Owner)
	{
		return;
	}
	if (!bResolved)
	{
		Resolve();
		if (!bResolved)
		{
			return;
		}
	}

	FCollisionQueryParams Params(SCENE_QUERY_STAT(CrisisHand), false, Owner);
	const FCollisionShape Sphere = FCollisionShape::MakeSphere(HandRadius);

	for (FHand& H : Hands)
	{
		if (H.Mesh->GetAttachParent() != H.Grip)
		{
			H.bInit = false;   // held by something else (door handle...): not ours
			H.LastOffset = 0.f;
			continue;
		}
		const FVector Real = H.Grip->GetComponentLocation();
		if (!bCollisionEnabled || !H.bInit || FVector::DistSquared(H.Vis, Real) > MaxOffset * MaxOffset)
		{
			H.Vis = Real;
			H.bInit = true;
		}
		else
		{
			// move the visible hand towards the tracked one, stopping at / sliding along blocking geometry
			FVector From = H.Vis;
			FVector To = Real;
			FHitResult Hit;
			for (int32 Iter = 0; Iter < 2; ++Iter)
			{
				if ((To - From).IsNearlyZero(0.01f))
				{
					break;
				}
				if (W->SweepSingleByChannel(Hit, From, To, FQuat::Identity, ECC_Pawn, Sphere, Params))
				{
					if (Hit.bStartPenetrating)
					{
						From += Hit.Normal * (Hit.PenetrationDepth + 0.1f);
						continue;
					}
					From = Hit.Location + Hit.Normal * 0.05f;
					const FVector Rest = To - From;
					To = From + (Rest - FVector::DotProduct(Rest, Hit.Normal) * Hit.Normal);   // slide along the surface
				}
				else
				{
					From = To;
					break;
				}
			}
			H.Vis = From;
		}
		const FVector Corr = H.Vis - Real;
		// Manual handle poses must not stick after release, including when an input context changes.
		if (auto* Skel=Cast<USkeletalMeshComponent>(H.Mesh)) if(auto* AI=Skel->GetAnimInstance())
			if(auto* P=FindFProperty<FNumericProperty>(AI->GetClass(),TEXT("PoseAlphaGrasp")))
				P->SetFloatingPointPropertyValue(P->ContainerPtrToValuePtr<void>(AI),CurrentHandGrip(Owner, &H == &Hands[1] ? 1 : 0));
		H.LastOffset = Corr.Size();
		const FVector Local = H.Grip->GetComponentTransform().InverseTransformVectorNoScale(Corr);
		H.Mesh->SetRelativeLocation(H.BaseRelLoc + Local);
	}
}
