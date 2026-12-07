#include "Twin/TAI3sLabels.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

THIRD_PARTY_INCLUDES_START
#include "draco/compression/decode.h"
#include "draco/core/decoder_buffer.h"
#include "draco/point_cloud/point_cloud.h"
THIRD_PARTY_INCLUDES_END

namespace TAI3sPrivate
{
	static FString CleanLabel(const FString& Raw)
	{
		FString Out;
		bool bPrevSpace = true;
		for (const TCHAR C : Raw)
		{
			const bool bSpace = FChar::IsWhitespace(C);
			if (C < 32 && !bSpace) { continue; }
			if (bSpace && bPrevSpace) { continue; }
			Out.AppendChar(bSpace ? TEXT(' ') : C);
			bPrevSpace = bSpace;
			if (Out.Len() >= 80) { break; }
		}
		return Out.TrimEnd();
	}

	static bool GetNumbers(const TSharedPtr<FJsonObject>& Obj, const TCHAR* Field, int32 N, double* Out)
	{
		const TArray<TSharedPtr<FJsonValue>>* A = nullptr;
		if (!Obj->TryGetArrayField(Field, A) || !A || A->Num() < N) { return false; }
		for (int32 I = 0; I < N; ++I)
		{
			double V = 0.0;
			if (!(*A)[I].IsValid() || !(*A)[I]->TryGetNumber(V) || !FMath::IsFinite(V)) { return false; }
			Out[I] = V;
		}
		return true;
	}
}

bool FTAI3sLabels::ParseNodePage(const FString& Json, TArray<FNode>& Out, FString& Error)
{
	Out.Reset();
	if (Json.IsEmpty() || Json.Len() > 4'000'000) { Error = TEXT("The node page is empty or too large."); return false; }
	TSharedPtr<FJsonObject> Root;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) || !Root.IsValid()) { Error = TEXT("The node page is not JSON."); return false; }
	const TArray<TSharedPtr<FJsonValue>>* Nodes = nullptr;
	if (!Root->TryGetArrayField(TEXT("nodes"), Nodes) || !Nodes) { Error = TEXT("The answer has no nodes list."); return false; }
	for (const TSharedPtr<FJsonValue>& V : *Nodes)
	{
		const TSharedPtr<FJsonObject>* Obj = nullptr;
		if (!V.IsValid() || !V->TryGetObject(Obj) || !Obj) { continue; }
		FNode N;
		double Index = 0.0;
		if (!(*Obj)->TryGetNumberField(TEXT("index"), Index) || Index < 0.0 || Index > 2.0e9) { continue; }
		N.Index = static_cast<int32>(Index);
		const TSharedPtr<FJsonObject>* Obb = nullptr;
		if (!(*Obj)->TryGetObjectField(TEXT("obb"), Obb)) { continue; }
		double C[3], H[3];
		if (!TAI3sPrivate::GetNumbers(*Obb, TEXT("center"), 3, C) || !TAI3sPrivate::GetNumbers(*Obb, TEXT("halfSize"), 3, H)) { continue; }
		if (FMath::Abs(C[0]) > 180.0 || FMath::Abs(C[1]) > 90.0) { continue; }
		N.CentreLon = C[0]; N.CentreLat = C[1]; N.CentreAltM = C[2];
		for (int32 I = 0; I < 3; ++I) { N.HalfSizeM[I] = FMath::Clamp(H[I], 0.0, 2.0e7); }
		const TArray<TSharedPtr<FJsonValue>>* Children = nullptr;
		if ((*Obj)->TryGetArrayField(TEXT("children"), Children) && Children)
		{
			for (const TSharedPtr<FJsonValue>& Ch : *Children)
			{
				double CI = 0.0;
				if (Ch.IsValid() && Ch->TryGetNumber(CI) && CI >= 0.0 && CI < 2.0e9 && N.Children.Num() < 16) { N.Children.Add(static_cast<int32>(CI)); }
			}
		}
		const TSharedPtr<FJsonObject>* Mesh = nullptr;
		if ((*Obj)->TryGetObjectField(TEXT("mesh"), Mesh))
		{
			const TSharedPtr<FJsonObject>* Geometry = nullptr;
			const TSharedPtr<FJsonObject>* Attribute = nullptr;
			double GRes = 0.0, ARes = 0.0, VC = 0.0;
			if ((*Mesh)->TryGetObjectField(TEXT("geometry"), Geometry) && (*Mesh)->TryGetObjectField(TEXT("attribute"), Attribute)
				&& (*Geometry)->TryGetNumberField(TEXT("resource"), GRes) && (*Attribute)->TryGetNumberField(TEXT("resource"), ARes))
			{
				(*Geometry)->TryGetNumberField(TEXT("vertexCount"), VC);
				N.bHasMesh = GRes >= 0.0 && ARes >= 0.0;
				N.GeometryResource = static_cast<int32>(GRes);
				N.AttributeResource = static_cast<int32>(ARes);
				N.VertexCount = static_cast<int32>(FMath::Clamp(VC, 0.0, 100000.0));
			}
		}
		Out.Add(MoveTemp(N));
	}
	return true;
}

bool FTAI3sLabels::ParseLabelAttribute(const TArray<uint8>& Bytes, int32 ExpectedCount, TArray<FString>& Out, FString& Error)
{
	Out.Reset();
	if (Bytes.Num() < 8) { Error = TEXT("The label data is too short."); return false; }
	auto U32 = [&Bytes](int64 At) { uint32 V; FMemory::Memcpy(&V, Bytes.GetData() + At, 4); return V; };
	const int64 Count = U32(0);
	const int64 Total = U32(4);
	if (Count > 100000 || (ExpectedCount >= 0 && Count != ExpectedCount)) { Error = TEXT("The label count does not match."); return false; }
	if (8 + Count * 4 + Total != Bytes.Num()) { Error = TEXT("The label sizes do not add up."); return false; }
	int64 Offset = 8 + Count * 4;
	int64 Sum = 0;
	for (int64 I = 0; I < Count; ++I)
	{
		const int64 Len = U32(8 + I * 4);
		Sum += Len;
		if (Sum > Total) { Error = TEXT("A label is longer than the data."); Out.Reset(); return false; }
		TArray<uint8> Text;
		Text.Append(Bytes.GetData() + Offset, static_cast<int32>(Len));
		while (Text.Num() > 0 && Text.Last() == 0) { Text.Pop(); }
		Text.Add(0);
		Out.Add(TAI3sPrivate::CleanLabel(FString(UTF8_TO_TCHAR(reinterpret_cast<const char*>(Text.GetData())))));
		Offset += Len;
	}
	if (Sum != Total) { Error = TEXT("The label lengths do not match the total."); Out.Reset(); return false; }
	return true;
}

bool FTAI3sLabels::DecodeGeometry(const TArray<uint8>& Bytes, TArray<FVector3f>& OutOffsets, TArray<int32>& OutFeature, FString& Error)
{
	OutOffsets.Reset();
	OutFeature.Reset();
	if (Bytes.Num() < 16 || Bytes.Num() > 8'000'000) { Error = TEXT("The geometry data is missing or too large."); return false; }
	draco::DecoderBuffer Buffer;
	Buffer.Init(reinterpret_cast<const char*>(Bytes.GetData()), static_cast<size_t>(Bytes.Num()));
	draco::Decoder Decoder;
	const auto Type = Decoder.GetEncodedGeometryType(&Buffer);
	if (!Type.ok()) { Error = TEXT("The geometry is not Draco data."); return false; }
	std::unique_ptr<draco::PointCloud> Cloud;
	if (Type.value() == draco::POINT_CLOUD)
	{
		auto R = Decoder.DecodePointCloudFromBuffer(&Buffer);
		if (!R.ok()) { Error = TEXT("The point cloud could not be decoded."); return false; }
		Cloud = std::move(R).value();
	}
	else if (Type.value() == draco::TRIANGULAR_MESH)
	{
		auto R = Decoder.DecodeMeshFromBuffer(&Buffer);
		if (!R.ok()) { Error = TEXT("The mesh could not be decoded."); return false; }
		Cloud = std::unique_ptr<draco::PointCloud>(std::move(R).value().release());
	}
	else { Error = TEXT("Unexpected geometry type."); return false; }
	const int32 Points = static_cast<int32>(Cloud->num_points());
	if (Points <= 0 || Points > 100000) { Error = TEXT("The geometry has no points."); return false; }
	const draco::PointAttribute* Position = Cloud->GetNamedAttribute(draco::GeometryAttribute::POSITION);
	if (!Position || Position->num_components() != 3) { Error = TEXT("The geometry has no 3D positions."); return false; }
	const draco::PointAttribute* Feature = nullptr;
	for (int32 A = 0; A < Cloud->num_attributes(); ++A)
	{
		const draco::PointAttribute* Att = Cloud->attribute(A);
		if (Att != Position && Att->num_components() == 1) { Feature = Att; break; }
	}
	for (int32 I = 0; I < Points; ++I)
	{
		float P[3] = { 0.f, 0.f, 0.f };
		if (!Position->ConvertValue<float, 3>(Position->mapped_index(draco::PointIndex(I)), P)) { Error = TEXT("A position could not be read."); OutOffsets.Reset(); OutFeature.Reset(); return false; }
		OutOffsets.Add(FVector3f(P[0], P[1], P[2]));
		float F = static_cast<float>(I);
		if (Feature) { Feature->ConvertValue<float, 1>(Feature->mapped_index(draco::PointIndex(I)), &F); }
		OutFeature.Add(FMath::IsFinite(F) ? FMath::RoundToInt(F) : I);
	}
	return true;
}

bool FTAI3sLabels::ToGeo(const FNode& Node, const FVector3f& Offset, FTAGeoPoint& Out)
{
	// The offsets are metres east / north / up from the node centre (validated against real OSM positions of the same names: plain east / north matches, the node's rotation does not).
	const double CosLat = FMath::Max(0.05, FMath::Cos(FMath::DegreesToRadians(Node.CentreLat)));
	const double Lon = Node.CentreLon + Offset.X / (111320.0 * CosLat), Lat = Node.CentreLat + Offset.Y / 111320.0;
	if (!FMath::IsFinite(Lon) || !FMath::IsFinite(Lat) || FMath::Abs(Lon) > 180.0 || FMath::Abs(Lat) > 90.0) { return false; }
	Out = FTAGeoPoint{ Lat, Lon, Node.CentreAltM + Offset.Z };
	return FMath::IsFinite(Out.Alt);
}

double FTAI3sLabels::DistanceToNodeM(const FNode& N, double CamLat, double CamLon, double CamAltM)
{
	// 3D distance between the camera and the node centre on a spherical Earth: the big nodes at the top of the tree have their centre deep
	// inside the Earth (height of minus thousands of km), so a flat lat / lon distance would call the whole world "far".
	auto Ecef = [](double Lon, double Lat, double AltM)
	{
		const double R = 6371000.0 + AltM;
		const double LatR = FMath::DegreesToRadians(Lat), LonR = FMath::DegreesToRadians(Lon);
		return FVector(R * FMath::Cos(LatR) * FMath::Cos(LonR), R * FMath::Cos(LatR) * FMath::Sin(LonR), R * FMath::Sin(LatR));
	};
	const double CamAlt = FMath::IsFinite(CamAltM) ? CamAltM : 0.0;
	return FVector::Dist(Ecef(CamLon, CamLat, CamAlt), Ecef(N.CentreLon, N.CentreLat, N.CentreAltM));
}

bool FTAI3sLabels::ShouldRefine(const FNode& N, double CamLat, double CamLon, double CamAltM, double Factor)
{
	return N.Children.Num() > 0 && DistanceToNodeM(N, CamLat, CamLon, CamAltM) < N.RadiusM() * Factor;
}

bool FTAI3sLabels::IsNodeRelevant(const FNode& N, double CamLat, double CamLon, double CamAltM, double MaxRangeM)
{
	return DistanceToNodeM(N, CamLat, CamLon, CamAltM) - N.RadiusM() <= MaxRangeM;
}

FTAI3sLabels::FCut FTAI3sLabels::SelectCut(TFunctionRef<const FNode*(int32)> Lookup, TFunctionRef<bool(int32)> HasLabels, TMap<int32, int32>& Levels,
	double CamLat, double CamLon, double CamAltM, double RangeM, int32 MaxSelected)
{
	FCut Cut;
	Levels.FindOrAdd(0) = 0;
	TArray<int32> Stack = { 0 };
	TSet<int32> Visited;
	int32 Guard = 0;
	while (Stack.Num() > 0 && ++Guard < 4000)
	{
		const int32 Index = Stack.Pop();
		if (Visited.Contains(Index)) { continue; }
		Visited.Add(Index);
		const FNode* N = Lookup(Index);
		if (!N) { Cut.NeedPages.AddUnique(PageOf(Index)); continue; }
		if (!IsNodeRelevant(*N, CamLat, CamLon, CamAltM, RangeM)) { continue; }
		const int32 Level = Levels.FindRef(Index);
		bool bUseChildren = false;
		if (ShouldRefine(*N, CamLat, CamLon, CamAltM))
		{
			bUseChildren = true;
			for (const int32 C : N->Children)
			{
				Levels.FindOrAdd(C) = Level + 1;
				const FNode* CN = Lookup(C);
				if (!CN) { Cut.NeedPages.AddUnique(PageOf(C)); bUseChildren = false; continue; }
				if (!IsNodeRelevant(*CN, CamLat, CamLon, CamAltM, RangeM)) { continue; }
				if (CN->bHasMesh && !HasLabels(C)) { Cut.NeedNodes.AddUnique(C); bUseChildren = false; }
			}
		}
		if (bUseChildren) { for (const int32 C : N->Children) { Stack.Add(C); } }
		else if (N->bHasMesh)
		{
			Cut.Selected.Add(Index);
			if (!HasLabels(Index)) { Cut.NeedNodes.AddUnique(Index); }
		}
	}
	// Nearest first (the nodes to show and the nodes to fetch), and no more than MaxSelected.
	auto ByDistance = [&](int32 A, int32 B)
	{
		const FNode* NA = Lookup(A); const FNode* NB = Lookup(B);
		return (NA ? DistanceToNodeM(*NA, CamLat, CamLon, CamAltM) : 1.0e12) < (NB ? DistanceToNodeM(*NB, CamLat, CamLon, CamAltM) : 1.0e12);
	};
	Cut.Selected.Sort(ByDistance);
	Cut.NeedNodes.Sort(ByDistance);
	if (Cut.Selected.Num() > MaxSelected) { Cut.Selected.SetNum(MaxSelected); }
	return Cut;
}
