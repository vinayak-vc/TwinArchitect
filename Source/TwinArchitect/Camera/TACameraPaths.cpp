#include "Camera/TACameraPaths.h"

float FTACameraPaths::SuggestTravelSec(double HopMetres)
{
	const double Hop = FMath::IsFinite(HopMetres) ? FMath::Max(0.0, HopMetres) : 0.0;
	return static_cast<float>(FMath::Clamp(2.0 + Hop / 600.0, 1.5, 12.0));
}

FTACameraPathKey FTACameraPaths::KeyFromPose(const FTACinePose& Pose, const FTACinePose* PreviousPose)
{
	FTACameraPathKey K;
	K.Lat = Pose.Lat; K.Lon = Pose.Lon; K.AltM = Pose.AltM;
	K.DistanceM = Pose.DistanceM; K.HeadingDeg = Pose.HeadingDeg; K.PitchDeg = Pose.PitchDeg;
	K.HoldSec = DefaultHoldSec;
	K.TravelSec = PreviousPose ? SuggestTravelSec(FTACineTimeline::MetresBetween(PreviousPose->Lat, PreviousPose->Lon, Pose.Lat, Pose.Lon)) : 2.f;
	return K;
}

bool FTACameraPaths::Sanitize(const FTACameraPath& In, FTACameraPath& Out)
{
	Out = FTACameraPath();
	Out.Id = In.Id;
	// Name: control characters dropped, whitespace collapsed, at most MaxNameChars.
	FString Name;
	bool bPrevSpace = true;
	for (const TCHAR C : In.Name)
	{
		const bool bSpace = FChar::IsWhitespace(C); // tabs and line breaks become spaces; other control characters are dropped
		if (C < 32 && !bSpace) { continue; }
		if (bSpace && bPrevSpace) { continue; }
		Name.AppendChar(bSpace ? TEXT(' ') : C);
		bPrevSpace = bSpace;
	}
	Name = Name.TrimEnd().Left(MaxNameChars).TrimEnd();
	Out.Name = Name.IsEmpty() ? FString(TEXT("Path")) : Name;

	for (const FTACameraPathKey& K : In.Keys)
	{
		if (Out.Keys.Num() >= MaxKeys) { break; }
		if (!FMath::IsFinite(K.Lat) || !FMath::IsFinite(K.Lon) || !FMath::IsFinite(K.AltM)) { continue; }
		if (FMath::Abs(K.Lat) > 90.0 || FMath::Abs(K.Lon) > 180.0) { continue; }
		FTACameraPathKey C = K;
		auto Fin = [](float V, float Fallback) { return FMath::IsFinite(V) ? V : Fallback; };
		C.DistanceM = FMath::Clamp(Fin(K.DistanceM, 1500.f), FTACineLimits::MinDistanceM, FTACineLimits::MaxDistanceM);
		C.HeadingDeg = FMath::Fmod(Fin(K.HeadingDeg, 0.f), 360.f);
		C.PitchDeg = FMath::Clamp(Fin(K.PitchDeg, -35.f), -89.f, 89.f);
		C.TravelSec = FMath::Clamp(Fin(K.TravelSec, 4.f), FTACineLimits::MinTravelSec, FTACineLimits::MaxTravelSec);
		C.HoldSec = FMath::Clamp(Fin(K.HoldSec, 1.f), 0.f, FTACineLimits::MaxHoldSec);
		Out.Keys.Add(C);
	}
	return Out.Keys.Num() > 0;
}

FTACineScript FTACameraPaths::ToScript(const FTACameraPath& Path)
{
	FTACameraPath Clean;
	FTACineScript Script;
	Script.Name = Path.Name.IsEmpty() ? FString(TEXT("Path")) : Path.Name;
	Script.bLoop = false;
	if (!Sanitize(Path, Clean)) { return Script; }
	Script.Name = Clean.Name;
	for (int32 I = 0; I < Clean.Keys.Num(); ++I)
	{
		const FTACameraPathKey& K = Clean.Keys[I];
		FTACineShot S;
		S.Name = FString::Printf(TEXT("%s %d"), *Clean.Name, I + 1);
		S.Lat = K.Lat; S.Lon = K.Lon; S.AltM = K.AltM;
		S.DistanceM = K.DistanceM; S.HeadingDeg = K.HeadingDeg; S.PitchDeg = K.PitchDeg;
		S.TravelSec = K.TravelSec; S.HoldSec = K.HoldSec;
		S.OrbitDeg = 0.f;
		Script.Shots.Add(S);
	}
	return Script;
}

float FTACameraPaths::TotalSec(const FTACameraPath& Path)
{
	FTACameraPath Clean;
	if (!Sanitize(Path, Clean)) { return 0.f; }
	float T = 0.f;
	for (const FTACameraPathKey& K : Clean.Keys) { T += K.TravelSec + K.HoldSec; }
	return T;
}

FString FTACameraPaths::NextName(const TArray<FTACameraPath>& Existing)
{
	for (int32 N = 1; N <= MaxPaths + 1; ++N)
	{
		const FString Candidate = FString::Printf(TEXT("Path %d"), N);
		if (!Existing.ContainsByPredicate([&Candidate](const FTACameraPath& P) { return P.Name.Equals(Candidate, ESearchCase::IgnoreCase); })) { return Candidate; }
	}
	return TEXT("Path");
}
