#include "Decide/TADashboardModel.h"
#include "Twin/TAInsightsModel.h"

namespace TADashboardPrivate
{
	static const FLinearColor Green(0.20f, 0.70f, 0.40f, 1.f);
	static const FLinearColor Amber(0.91f, 0.64f, 0.24f, 1.f);
	static const FLinearColor Red(0.78f, 0.13f, 0.23f, 1.f);
	static const FLinearColor Grey(0.55f, 0.60f, 0.70f, 1.f);

	static ETATwinRoadClass RoadClassFromLabel(const FString& Label, bool& bOk)
	{
		bOk = true;
		for (int32 i = 0; i <= static_cast<int32>(ETATwinRoadClass::Service); ++i)
		{
			const ETATwinRoadClass C = static_cast<ETATwinRoadClass>(i);
			if (Label == FTATwinData::RoadClassLabel(C)) { return C; }
		}
		bOk = false;
		return ETATwinRoadClass::Local;
	}

	/** Section titles and empty texts, by agency and list key. */
	static bool Describe(const FString& AgencyId, const FString& ListKey, FString& Title, FString& Empty)
	{
		auto Is = [&](const TCHAR* A, const TCHAR* L) { return AgencyId == A && ListKey == L; };
		if (Is(TEXT("civil_defense"), TEXT("tallest_exposed"))) { Title = TEXT("MOST EXPOSED HIGH-RISE BUILDINGS (RESCUE PRIORITY)"); Empty = TEXT("No building is flooded."); return true; }
		if (Is(TEXT("civil_defense"), TEXT("facilities"))) { Title = TEXT("SCHOOLS & CIVIL-DEFENSE ASSETS"); Empty = TEXT("None in the data for this area."); return true; }
		if (Is(TEXT("traffic_police"), TEXT("closed_links_by_class"))) { Title = TEXT("CLOSED ROAD LINKS BY CLASS"); Empty = TEXT("No road is closed."); return true; }
		if (Is(TEXT("traffic_police"), TEXT("facilities"))) { Title = TEXT("POLICE ASSET"); Empty = TEXT("No police station is in the OpenStreetMap data for this area."); return true; }
		if (Is(TEXT("ashghal_drainage"), TEXT("lowest_ponding"))) { Title = TEXT("LOWEST PONDING POINTS (TANKER DEPLOYMENT)"); Empty = TEXT("No deep ponding yet."); return true; }
		if (Is(TEXT("ashghal_drainage"), TEXT("facilities"))) { Title = TEXT("PUMPING STATIONS"); Empty = TEXT("No pumping station is in the data for this area."); return true; }
		if (Is(TEXT("iccc"), TEXT("breached_gauges"))) { Title = TEXT("BREACHED GAUGES"); Empty = TEXT("No gauge is breached."); return true; }
		if (Is(TEXT("mme"), TEXT("facilities_flooded"))) { Title = TEXT("AFFECTED PUBLIC FACILITIES"); Empty = TEXT("No facility is flooded."); return true; }
		if (Is(TEXT("mme"), TEXT("inspection"))) { Title = TEXT("BUILDINGS NEEDING INSPECTION (OVER 0.8 M)"); Empty = TEXT("No building is under more than 0.8 m of water."); return true; }
		if (Is(TEXT("mcit"), TEXT("sensors"))) { Title = TEXT("SENSOR NETWORK STATUS"); Empty = TEXT("There are no sensors."); return true; }
		return false;
	}
}

FLinearColor FTADashboardBuilder::DepthBadgeColour(double DepthM, bool bSafe)
{
	if (bSafe) { return TADashboardPrivate::Green; }
	return DepthM > 1.5 ? TADashboardPrivate::Red : TADashboardPrivate::Amber;
}

FLinearColor FTADashboardBuilder::RoadBadgeColour(bool bMajor)
{
	return bMajor ? TADashboardPrivate::Red : TADashboardPrivate::Amber;
}

FLinearColor FTADashboardBuilder::SensorBadgeColour(bool bBreached)
{
	return bBreached ? TADashboardPrivate::Red : TADashboardPrivate::Green;
}

FTADashboardModel FTADashboardBuilder::Build(const FTAAgencyBrief& Brief, const FTADisseminator* Delivery)
{
	using namespace TADashboardPrivate;
	FTADashboardModel M;
	M.AgencyId = Brief.AgencyId;
	M.Title = Brief.AgencyName;
	M.Subtitle = FString::Printf(TEXT("%s · %s"), *Brief.Action, *Brief.RunLabel);
	M.Tiles = Brief.Kpis;
	M.Banner = FTAAgencyBrief::SimulationLabel();
	M.bDraft = Brief.bDraftAgency;
	M.Footer = TEXT("The figures come from a simulation on real city data (OpenStreetMap); building heights are estimates where marked. This is not an official alert.");
	if (Brief.bDraftAgency)
	{
		M.Footer += TEXT(" This agency's content is a DRAFT for review; its full official name is still to be confirmed.");
	}

	// The brief's lists, in the order the agency defines them (TMap order is not stable, so follow the known keys first).
	static const TCHAR* const Order[] = { TEXT("tallest_exposed"), TEXT("closed_links_by_class"), TEXT("lowest_ponding"), TEXT("breached_gauges"),
		TEXT("facilities_flooded"), TEXT("inspection"), TEXT("sensors"), TEXT("facilities") };
	TArray<FString> Keys;
	for (const TCHAR* K : Order) { if (Brief.Lists.Contains(K)) { Keys.Add(K); } }
	for (const TPair<FString, TArray<FTABriefEntity>>& P : Brief.Lists) { if (!Keys.Contains(P.Key) && P.Key != TEXT("sensor_network")) { Keys.Add(P.Key); } }

	for (const FString& Key : Keys)
	{
		FTADashSection Section;
		if (!Describe(Brief.AgencyId, Key, Section.Title, Section.EmptyText))
		{
			Section.Title = Key.Replace(TEXT("_"), TEXT(" ")).ToUpper();
			Section.EmptyText = TEXT("Nothing to show.");
		}
		for (const FTABriefEntity& E : Brief.Lists.FindRef(Key))
		{
			FTADashRow R;
			R.Label = E.Label;
			R.Sub = E.Sub;
			R.bHasPoint = E.bHasPoint;
			R.Lat = E.Lat;
			R.Lon = E.Lon;
			R.TargetId = E.Id;
			if (E.Kind == TEXT("building"))
			{
				R.Action = ETADashAction::FocusBuilding;
				R.Badge = FString::Printf(TEXT("%.1f m"), E.DepthM);
				R.BadgeColour = DepthBadgeColour(E.DepthM, false);
			}
			else if (E.Kind == TEXT("facility"))
			{
				R.Action = ETADashAction::FocusFacility;
				const bool bSafe = E.Sub == TEXT("SAFE");
				R.Badge = bSafe ? FString(TEXT("SAFE")) : FString::Printf(TEXT("%.1f m"), E.DepthM);
				R.BadgeColour = DepthBadgeColour(E.DepthM, bSafe);
				R.Sub = FString(); // the badge says it
			}
			else if (E.Kind == TEXT("sensor"))
			{
				R.Action = ETADashAction::FocusSensor;
				const bool bBreached = E.Sub.StartsWith(TEXT("Breached"));
				R.Badge = bBreached ? TEXT("BREACHED") : TEXT("ONLINE");
				R.BadgeColour = SensorBadgeColour(bBreached);
			}
			else if (E.Kind == TEXT("road_class"))
			{
				bool bOk = false;
				const ETATwinRoadClass Class = RoadClassFromLabel(E.Id, bOk);
				if (bOk)
				{
					R.Action = ETADashAction::HighlightRoadClass;
					R.Group = static_cast<int32>(FTAInsightsModelBuilder::RoadGroupFor(Class));
					const bool bMajor = R.Group == static_cast<int32>(ETARoadGroup::Major);
					R.BadgeColour = RoadBadgeColour(bMajor);
					R.Sub = bMajor ? TEXT("major - needs a signed reroute") : TEXT("local or secondary - minor reroute");
					FString Count = E.Sub;
					Count.Split(TEXT(" "), &Count, nullptr);
					R.Badge = Count + TEXT(" CLOSED");
				}
			}
			else if (E.Kind == TEXT("ponding"))
			{
				R.Action = E.bHasPoint ? ETADashAction::FocusPoint : ETADashAction::None;
				R.Badge = FString::Printf(TEXT("%.1f m"), E.DepthM);
				R.BadgeColour = DepthBadgeColour(E.DepthM, false);
			}
			Section.Rows.Add(MoveTemp(R));
		}
		M.Sections.Add(MoveTemp(Section));
	}

	// ICCC also tracks the delivery to every agency.
	if (Brief.AgencyId == TEXT("iccc"))
	{
		FTADashSection Status;
		Status.Title = TEXT("AGENCY STATUS");
		Status.EmptyText = TEXT("Nothing has been disseminated yet.");
		if (Delivery)
		{
			for (const FTADisseminateItem& I : Delivery->GetItems())
			{
				FTADashRow R;
				R.Label = I.AgencyName.IsEmpty() ? I.AgencyId : I.AgencyName;
				R.Sub = I.Detail;
				R.Badge = FTADecideModelBuilder::StatusLabel(I.Status);
				R.BadgeColour = I.Status == ETADisseminateStatus::Sent ? Green : (I.Status == ETADisseminateStatus::Failed ? Red : Grey);
				Status.Rows.Add(R);
			}
		}
		M.Sections.Add(MoveTemp(Status));
	}
	// MCIT's public alert channel: honest about what exists (nothing is ever published automatically).
	if (Brief.AgencyId == TEXT("mcit"))
	{
		FTADashSection Alert;
		Alert.Title = TEXT("PUBLIC ALERT CHANNEL");
		FTADashRow R;
		R.Label = TEXT("No public advisory is set up");
		R.Sub = TEXT("A draft advisory would need your approval; nothing is ever published automatically.");
		R.Badge = TEXT("DRAFT");
		R.BadgeColour = Grey;
		Alert.Rows.Add(R);
		M.Sections.Add(MoveTemp(Alert));
	}
	return M;
}
