#pragma once

#include "CoreMinimal.h"
#include "Core/TAProjectTypes.h"
#include "Models/TAModelLibrary.h"
#include "UI/TAWidgetBase.h"
#include "TAModelGallery.generated.h"

class UTexture2D;
class UVerticalBox;
class UWrapBox;

/** Pure rules of the model gallery (tested without a screen). */
struct TWINARCHITECT_API FTAModelGallery
{
	struct FTile
	{
		FString Id;
		FString Name;
		FString Caption;
	};

	/** One tile per library model, sorted by name (case-insensitive, then id), with a size caption "12 x 8 x 6 m". */
	static TArray<FTile> Tiles(const TArray<FTAModelEntry>& Models);
	/** A point a model may be placed at: finite, inside the lat / lon range, and not the null island (0, 0). */
	static bool IsPointValid(const FTAGeoPoint& Point);
	/**
	 * Where the N-th copy placed at the same site goes: copy 0 on the site itself, the others on a spiral (8 m * sqrt(N), golden angle)
	 * so repeated "Add" clicks do not stack models on top of each other.
	 */
	static FTAGeoPoint SpiralPoint(const FTAGeoPoint& Site, int32 N);
	/** Offset in metres east / north of the N-th spiral position. */
	static FVector2D SpiralOffsetM(int32 N);
	/** How many of the given points lie within RadiusM of the site (flat-earth distance, fine at this scale): the N for SpiralPoint. */
	static int32 CountNear(const TArray<FTAGeoPoint>& Existing, const FTAGeoPoint& Site, double RadiusM);
};

/**
 * BT-138: the model gallery: a glass card with a thumbnail tile for every model in the library (the 16 bundled demo models and the
 * user's own). Click a tile to place the model at the site pin; press a tile and release over the map to drop it there.
 */
UCLASS()
class TWINARCHITECT_API UTAModelGallery : public UTAWidgetBase
{
	GENERATED_BODY()

public:
	/** What the library holds (called on every Open / Refresh). */
	TFunction<TArray<FTAModelEntry>()> ModelProvider;
	/** The thumbnail of a model, or null (a plain tile is drawn). */
	TFunction<UTexture2D*(const FString&)> ThumbnailProvider;
	/** Click: place at the site pin. */
	TFunction<void(const FString& /*ModelId*/)> OnPlaceAtSite;
	/** Press on a tile and release outside the gallery: place where the cursor is (the owner reads the cursor). */
	TFunction<void(const FString& /*ModelId*/)> OnDropped;
	/** "More: trees, roads and areas" (opens the Components section). */
	TFunction<void()> OnMore;
	TFunction<void()> OnClosed;

	void Open();
	void Close();
	void Toggle() { if (bOpen) { Close(); } else { Open(); } }
	void Refresh();
	bool IsOpen() const { return bOpen; }
	int32 GetTileCount() const { return Tiles.Num(); }
	const TArray<FTAModelGallery::FTile>& GetTiles() const { return Tiles; }

	/** Same as clicking / dropping a tile (tests and the console). False for an unknown id. */
	bool PlaceAtSite(const FString& ModelId);
	bool DropOnMap(const FString& ModelId);

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;

private:
	void BuildTree();
	void HandleTilePressed(int32 Index);
	void HandleTileReleased(int32 Index, bool bOverButton);

	UPROPERTY(Transient)
	TObjectPtr<UVerticalBox> Body;

	TArray<FTAModelGallery::FTile> Tiles;
	FString PressedId;
	bool bOpen = false;
};
