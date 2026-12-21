#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "CrisisPropCluster.generated.h"

class UStaticMesh;
class UMaterialInterface;
class UHierarchicalInstancedStaticMeshComponent;

/** One mesh + all of its placements (data driven; the cluster builds one hierarchical instanced mesh per batch). */
USTRUCT(BlueprintType)
struct FCrisisPropBatch
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Props") TObjectPtr<UStaticMesh> Mesh = nullptr;
	/** Actor-local transforms (the cluster actor sits at the world origin). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Props") TArray<FTransform> Transforms;
	/** Optional material per slot name (e.g. alternative fabric colour). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Props") TMap<FName, TObjectPtr<UMaterialInterface>> SlotMaterials;
	/** true: simple collision of the mesh blocks the player; false: no collision (clutter, wall decorations). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Props") bool bCollision = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Props") bool bCastShadow = false;
	/** Free tag for tools (room type, "Damage", "Decor" ...). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Props") FName Group;
	/** > 0: instances are culled beyond this distance (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Props") float CullDistance = 0.f;
};

/**
 * Container of instanced, non-interactive props for one floor / area. Builds its components in OnConstruction, so the props are
 * visible in the editor and in game, cost one draw call per mesh+material batch cluster instead of one per actor, and the placement
 * stays inspectable data (Batches).
 */
UCLASS(Blueprintable)
class CRISISRUNTIMETOOLS_API ACrisisPropCluster : public AActor
{
	GENERATED_BODY()

public:
	ACrisisPropCluster();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Props") TArray<FCrisisPropBatch> Batches;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Props") FName ClusterName;
	/** Only used by tools: show/hide all batches whose Group matches (e.g. toggle damage props per scenario). */
	UFUNCTION(BlueprintCallable, Category = "Props") void SetGroupEnabled(FName Group, bool bEnabled);

	UFUNCTION(CallInEditor, Category = "Props") void Rebuild();
	UFUNCTION(BlueprintPure, Category = "Props") int32 GetInstanceCount() const;

	virtual void OnConstruction(const FTransform& Transform) override;
	/** PIE / Simulate duplicate the actor without its transient components: rebuild them here. */
	virtual void PostInitializeComponents() override;
	virtual void BeginPlay() override;

private:
	UPROPERTY(Transient) TArray<TObjectPtr<UHierarchicalInstancedStaticMeshComponent>> Built;
};

/**
 * Debug label switch: every actor with the tag "DebugLabel" keeps its TextRender components hidden unless bShowDebugLabels is true
 * (developer overlay: EventIds, score values, hazard names ...). Realistic signage is not tagged and stays visible.
 */
UCLASS(Blueprintable)
class CRISISRUNTIMETOOLS_API ACrisisDebugLabels : public AActor
{
	GENERATED_BODY()

public:
	ACrisisDebugLabels();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Debug") bool bShowDebugLabels = false;

	UFUNCTION(BlueprintCallable, CallInEditor, Category = "Debug") void ApplyVisibility();

	virtual void BeginPlay() override;
	virtual void OnConstruction(const FTransform& Transform) override;
#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& E) override;
#endif
};
