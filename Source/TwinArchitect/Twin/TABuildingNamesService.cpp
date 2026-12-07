#include "Twin/TABuildingNamesService.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "Core/TALog.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Geo/TAElevationService.h"
#include "Geo/TAGeoSubsystem.h"
#include "HAL/IConsoleManager.h"
#include "HttpModule.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "Misc/ConfigCacheIni.h"
#include "Twin/TATwinData.h"
#include "UI/TABuildingNameWidget.h"

bool UTABuildingNamesService::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* World = Cast<UWorld>(Outer);
	return World && World->IsGameWorld() && Super::ShouldCreateSubsystem(Outer);
}

ETANamesMode UTABuildingNamesService::LoadModeSetting()
{
	int32 M = 1; // Smart by default: the reference look has the names
	bool bLegacy = true;
	if (GConfig)
	{
		if (GConfig->GetInt(TEXT("TwinArchitect"), TEXT("BuildingNamesMode"), M, GGameUserSettingsIni)) { return static_cast<ETANamesMode>(FMath::Clamp(M, 0, 2)); }
		GConfig->GetBool(TEXT("TwinArchitect"), TEXT("BuildingNames"), bLegacy, GGameUserSettingsIni); // the older on / off setting
	}
	return bLegacy ? ETANamesMode::Smart : ETANamesMode::Off;
}

bool UTABuildingNamesService::LoadEnabledSetting()
{
	return LoadModeSetting() != ETANamesMode::Off;
}

void UTABuildingNamesService::SetMode(ETANamesMode InMode, bool bSave)
{
	Mode = InMode;
	bEnabled = InMode != ETANamesMode::Off;
	bSettingRead = true;
	if (bSave && GConfig)
	{
		GConfig->SetInt(TEXT("TwinArchitect"), TEXT("BuildingNamesMode"), static_cast<int32>(InMode), GGameUserSettingsIni);
		GConfig->SetBool(TEXT("TwinArchitect"), TEXT("BuildingNames"), bEnabled, GGameUserSettingsIni);
		GConfig->Flush(false, GGameUserSettingsIni);
	}
	if (!bEnabled && Widget) { Widget->HideAll(); ShownCount = 0; PreviousKeys.Reset(); }
}

void UTABuildingNamesService::SetEnabled(bool bOn, bool bSave)
{
	const ETANamesMode Saved = LoadModeSetting();
	SetMode(bOn ? (Saved == ETANamesMode::Off ? ETANamesMode::Smart : Saved) : ETANamesMode::Off, bSave);
}

void UTABuildingNamesService::LoadLocalNames()
{
	if (bLocalLoaded) { return; }
	bLocalLoaded = true;
	FTATwinDataset Data;
	FString Error;
	if (!FTATwinData::LoadArea(FTATwinData::GetDefaultDir(), TEXT("westbay"), Data, Error))
	{
		UE_LOG(LogTwinArchitect, Log, TEXT("Building names: no offline dataset (%s)."), *Error);
		return;
	}
	for (const FTABuildingNames::FNamed& N : FTABuildingNames::NamedFrom(Data))
	{
		FLabelEntry E;
		E.Text = N.Name; E.Point = N.Point; E.Priority = N.HeightM;
		LocalLabels.Add(MoveTemp(E));
	}
	UE_LOG(LogTwinArchitect, Log, TEXT("Building names: %d names from the offline West Bay dataset."), LocalLabels.Num());
}

int32 UTABuildingNamesService::StoreNodeLabels(int32 NodeIndex, const TArray<FTAI3sLabels::FLabel>& Labels)
{
	TArray<FLabelEntry>& Out = NodeLabels.FindOrAdd(NodeIndex);
	Out.Reset();
	TSet<FString> Seen;
	for (const FTAI3sLabels::FLabel& L : Labels)
	{
		if (L.Text.IsEmpty()) { continue; }
		const FString Key = FTABuildingNames::DedupeKey(FTABuildingNames::FNamed{ L.Text, L.Point, 0.f });
		if (Seen.Contains(Key)) { continue; }
		Seen.Add(Key);
		FLabelEntry E;
		E.Text = L.Text;
		E.Point = L.Point;
		E.Priority = FMath::Max(1.f, 200.f - L.Level * 8.f); // shallower node = more important label
		Out.Add(MoveTemp(E));
	}
	return Out.Num();
}

void UTABuildingNamesService::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	if (!bSettingRead) { Mode = LoadModeSetting(); bEnabled = Mode != ETANamesMode::Off; bSettingRead = true; }
	Elapsed += DeltaTime;
	if (Elapsed < 0.2f) { return; }
	ElapsedSelect += Elapsed;
	Elapsed = 0.f;
	if (bEnabled) { Update(); }
}

// ---------------------------------------------------------------------------------------------------------------------
// Walking the node tree
// ---------------------------------------------------------------------------------------------------------------------

void UTABuildingNamesService::SelectNodes(double CamLat, double CamLon, double CamAlt, TArray<int32>& OutSelected)
{
	const FTAI3sLabels::FCut Cut = FTAI3sLabels::SelectCut(
		[this](int32 I) { return Nodes.Find(I); },
		[this](int32 I) { return NodeLabels.Contains(I); },
		NodeLevels, CamLat, CamLon, CamAlt, RangeM, MaxSelectedNodes);
	OutSelected = Cut.Selected;
	for (const int32 Page : Cut.NeedPages) { EnsurePage(Page); }
	for (const int32 Node : Cut.NeedNodes) { RequestNode(Node); }
}

// ---------------------------------------------------------------------------------------------------------------------
// Network (small public GETs: no key, no user data; only node numbers)
// ---------------------------------------------------------------------------------------------------------------------

void UTABuildingNamesService::EnsurePage(int32 Page)
{
	if (Page < 0 || PagesLoaded.Contains(Page) || PagesInFlight.Contains(Page) || PagesInFlight.Num() >= MaxPagesInFlight) { return; }
	if (FPlatformTime::Seconds() < BackoffUntil || PageFailures.FindRef(Page) >= 3) { return; }
	PagesInFlight.Add(Page);
	TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Req = FHttpModule::Get().CreateRequest();
	Req->SetURL(FString::Printf(TEXT("%s/nodepages/%d?f=json"), FTAI3sLabels::GetLayerUrl(), Page));
	Req->SetVerb(TEXT("GET"));
	Req->SetHeader(TEXT("User-Agent"), TEXT("TwinArchitect")); // a generic client name: nothing about the user or project is sent
	Req->SetTimeout(20.f);
	Req->OnProcessRequestComplete().BindWeakLambda(this, [this, Page](FHttpRequestPtr, FHttpResponsePtr Resp, bool bSucceeded)
	{
		HandlePage(Page, bSucceeded && Resp.IsValid(), Resp.IsValid() ? Resp->GetResponseCode() : 0, Resp.IsValid() ? Resp->GetContentAsString() : FString());
	});
	if (!Req->ProcessRequest()) { HandlePage(Page, false, 0, FString()); }
}

void UTABuildingNamesService::HandlePage(int32 Page, bool bOk, int32 Code, const FString& Body)
{
	PagesInFlight.Remove(Page);
	TArray<FTAI3sLabels::FNode> Parsed;
	FString Error;
	if (bOk && Code == 200 && FTAI3sLabels::ParseNodePage(Body, Parsed, Error))
	{
		PagesLoaded.Add(Page);
		ConsecutiveFailures = 0;
		for (FTAI3sLabels::FNode& N : Parsed) { Nodes.Add(N.Index, N); }
		return;
	}
	++PageFailures.FindOrAdd(Page);
	++ConsecutiveFailures;
	BackoffUntil = FPlatformTime::Seconds() + FMath::Min(120.0, 10.0 * ConsecutiveFailures);
	UE_LOG(LogTwinArchitect, Log, TEXT("Building names: node page %d not read (code %d%s%s); waiting."), Page, Code, Error.IsEmpty() ? TEXT("") : TEXT(", "), *Error);
}

void UTABuildingNamesService::RequestNode(int32 NodeIndex)
{
	const FTAI3sLabels::FNode* N = Nodes.Find(NodeIndex);
	const double Now = FPlatformTime::Seconds();
	if (!N || !N->bHasMesh || Jobs.Contains(NodeIndex) || Jobs.Num() >= MaxNodesInFlight || Now < BackoffUntil) { return; }
	if (NodeFailures.FindRef(NodeIndex) >= 3 || Now < NodeRetryAt.FindRef(NodeIndex)) { return; }
	Jobs.Add(NodeIndex);
	for (const bool bGeometry : { true, false })
	{
		TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Req = FHttpModule::Get().CreateRequest();
		Req->SetURL(bGeometry
			? FString::Printf(TEXT("%s/nodes/%d/geometries/0"), FTAI3sLabels::GetLayerUrl(), N->GeometryResource)
			: FString::Printf(TEXT("%s/nodes/%d/attributes/f_0/0"), FTAI3sLabels::GetLayerUrl(), N->AttributeResource));
		Req->SetVerb(TEXT("GET"));
		Req->SetHeader(TEXT("User-Agent"), TEXT("TwinArchitect"));
		Req->SetTimeout(20.f);
		Req->OnProcessRequestComplete().BindWeakLambda(this, [this, NodeIndex, bGeometry](FHttpRequestPtr, FHttpResponsePtr Resp, bool bSucceeded)
		{
			HandleGet(NodeIndex, bGeometry, bSucceeded && Resp.IsValid(), Resp.IsValid() ? Resp->GetResponseCode() : 0, Resp.IsValid() ? Resp->GetContent() : TArray<uint8>());
		});
		if (!Req->ProcessRequest()) { HandleGet(NodeIndex, bGeometry, false, 0, TArray<uint8>()); }
	}
}

void UTABuildingNamesService::HandleGet(int32 NodeIndex, bool bGeometry, bool bOk, int32 Code, const TArray<uint8>& Body)
{
	FJob* Job = Jobs.Find(NodeIndex);
	if (!Job) { return; }
	if (!bOk || Code != 200 || Body.Num() == 0) { Job->bFailed = true; }
	if (bGeometry) { Job->bGeometryDone = true; if (bOk && Code == 200) { Job->Geometry = Body; } }
	else { Job->bAttributeDone = true; if (bOk && Code == 200) { Job->Attribute = Body; } }
	if (Job->bGeometryDone && Job->bAttributeDone) { FinishJob(NodeIndex); }
}

void UTABuildingNamesService::FinishJob(int32 NodeIndex)
{
	FJob Job;
	if (FJob* Found = Jobs.Find(NodeIndex)) { Job = MoveTemp(*Found); }
	Jobs.Remove(NodeIndex);
	const FTAI3sLabels::FNode* N = Nodes.Find(NodeIndex);
	FString Error;
	TArray<FVector3f> Offsets;
	TArray<int32> Feature;
	TArray<FString> Texts;
	if (N && !Job.bFailed && FTAI3sLabels::DecodeGeometry(Job.Geometry, Offsets, Feature, Error) && FTAI3sLabels::ParseLabelAttribute(Job.Attribute, N->VertexCount > 0 ? N->VertexCount : -1, Texts, Error))
	{
		TArray<FTAI3sLabels::FLabel> Labels;
		const int32 Level = NodeLevels.FindRef(NodeIndex);
		for (int32 I = 0; I < Offsets.Num(); ++I)
		{
			if (!Texts.IsValidIndex(Feature[I])) { continue; }
			FTAI3sLabels::FLabel L;
			L.Text = Texts[Feature[I]];
			L.Level = Level;
			if (FTAI3sLabels::ToGeo(*N, Offsets[I], L.Point)) { Labels.Add(MoveTemp(L)); }
		}
		StoreNodeLabels(NodeIndex, Labels);
		ConsecutiveFailures = 0;
		return;
	}
	// Failed: try again later (at most 3 times); an unreadable node is given up for the session.
	const int32 Fails = ++NodeFailures.FindOrAdd(NodeIndex);
	NodeRetryAt.FindOrAdd(NodeIndex) = FPlatformTime::Seconds() + 20.0 * Fails;
	++ConsecutiveFailures;
	BackoffUntil = FPlatformTime::Seconds() + FMath::Min(60.0, 5.0 * ConsecutiveFailures);
	UE_LOG(LogTwinArchitect, Log, TEXT("Building names: node %d not read (%s)."), NodeIndex, Error.IsEmpty() ? TEXT("request failed") : *Error);
}

void UTABuildingNamesService::Evict(double CamLat, double CamLon)
{
	if (NodeLabels.Num() <= MaxLoadedNodes) { return; }
	TArray<TPair<double, int32>> ByDistance;
	for (const TPair<int32, TArray<FLabelEntry>>& P : NodeLabels)
	{
		const FTAI3sLabels::FNode* N = Nodes.Find(P.Key);
		ByDistance.Add(TPair<double, int32>(N ? FTAI3sLabels::DistanceToNodeM(*N, CamLat, CamLon, 0.0) : 1.0e12, P.Key));
	}
	ByDistance.Sort([](const TPair<double, int32>& A, const TPair<double, int32>& B) { return A.Key > B.Key; });
	for (int32 I = 0; I < ByDistance.Num() - MaxLoadedNodes * 3 / 4; ++I) { NodeLabels.Remove(ByDistance[I].Value); }
}

// ---------------------------------------------------------------------------------------------------------------------
// Placing the labels
// ---------------------------------------------------------------------------------------------------------------------

void UTABuildingNamesService::ResolvePositions(TArray<FLabelEntry*>& Active, double CamLat, double CamLon)
{
	UWorld* World = GetWorld();
	UTAGeoSubsystem* Geo = World ? World->GetSubsystem<UTAGeoSubsystem>() : nullptr;
	UTAElevationService* Elevation = World ? World->GetSubsystem<UTAElevationService>() : nullptr;
	if (!Geo || !Elevation) { return; }
	const double Now = FPlatformTime::Seconds();
	TArray<FLabelEntry*> Pending;
	for (FLabelEntry* E : Active)
	{
		if (!E->bHavePosition)
		{
			double Alt = 0.0;
			if (Elevation->TryGetGroundAlt(E->Point.Lat, E->Point.Lon, Alt))
			{
				// The layer is "relative to scene": height above the ground or the building under it. Start on the ground plus a lift.
				E->Cm = Geo->GeoToWorld(FTAGeoPoint{ E->Point.Lat, E->Point.Lon, Alt + FMath::Max(0.0, E->Point.Alt) + 12.0 });
				E->bHavePosition = true;
			}
			else { Pending.Add(E); }
		}
	}
	Pending.Sort([&](const FLabelEntry& A, const FLabelEntry& B)
	{
		const double Da = FMath::Square(A.Point.Lat - CamLat) + FMath::Square(A.Point.Lon - CamLon), Db = FMath::Square(B.Point.Lat - CamLat) + FMath::Square(B.Point.Lon - CamLon);
		return Da < Db;
	});
	for (int32 K = 0; K < Pending.Num() && K < 40; ++K) { Elevation->Request(Pending[K]->Point.Lat, Pending[K]->Point.Lon); }

	// Put the label on top of the 3D building under it: a downward trace against the loaded building tiles (a few a round; the tiles may still be
	// loading, so a label tries a few times, a few seconds apart).
	int32 Traces = 0;
	for (FLabelEntry* E : Active)
	{
		if (!E->bHavePosition || E->TraceTries >= 3 || Now < E->NextTraceSeconds || Traces >= 12) { continue; }
		++Traces;
		++E->TraceTries;
		E->NextTraceSeconds = Now + 4.0;
		FHitResult Hit;
		const FVector From = E->Cm + FVector(0.0, 0.0, 40000.0);
		const FVector To = E->Cm - FVector(0.0, 0.0, 6000.0);
		FCollisionQueryParams Params(SCENE_QUERY_STAT(TABuildingNameTrace), false);
		if (World->LineTraceSingleByChannel(Hit, From, To, ECC_Visibility, Params) && Hit.ImpactPoint.Z > E->Cm.Z - 1500.0)
		{
			E->Cm.Z = Hit.ImpactPoint.Z + 600.0; // 6 m above the roof
		}
	}
}

void UTABuildingNamesService::Update()
{
	UWorld* World = GetWorld();
	APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	UTAGeoSubsystem* Geo = World ? World->GetSubsystem<UTAGeoSubsystem>() : nullptr;
	UTAElevationService* Elevation = World ? World->GetSubsystem<UTAElevationService>() : nullptr;
	if (!PC || !Geo || !Elevation || !Geo->IsMapReady()) { return; }
	LoadLocalNames();
	if (!Widget)
	{
		Widget = CreateWidget<UTABuildingNameWidget>(PC, UTABuildingNameWidget::StaticClass());
		if (Widget) { Widget->AddToViewport(5); } // below the HUD (10): a name never draws over a panel or a dialog
	}
	if (!Widget) { return; }

	FVector CamLoc;
	FRotator CamRot;
	PC->GetPlayerViewPoint(CamLoc, CamRot);
	const FTAGeoPoint Cam = Geo->WorldToGeo(CamLoc);
	if (!FMath::IsFinite(Cam.Lat) || !FMath::IsFinite(Cam.Lon)) { return; }

	// Which streamed nodes the camera needs (a few times a second); the cut changes as you fly.
	if (ElapsedSelect >= 0.5f)
	{
		ElapsedSelect = 0.f;
		if (FMath::IsFinite(Cam.Alt) && Cam.Alt < MaxCameraAltitudeM) { SelectNodes(Cam.Lat, Cam.Lon, FMath::Max(0.0, Cam.Alt), LastSelected); }
		else { LastSelected.Reset(); }
		Evict(Cam.Lat, Cam.Lon);
	}

	// The labels in use: the streamed ones of the selected nodes, else the offline dataset.
	TArray<FLabelEntry*> Active;
	for (const int32 Node : LastSelected)
	{
		if (TArray<FLabelEntry>* L = NodeLabels.Find(Node)) { for (FLabelEntry& E : *L) { Active.Add(&E); } }
	}
	bUsingStreamed = Active.Num() > 0;
	if (!bUsingStreamed) { for (FLabelEntry& E : LocalLabels) { Active.Add(&E); } }
	ResolvePositions(Active, Cam.Lat, Cam.Lon);

	int32 SizeX = 0, SizeY = 0;
	PC->GetViewportSize(SizeX, SizeY);
	const float Scale = FMath::Max(UWidgetLayoutLibrary::GetViewportScale(PC), 0.1f);
	TArray<FTABuildingNames::FCandidate> Candidates;
	Candidates.Reserve(Active.Num());
	const FString HoverLower = FocusHover.ToLower(), SelectedLower = FocusSelected.ToLower();
	for (const FLabelEntry* E : Active)
	{
		if (!E->bHavePosition) { continue; }
		FTABuildingNames::FCandidate C;
		C.Name = E->Text;
		C.HeightM = E->Priority;
		C.WorldCm = E->Cm;
		C.DistanceM = static_cast<float>(FVector::Dist(E->Cm, CamLoc) / 100.0);
		FVector2D Px;
		C.bOnScreen = PC->ProjectWorldLocationToScreen(E->Cm, Px, /*bPlayerViewportRelative=*/false) && Px.X >= 0 && Px.Y >= 0 && Px.X <= SizeX && Px.Y <= SizeY;
		C.Screen = Px / Scale; // the roof point; the pill stands above it on its leader line
		const FString Lower = E->Text.ToLower();
		C.FocusKind = (!SelectedLower.IsEmpty() && Lower == SelectedLower) ? 2 : (!HoverLower.IsEmpty() && Lower == HoverLower) ? 1 : 0;
		C.bWasShown = PreviousKeys.Contains(FTABuildingNames::KeyFor(E->Text, E->Cm));
		Candidates.Add(C);
	}
	// What the camera height allows: a few landmarks from high up, more as it comes down. Hover mode shows only the hovered / selected name.
	const FTABuildingNames::FTier Tier = FTABuildingNames::TierFor(FMath::IsFinite(Cam.Alt) ? FMath::Max(0.0, Cam.Alt) : 0.0);
	const TArray<FTABuildingNames::FPlaced> Placed = FTABuildingNames::PickTiered(Candidates, Tier, Mode == ETANamesMode::Hover, FTABuildingNames::UiBlockedRects(FVector2D(SizeX, SizeY) / Scale), FTABuildingNames::PinPx);
	PreviousKeys.Reset();
	for (const FTABuildingNames::FPlaced& P : Placed) { PreviousKeys.Add(P.Key); }
	ShownCount = Placed.Num();
	Widget->Present(Placed);
}

bool UTABuildingNamesService::FindNameNear(const FVector& Cm, double MaxM, FString& OutName) const
{
	double Best = MaxM * 100.0;
	bool bFound = false;
	auto Consider = [&](const FLabelEntry& E)
	{
		if (!E.bHavePosition) { return; }
		const double D = FVector::Dist(E.Cm, Cm);
		if (D < Best) { Best = D; OutName = E.Text; bFound = true; }
	};
	for (const TPair<int32, TArray<FLabelEntry>>& Pair : NodeLabels) { for (const FLabelEntry& E : Pair.Value) { Consider(E); } }
	for (const FLabelEntry& E : LocalLabels) { Consider(E); }
	return bFound;
}

static FAutoConsoleCommandWithWorldAndArgs GTANamesCmd(
	TEXT("ta.names"),
	TEXT("Building names over the 3D buildings: ta.names on | smart | hover | off. `on` and `smart`: a few landmarks from high up, more as you come down, plus the hovered / selected name. `hover`: only that name. No word: next mode. Remembered."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		UTABuildingNamesService* S = World ? World->GetSubsystem<UTABuildingNamesService>() : nullptr;
		if (!S) { UE_LOG(LogTwinArchitect, Log, TEXT("ta.names: only in a running game.")); return; }
		if (Args.Num() >= 1)
		{
			const FString A = Args[0].ToLower();
			if (A == TEXT("on") || A == TEXT("smart")) { S->SetMode(ETANamesMode::Smart); }
			else if (A == TEXT("hover")) { S->SetMode(ETANamesMode::Hover); }
			else if (A == TEXT("off")) { S->SetMode(ETANamesMode::Off); }
		}
		else { S->SetMode(UTABuildingNamesService::NextMode(S->GetMode())); }
		UE_LOG(LogTwinArchitect, Log, TEXT("ta.names: mode %s; source %s; %d streamed nodes loaded, %d offline names, %d requests in flight, %d labels shown"),
			S->GetMode() == ETANamesMode::Off ? TEXT("off") : S->GetMode() == ETANamesMode::Smart ? TEXT("smart") : TEXT("hover"),
			S->IsUsingStreamedLabels() ? TEXT("Esri Open 3D Labels (streamed)") : TEXT("offline West Bay dataset"),
			S->GetLoadedNodeCount(), S->GetLocalNameCount(), S->GetRequestsInFlight(), S->GetLabelCount());
	}));

