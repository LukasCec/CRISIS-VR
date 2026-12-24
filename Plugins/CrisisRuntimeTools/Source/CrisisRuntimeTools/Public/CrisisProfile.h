#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Engine/World.h"
#include "GameFramework/SaveGame.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "CrisisMoment.h"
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

/** The way of an earlier run, one point every two seconds. */
USTRUCT()
struct FCrisisGhost
{
	GENERATED_BODY()

	UPROPERTY() int32 Preset = -1;
	UPROPERTY() TArray<FVector3f> Points;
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
	/** The experiment is running: the group decides about the mode, whatever was chosen in the menu. */
	UPROPERTY() bool bExperiment = false;
	/** Best score of the daily challenge by date (YYYY-MM-DD). */
	UPROPERTY() TMap<FString, int32> DailyBest;
	/** The way walked last time, by scenario. */
	UPROPERTY() TMap<int32, FCrisisGhost> Ghosts;
	/** Where people and tools stood last time, so that the next adaptive session places them elsewhere. */
	UPROPERTY() TMap<FName, int32> LastSpots;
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
	/** Keeps the finished profile in its own slot and starts an empty one. On an untouched profile it switches between the experiment and free play. */
	UFUNCTION(BlueprintCallable, Category = "Profile", meta = (WorldContext = "WorldContextObject")) static void NewParticipant(const UObject* WorldContextObject);
	UFUNCTION(BlueprintPure, Category = "Profile") int32 GetParticipant() const { return Save ? Save->Participant : 1; }
	/** The way out from a place; blind = the shortest one, whatever burns on it. */
	bool FindWay(UWorld* World, const class ACrisisDangerSystem* Danger, const FVector& From, bool bBlind, TArray<FVector>& Points) const;
	UFUNCTION(BlueprintPure, Category = "Profile") int32 GetGroup() const { return Save ? Save->Group : 0; }
	UFUNCTION(BlueprintPure, Category = "Profile") bool IsExperiment() const { return Save && Save->bExperiment; }
	/** Experiment: sets the training mode of the participant's group. Called before a scenario reads the mode. */
	static void ApplyGroupMode(UGameInstance* GI);
	/** One scenario a day, the same for everybody: the date decides about the building, the level, the situations and the places. Does not change the profile. */
	UFUNCTION(BlueprintCallable, Category = "Profile", meta = (WorldContext = "WorldContextObject")) static void StartDaily(const UObject* WorldContextObject);
	UFUNCTION(BlueprintPure, Category = "Profile") bool IsDaily() const { return bDaily; }
	/** Another date for the daily challenge (tests), "YYYY-MM-DD". */
	UPROPERTY(BlueprintReadWrite, Category = "Profile") FString DailyDate;
	/** The instructor shows the way with the green light. */
	UFUNCTION(BlueprintCallable, Category = "Profile") bool HintNow();
	/** What the instructor did during this run. */
	UPROPERTY(BlueprintReadOnly, Category = "Profile") int32 InstructorActions = 0;
	void CountInstructor() { ++InstructorActions; }
	/** Plays the last session again from the situation before one of its mistakes. A practice run: it does not change the profile. */
	UFUNCTION(BlueprintCallable, Category = "Profile") bool TryAgainFrom(int32 Index);
	UFUNCTION(BlueprintPure, Category = "Profile") int32 CountMoments() const { return Moments.Num(); }
	UFUNCTION(BlueprintPure, Category = "Profile") bool IsSecondTry() const { return bSecondTry; }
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
	void PlaceSpots(UWorld* World);
	void ShowMoments(class UUserWidget* Debrief);
	UFUNCTION() void Try0() { TryAgainFrom(0); }
	UFUNCTION() void Try1() { TryAgainFrom(1); }
	UFUNCTION() void Try2() { TryAgainFrom(2); }
	UFUNCTION() void Try3() { TryAgainFrom(3); }
	void ChooseCards(UWorld* World, class ACrisisDangerSystem* Danger);
	void UpdateHints(UWorld* World, class ACrisisDangerSystem* Danger, float Dt);
	/** The way to the best exit that does not lead through fire. */
	bool BestWay(UWorld* World, const class ACrisisDangerSystem* Danger, TArray<FVector>& Points, float& Length, const FVector* Start = nullptr, bool bBlind = false) const;
	void FindBestRoute(UWorld* World, const class ACrisisDangerSystem* Danger);
	void WriteScore(int32 Score);
	bool ShowHintLight(UWorld* World, class ACrisisDangerSystem* Danger, const TArray<FVector>& Way);
	FString Today() const;
	/** The same number for the same day and purpose on every computer. */
	uint32 DailySeed(const FString& What) const;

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
	/** The last fire session: situations before its mistakes and what had happened until then. */
	TArray<FCrisisMoment> Moments;
	TMap<FName, float> FirstEvents;
	TArray<TPair<float, FName>> Slips;
	TArray<FName> FirstCards;
	TMap<FName, int32> Spots, FirstSpots;
	int32 FirstScore = 0, NextTry = -1;
	bool bDaily = false;
	/** The last run second by second, and the one before it in the same variant. */
	TArray<FCrisisAirSample> Air, FirstAir;
	TArray<FCrisisPlanPart> Rooms, DoorPlan;
	TArray<FVector3f> Ghost;
	UPROPERTY(Transient) TObjectPtr<class UStaticMeshComponent> GhostMark;
	bool bSecondTry = false, bRestorePending = false, bOfferMoments = false;
	UPROPERTY(Transient) TObjectPtr<class UWidget> MomentRow;
	UPROPERTY(Transient) TObjectPtr<class UCrisisRouteOverlay> Overlay;
};
