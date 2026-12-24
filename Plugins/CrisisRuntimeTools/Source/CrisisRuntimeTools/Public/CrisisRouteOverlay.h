#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "CrisisMoment.h"
#include "CrisisRouteOverlay.generated.h"

/** Draws the recommended way as a dashed line over the floor plan of the review. */
UCLASS(NotBlueprintable)
class UCrisisRouteOverlay : public UUserWidget
{
	GENERATED_BODY()

public:
	/** Takes the shown storey from the route painter and prepares the line; does nothing while neither changed. */
	void Follow(UUserWidget* Painter, const TArray<FVector>& Way, float BestCm, float WalkedCm);
	/** The spread of smoke or gas, the open doors, the player and the previous attempt at the time shown by the replay. */
	void Breathe(UUserWidget* Painter, const TArray<FCrisisAirSample>& Air, const TArray<FCrisisPlanPart>& Rooms, const TArray<FCrisisPlanPart>& Doors, const TArray<FVector3f>& Ghost, float Now);

protected:
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Clip, FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle& Style, bool bParentEnabled) const override;

private:
	TArray<TArray<FVector2f>> Dashes;
	FVector2f MapSize = FVector2f(1120, 660);
	FString Caption;
	int32 Floor = -1, Points = 0;

	struct FCloud
	{
		FVector2f At, Size;
		FLinearColor Color;
	};
	TArray<FCloud> Clouds;
	/** Pairs of points: leaves that stand open. */
	TArray<FVector2f> Open;
	/** Share of the building in smoke or gas over time, 0..1. */
	TArray<float> Curve;
	TArray<FVector2f> GhostTrail;
	FVector2f Player = FVector2f(-1, -1), Shade = FVector2f(-1, -1);
	FString AirCaption;
	float Share = 1.f;
	int32 LastSample = -1, LastFloor = -1;
};
