#include "CrisisPersonAnim.h"

#include "Animation/AnimNodeBase.h"
#include "Animation/AnimSequence.h"
#include "Animation/AttributesRuntime.h"
#include "AnimationRuntime.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Actor.h"

namespace
{
	bool IsGait(int32 C)
	{
		return C == (int32)ECrisisClip::Walk || C == (int32)ECrisisClip::Run || C == (int32)ECrisisClip::CrouchWalk || C == (int32)ECrisisClip::Limp;
	}
	/** Speed at which the feet of the clip stand still on the floor (cm/s), see gait() in Tools/Toon/people.py. */
	float GaitSpeed(int32 C)
	{
		return C == (int32)ECrisisClip::Run ? 313.f : C == (int32)ECrisisClip::CrouchWalk ? 82.f : C == (int32)ECrisisClip::Limp ? 51.f : 100.f;
	}
}

void UCrisisPersonAnim::NativeInitializeAnimation()
{
	Super::NativeInitializeAnimation();
	if (Clips.Num())
	{
		return;
	}
	const UEnum* Names = StaticEnum<ECrisisClip>();
	for (int32 i = 0; i < (int32)ECrisisClip::Num; ++i)
	{
		const FString N = TEXT("A_") + Names->GetNameStringByIndex(i);
		Clips.Add(LoadObject<UAnimSequence>(nullptr, *FString::Printf(TEXT("/Game/Characters/People/Anims/%s.%s"), *N, *N)));
	}
	// people do not breathe in step
	const uint32 H = GetTypeHash(GetOwningActor() ? GetOwningActor()->GetFName() : NAME_None);
	for (int32 i = 0; i < Clips.Num(); ++i)
	{
		Time[i] = Clips[i] ? FMath::Fmod(float((H >> 3) % 977) * 0.11f, Clips[i]->GetPlayLength()) : 0.f;
	}
	Phase = float(H % 100) / 100.f;
	Own = 0.92f + 0.02f * float((H / 7) % 9);
	Other = 6.f + float((H / 13) % 14);
	Weight[(int32)Stand] = 1.f;
}

void UCrisisPersonAnim::NativeUpdateAnimation(float Dt)
{
	Super::NativeUpdateAnimation(Dt);
	Dt = FMath::Min(Dt, 0.1f);
	Age += Dt;
	const AActor* Owner = GetOwningActor();
	const float Scale = Owner ? FMath::Max(0.3f, float(Owner->GetActorScale3D().Z)) : 1.f;
	Speed = FMath::FInterpTo(Speed, Owner ? float(Owner->GetVelocity().Size2D()) / Scale : 0.f, Dt, 9.f);

	float Want[(int32)ECrisisClip::Num] = {};
	int32 Main = (int32)Stand;
	const bool bPosed = Stand == ECrisisClip::Sit || Stand == ECrisisClip::Lie || Stand == ECrisisClip::Cower || Stand == ECrisisClip::Hurt;
	const float Moving = bPosed ? 0.f : FMath::SmoothStep(8.f, 45.f, Speed);
	if (Stand == ECrisisClip::Idle)
	{
		// from time to time a look at the watch
		Other -= Dt;
		if (Other < 0.f)
		{
			Main = (int32)ECrisisClip::Idle2;
			if (Other < -9.f / Own)
			{
				Other = 14.f + FMath::FRand() * 16.f;
			}
		}
		else
		{
			Time[(int32)ECrisisClip::Idle2] = 0.f;
		}
		if (bTalking)
		{
			Main = (int32)ECrisisClip::Talk;
		}
	}
	if (bLow && Stand == ECrisisClip::Idle)
	{
		Main = (int32)ECrisisClip::CrouchIdle;
	}
	Want[Main] = 1.f - Moving;
	if (Moving > 0.f)
	{
		const float Run = bLow || bLimp ? 0.f : FMath::SmoothStep(165.f, 235.f, Speed);
		Want[(int32)(bLimp ? ECrisisClip::Limp : bLow ? ECrisisClip::CrouchWalk : ECrisisClip::Walk)] += Moving * (1.f - Run);
		Want[(int32)ECrisisClip::Run] += Moving * Run;
	}
	float Sum = 0.f, Cycles = 0.f, Gait = 0.f;
	const float K = 1.f - FMath::Exp(-Dt * 8.5f);
	int32 Best = Main;
	for (int32 i = 0; i < (int32)ECrisisClip::Num; ++i)
	{
		Weight[i] = FMath::Lerp(Weight[i], Want[i], K);
		if (Weight[i] < 0.004f)
		{
			Weight[i] = 0.f;
		}
		Sum += Weight[i];
		if (Weight[i] > Weight[Best])
		{
			Best = i;
		}
		const float L = Clips.IsValidIndex(i) && Clips[i] ? Clips[i]->GetPlayLength() : 1.f;
		if (IsGait(i))
		{
			Cycles += Weight[i] * FMath::Clamp(Speed / GaitSpeed(i), 0.35f, 2.f) / L;
			Gait += Weight[i];
		}
		else if (Weight[i] > 0.f)
		{
			Time[i] = FMath::Fmod(Time[i] + Dt * Own, L);
		}
	}
	Shown = (ECrisisClip)Best;
	if (Gait > 0.f)
	{
		Phase = FMath::Frac(Phase + Dt * Cycles / Gait);
	}
	for (int32 i = 0; i < (int32)ECrisisClip::Num; ++i)
	{
		Weight[i] = Sum > 0.f ? Weight[i] / Sum : 0.f;
	}
	const bool bLook = !(Stand == ECrisisClip::Lie || Stand == ECrisisClip::Cower);
	Yaw = FMath::FInterpTo(Yaw, bLook ? WantYaw : 0.f, Dt, 4.f);
	Pitch = FMath::FInterpTo(Pitch, bLook ? WantPitch : 0.f, Dt, 4.f);
	Mouth = FMath::FInterpTo(Mouth, bTalking ? 0.5f + 0.5f * FMath::Sin(Age * 17.f) * FMath::Sin(Age * 6.3f + 1.f) : 0.f, Dt, 18.f);
}

void FCrisisPersonProxy::PreUpdate(UAnimInstance* I, float Dt)
{
	FAnimInstanceProxy::PreUpdate(I, Dt);
	const UCrisisPersonAnim* A = CastChecked<UCrisisPersonAnim>(I);
	Now.Reset();
	for (int32 i = 0; i < A->Clips.Num(); ++i)
	{
		if (A->Weight[i] > 0.f && A->Clips[i])
		{
			Now.Add({A->Clips[i].Get(), IsGait(i) ? A->Phase * A->Clips[i]->GetPlayLength() : A->Time[i], A->Weight[i]});
		}
	}
	LookYaw = A->Yaw;
	LookPitch = A->Pitch;
	Mouth = A->Mouth;
}

bool FCrisisPersonProxy::Evaluate(FPoseContext& Out)
{
	if (!Now.Num())
	{
		Out.ResetToRefPose();
		return true;
	}
	const FBoneContainer& Bones = Out.Pose.GetBoneContainer();
	for (int32 n = 0; n < Now.Num(); ++n)
	{
		FCompactPose Pose;
		Pose.SetBoneContainer(&Bones);
		FBlendedCurve Curve;
		Curve.InitFrom(Out.Curve);
		UE::Anim::FStackAttributeContainer Attributes;
		FAnimationPoseData Data(Pose, Curve, Attributes);
		Now[n].Clip->GetAnimationPose(Data, FAnimExtractContext(double(Now[n].Time), false));
		const ScalarRegister W(Now[n].Weight);
		for (const FCompactPoseBoneIndex B : Out.Pose.ForEachBoneIndex())
		{
			if (n == 0)
			{
				Out.Pose[B] = Pose[B] * W;
			}
			else
			{
				Out.Pose[B].AccumulateWithShortestRotation(Pose[B], W);
			}
		}
	}
	Out.Pose.NormalizeRotations();
	const auto Index = [&Bones](const TCHAR* Name)
	{
		const int32 M = Bones.GetPoseBoneIndexForBoneName(Name);
		return M == INDEX_NONE ? FCompactPoseBoneIndex(INDEX_NONE) : Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(M));
	};
	if (FMath::Abs(LookYaw) + FMath::Abs(LookPitch) > 0.5f)
	{
		// the neck takes a third, the head the rest; the axes are those of the figure, not of the bones
		for (const TPair<const TCHAR*, float>& Part : {TPair<const TCHAR*, float>(TEXT("neck_01"), 0.35f), TPair<const TCHAR*, float>(TEXT("head"), 0.65f)})
		{
			const FCompactPoseBoneIndex B = Index(Part.Key);
			if (B == INDEX_NONE)
			{
				continue;
			}
			FQuat Parent = FQuat::Identity;
			for (FCompactPoseBoneIndex P = Bones.GetParentBoneIndex(B); P != INDEX_NONE; P = Bones.GetParentBoneIndex(P))
			{
				Parent = Out.Pose[P].GetRotation() * Parent;
			}
			const FQuat Turn = FQuat(FVector::UpVector, FMath::DegreesToRadians(LookYaw * Part.Value)) * FQuat(FVector::XAxisVector, FMath::DegreesToRadians(LookPitch * Part.Value));
			Out.Pose[B].SetRotation((Parent.Inverse() * Turn * Parent * Out.Pose[B].GetRotation()).GetNormalized());
		}
	}
	const FCompactPoseBoneIndex M = Index(TEXT("mouth"));
	if (M != INDEX_NONE && Mouth > 0.02f)
	{
		Out.Pose[M].SetScale3D(Out.Pose[M].GetScale3D() * FVector(1.f, 1.f + 1.7f * Mouth, 1.f));
	}
	return true;
}
