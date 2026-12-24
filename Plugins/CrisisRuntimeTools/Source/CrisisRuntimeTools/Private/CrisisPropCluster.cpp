#include "CrisisPropCluster.h"

#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Components/SceneComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/StaticMesh.h"
#include "EngineUtils.h"
#include "Materials/MaterialInterface.h"

ACrisisPropCluster::ACrisisPropCluster()
{
	PrimaryActorTick.bCanEverTick = false;
	USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	Root->SetMobility(EComponentMobility::Static);
	SetRootComponent(Root);
}

void ACrisisPropCluster::Rebuild()
{
	for (UHierarchicalInstancedStaticMeshComponent* C : Built)
	{
		if (C)
		{
			C->DestroyComponent();
		}
	}
	Built.Reset();

	for (int32 i = 0; i < Batches.Num(); ++i)
	{
		const FCrisisPropBatch& B = Batches[i];
		if (!B.Mesh || B.Transforms.Num() == 0)
		{
			continue;
		}
		UHierarchicalInstancedStaticMeshComponent* C = NewObject<UHierarchicalInstancedStaticMeshComponent>(this, NAME_None, RF_Transient);
		C->SetMobility(EComponentMobility::Static);
		C->SetStaticMesh(B.Mesh);
		// everything larger than a cup throws a shadow; glass does not
		const UMaterialInterface* First = B.Mesh->GetMaterial(0);
		C->SetCastShadow(B.bCastShadow || (B.Mesh->GetBounds().SphereRadius > 13.f && !(First && First->GetBlendMode() != BLEND_Opaque && First->GetBlendMode() != BLEND_Masked)));
		C->SetCollisionProfileName(B.bCollision ? TEXT("BlockAll") : TEXT("NoCollision"));
		C->SetCanEverAffectNavigation(B.bCollision);
		if (B.CullDistance > 0.f)
		{
			C->SetCullDistances(0, FMath::RoundToInt(B.CullDistance));
		}
		C->ComponentTags.Add(B.Group);
		for (const TPair<FName, TObjectPtr<UMaterialInterface>>& P : B.SlotMaterials)
		{
			const int32 Slot = B.Mesh->GetMaterialIndex(P.Key);
			if (Slot != INDEX_NONE && P.Value)
			{
				C->SetMaterial(Slot, P.Value);
			}
		}
		C->SetupAttachment(GetRootComponent());
		C->RegisterComponent();
		C->AddInstances(B.Transforms, false, false);
		C->BuildTreeIfOutdated(true, true);
		Built.Add(C);
	}
}

int32 ACrisisPropCluster::GetInstanceCount() const
{
	int32 N = 0;
	for (const FCrisisPropBatch& B : Batches)
	{
		N += B.Transforms.Num();
	}
	return N;
}

void ACrisisPropCluster::SetGroupEnabled(FName Group, bool bEnabled)
{
	for (UHierarchicalInstancedStaticMeshComponent* C : Built)
	{
		if (C && C->ComponentTags.Contains(Group))
		{
			C->SetVisibility(bEnabled);
			C->SetCollisionEnabled(bEnabled ? ECollisionEnabled::QueryAndPhysics : ECollisionEnabled::NoCollision);
		}
	}
}

void ACrisisPropCluster::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	Rebuild();
}

void ACrisisPropCluster::PostInitializeComponents()
{
	Super::PostInitializeComponents();
	if (Built.Num() == 0)
	{
		Rebuild();
	}
}

void ACrisisPropCluster::BeginPlay()
{
	Super::BeginPlay();
	if (Built.Num() == 0 && Batches.Num() > 0)
	{
		Rebuild();
	}
}

// ------------------------------------------------------------------------------------------------ debug labels
ACrisisDebugLabels::ACrisisDebugLabels()
{
	PrimaryActorTick.bCanEverTick = false;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
}

void ACrisisDebugLabels::ApplyVisibility()
{
	UWorld* W = GetWorld();
	if (!W)
	{
		return;
	}
	for (TActorIterator<AActor> It(W); It; ++It)
	{
		AActor* A = *It;
		if (!A || !A->ActorHasTag(TEXT("DebugLabel")))
		{
			continue;
		}
		TArray<UTextRenderComponent*> Texts;
		A->GetComponents<UTextRenderComponent>(Texts);
		for (UTextRenderComponent* T : Texts)
		{
			T->SetVisibility(bShowDebugLabels);
			T->SetHiddenInGame(!bShowDebugLabels);
		}
		if (Texts.Num() > 0 && A->GetClass()->GetName().StartsWith(TEXT("TextRenderActor")))
		{
			A->SetActorHiddenInGame(!bShowDebugLabels);
		}
	}
}

void ACrisisDebugLabels::BeginPlay()
{
	Super::BeginPlay();
	ApplyVisibility();
}

void ACrisisDebugLabels::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
}

#if WITH_EDITOR
void ACrisisDebugLabels::PostEditChangeProperty(FPropertyChangedEvent& E)
{
	Super::PostEditChangeProperty(E);
	ApplyVisibility();
}
#endif
