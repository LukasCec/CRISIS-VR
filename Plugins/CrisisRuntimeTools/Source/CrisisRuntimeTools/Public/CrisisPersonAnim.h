#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimInstanceProxy.h"
#include "CrisisPersonAnim.generated.h"

class UAnimSequence;

/** What a cartoon person is doing. The names are the names of the clips: /Game/Characters/People/A_<Name>. */
UENUM(BlueprintType)
enum class ECrisisClip : uint8
{
	Idle, Idle2, Walk, Run, CrouchWalk, CrouchIdle, Scared, Cower, Sit, Hurt, Limp, Lie, Wave, Talk, Impatient, Num UMETA(Hidden)
};

struct FCrisisClipNow
{
	const UAnimSequence* Clip = nullptr;
	float Time = 0.f, Weight = 0.f;
};

USTRUCT()
struct FCrisisPersonProxy : public FAnimInstanceProxy
{
	GENERATED_BODY()

	FCrisisPersonProxy() {}
	FCrisisPersonProxy(UAnimInstance* I) : FAnimInstanceProxy(I) {}
	virtual void PreUpdate(UAnimInstance* I, float Dt) override;
	virtual bool Evaluate(FPoseContext& Out) override;

	TArray<FCrisisClipNow, TInlineAllocator<6>> Now;
	float LookYaw = 0.f, LookPitch = 0.f, Mouth = 0.f;
};

/** Smooth blending of looping clips, steps that match the speed, a head that turns to the player and a mouth that moves with the caption. */
UCLASS(Transient)
class CRISISRUNTIMETOOLS_API UCrisisPersonAnim : public UAnimInstance
{
	GENERATED_BODY()

public:
	/** The pose while standing; the steps are chosen by the speed. */
	UPROPERTY(BlueprintReadOnly, Category = "Person") ECrisisClip Stand = ECrisisClip::Idle;
	bool bLow = false, bLimp = false, bTalking = false;
	/** Where the head should turn, in degrees relative to the body. */
	float WantYaw = 0.f, WantPitch = 0.f;
	/** The strongest clip now (tests). */
	UPROPERTY(BlueprintReadOnly, Category = "Person") ECrisisClip Shown = ECrisisClip::Idle;

	virtual void NativeInitializeAnimation() override;
	virtual void NativeUpdateAnimation(float Dt) override;

protected:
	virtual FAnimInstanceProxy* CreateAnimInstanceProxy() override { return new FCrisisPersonProxy(this); }
	virtual void DestroyAnimInstanceProxy(FAnimInstanceProxy* P) override { delete static_cast<FCrisisPersonProxy*>(P); }

private:
	friend struct FCrisisPersonProxy;
	UPROPERTY(Transient) TArray<TObjectPtr<UAnimSequence>> Clips;
	float Weight[(int32)ECrisisClip::Num] = {}, Time[(int32)ECrisisClip::Num] = {};
	float Phase = 0.f, Yaw = 0.f, Pitch = 0.f, Mouth = 0.f, Age = 0.f, Own = 1.f, Other = 9.f, Speed = 0.f;
};
