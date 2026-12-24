#include "CrisisErrand.h"

#include "Components/StaticMeshComponent.h"
#include "CrisisDanger.h"
#include "CrisisDoorHandleComponent.h"
#include "Engine/StaticMesh.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInterface.h"

static const FVector FolderSize(0.24, 0.32, 0.035);      // metres: an A4 folder

ACrisisErrand::ACrisisErrand()
{
	PrimaryActorTick.bCanEverTick = true;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
}

void ACrisisErrand::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	Build();
}

void ACrisisErrand::Build()
{
	for (UStaticMeshComponent* C : Covers) { if (C) { C->DestroyComponent(); } }
	for (UStaticMeshComponent* C : Parts) { if (C) { C->DestroyComponent(); } }
	Covers.Reset();
	Parts.Reset();
	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	auto Add = [this, Cube](USceneComponent* Parent, const FVector& At, const FVector& Size, UMaterialInterface* M)
	{
		UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this, NAME_None, RF_Transient);
		C->SetupAttachment(Parent);
		C->SetStaticMesh(Cube);
		C->SetRelativeLocation(At);
		C->SetRelativeScale3D(Size);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		if (M)
		{
			C->SetMaterial(0, M);
		}
		C->RegisterComponent();
		return C;
	};
	// a flat tray with a low rim, open towards the player (+X)
	Parts.Add(Add(RootComponent, FVector(0, 0, 0.8), FVector(0.29, 0.38, 0.016), TrayMaterial));
	Parts.Add(Add(RootComponent, FVector(-14, 0, 5), FVector(0.014, 0.38, 0.10), TrayMaterial));
	Parts.Add(Add(RootComponent, FVector(0, -18.5, 4), FVector(0.29, 0.014, 0.08), TrayMaterial));
	Parts.Add(Add(RootComponent, FVector(0, 18.5, 4), FVector(0.29, 0.014, 0.08), TrayMaterial));
	for (int32 i = 0; i < Folders.Num(); ++i)
	{
		UMaterialInterface* M = FolderMaterials.Num() ? FolderMaterials[i % FolderMaterials.Num()].Get() : nullptr;
		UStaticMeshComponent* Cover = Add(RootComponent, Folders[i].GetLocation() + FVector(0, 0, 1.8), FolderSize, M);
		Cover->SetRelativeRotation(Folders[i].GetRotation());
		Covers.Add(Cover);
		// the sheets stick out a little on three sides
		Parts.Add(Add(Cover, FVector(2.5, 0, 0), FVector(1.0, 0.94, 0.6), PaperMaterial));
		Parts.Add(Add(Cover, FVector(8, 0, 51), FVector(0.3, 0.55, 0.06), PaperMaterial));
	}
}

void ACrisisErrand::BeginPlay()
{
	Super::BeginPlay();
	Build();
	InTray.Init(false, Covers.Num());
	for (TActorIterator<ACrisisDangerSystem> It(GetWorld()); It; ++It)
	{
		Danger = *It;
	}
}

FVector ACrisisErrand::GetFolderLocation(int32 Index) const
{
	return Covers.IsValidIndex(Index) && Covers[Index] ? Covers[Index]->GetComponentLocation() : GetActorLocation();
}

void ACrisisErrand::Pulse(int32 Hand, float Amplitude)
{
	if (APlayerController* PC = UGameplayStatics::GetPlayerController(this, 0))
	{
		PC->SetHapticsByValue(Amplitude > 0.f ? 0.5f : 0.f, Amplitude, Hand == 0 ? EControllerHand::Left : EControllerHand::Right);
	}
	PulseLeft[Hand] = Amplitude > 0.f ? 0.1f : 0.f;
}

void ACrisisErrand::LetGo(int32 Hand)
{
	const int32 i = Held[Hand];
	Held[Hand] = -1;
	UStaticMeshComponent* C = Covers[i];
	const FVector At = C->GetComponentLocation();
	if (FVector::Dist2D(At, GetActorLocation()) < 34.f && FMath::Abs(At.Z - GetActorLocation().Z) < 40.f)
	{
		C->SetWorldLocationAndRotation(GetActorTransform().TransformPosition(FVector(0, 0, 3.6 + 3.8 * Done)), GetActorRotation());
		InTray[i] = true;
		++Done;
		Pulse(Hand, 0.8f);
		if (Danger && Danger->bCalm)
		{
			Danger->ShowNotice(FString::Printf(TEXT("FOLDER %d OF %d"), Done, Covers.Num()), 2.f);
		}
		return;
	}
	FHitResult Hit;
	FCollisionQueryParams Q(NAME_None, false, this);
	Q.AddIgnoredActor(UGameplayStatics::GetPlayerPawn(this, 0));
	const bool bFloor = GetWorld()->LineTraceSingleByChannel(Hit, At, At - FVector(0, 0, 400), ECC_Visibility, Q);
	C->SetWorldLocationAndRotation((bFloor ? Hit.ImpactPoint : At) + FVector(0, 0, 1.8), FRotator(0, C->GetComponentRotation().Yaw, 0));
}

void ACrisisErrand::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	for (int32 h = 0; h < 2; ++h)
	{
		if (PulseLeft[h] > 0.f && (PulseLeft[h] -= DeltaSeconds) <= 0.f)
		{
			Pulse(h, 0.f);
		}
	}
	const APawn* Pawn = UGameplayStatics::GetPlayerPawn(this, 0);
	if (!Pawn || IsHidden() || (Held[0] < 0 && Held[1] < 0 && FVector::Dist(Pawn->GetActorLocation(), GetActorLocation()) > 900.f))
	{
		return;
	}
	USceneComponent* Hand[2] = {nullptr, nullptr};
	TArray<USceneComponent*> All;
	Pawn->GetComponents(All);
	for (USceneComponent* S : All)
	{
		if (S->GetName() == TEXT("MotionControllerLeftGrip")) { Hand[0] = S; }
		if (S->GetName() == TEXT("MotionControllerRightGrip")) { Hand[1] = S; }
	}
	if (!Hand[0] || !Hand[1])
	{
		return;
	}
	for (int32 h = 0; h < 2; ++h)
	{
		const bool bGrip = (h == 0 ? bDebugGripLeft : bDebugGripRight) || UCrisisDoorHandleComponent::GripValue(GetWorld(), h == 1) > 0.6f;
		if (Held[h] < 0 && bGrip && !bPrev[h])
		{
			float Best = GrabRadius;
			for (int32 i = 0; i < Covers.Num(); ++i)
			{
				const float D = float(FVector::Dist(Hand[h]->GetComponentLocation(), Covers[i]->GetComponentLocation()));
				if (!InTray[i] && Held[1 - h] != i && D < Best)
				{
					Best = D;
					Held[h] = i;
				}
			}
			if (Held[h] >= 0)
			{
				Pulse(h, 0.5f);
			}
		}
		else if (Held[h] >= 0 && !bGrip)
		{
			LetGo(h);
		}
		bPrev[h] = bGrip;
		if (Held[h] >= 0)
		{
			Covers[Held[h]]->SetWorldLocationAndRotation(Hand[h]->GetComponentLocation() + Hand[h]->GetForwardVector() * 8.f, Hand[h]->GetComponentRotation());
		}
	}
}
