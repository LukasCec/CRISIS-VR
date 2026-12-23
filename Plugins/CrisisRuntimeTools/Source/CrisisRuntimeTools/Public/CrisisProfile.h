#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Engine/World.h"
#include "GameFramework/SaveGame.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "CrisisProfile.generated.h"

/** Why the next session is what it is: skills before and after, level and a sentence for the player. */
USTRUCT(BlueprintType)
struct FCrisisProfileRun
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Profile") FString SessionId;
	/** 1 fire, 2 gas, 3 earthquake. */
	UPROPERTY(BlueprintReadOnly, Category = "Profile") int32 Scenario = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Profile") bool bAdaptive = false;
	UPROPERTY(BlueprintReadOnly, Category = "Profile") bool bCritical = false;
	UPROPERTY(BlueprintReadOnly, Category = "Profile") TArray<float> Result;
	UPROPERTY(BlueprintReadOnly, Category = "Profile") TArray<float> Before;
	UPROPERTY(BlueprintReadOnly, Category = "Profile") TArray<float> After;
	UPROPERTY(BlueprintReadOnly, Category = "Profile") int32 LevelBefore = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Profile") int32 LevelAfter = 0;
	/** Index of the weakest skill. */
	UPROPERTY(BlueprintReadOnly, Category = "Profile") int32 Focus = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Profile") FString Reason;
	/** Situations that were part of this session. */
	UPROPERTY(BlueprintReadOnly, Category = "Profile") TArray<FName> Cards;
	UPROPERTY(BlueprintReadOnly, Category = "Profile") int32 Hints = 0;
	/** 0..100: result 40, safety 25, procedure 20, helping 15. */
	UPROPERTY(BlueprintReadOnly, Category = "Profile") int32 Score = 0;
};

UCLASS()
class CRISISRUNTIMETOOLS_API UCrisisProfileSave : public USaveGame
{
	GENERATED_BODY()

public:
	UPROPERTY() TArray<float> Skills;
	/** Level 1..5, indexed by scenario. */
	UPROPERTY() TArray<int32> Levels;
	UPROPERTY() TArray<FCrisisProfileRun> Runs;
	UPROPERTY() FString LastSessionId;
	UPROPERTY() int32 Participant = 1;
	/** Experiment: 1 = A (adaptive), 2 = B (static). Drawn in pairs, so both groups stay equally big. */
	UPROPERTY() int32 Group = 0;
};

/**
 * The player's profile behind the adaptive mode. Five skills 0..1: reaction, orientation, hazards, procedure, helping.
 * After a run every skill moves by 0.4 towards the new result. Average above 0.8 without a critical mistake = level up, below 0.5 = level down.
 * The chosen level is handed to the scenario before its actors begin play. The static mode is recorded but never changed.
 */
UCLASS()
class CRISISRUNTIMETOOLS_API UCrisisProfile : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	UFUNCTION(BlueprintPure, Category = "Profile") int32 GetLevel(int32 Scenario) const;
	UFUNCTION(BlueprintPure, Category = "Profile") TArray<float> GetSkills() const;
	UFUNCTION(BlueprintPure, Category = "Profile") TArray<FCrisisProfileRun> GetRuns() const;
	/** Index into the scenario's presets for a level. */
	UFUNCTION(BlueprintPure, Category = "Profile") static int32 PresetForLevel(int32 Scenario, int32 Level);
	UFUNCTION(BlueprintPure, Category = "Profile") static int32 NextLevel(int32 Level, float Average, bool bCritical);
	/** Applies one result to the profile (normally called by itself when a session is stored). */
	UFUNCTION(BlueprintCallable, Category = "Profile") FCrisisProfileRun ApplyResult(const FString& SessionId, int32 Scenario, bool bAdaptive, bool bCritical, const TArray<float>& Result);
	UFUNCTION(BlueprintCallable, Category = "Profile") void ResetProfile();
	/** Keeps the finished profile in its own slot and starts an empty one. */
	UFUNCTION(BlueprintCallable, Category = "Profile", meta = (WorldContext = "WorldContextObject")) static void NewParticipant(const UObject* WorldContextObject);
	UFUNCTION(BlueprintPure, Category = "Profile") int32 GetParticipant() const { return Save ? Save->Participant : 1; }
	/** The way out from a place; blind = the shortest one, whatever burns on it. */
	bool FindWay(UWorld* World, const class ACrisisDangerSystem* Danger, const FVector& From, bool bBlind, TArray<FVector>& Points) const;
	UFUNCTION(BlueprintPure, Category = "Profile") int32 GetGroup() const { return Save ? Save->Group : 0; }
	/** The closing run of the experiment: the gas house on level 3, the same for everybody and without adaptation. */
	UFUNCTION(BlueprintCallable, Category = "Profile", meta = (WorldContext = "WorldContextObject")) static void StartFinalTest(const UObject* WorldContextObject);
	UFUNCTION(BlueprintPure, Category = "Profile") bool IsFinalTest() const { return bFinalTest; }
	UFUNCTION(BlueprintPure, Category = "Profile") TArray<FVector> GetBestWay() const { return BestRoute; }
	UFUNCTION(BlueprintPure, Category = "Profile") TArray<FName> GetActiveCards() const { return Cards; }
	/** Shares of the score: result 40, safety of the way 25, procedure 20, helping 15. */
	static FIntVector4 ScoreParts(bool bSuccess, const TArray<float>& Result);
	/** Seconds without getting closer to an exit until the first hint (light), and from there to the second one (text). */
	UPROPERTY(BlueprintReadWrite, Category = "Profile") float HintSeconds = 45.f;
	UPROPERTY(BlueprintReadWrite, Category = "Profile") float SecondHintSeconds = 25.f;
	UPROPERTY(BlueprintReadOnly, Category = "Profile") int32 Hints = 0;

private:
	void OnActorsReady(const FActorsInitializedParams& Params);
	bool Tick(float Dt);
	void MeasureRoutes(UWorld* World);
	void ReadSession();
	void ShowInDebrief();
	bool IsAdaptive() const;
	void ChooseCards(UWorld* World, class ACrisisDangerSystem* Danger);
	void UpdateHints(UWorld* World, class ACrisisDangerSystem* Danger, float Dt);
	/** The way to the best exit that does not lead through fire. */
	bool BestWay(UWorld* World, const class ACrisisDangerSystem* Danger, TArray<FVector>& Points, float& Length, const FVector* Start = nullptr, bool bBlind = false) const;
	void FindBestRoute(UWorld* World, const class ACrisisDangerSystem* Danger);
	void WriteScore(int32 Score);

	UPROPERTY(Transient) TObjectPtr<UCrisisProfileSave> Save;
	FDelegateHandle ActorsHandle;
	FTSTicker::FDelegateHandle TickHandle;
	TWeakObjectPtr<UWorld> RunWorld;
	/** Shortest walk (cm) from the start to every exit, by exit id. */
	TMap<FName, float> Routes;
	float Peak = 0.f;
	bool bRoutes = false, bAnnounced = false, bPeople = false;
	FString Pending, PendingScore;
	bool bPendingGas = false;
	FIntVector4 PendingParts = FIntVector4(0, 0, 0, 0);
	TArray<FName> Cards;
	TWeakObjectPtr<class UPointLightComponent> HintLight;
	float Stuck = 0.f, WayLeft = -1.f, PathClock = 0.f, HintLightLeft = 0.f;
	int32 HintStage = 0, EventCount = 0;
	bool bCards = false, bFinalTest = false;
	/** The way the review recommends, from the start of the run. */
	TArray<FVector> BestRoute;
	FVector StartAt = FVector::ZeroVector;
	float BestRouteCm = 0.f, WalkedCm = 0.f, RouteClock = 0.f;
	int32 RouteTries = 0;
	UPROPERTY(Transient) TObjectPtr<class UCrisisRouteOverlay> Overlay;
};
