#include "CrisisRouteOverlay.h"

#include "CrisisLanguage.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"
#include "UObject/StructOnScope.h"
#include "UObject/UnrealType.h"

namespace
{
	const FLinearColor WayColor(1.f, 0.86f, 0.35f, 0.95f);

	double ReadNumber(const UObject* O, const TCHAR* Name)
	{
		const FNumericProperty* P = O ? FindFProperty<FNumericProperty>(O->GetClass(), Name) : nullptr;
		if (!P)
		{
			return 0.0;
		}
		const void* V = P->ContainerPtrToValuePtr<void>(O);
		return P->IsFloatingPoint() ? P->GetFloatingPointPropertyValue(V) : double(P->GetSignedIntPropertyValue(V));
	}

	FVector2D ToMap(UUserWidget* Painter, UFunction* F, const FVector2D& World)
	{
		FStructOnScope Args(F);
		const FStructProperty* In = FindFProperty<FStructProperty>(F, TEXT("Pos"));
		const FStructProperty* Local = FindFProperty<FStructProperty>(F, TEXT("Local"));
		if (!In || !Local)
		{
			return FVector2D::ZeroVector;
		}
		*In->ContainerPtrToValuePtr<FVector2D>(Args.GetStructMemory()) = World;
		Painter->ProcessEvent(F, Args.GetStructMemory());
		return *Local->ContainerPtrToValuePtr<FVector2D>(Args.GetStructMemory());
	}
}

void UCrisisRouteOverlay::Follow(UUserWidget* Painter, const TArray<FVector>& Way, float BestCm, float WalkedCm)
{
	const FObjectPropertyBase* PlanP = Painter ? FindFProperty<FObjectPropertyBase>(Painter->GetClass(), TEXT("Plan")) : nullptr;
	const UObject* Plan = PlanP ? PlanP->GetObjectPropertyValue_InContainer(Painter) : nullptr;
	UFunction* F = Painter ? Painter->FindFunction(TEXT("WorldToLocal")) : nullptr;
	if (!Plan || !F)
	{
		return;
	}
	Caption = UCrisisLanguage::Translate(FString::Printf(TEXT("RECOMMENDED WAY: %d M, YOURS: %d M"), FMath::RoundToInt(BestCm / 100.f), FMath::RoundToInt(WalkedCm / 100.f)));
	const int32 Now = int32(ReadNumber(Painter, TEXT("Floor")));
	if (Now == Floor && Points == Way.Num())
	{
		return;
	}
	Floor = Now;
	Points = Way.Num();
	if (const FStructProperty* S = FindFProperty<FStructProperty>(Painter->GetClass(), TEXT("MapSize")))
	{
		MapSize = FVector2f(*S->ContainerPtrToValuePtr<FVector2D>(Painter));
	}
	const double Base = ReadNumber(Plan, TEXT("FloorBaseZ")), Height = FMath::Max(100.0, ReadNumber(Plan, TEXT("FloorHeight")));
	const int32 Last = FMath::Max(1, int32(ReadNumber(Plan, TEXT("FloorCount")))) - 1;
	// walk along the way in small steps: 90 cm line, 60 cm gap, only what lies on this storey
	Dashes.Reset();
	TArray<FVector2f> Dash;
	double Walk = 0.0;
	auto Close = [&]()
	{
		if (Dash.Num() > 1)
		{
			Dashes.Add(Dash);
		}
		Dash.Reset();
	};
	for (int32 i = 1; i < Way.Num(); ++i)
	{
		const double Length = FVector::Dist(Way[i - 1], Way[i]);
		const int32 Steps = FMath::Max(1, FMath::CeilToInt(Length / 30.0));
		for (int32 s = 0; s <= Steps; ++s)
		{
			const FVector At = FMath::Lerp(Way[i - 1], Way[i], double(s) / Steps);
			const int32 On = FMath::Clamp(FMath::FloorToInt((At.Z - Base + 60.0) / Height), 0, Last);
			if (On != Floor || FMath::Fmod(Walk + Length * s / Steps, 150.0) > 90.0)
			{
				Close();
				continue;
			}
			Dash.Add(FVector2f(ToMap(Painter, F, FVector2D(At.X, At.Y))));
		}
		Walk += Length;
	}
	Close();
	Invalidate(EInvalidateWidgetReason::Paint);
}

int32 UCrisisRouteOverlay::NativePaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Clip, FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle& Style, bool bParentEnabled) const
{
	Layer = Super::NativePaint(Args, Geometry, Clip, Out, Layer, Style, bParentEnabled);
	const FVector2f Shift = (FVector2f(Geometry.GetLocalSize()) - MapSize) * 0.5f;
	const FPaintGeometry Paint = Geometry.ToPaintGeometry(FSlateLayoutTransform(FVector2f(Shift)));
	for (const TArray<FVector2f>& D : Dashes)
	{
		FSlateDrawElement::MakeLines(Out, Layer + 1, Paint, D, ESlateDrawEffect::None, WayColor, true, 4.f);
	}
	if (!Caption.IsEmpty())
	{
		const FVector2f At(20.f, MapSize.Y - 34.f);
		FSlateDrawElement::MakeLines(Out, Layer + 1, Paint, TArray<FVector2f>{At + FVector2f(0, 11), At + FVector2f(16, 11)}, ESlateDrawEffect::None, WayColor, true, 4.f);
		FSlateDrawElement::MakeLines(Out, Layer + 1, Paint, TArray<FVector2f>{At + FVector2f(24, 11), At + FVector2f(40, 11)}, ESlateDrawEffect::None, WayColor, true, 4.f);
		FSlateDrawElement::MakeText(Out, Layer + 1, Geometry.ToPaintGeometry(FVector2f(900, 24), FSlateLayoutTransform(Shift + At + FVector2f(52, 0))), Caption,
			FCoreStyle::GetDefaultFontStyle("Bold", 14), ESlateDrawEffect::None, WayColor);
	}
	return Layer + 1;
}
