#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "CrisisRouteOverlay.generated.h"

/** Draws the recommended way as a dashed line over the floor plan of the review. */
UCLASS(NotBlueprintable)
class UCrisisRouteOverlay : public UUserWidget
{
	GENERATED_BODY()

public:
	/** Takes the shown storey from the route painter and prepares the line; does nothing while neither changed. */
	void Follow(UUserWidget* Painter, const TArray<FVector>& Way, float BestCm, float WalkedCm);

protected:
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Clip, FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle& Style, bool bParentEnabled) const override;

private:
	TArray<TArray<FVector2f>> Dashes;
	FVector2f MapSize = FVector2f(1120, 660);
	FString Caption;
	int32 Floor = -1, Points = 0;
};
