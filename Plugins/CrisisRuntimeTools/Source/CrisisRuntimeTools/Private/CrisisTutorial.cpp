#include "CrisisTutorial.h"
#include "CrisisLanguage.h"

#include "Camera/CameraComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "CrisisDoorHandleComponent.h"
#include "CrisisPerson.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInterface.h"
#include "Sound/SoundBase.h"
#include "UObject/StructOnScope.h"
#include "UObject/UnrealType.h"

ACrisisTutorial::ACrisisTutorial()
{
	PrimaryActorTick.bCanEverTick = true;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
}

void ACrisisTutorial::SetLocked(AActor* Door, bool bLocked)
{
	if (!Door)
	{
		return;
	}
	if (UFunction* F = Door->FindFunction(TEXT("SetLocked")))
	{
		FStructOnScope Args(F);
		for (TFieldIterator<FBoolProperty> P(F); P; ++P)
		{
			if (P->HasAnyPropertyFlags(CPF_Parm))
			{
				P->SetPropertyValue_InContainer(Args.GetStructMemory(), bLocked);
			}
		}
		Door->ProcessEvent(F, Args.GetStructMemory());
	}
	if (UCrisisDoorHandleComponent* H = Door->FindComponentByClass<UCrisisDoorHandleComponent>())
	{
		H->SetDoorLocked(bLocked);
	}
}

void ACrisisTutorial::BeginPlay()
{
	Super::BeginPlay();
	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	for (int32 i = 0; i < Steps.Num(); ++i)
	{
		UTextRenderComponent* T = NewObject<UTextRenderComponent>(this);
		T->SetupAttachment(GetRootComponent());
		T->RegisterComponent();
		T->SetWorldTransform(Steps[i].Board);
		T->SetHorizontalAlignment(EHTA_Center);
		T->SetVerticalAlignment(EVRTA_TextCenter);
		T->SetWorldSize(9.f);
		T->SetCastShadow(false);
		if (TextMaterial)
		{
			T->SetTextMaterial(TextMaterial);
		}
		Texts.Add(T);
		UStaticMeshComponent* B = NewObject<UStaticMeshComponent>(this);
		B->SetupAttachment(T);
		B->RegisterComponent();
		B->SetStaticMesh(Cube);
		B->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		B->SetCastShadow(false);
		B->SetRelativeLocation(FVector(-1.2, 0, 0));
		if (BackMaterial)
		{
			B->SetMaterial(0, BackMaterial);
		}
		Backs.Add(B);
		ShowBoard(i, false);
		T->SetVisibility(i == 0, true);
	}
}

void ACrisisTutorial::ShowBoard(int32 Index, bool bDone)
{
	UTextRenderComponent* T = Texts[Index];
	const FString Body = Steps[Index].Text.Replace(TEXT("|"), TEXT("\n"));
	UCrisisLanguage::Write(T, Body);
	if (bDone)
	{
		T->SetText(FText::FromString(T->Text.ToString() + TEXT("\n") + UCrisisLanguage::Translate(TEXT("DONE"))));
	}
	T->SetTextRenderColor(bDone ? FColor(120, 255, 140) : FColor::White);
	const FVector Size = T->GetTextLocalSize();
	Backs[Index]->SetRelativeScale3D(FVector(0.01, (Size.Y + 14) / 100.0, (Size.Z + 12) / 100.0));
	T->SetVisibility(true, true);
}

bool ACrisisTutorial::IsDoing(const FCrisisTutorialStep& S, const FVector& Head, float Dt) const
{
	const bool bInside = Head.X > S.AreaMin.X && Head.X < S.AreaMax.X && Head.Y > S.AreaMin.Y && Head.Y < S.AreaMax.Y;
	const UCrisisDoorHandleComponent* Door = S.Target ? S.Target->FindComponentByClass<UCrisisDoorHandleComponent>() : nullptr;
	switch (S.Kind)
	{
	case ECrisisTutorialKind::Reach:
		return bInside;
	case ECrisisTutorialKind::OpenDoor:
		return Door && Door->IsDoorOpen();
	case ECrisisTutorialKind::Crouch:
		return bInside && Head.Z < S.AreaMax.Z;
	case ECrisisTutorialKind::TouchDoor:
	{
		if (!Door)
		{
			return false;
		}
		const FVector A = S.Target->GetActorLocation(), B = Door->GetFreeEdge();
		TArray<USceneComponent*> Parts;
		UGameplayStatics::GetPlayerPawn(this, 0)->GetComponents(Parts);
		for (const USceneComponent* C : Parts)
		{
			const FString N = C->GetName();
			if (N != TEXT("MotionControllerLeftGrip") && N != TEXT("MotionControllerRightGrip"))
			{
				continue;
			}
			const FVector H = C->GetComponentLocation();
			if (H.Z > A.Z + 40.f && H.Z < A.Z + 200.f && FMath::PointDistToSegment(FVector(H.X, H.Y, 0), FVector(A.X, A.Y, 0), FVector(B.X, B.Y, 0)) < 14.f)
			{
				if (APlayerController* PC = UGameplayStatics::GetPlayerController(this, 0))      // the same buzz as a hot door in the scenarios
				{
					PC->PlayDynamicForceFeedback(0.5f, 0.1f, true, true, true, true);
				}
				return true;
			}
		}
		return false;
	}
	case ECrisisTutorialKind::Person:
	{
		const ACrisisPerson* P = Cast<ACrisisPerson>(S.Target);
		return P && P->State == ECrisisPersonState::Following;
	}
	}
	return false;
}

void ACrisisTutorial::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const APawn* Pawn = UGameplayStatics::GetPlayerPawn(this, 0);
	const UCameraComponent* Cam = Pawn ? Pawn->FindComponentByClass<UCameraComponent>() : nullptr;
	if (!Cam)
	{
		return;
	}
	if (Start < 1.f)
	{
		// the doors initialise themselves first
		Start += DeltaSeconds;
		if (Start >= 1.f)
		{
			for (const FCrisisTutorialStep& S : Steps)
			{
				SetLocked(S.Unlocks, true);
			}
		}
		return;
	}
	if (Leave >= 0.f)
	{
		Leave += DeltaSeconds;
		if (Leave > 5.f && !bFinished)
		{
			bFinished = true;
			UGameplayStatics::OpenLevel(this, NextLevel);
		}
		return;
	}
	if (!Steps.IsValidIndex(Current))
	{
		return;
	}
	const FCrisisTutorialStep& S = Steps[Current];
	Held = IsDoing(S, Cam->GetComponentLocation(), DeltaSeconds) ? Held + DeltaSeconds : 0.f;
	if (Held <= S.Seconds)
	{
		return;
	}
	Held = 0.f;
	ShowBoard(Current, true);
	SetLocked(S.Unlocks, false);
	if (DoneSound)
	{
		UGameplayStatics::PlaySound2D(this, DoneSound, 0.6f);
	}
	++Current;
	if (Steps.IsValidIndex(Current))
	{
		ShowBoard(Current, false);
	}
	else
	{
		Leave = 0.f;
	}
}
