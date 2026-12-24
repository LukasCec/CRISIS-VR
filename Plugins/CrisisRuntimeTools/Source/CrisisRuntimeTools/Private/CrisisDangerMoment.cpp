// The ordinary start of the day, and the situations before a mistake to which the player can return.
#include "CrisisDanger.h"

#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/PointLightComponent.h"
#include "CrisisDoorHandleComponent.h"
#include "CrisisEarthquake.h"
#include "CrisisErrand.h"
#include "CrisisFireFX.h"
#include "CrisisGas.h"
#include "CrisisPerson.h"
#include "CrisisTool.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "UObject/StructOnScope.h"
#include "UObject/UnrealType.h"

namespace
{
	double GetReal(const UObject* O, const TCHAR* Name, double Default)
	{
		const FNumericProperty* P = O ? FindFProperty<FNumericProperty>(O->GetClass(), Name) : nullptr;
		return P && P->IsFloatingPoint() ? P->GetFloatingPointPropertyValue(P->ContainerPtrToValuePtr<void>(O)) : Default;
	}

	void SetReal(UObject* O, const TCHAR* Name, double Value)
	{
		if (const FNumericProperty* P = O ? FindFProperty<FNumericProperty>(O->GetClass(), Name) : nullptr; P && P->IsFloatingPoint())
		{
			P->SetFloatingPointPropertyValue(P->ContainerPtrToValuePtr<void>(O), Value);
		}
	}

	bool GetFlag(const UObject* O, const TCHAR* Name)
	{
		const FBoolProperty* P = O ? FindFProperty<FBoolProperty>(O->GetClass(), Name) : nullptr;
		return P && P->GetPropertyValue_InContainer(O);
	}

	void SetFlag(UObject* O, const TCHAR* Name, bool bValue)
	{
		if (const FBoolProperty* P = O ? FindFProperty<FBoolProperty>(O->GetClass(), Name) : nullptr)
		{
			P->SetPropertyValue_InContainer(O, bValue);
		}
	}

	/** The door itself and its handle both know about the lock. */
	void SetLock(AActor* Door, UCrisisDoorHandleComponent* Handle, bool bLocked)
	{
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
		Handle->SetDoorLocked(bLocked);
	}

	/** Members of Blueprint structs carry generated suffixes; the authored name is stable. */
	const FProperty* Member(const UStruct* Type, const TCHAR* Name)
	{
		for (TFieldIterator<FProperty> P(Type); P; ++P)
		{
			if (P->GetAuthoredName() == Name)
			{
				return *P;
			}
		}
		return nullptr;
	}
}

/** true while the day is still ordinary. */
bool ACrisisDangerSystem::UpdateCalm(float Dt)
{
	if (!bCalmChosen)
	{
		if (!Camera)
		{
			return false;
		}
		bCalmChosen = true;
		for (TActorIterator<ACrisisErrand> It(GetWorld()); It; ++It)
		{
			const bool bHere = !Quake && !Gas && FMath::Abs(It->GetActorLocation().Z - HeadPoint().Z) < 200.f && FVector::Dist2D(It->GetActorLocation(), HeadPoint()) < 800.f
				&& FindSpace(It->GetActorLocation()) == FindSpace(HeadPoint());
			if (bHere && !Errand)
			{
				Errand = *It;
			}
			else
			{
				It->SetActorHiddenInGame(true);
				It->SetActorTickEnabled(false);
			}
		}
		if (Errand)
		{
			bCalm = true;
			CalmSpace = FindSpace(HeadPoint());
		}
	}
	if (!bCalm)
	{
		return false;
	}
	const float Before = CalmSeconds;
	CalmSeconds += Dt;
	if (CalmSeconds > 6.f && Before <= 6.f && Errand->Done == 0)      // the level and the focus are announced first
	{
		ShowNotice(TEXT("AN ORDINARY MORNING.\nPUT THE FOLDERS INTO THE TRAY"), 7.f);
	}
	bool bUsed = bAlarmOn;
	for (const TArray<TWeakObjectPtr<AActor>>* Set : {&Alarms, &Phones})
	{
		for (const TWeakObjectPtr<AActor>& A : *Set)
		{
			bUsed |= GetFlag(A.Get(), TEXT("bAlreadyInteracted"));
		}
	}
	const bool bLeft = CalmSeconds > 1.f && FindSpace(HeadPoint()) != CalmSpace;
	if (CalmSeconds < CalmLimit && Errand->Done < FMath::Min(CalmFolders, Errand->Folders.Num()) && !bLeft && !bUsed)
	{
		return true;
	}
	bCalm = false;
	FireSeconds = 5.5f;      // the first sign follows almost at once
	MomentClock = 1.f;
	CaptureClock = 4.f;      // the outbreak itself is the first place to return to
	return false;
}

void ACrisisDangerSystem::UpdateMoments(float Dt)
{
	if (!Manager)
	{
		return;
	}
	const double Now = GetWorld()->GetTimeSeconds() - GetReal(Manager, TEXT("ScenarioStartTime"), 0.0);
	if (!bReactionAdjusted && CalmSeconds > 0.f && GetFlag(Manager, TEXT("bReactionCaptured")))
	{
		// the time to react runs from the outbreak, not from the start of the working day
		bReactionAdjusted = true;
		SetReal(Manager, TEXT("ReactionTime"), FMath::Max(0.0, GetReal(Manager, TEXT("ReactionTime"), 0.0) - CalmSeconds));
	}
	PeakExposure = FMath::Max(PeakExposure, Exposure);
	MomentClock += Dt;
	if (MomentClock < 1.f)
	{
		return;
	}
	MomentClock = 0.f;
	const float Step = LastHead.IsZero() ? 0.f : float(FVector::Dist2D(HeadPoint(), LastHead));
	WalkedCm += Step > 15.f && Step < 500.f ? Step : 0.f;
	LastHead = HeadPoint();
	if (bRestored || RollStep >= 0)
	{
		return;      // the second try keeps the list of the first one
	}
	const FObjectPropertyBase* Ref = FindFProperty<FObjectPropertyBase>(Manager->GetClass(), TEXT("EventLoggerRef"));
	const UObject* Log = Ref ? Ref->GetObjectPropertyValue_InContainer(Manager) : nullptr;
	const FArrayProperty* A = Log ? FindFProperty<FArrayProperty>(Log->GetClass(), TEXT("Events")) : nullptr;
	const FStructProperty* E = A ? CastField<FStructProperty>(A->Inner) : nullptr;
	const FNameProperty* Id = E ? CastField<FNameProperty>(Member(E->Struct, TEXT("EventId"))) : nullptr;
	const FNumericProperty* Delta = E ? CastField<FNumericProperty>(Member(E->Struct, TEXT("RequestedDelta"))) : nullptr;
	if (Id && Delta)
	{
		FScriptArrayHelper H(A, A->ContainerPtrToValuePtr<void>(Log));
		for (; SeenEvents < H.Num(); ++SeenEvents)
		{
			const void* Row = H.GetRawPtr(SeenEvents);
			if (Delta->GetSignedIntPropertyValue(Delta->ContainerPtrToValuePtr<void>(Row)) < 0)
			{
				KeepMoment(Id->GetPropertyValue_InContainer(Row), float(Now));
			}
		}
	}
	CaptureClock += 1.f;
	if ((Quake && Quake->IsShaking()) || (Gas && Gas->bExploded))
	{
		return;      // nothing to decide while things are falling, and nothing left to decide after the explosion
	}
	if (CaptureClock >= 4.f && !(CallStep >= 0 && CallStep < 3) && !bCollapsed && Exposure < 0.5f && HeadSmoke < 0.15f)
	{
		CaptureClock = 0.f;
		Capture(float(Now));
	}
}

void ACrisisDangerSystem::KeepMoment(FName Mistake, float Now)
{
	const FCrisisMoment* Pick = nullptr;
	for (const FCrisisMoment& M : Ring)
	{
		// long enough before the mistake to decide otherwise
		if (!Pick || M.Time <= Now - 10.f)
		{
			Pick = &M;
		}
	}
	if (!Pick || Moments.Num() >= 4 || (Moments.Num() && Pick->Time - Moments.Last().Time < 15.f))
	{
		return;
	}
	FCrisisMoment& M = Moments.Add_GetRef(*Pick);
	M.Mistake = Mistake;
	M.MistakeTime = Now;
}

void ACrisisDangerSystem::Capture(float Now)
{
	const APawn* Pawn = UGameplayStatics::GetPlayerPawn(this, 0);
	if (!Pawn || !Camera)
	{
		return;
	}
	FCrisisMoment M;
	M.Time = Now;
	M.Head = HeadPoint();
	M.Yaw = float(Camera->GetComponentRotation().Yaw);
	M.PawnZ = float(Pawn->GetActorLocation().Z);
	for (const FCrisisSpace& S : Spaces)
	{
		M.Smoke.Add(S.Smoke);
		M.Heat.Add(S.Heat);
	}
	M.Critical = CriticalTime;
	M.Flashed = FlashedOver;
	M.Dark = DarkSpaces.Array();
	for (const FCrisisSpaceLink& L : Links)
	{
		const UCrisisDoorHandleComponent* H = L.Door ? L.Door->FindComponentByClass<UCrisisDoorHandleComponent>() : nullptr;
		if (H)
		{
			M.Doors.Add(L.Door->GetFName(), H->GetDoorAngle());
			if (H->IsDoorLocked())
			{
				M.Locked.Add(L.Door->GetFName());
			}
		}
	}
	for (const TWeakObjectPtr<ACrisisFireSource>& F : Fires)
	{
		if (F.IsValid() && F->bExtinguished)
		{
			M.FiresOut.Add(F->GetFName());
		}
	}
	for (TActorIterator<AActor> It(GetWorld()); It; ++It)
	{
		if (const ACrisisPerson* P = Cast<ACrisisPerson>(*It))
		{
			if (P->State != ECrisisPersonState::Passerby)
			{
				P->Remember(M.People.AddDefaulted_GetRef());
			}
		}
		else if (const ACrisisTool* T = Cast<ACrisisTool>(*It))
		{
			T->Remember(M);
		}
		else if (const ACrisisBreakGlass* G = Cast<ACrisisBreakGlass>(*It))
		{
			if (G->bBroken)
			{
				M.Broken.Add(G->GetFName());
			}
		}
		else if (GetFlag(*It, TEXT("bAlreadyInteracted")))
		{
			M.Used.Add(It->GetFName());
		}
	}
	if (Gas)
	{
		Gas->Remember(M);
	}
	if (Quake)
	{
		Quake->Remember(M);
	}
	M.Exposure = Exposure;
	M.Peak = PeakExposure;
	M.Hood = HoodLeft;
	M.Run = RunSeconds;
	M.FireSeconds = FireSeconds;
	M.HelpClock = HelpClock;
	M.HelpDelay = HelpDelay;
	M.Calm = CalmSeconds;
	M.Walked = WalkedCm;
	M.CallStep = CallStep;
	M.bShelterReported = bShelterReported;
	M.bAdjusted = bReactionAdjusted;
	M.bReacted = GetFlag(Manager, TEXT("bReactionCaptured"));
	M.Reaction = GetReal(Manager, TEXT("ReactionTime"), -1.0);
	Ring.Add(MoveTemp(M));
	if (Ring.Num() > 8)
	{
		Ring.RemoveAt(0);
	}
}

void ACrisisDangerSystem::Restore(const FCrisisMoment& M)
{
	bRestored = true;
	bCalm = false;
	bFirstSign = true;
	for (int32 i = 0; i < FMath::Min(Spaces.Num(), M.Smoke.Num()); ++i)
	{
		Spaces[i].Smoke = M.Smoke[i];
		Spaces[i].Heat = M.Heat[i];
	}
	CriticalTime = M.Critical;
	FlashedOver = M.Flashed;
	Exposure = M.Exposure;
	PeakExposure = M.Peak;
	HoodLeft = M.Hood;
	RunSeconds = M.Run;
	FireSeconds = M.FireSeconds;
	HelpClock = M.HelpClock;
	HelpDelay = M.HelpDelay;
	CalmSeconds = M.Calm;
	WalkedCm = M.Walked;
	CallStep = M.CallStep;
	bShelterReported = M.bShelterReported;
	bReactionAdjusted = M.bAdjusted;
	if (Gas)
	{
		Gas->Recall(M);
	}
	if (Quake)
	{
		Quake->Recall(M);      // before the doors: some of them jam with their surroundings
	}
	for (TActorIterator<AActor> It(GetWorld()); It; ++It)
	{
		const FName Name = It->GetFName();
		if (const float* Angle = M.Doors.Find(Name))
		{
			UCrisisDoorHandleComponent* H = It->FindComponentByClass<UCrisisDoorHandleComponent>();
			if (H->IsDoorLocked() != M.Locked.Contains(Name))
			{
				SetLock(*It, H, M.Locked.Contains(Name));
			}
			H->PlaceAt(*Angle);
		}
		if (ACrisisPerson* P = Cast<ACrisisPerson>(*It))
		{
			if (const FCrisisMomentPerson* Saved = M.People.FindByPredicate([Name](const FCrisisMomentPerson& K) { return K.Name == Name; }))
			{
				P->Recall(*Saved);
			}
		}
		else if (M.FiresOut.Contains(Name))
		{
			if (ACrisisFireSource* F = Cast<ACrisisFireSource>(*It))
			{
				F->PutOut();
			}
		}
		else if (ACrisisTool* T = Cast<ACrisisTool>(*It))
		{
			T->Recall(M);
		}
		else if (ACrisisBreakGlass* G = Cast<ACrisisBreakGlass>(*It))
		{
			if (M.Broken.Contains(Name))
			{
				G->Shatter(true);
			}
		}
		else if (M.Used.Contains(Name))
		{
			SetFlag(*It, TEXT("bAlreadyInteracted"), true);
		}
	}
	if (M.Dark.Num())
	{
		DarkSpaces.Append(M.Dark);
		FailingSpaces = M.Dark;
		DarkenFailing();
		FailClock = 2.6f;
		bQuietLights = true;
	}
	if (Manager)
	{
		SetReal(Manager, TEXT("ScenarioStartTime"), GetWorld()->GetTimeSeconds() - M.Time);
		SetReal(Manager, TEXT("ReactionTime"), M.Reaction);
		SetFlag(Manager, TEXT("bReactionCaptured"), M.bReacted);
	}
	APawn* Pawn = UGameplayStatics::GetPlayerPawn(this, 0);
	APlayerController* PC = UGameplayStatics::GetPlayerController(this, 0);
	if (Pawn && Camera)
	{
		// the head goes back to its place, wherever the player stands in the real room
		const float Turn = FRotator::NormalizeAxis(M.Yaw - float(Camera->GetComponentRotation().Yaw));
		const FRotator Facing(0, Pawn->GetActorRotation().Yaw + Turn, 0);
		if (PC)
		{
			PC->SetControlRotation(Facing);
		}
		Pawn->SetActorRotation(Facing, ETeleportType::TeleportPhysics);
		const FVector Off = HeadPoint() - Pawn->GetActorLocation();
		Pawn->SetActorLocation(FVector(M.Head.X - Off.X, M.Head.Y - Off.Y, M.PawnZ + 2.f), false, nullptr, ETeleportType::TeleportPhysics);
		LastHead = FVector::ZeroVector;
	}
	if (PC && PC->PlayerCameraManager)
	{
		PC->PlayerCameraManager->StartCameraFade(1.f, 0.f, 1.5f, FLinearColor::Black, false, false);
	}
}

bool ACrisisDangerSystem::CanRestore() const
{
	return IsRunning() && (!Quake || Quake->HasBegun());
}

TArray<FCrisisPlanPart> ACrisisDangerSystem::DoorPlan() const
{
	TArray<FCrisisPlanPart> Out;
	for (const FCrisisSpaceLink& L : Links)
	{
		if (const UCrisisDoorHandleComponent* H = L.Door ? L.Door->FindComponentByClass<UCrisisDoorHandleComponent>() : nullptr)
		{
			FCrisisPlanPart& P = Out.AddDefaulted_GetRef();
			P.A = L.Door->GetActorLocation();
			P.B = H->GetFreeEdge();
		}
	}
	return Out;
}

void ACrisisDangerSystem::SampleAir(float Dt)
{
	AirClock += Dt;
	if (AirClock < 2.f || Air.Num() > 600)
	{
		return;
	}
	AirClock = 0.f;
	FCrisisAirSample& S = Air.AddDefaulted_GetRef();
	S.Time = float(GetWorld()->GetTimeSeconds() - GetReal(Manager, TEXT("ScenarioStartTime"), 0.0));
	S.Head = FVector3f(HeadPoint());
	auto Byte = [](float V) { return uint8(FMath::Clamp(FMath::RoundToInt(V * 255.f), 0, 255)); };
	for (const FCrisisSpace& R : Spaces)
	{
		S.Smoke.Add(Byte(R.Smoke));
	}
	if (Gas)
	{
		for (const float G : Gas->Gas)
		{
			S.Gas.Add(Byte(G / FMath::Max(0.1f, Gas->ExplosiveLimit)));      // full = the mixture can explode
		}
	}
	for (const FCrisisSpaceLink& L : Links)
	{
		if (L.Door && L.Door->FindComponentByClass<UCrisisDoorHandleComponent>())
		{
			S.Doors.Add(Byte(DoorOpenness(L.Door)));
		}
	}
}

bool ACrisisDangerSystem::StartEvent()
{
	if (!IsRunning() || bCollapsed || bCalm || RollStep >= 0)
	{
		return false;
	}
	if (Quake)
	{
		return Quake->StartExtraAftershock();
	}
	if (Gas)
	{
		if (!Gas->IsLeaking())
		{
			return false;
		}
		Gas->RateScale = FMath::Min(Gas->RateScale * 1.5f, 4.f);
		return true;
	}
	return StartLightFailure();
}

/** A person at the window who waves is seen from the street, and the crew comes straight to that room. */
void ACrisisDangerSystem::UpdateSignal(float Dt)
{
	const APawn* Pawn = UGameplayStatics::GetPlayerPawn(this, 0);
	if (bSignalled || !bShelterReported || Quake || Gas || !Pawn || !Windows.Num())
	{
		return;
	}
	const FVector Head = HeadPoint();
	const int32 Here = FindSpace(Head);
	const FBox Room = Here == INDEX_NONE ? FBox(ForceInit) : FBox(Spaces[Here].Min, Spaces[Here].Max).ExpandBy(40.0);
	double Near = 1.e6;
	for (const FBox& W : Windows)
	{
		if (Room.IsValid && !Room.Intersect(W))
		{
			continue;
		}
		Near = FMath::Min(Near, FMath::Sqrt(W.ComputeSquaredDistanceToPoint(Head)));
	}
	if (!bSignalHint && ShelterTime > 14.f && Near < 900.0)
	{
		bSignalHint = true;
		ShowNotice(TEXT("GO TO THE WINDOW AND WAVE,\nSO THAT THEY SEE YOU"), 6.f);
	}
	TArray<USceneComponent*> Parts;
	Pawn->GetComponents(Parts);
	for (const USceneComponent* S : Parts)
	{
		const int32 h = S->GetName() == TEXT("MotionControllerLeftGrip") ? 0 : S->GetName() == TEXT("MotionControllerRightGrip") ? 1 : -1;
		if (h < 0)
		{
			continue;
		}
		const FVector At = S->GetComponentLocation() - Pawn->GetActorLocation();
		const double Step = FVector::Dist2D(At, SignalHand[h]);
		if (Near < 180.0 && S->GetComponentLocation().Z > Head.Z - 5.0 && Step < 40.0)
		{
			SignalTravel += float(Step);
		}
		SignalHand[h] = At;
	}
	SignalTravel = FMath::Max(0.f, SignalTravel - 12.f * Dt);
	if (SignalTravel > 160.f)
	{
		bSignalled = true;
		HelpDelay -= 40.f;
		Report(TEXT("SignalledFromWindow"));
		ShowNotice(TEXT("THEY HAVE SEEN YOU"), 4.f);
	}
}
