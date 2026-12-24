#pragma once

#include "CoreMinimal.h"

/** Where one person was and what they were doing. */
struct FCrisisMomentPerson
{
	FName Name;
	FTransform At;
	uint8 State = 0;
	bool bTakesPart = true, bHidden = false, bSupported = false;
	float LiftClock = -1.f, FollowDistance = 170.f;
};

/** A tap, window, switch or door of the gas house. */
struct FCrisisMomentPoint
{
	bool bDone = false, bWarned = false;
	float Turned = 0.f, SparkClock = 0.f;
	int32 Knocks = 0;
};

/** A tool that no longer hangs at its place. */
struct FCrisisMomentTool
{
	FTransform At;
	bool bUsed = false, bWet = false, bHinted = false, bLaid = false;
};

/** One part of the building that can fall, jam or burn after an earthquake. */
struct FCrisisMomentElement
{
	bool bTriggered = false, bHanging = false, bWarned = false, bImpact = false, bAvoided = false, bSuppressed = false;
	FTransform Visual;
};

/** What the air, the doors and the player were like at one time; drawn over the plan in the review. */
struct FCrisisAirSample
{
	float Time = 0.f;
	FVector3f Head = FVector3f::ZeroVector;
	/** 0..255 per room / per door. */
	TArray<uint8> Smoke, Gas, Doors;
};

/** A room or a door leaf on the plan. */
struct FCrisisPlanPart
{
	FVector A = FVector::ZeroVector, B = FVector::ZeroVector;
};

/** The state of a session shortly before a mistake, so that the player can decide again from there. */
struct FCrisisMoment
{
	/** Seconds since the start of the scenario. */
	float Time = 0.f;
	/** The mistake that followed, and when. */
	FName Mistake;
	float MistakeTime = 0.f;

	FVector Head = FVector::ZeroVector;
	float Yaw = 0.f, PawnZ = 0.f;
	TArray<float> Smoke, Heat, Critical;
	TArray<bool> Flashed;
	TArray<int32> Dark;
	TMap<FName, float> Doors;
	TArray<FName> FiresOut, Used;
	TArray<FCrisisMomentPerson> People;
	float Exposure = 0.f, Peak = 0.f, Hood = 0.f, Run = 0.f, FireSeconds = 0.f, HelpClock = -1.f, HelpDelay = 0.f, Calm = 0.f, Walked = 0.f;
	int32 CallStep = -1;
	bool bAdjusted = false, bShelterReported = false;
	/** Doors that could not be opened. */
	TArray<FName> Locked;
	TMap<FName, FCrisisMomentTool> Tools;
	/** Emergency glass that was already broken. */
	TArray<FName> Broken;

	// gas
	TArray<float> Gas;
	TMap<FName, FCrisisMomentPoint> Points;
	bool bTap = false, bMain = false, bVented = false, bValveWarned = false;
	int32 Smell = 0;

	// earthquake
	FName Spawn;
	TMap<FName, FCrisisMomentElement> Elements;
	TArray<FName> Taken, Aided;
	FName AidTarget;
	int32 Stage = 0, AidStage = 0, Aftershocks = 0;
	uint8 Phase = 0;
	float Elapsed = 0.f, PhaseElapsed = 0.f, AidProgress = 0.f;
	bool bPowerFailed = false, bPowerIsolated = false, bGasShut = false, bTorch = false, bKit = false;

	double Reaction = -1.0;
	bool bReacted = false;
};
