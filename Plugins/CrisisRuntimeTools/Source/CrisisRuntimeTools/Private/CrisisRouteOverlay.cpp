#include "CrisisRouteOverlay.h"

#include "CrisisLanguage.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"
#include "UObject/StructOnScope.h"
#include "UObject/UnrealType.h"

namespace
{
	const FLinearColor WayColor(0.72f, 0.3f, 0.01f, 0.95f);      // readable on the light plan
	const FLinearColor GhostColor(0.42f, 0.24f, 0.75f, 0.9f);
	const FLinearColor PlayerColor(0.05f, 0.45f, 0.5f, 1.f);
	const FLinearColor OpenColor(0.95f, 0.35f, 0.1f, 0.95f);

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

void UCrisisRouteOverlay::Breathe(UUserWidget* Painter, const TArray<FCrisisAirSample>& Air, const TArray<FCrisisPlanPart>& Rooms, const TArray<FCrisisPlanPart>& Doors, const TArray<FVector3f>& Ghost, float Now)
{
	const FObjectPropertyBase* PlanP = Painter ? FindFProperty<FObjectPropertyBase>(Painter->GetClass(), TEXT("Plan")) : nullptr;
	const UObject* Plan = PlanP ? PlanP->GetObjectPropertyValue_InContainer(Painter) : nullptr;
	UFunction* F = Painter ? Painter->FindFunction(TEXT("WorldToLocal")) : nullptr;
	if (!Plan || !F || !Air.Num())
	{
		return;
	}
	const int32 Shown = int32(ReadNumber(Painter, TEXT("Floor")));
	int32 I = 0;
	while (I + 1 < Air.Num() && Air[I + 1].Time <= Now)
	{
		++I;
	}
	if (I == LastSample && Shown == LastFloor)
	{
		return;
	}
	LastSample = I;
	LastFloor = Shown;
	const double Base = ReadNumber(Plan, TEXT("FloorBaseZ")), Height = FMath::Max(100.0, ReadNumber(Plan, TEXT("FloorHeight")));
	const int32 Last = FMath::Max(1, int32(ReadNumber(Plan, TEXT("FloorCount")))) - 1;
	auto FloorOf = [&](double Z) { return FMath::Clamp(FMath::FloorToInt((Z - Base + 60.0) / Height), 0, Last); };
	auto Map = [&](const FVector& P) { return FVector2f(ToMap(Painter, F, FVector2D(P.X, P.Y))); };
	const FCrisisAirSample& S = Air[I];
	const bool bGas = S.Gas.Num() > 0;
	Clouds.Reset();
	for (int32 r = 0; r < Rooms.Num(); ++r)
	{
		if (FloorOf(Rooms[r].A.Z) != Shown)
		{
			continue;
		}
		const float Smoke = S.Smoke.IsValidIndex(r) ? S.Smoke[r] / 255.f : 0.f, Gas = S.Gas.IsValidIndex(r) ? S.Gas[r] / 255.f : 0.f;
		const FVector2f A = Map(Rooms[r].A), B = Map(Rooms[r].B);
		const FVector2f Lo(FMath::Min(A.X, B.X), FMath::Min(A.Y, B.Y)), Size(FMath::Abs(B.X - A.X), FMath::Abs(B.Y - A.Y));
		if (Smoke > 0.03f)
		{
			Clouds.Add({Lo, Size, FLinearColor(0.09f, 0.08f, 0.12f, 0.12f + 0.68f * Smoke)});
		}
		if (Gas > 0.06f)
		{
			// yellow while it only smells, red when it can explode
			Clouds.Add({Lo, Size, (Gas >= 0.99f ? FLinearColor(0.9f, 0.08f, 0.04f) : FLinearColor(0.85f, 0.62f, 0.02f)).CopyWithNewOpacity(0.12f + 0.45f * Gas)});
		}
	}
	Open.Reset();
	for (int32 d = 0; d < FMath::Min(Doors.Num(), S.Doors.Num()); ++d)
	{
		if (S.Doors[d] > 60 && FloorOf(Doors[d].A.Z) == Shown)
		{
			Open.Add(Map(Doors[d].A));
			Open.Add(Map(Doors[d].B));
		}
	}
	if (Curve.Num() != Air.Num())
	{
		Curve.Reset();
		for (const FCrisisAirSample& K : Air)
		{
			const TArray<uint8>& V = bGas ? K.Gas : K.Smoke;
			float Sum = 0.f;
			for (const uint8 X : V)
			{
				Sum += X / 255.f;
			}
			Curve.Add(V.Num() ? Sum / V.Num() : 0.f);
		}
	}
	Share = Air.Num() > 1 ? float(I) / (Air.Num() - 1) : 1.f;
	Player = FloorOf(S.Head.Z - 100.0) == Shown ? Map(FVector(S.Head)) : FVector2f(-1, -1);
	GhostTrail.Reset();
	Shade = FVector2f(-1, -1);
	for (int32 g = 0; g < Ghost.Num() && g <= I; ++g)
	{
		if (FloorOf(Ghost[g].Z - 100.0) == Shown)
		{
			GhostTrail.Add(Map(FVector(Ghost[g])));
			Shade = GhostTrail.Last();
		}
	}
	if (Ghost.Num() && FloorOf(Ghost[FMath::Min(I, Ghost.Num() - 1)].Z - 100.0) != Shown)
	{
		Shade = FVector2f(-1, -1);
	}
	AirCaption = UCrisisLanguage::Translate(FString::Printf(TEXT("%s AT %d:%02d"), bGas ? TEXT("GAS") : TEXT("SMOKE"), int32(S.Time) / 60, int32(S.Time) % 60));
	Invalidate(EInvalidateWidgetReason::Paint);
}

int32 UCrisisRouteOverlay::NativePaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Clip, FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle& Style, bool bParentEnabled) const
{
	Layer = Super::NativePaint(Args, Geometry, Clip, Out, Layer, Style, bParentEnabled);
	const FVector2f Shift = (FVector2f(Geometry.GetLocalSize()) - MapSize) * 0.5f;
	const FPaintGeometry Paint = Geometry.ToPaintGeometry(FSlateLayoutTransform(FVector2f(Shift)));
	static const FSlateRoundedBoxBrush Cloud(FLinearColor::White, 6.f);
	static const FSlateRoundedBoxBrush Dot(FLinearColor::White, FVector2f(16.f, 16.f));      // without a radius it is always a circle
	auto Box = [&](const FVector2f& At, const FVector2f& Size, const FSlateBrush* Brush, const FLinearColor& Color, int32 Over)
	{
		FSlateDrawElement::MakeBox(Out, Layer + Over, Geometry.ToPaintGeometry(Size, FSlateLayoutTransform(Shift + At)), Brush, ESlateDrawEffect::None, Color);
	};
	for (const FCloud& C : Clouds)
	{
		Box(C.At, C.Size, &Cloud, C.Color, 1);
	}
	for (int32 i = 0; i + 1 < Open.Num(); i += 2)
	{
		FSlateDrawElement::MakeLines(Out, Layer + 1, Paint, TArray<FVector2f>{Open[i], Open[i + 1]}, ESlateDrawEffect::None, OpenColor, true, 5.f);
	}
	if (GhostTrail.Num() > 1)
	{
		for (const FVector2f& P : GhostTrail)
		{
			Box(P - FVector2f(3, 3), FVector2f(6, 6), &Dot, GhostColor.CopyWithNewOpacity(0.6f), 1);
		}
	}
	for (const TPair<FVector2f, FLinearColor>& M : {TPair<FVector2f, FLinearColor>(Shade, GhostColor), TPair<FVector2f, FLinearColor>(Player, PlayerColor)})
	{
		if (M.Key.X >= 0.f)
		{
			Box(M.Key - FVector2f(11, 11), FVector2f(22, 22), &Dot, FLinearColor::White, 2);
			Box(M.Key - FVector2f(8, 8), FVector2f(16, 16), &Dot, M.Value, 2);
		}
	}
	const FSlateFontInfo Small = FCoreStyle::GetDefaultFontStyle("Bold", 13);
	if (Curve.Num() > 1)
	{
		// how the whole building filled, with the shown time
		const FVector2f At(MapSize.X - 330.f, MapSize.Y - 62.f), Size(300.f, 44.f);
		Box(At - FVector2f(10, 24), Size + FVector2f(20, 32), &Cloud, FLinearColor(1.f, 0.97f, 0.9f, 0.82f), 1);
		float Top = 0.05f;
		for (const float V : Curve)
		{
			Top = FMath::Max(Top, V);
		}
		TArray<FVector2f> Line;
		const int32 Step = FMath::Max(1, Curve.Num() / 150);
		for (int32 i = 0; i < Curve.Num(); i += Step)
		{
			Line.Add(At + FVector2f(Size.X * i / (Curve.Num() - 1), Size.Y * (1.f - Curve[i] / Top)));
		}
		FSlateDrawElement::MakeLines(Out, Layer + 2, Paint, Line, ESlateDrawEffect::None, FLinearColor(0.12f, 0.1f, 0.18f, 1.f), true, 2.5f);
		FSlateDrawElement::MakeLines(Out, Layer + 2, Paint, TArray<FVector2f>{At + FVector2f(Size.X * Share, 0), At + FVector2f(Size.X * Share, Size.Y)}, ESlateDrawEffect::None, OpenColor, true, 3.f);
		FSlateDrawElement::MakeText(Out, Layer + 2, Geometry.ToPaintGeometry(FVector2f(300, 20), FSlateLayoutTransform(Shift + At - FVector2f(0, 22))), AirCaption, Small, ESlateDrawEffect::None, FLinearColor(0.12f, 0.1f, 0.18f, 1.f));
	}
	if (GhostTrail.Num() > 1 || Shade.X >= 0.f)
	{
		const FVector2f At(20.f, MapSize.Y - 60.f);
		Box(At + FVector2f(12, 4), FVector2f(14, 14), &Dot, GhostColor, 2);
		FSlateDrawElement::MakeText(Out, Layer + 2, Geometry.ToPaintGeometry(FVector2f(600, 24), FSlateLayoutTransform(Shift + At + FVector2f(52, 0))), UCrisisLanguage::Translate(TEXT("YOUR LAST ATTEMPT")), Small, ESlateDrawEffect::None, GhostColor);
	}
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
	return Layer + 2;
}
