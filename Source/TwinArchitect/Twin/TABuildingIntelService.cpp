#include "Twin/TABuildingIntelService.h"
#include "Camera/TAMapPawn.h"
#include "Containers/Ticker.h"
#include "Core/TALog.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Geo/TAElevationService.h"
#include "Geo/TAGeoSubsystem.h"
#include "HAL/IConsoleManager.h"
#include "Twin/TABuildingIntelActor.h"
#include "UI/TABuildingIntelScreen.h"

void UTABuildingIntelService::Deinitialize()
{
	if (ElevationTicker.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(ElevationTicker);
		ElevationTicker.Reset();
	}
	if (UTABuildingIntelScreen* S = Screen.Get()) { S->RemoveFromParent(); }
	Super::Deinitialize();
}

bool UTABuildingIntelService::EnsureData(FString* OutError)
{
	if (Data.IsValid())
	{
		return true;
	}
	FString Error;
	TSharedPtr<FTATwinDataset> Loaded = MakeShared<FTATwinDataset>();
	if (!FTATwinData::LoadArea(FTATwinData::GetDefaultDir(), TEXT("westbay"), *Loaded, Error))
	{
		if (OutError) { *OutError = Error; }
		UE_LOG(LogTwinArchitect, Warning, TEXT("Building intelligence: %s"), *Error);
		return false;
	}
	Data = Loaded;
	Model = FTABuildingIntel::Build(*Data);
	return true;
}

double UTABuildingIntelService::GroundAlt(double Lat, double Lon)
{
	if (UTAElevationService* Elevation = GetWorld() ? GetWorld()->GetSubsystem<UTAElevationService>() : nullptr)
	{
		Elevation->Request(Lat, Lon);
		double A = 0.0;
		if (Elevation->TryGetGroundAlt(Lat, Lon, A))
		{
			KnownAltSum += A;
			++KnownAltCount;
			return A;
		}
	}
	// Not known yet: the average of the known ground so far (0 at first). The geometry is prepared again as the elevation arrives.
	return KnownAltCount > 0 ? KnownAltSum / KnownAltCount : 0.0;
}

TArray<int32> UTABuildingIntelService::ComputePaletteIndices(TArray<FLinearColor>& OutPalette) const
{
	OutPalette.Reset();
	for (const FTAIntelBucket& B : FTABuildingIntel::Legend(ColorBy)) { OutPalette.Add(B.Colour); }
	const int32 DimIndex = OutPalette.Num();
	OutPalette.Add(FTABuildingIntel::DimColour());
	TArray<int32> Out;
	if (!Data.IsValid())
	{
		return Out;
	}
	const bool bIsolating = Selections.Num() > 0;
	TSet<int32> Matching;
	if (bIsolating) { Matching.Append(FTABuildingIntel::MatchingIndices(*Data, Selections)); }
	Out.SetNum(Data->Buildings.Num());
	for (int32 i = 0; i < Data->Buildings.Num(); ++i)
	{
		Out[i] = (!bIsolating || Matching.Contains(i)) ? FTABuildingIntel::BucketOf(ColorBy, Data->Buildings[i]) : DimIndex;
	}
	return Out;
}

void UTABuildingIntelService::PrepareGeometry()
{
	ATABuildingIntelActor* V = Visual.Get();
	UTAGeoSubsystem* Geo = GetWorld() ? GetWorld()->GetSubsystem<UTAGeoSubsystem>() : nullptr;
	if (!V || !Geo || !Data.IsValid())
	{
		return;
	}
	KnownAltSum = 0.0;
	KnownAltCount = 0;
	const int32 Count = V->Prepare(*Data, [Geo](const FTAGeoPoint& P) { return Geo->GeoToWorld(P); }, [this](double Lat, double Lon) { return GroundAlt(Lat, Lon); });
	if (const UTAElevationService* E = GetWorld()->GetSubsystem<UTAElevationService>()) { PreparedElevationRevision = E->GetRevision(); }
	UE_LOG(LogTwinArchitect, Log, TEXT("Building intelligence: %d buildings prepared (%d with known ground height)"), Count, KnownAltCount);
}

void UTABuildingIntelService::Refresh()
{
	MatchingCount = Selections.Num() > 0 && Data.IsValid() ? FTABuildingIntel::MatchingIndices(*Data, Selections).Num() : 0;
	if (!bHeadless)
	{
		if (ATABuildingIntelActor* V = Visual.Get())
		{
			TArray<FLinearColor> Palette;
			const TArray<int32> Idx = ComputePaletteIndices(Palette);
			V->Apply(Idx, Palette);
		}
	}
	PushToScreen();
}

void UTABuildingIntelService::PushToScreen()
{
	if (UTABuildingIntelScreen* S = Screen.Get())
	{
		S->SetModel(Model, ColorBy, Selections, MatchingCount);
	}
}

bool UTABuildingIntelService::Open(FString* OutError)
{
	auto Fail = [&](const FString& Why) { if (OutError) { *OutError = Why; } return false; };
	if (!EnsureData(OutError))
	{
		return false;
	}
	bOpen = true;
	if (!bHeadless)
	{
		UWorld* World = GetWorld();
		UTAGeoSubsystem* Geo = World ? World->GetSubsystem<UTAGeoSubsystem>() : nullptr;
		if (!Geo || !Geo->IsMapReady())
		{
			bOpen = false;
			return Fail(TEXT("The map is not ready yet."));
		}
		const FTATwinManifest& M = Data->Manifest;
		AnchorCm = Geo->GeoToWorld(FTAGeoPoint{ 0.5 * (M.South + M.North), 0.5 * (M.West + M.East), 0.0 });
		if (!Visual.IsValid())
		{
			FActorSpawnParameters Params;
			Params.ObjectFlags |= RF_Transient;
			Visual = World->SpawnActor<ATABuildingIntelActor>(AnchorCm, FRotator::ZeroRotator, Params);
		}
		if (ATABuildingIntelActor* V = Visual.Get())
		{
			V->SetActorLocation(AnchorCm);
			V->ShowAll(true);
			if (!V->IsPrepared()) { PrepareGeometry(); }
		}
		if (!Screen.IsValid())
		{
			APlayerController* PC = World->GetFirstPlayerController();
			UTABuildingIntelScreen* S = PC ? CreateWidget<UTABuildingIntelScreen>(PC, UTABuildingIntelScreen::StaticClass()) : nullptr;
			if (!S)
			{
				bOpen = false;
				return Fail(TEXT("The screen could not be created."));
			}
			S->OnRowChosen = [this](ETAIntelGroup G, int32 Bucket, bool bCtrl) { ToggleSelection(G, Bucket, bCtrl); };
			S->OnFacilityChosen = [this](const FTAIntelFacilityRow& Row) { FocusFacility(Row); };
			S->OnColorByClicked = [this]() { CycleColorBy(); };
			S->OnReset = [this]() { Reset(); };
			S->OnClose = [this]() { Close(); };
			S->AddToViewport(110);
			Screen = S;
		}
		if (UTABuildingIntelScreen* S = Screen.Get())
		{
			S->SetModel(Model, ColorBy, Selections, MatchingCount);
			S->ShowScreen();
		}
		// The ground heights arrive as the map loads: prepare the geometry again while they change (a few tries).
		ElevationRetries = 0;
		if (!ElevationTicker.IsValid())
		{
			ElevationTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this](float)
			{
				if (!bOpen || ++ElevationRetries > 8)
				{
					ElevationTicker.Reset();
					return false;
				}
				const UTAElevationService* E = GetWorld() ? GetWorld()->GetSubsystem<UTAElevationService>() : nullptr;
				if (E && E->GetRevision() != PreparedElevationRevision)
				{
					PrepareGeometry();
					Refresh();
				}
				return true;
			}), 3.f);
		}
	}
	Refresh();
	return true;
}

void UTABuildingIntelService::Close()
{
	if (!bOpen)
	{
		return;
	}
	bOpen = false;
	if (!bHeadless)
	{
		if (ATABuildingIntelActor* V = Visual.Get()) { V->ShowAll(false); }
		if (UTABuildingIntelScreen* S = Screen.Get())
		{
			if (S->IsShowing())
			{
				S->OnClose = nullptr; // do not come back here
				S->HideScreen();
				S->OnClose = [this]() { Close(); };
			}
		}
	}
}

void UTABuildingIntelService::Toggle()
{
	if (bOpen) { Close(); } else { FString E; if (!Open(&E)) { UE_LOG(LogTwinArchitect, Warning, TEXT("Building intelligence: %s"), *E); } }
}

void UTABuildingIntelService::SetColorBy(ETAIntelGroup Group)
{
	ColorBy = Group;
	Refresh();
}

void UTABuildingIntelService::CycleColorBy()
{
	const int32 Next = (static_cast<int32>(ColorBy) + 1) % FTABuildingIntel::GroupCount;
	SetColorBy(static_cast<ETAIntelGroup>(Next));
}

void UTABuildingIntelService::ToggleSelection(ETAIntelGroup Group, int32 Bucket, bool bMulti)
{
	if (!Data.IsValid())
	{
		return;
	}
	const FTAIntelGroupModel* GM = Model.Find(Group);
	if (!GM || !GM->Buckets.IsValidIndex(Bucket) || GM->Buckets[Bucket].Count <= 0)
	{
		return; // an empty class does nothing
	}
	const FTAIntelSelection Sel{ Group, Bucket };
	if (Selections.Contains(Sel))
	{
		if (bMulti) { Selections.Remove(Sel); }
		else { Selections.Reset(); } // clicking the pinned row again clears it
	}
	else
	{
		if (!bMulti) { Selections.Reset(); }
		Selections.Add(Sel);
	}
	Refresh();
}

void UTABuildingIntelService::ClearSelection()
{
	Selections.Reset();
	Refresh();
}

void UTABuildingIntelService::Reset()
{
	Selections.Reset();
	ColorBy = ETAIntelGroup::LandUse;
	Refresh();
	if (!bHeadless && Data.IsValid() && GetWorld())
	{
		APlayerController* PC = GetWorld()->GetFirstPlayerController();
		if (ATAMapPawn* Pawn = PC ? Cast<ATAMapPawn>(PC->GetPawn()) : nullptr)
		{
			const FTATwinManifest& M = Data->Manifest;
			Pawn->FlyTo(FTAGeoPoint{ 0.5 * (M.South + M.North), 0.5 * (M.West + M.East), 0.0 }, 3000.f, 0.f, -45.f);
		}
	}
}

void UTABuildingIntelService::FocusFacility(const FTAIntelFacilityRow& Row)
{
	if (bHeadless || !GetWorld())
	{
		return;
	}
	APlayerController* PC = GetWorld()->GetFirstPlayerController();
	if (ATAMapPawn* Pawn = PC ? Cast<ATAMapPawn>(PC->GetPawn()) : nullptr)
	{
		Pawn->FlyTo(Row.Point, 400.f, 0.f, -35.f);
	}
}

TArray<FTAIntelInfoLine> UTABuildingIntelService::GetBuildingInfo(const FString& Id) const
{
	const FTATwinBuilding* B = Data.IsValid() ? Data->FindBuilding(Id) : nullptr;
	return B ? FTABuildingIntel::InfoFor(*B) : TArray<FTAIntelInfoLine>();
}

FString UTABuildingIntelService::DescribeStatus() const
{
	if (!Data.IsValid())
	{
		return TEXT("Building intelligence: not opened (ta.intel open).");
	}
	return FString::Printf(TEXT("Building intelligence %s: %d buildings, colour by %s, %d isolated by %d row(s)."), bOpen ? TEXT("open") : TEXT("closed"),
		Model.BuildingCount, FTABuildingIntel::GroupTitle(ColorBy), MatchingCount, Selections.Num());
}

// ---------------------------------------------------------------------------------------------------------------------
// Console: ta.intel
// ---------------------------------------------------------------------------------------------------------------------
static bool ParseIntelGroup(const FString& S, ETAIntelGroup& Out)
{
	const FString L = S.ToLower();
	if (L == TEXT("landuse") || L == TEXT("land")) { Out = ETAIntelGroup::LandUse; return true; }
	if (L == TEXT("height")) { Out = ETAIntelGroup::HeightBand; return true; }
	if (L == TEXT("floors")) { Out = ETAIntelGroup::FloorBand; return true; }
	if (L == TEXT("footprint")) { Out = ETAIntelGroup::FootprintBand; return true; }
	if (L == TEXT("source")) { Out = ETAIntelGroup::HeightSource; return true; }
	if (L == TEXT("approval")) { Out = ETAIntelGroup::ApprovalStatus; return true; }
	if (L == TEXT("zone")) { Out = ETAIntelGroup::MasterPlanZone; return true; }
	if (L == TEXT("bim")) { Out = ETAIntelGroup::Bim; return true; }
	return false;
}

static FAutoConsoleCommandWithWorldAndArgs GTAIntelCmd(
	TEXT("ta.intel"),
	TEXT("Building intelligence. ta.intel open | close | colorby <landuse|height|floors|footprint|source|approval|zone|bim> | select <group> <bucket> | clear | reset | info <building id>. Key: F9."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		UTABuildingIntelService* Intel = World ? World->GetSubsystem<UTABuildingIntelService>() : nullptr;
		if (!Intel)
		{
			UE_LOG(LogTwinArchitect, Warning, TEXT("ta.intel: no service in this world"));
			return;
		}
		const FString Cmd = Args.Num() > 0 ? Args[0].ToLower() : TEXT("status");
		FString Error;
		ETAIntelGroup G = ETAIntelGroup::LandUse;
		if (Cmd == TEXT("open")) { if (!Intel->Open(&Error)) { UE_LOG(LogTwinArchitect, Warning, TEXT("ta.intel open: %s"), *Error); } }
		else if (Cmd == TEXT("close")) { Intel->Close(); }
		else if (Cmd == TEXT("colorby") && Args.Num() > 1 && ParseIntelGroup(Args[1], G)) { Intel->SetColorBy(G); }
		else if (Cmd == TEXT("select") && Args.Num() > 2 && ParseIntelGroup(Args[1], G)) { Intel->ToggleSelection(G, FCString::Atoi(*Args[2]), /*bMulti=*/true); }
		else if (Cmd == TEXT("clear")) { Intel->ClearSelection(); }
		else if (Cmd == TEXT("reset")) { Intel->Reset(); }
		else if (Cmd == TEXT("info") && Args.Num() > 1)
		{
			for (const FTAIntelInfoLine& L : Intel->GetBuildingInfo(Args[1])) { UE_LOG(LogTwinArchitect, Log, TEXT("  %s: %s %s"), *L.Caption, *L.Value, *L.Flag); }
		}
		UE_LOG(LogTwinArchitect, Log, TEXT("%s"), *Intel->DescribeStatus());
	}));
