// People in the background: they stroll, are startled, warn others, turn back in front of smoke and get out by themselves.
// What they shout is always true, so listening to them helps.
#include "CrisisPerson.h"

#include "AIController.h"
#include "Components/PoseableMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "CrisisDanger.h"
#include "CrisisDoorHandleComponent.h"
#include "CrisisEarthquake.h"
#include "CrisisGas.h"
#include "CrisisProfile.h"
#include "Engine/GameInstance.h"
#include "Engine/SkinnedAsset.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Kismet/GameplayStatics.h"
#include "NavigationSystem.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundBase.h"

void ACrisisPerson::Duck(bool bDown)
{
	if (bDown == bDucked || (bDown && (State == ECrisisPersonState::Wheelchair || State == ECrisisPersonState::InRefuge || State == ECrisisPersonState::Trapped)))
	{
		return;
	}
	bDucked = bDown;
	if (bDown && !DuckPose)
	{
		UPoseableMeshComponent* Pose = NewObject<UPoseableMeshComponent>(this);
		Pose->SetupAttachment(GetRootComponent());
		Pose->SetSkinnedAssetAndUpdate(GetMesh()->GetSkinnedAsset());
		Pose->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Pose->bCastDynamicShadow = false;
		Pose->RegisterComponent();
		for (int32 i = 0; i < GetMesh()->GetNumMaterials(); ++i)
		{
			Pose->SetMaterial(i, GetMesh()->GetMaterial(i));
		}
		const auto Aim = [Pose](const FString& Bone, const FString& Next, const FVector& Dir)
		{
			const FVector Now = (Pose->GetBoneLocationByName(*Next, EBoneSpaces::ComponentSpace) - Pose->GetBoneLocationByName(*Bone, EBoneSpaces::ComponentSpace)).GetSafeNormal();
			const FQuat Old = Pose->GetBoneRotationByName(*Bone, EBoneSpaces::ComponentSpace).Quaternion();
			Pose->SetBoneRotationByName(*Bone, (FQuat::FindBetweenNormals(Now, Dir.GetSafeNormal()) * Old).Rotator(), EBoneSpaces::ComponentSpace);
		};
		// the figure looks along +Y of its own space: kneeling, the back bent forward, the arms over the head
		Aim(TEXT("spine_01"), TEXT("neck_01"), FVector(0, 1, 0.55));
		for (const FString& S : {FString(TEXT("_l")), FString(TEXT("_r"))})
		{
			const float Side = Pose->GetBoneLocationByName(*(TEXT("thigh") + S), EBoneSpaces::ComponentSpace).X > 0 ? 1.f : -1.f;
			Aim(TEXT("thigh") + S, TEXT("calf") + S, FVector(Side * 0.12, 0.75, -0.65));
			Aim(TEXT("calf") + S, TEXT("foot") + S, FVector(0, -1, -0.05));
			Aim(TEXT("foot") + S, TEXT("ball") + S, FVector(0, -0.6, -0.8));
			Aim(TEXT("upperarm") + S, TEXT("lowerarm") + S, FVector(Side * 0.5, 0.9, 0.45));
			Aim(TEXT("lowerarm") + S, TEXT("hand") + S, FVector(-Side * 0.8, -0.35, 0.35));
		}
		// the knees touch the floor
		const float Knee = float(FMath::Min(Pose->GetBoneLocationByName(TEXT("calf_l"), EBoneSpaces::ComponentSpace).Z, Pose->GetBoneLocationByName(TEXT("foot_l"), EBoneSpaces::ComponentSpace).Z));
		Pose->SetRelativeLocationAndRotation(MeshBase - FVector(0, 0, Knee - 6.f), FRotator(0, -90, 0));
		DuckPose = Pose;
	}
	if (DuckPose)
	{
		DuckPose->SetVisibility(bDown);
		GetMesh()->SetVisibility(!bDown);
	}
}

bool ACrisisPerson::IsStartled(const FVector& Head) const
{
	if (Quake)
	{
		return Quake->Phase == ECrisisQuakePhase::PostEarthquake;
	}
	for (TActorIterator<ACrisisGasController> It(GetWorld()); It; ++It)
	{
		return It->bExploded;
	}
	const FVector Eyes = GetActorLocation() + FVector(0, 0, 70);
	if (Danger->bAlarmOn || Danger->GetSmokeAt(Eyes) > 0.12f || Danger->FireWithin(GetActorLocation(), 650.f))
	{
		return true;
	}
	// somebody shouted
	for (TActorIterator<ACrisisPerson> It(GetWorld()); It; ++It)
	{
		if (*It != this && It->State == ECrisisPersonState::Passerby && It->Step == 2 && !It->IsHidden() && FVector::Dist(It->GetActorLocation(), GetActorLocation()) < 900.f)
		{
			return true;
		}
	}
	return false;
}

void ACrisisPerson::PlanWay(bool bBlind)
{
	Way.Reset();
	WayAt = 1;
	StuckClock = 0.f;
	const UCrisisProfile* Profile = GetGameInstance() ? GetGameInstance()->GetSubsystem<UCrisisProfile>() : nullptr;
	const bool bFound = Profile && Profile->FindWay(GetWorld(), Danger, GetActorLocation(), bBlind, Way) && Way.Num() > 1;
	Step = bFound ? 2 : 3;
	StepClock = FMath::FRandRange(8.f, 14.f);
	if (bFound)
	{
		// not everybody on the same spot outside
		Way.Last() += FVector(FMath::FRandRange(-220.f, 220.f), FMath::FRandRange(-220.f, 220.f), 0);
	}
}

void ACrisisPerson::UpdatePasserby(float Dt, const FVector& Head, float Flat, bool bLevel)
{
	StepClock -= Dt;
	TalkClock -= Dt;
	Think += Dt;
	if (Think < 0.3f || !Danger)
	{
		return;
	}
	const float Tick = Think;
	Think = 0.f;
	AAIController* AI = Cast<AAIController>(GetController());
	UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());
	if (!AI || !Nav)
	{
		return;
	}
	const FVector At = GetActorLocation();
	const bool bNear = bLevel && Flat < 750.f;
	const int32 Pick = int32(FCrc::StrCrc32(*PersonName) % 1000u);      // a character of their own, the same in every session
	if (Step == 0)
	{
		if (bLeaves && IsStartled(Head))
		{
			Step = 1;
			AI->StopMovement();
			StepClock = Quake ? FMath::FRandRange(3.f, 12.f) : FMath::FRandRange(1.f, 5.f);
			if (bNear)
			{
				Say(Quake ? TEXT("IS EVERYBODY ALL RIGHT?") : Danger->bAlarmOn ? TEXT("EVERYBODY OUT!") : TEXT("WHAT WAS THAT?"));
			}
			return;
		}
		if (TalkClock <= 0.f && Talked == 0 && bNear && Flat < 350.f && ClearLine(Head))
		{
			++Talked;
			Say(Pick % 2 ? TEXT("HELLO.") : TEXT("NICE DAY TODAY."));
			AI->StopMovement();
			SetActorRotation(FRotator(0, (Head - At).Rotation().Yaw, 0));
			StepClock = 5.f;
		}
		GetCharacterMovement()->MaxWalkSpeed = 105.f;
		if (StepClock <= 0.f && Stroll > 50.f)
		{
			StepClock = FMath::FRandRange(7.f, 18.f);
			FNavLocation To;
			if (Nav->GetRandomReachablePointInRadius(StartPoint, Stroll, To) && FMath::Abs(To.Location.Z - (At.Z - 88.f)) < 60.f)
			{
				AI->MoveToLocation(To.Location, 30.f, false, true, false, true);
			}
		}
		else if (HandleDoor(AI))
		{
			AI->StopMovement();      // nobody strolls through closed doors
			StepClock = FMath::Min(StepClock, 2.f);
		}
		CloseBehind();
		return;
	}
	const float Smoke = Danger->GetSmokeAt(At + FVector(0, 0, 70));
	CoughIn -= Tick;
	if (Smoke > 0.25f && CoughIn <= 0.f && Step != 4)
	{
		CoughIn = FMath::FRandRange(4.f, 9.f);
		if (Danger->CoughSound)
		{
			UGameplayStatics::PlaySoundAtLocation(this, Danger->CoughSound, At + FVector(0, 0, 60), 0.7f, FMath::FRandRange(0.9f, 1.15f), 0.f, Danger->WorldAttenuation);
		}
	}
	if (Step == 1)
	{
		if (StepClock <= 0.f)
		{
			if (bNear && !Quake)
			{
				Say(Danger->bAlarmOn ? TEXT("LEAVE EVERYTHING HERE!") : TEXT("FIRE! GET OUT!"));
			}
			PlanWay(Pick % 5 < 2);      // some run for the closest exit without a second thought
			TalkClock = FMath::FRandRange(6.f, 14.f);
		}
		return;
	}
	if (Step == 3)
	{
		if (bNear && TalkClock <= 0.f)
		{
			TalkClock = 12.f;
			Say(TEXT("WHERE IS THE EXIT?"));
		}
		if (StepClock <= 0.f)
		{
			PlanWay(false);
		}
		return;
	}
	if (Step != 2)
	{
		return;
	}
	// leaving
	while (Way.IsValidIndex(WayAt) && FVector::Dist2D(Way[WayAt], At) < 85.f && FMath::Abs(Way[WayAt].Z - At.Z) < 190.f)
	{
		++WayAt;
	}
	if (!Way.IsValidIndex(WayAt))
	{
		Step = 4;
		AI->StopMovement();
		return;
	}
	const FVector Dir = (Way[WayAt] - At).GetSafeNormal2D();
	const FVector Ahead = At + Dir * FMath::Min(320.0, FVector::Dist2D(Way[WayAt], At));
	const float SmokeAhead = Danger->GetSmokeAt(Ahead + FVector(0, 0, 70));
	if (!bTurned && ((SmokeAhead > 0.4f && Smoke < 0.3f) || Danger->FireWithin(Ahead, 230.f)))
	{
		bTurned = true;
		AI->StopMovement();
		if (bLevel && Flat < 1300.f)
		{
			Say(TEXT("THERE IS SMOKE!\nNOT THIS WAY!"), 4.f);
			TalkClock = 10.f;
		}
		PlanWay(false);
		return;
	}
	if (bNear && TalkClock <= 0.f && Talked < 3 && ClearLine(Head))
	{
		++Talked;
		TalkClock = FMath::FRandRange(14.f, 24.f);
		Say((Pick + Talked) % 3 == 0 ? TEXT("DO NOT RUN! WALK!") : (Pick + Talked) % 3 == 1 ? TEXT("EVERYBODY OUT!") : TEXT("LEAVE EVERYTHING HERE!"));
	}
	GetCharacterMovement()->MaxWalkSpeed = FMath::Lerp(230.f + 20.f * float(Pick % 5), 150.f, FMath::Clamp(Smoke * 1.5f, 0.f, 1.f));
	AI->MoveToLocation(Way[WayAt], 40.f, false, true, true, false, nullptr, true);
	if (HandleDoor(AI))
	{
		AI->StopMovement();
	}
	CloseBehind();
	StuckClock = FVector::Dist(At, LastSpot) > 60.f ? 0.f : StuckClock + Tick;
	if (StuckClock <= 0.f)
	{
		LastSpot = At;
	}
	if (StuckClock > 7.f)
	{
		StuckClock = 0.f;
		LastSpot = At;
		if (++Tries > 3)
		{
			Step = 3;
			StepClock = 20.f;
			Tries = 0;
			return;
		}
		if (Opened.IsValid())
		{
			Opened->MoveByOther(true);      // the leaf fell shut in the meantime
		}
		PlanWay(false);
	}
}
