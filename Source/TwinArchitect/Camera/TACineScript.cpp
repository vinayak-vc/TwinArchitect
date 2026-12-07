#include "Camera/TACineScript.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Geo/TAGeoSubsystem.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

namespace TACineScriptPrivate
{
	static FString CleanText(const FString& In, int32 MaxLen)
	{
		FString Out;
		for (const TCHAR C : In)
		{
			if (C >= 32 && C != 127)
			{
				Out.AppendChar(C);
			}
		}
		Out = Out.TrimStartAndEnd();
		if (Out.Len() > MaxLen)
		{
			Out.LeftInline(MaxLen);
		}
		return Out;
	}

	static bool GetNumber(const TSharedPtr<FJsonObject>& O, const TCHAR* Key, double& Out)
	{
		return O->TryGetNumberField(Key, Out) && FMath::IsFinite(Out);
	}

	static bool ParseActions(const TSharedPtr<FJsonObject>& O, const TCHAR* Key, TArray<FTACineAction>& Out, FString& Error, int32 ShotIndex)
	{
		const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
		if (!O->TryGetArrayField(Key, Arr)) { return true; }
		if (Arr->Num() > FTACineLimits::MaxActionsPerShot)
		{
			Error = FString::Printf(TEXT("shot %d has too many actions (%d, the limit is %d)"), ShotIndex, Arr->Num(), FTACineLimits::MaxActionsPerShot);
			return false;
		}
		for (const TSharedPtr<FJsonValue>& V : *Arr)
		{
			const TSharedPtr<FJsonObject>* AO = nullptr;
			FTACineAction A;
			if (!V->TryGetObject(AO) || !(*AO)->TryGetStringField(TEXT("do"), A.Do) || A.Do.TrimStartAndEnd().IsEmpty())
			{
				Error = FString::Printf(TEXT("shot %d: an action needs a \"do\" name"), ShotIndex);
				return false;
			}
			A.Do = CleanText(A.Do, 40).ToLower();
			FString Arg;
			if ((*AO)->TryGetStringField(TEXT("arg"), Arg)) { A.Arg = CleanText(Arg, 80); }
			double Num = 0.0;
			if ((*AO)->TryGetNumberField(TEXT("value"), Num) && FMath::IsFinite(Num)) { A.Value = static_cast<float>(Num); }
			FString When;
			if ((*AO)->TryGetStringField(TEXT("when"), When)) { A.bOnArrive = When.Equals(TEXT("arrive"), ESearchCase::IgnoreCase); }
			Out.Add(MoveTemp(A));
		}
		return true;
	}

	static void WriteActions(const TSharedRef<FJsonObject>& O, const TCHAR* Key, const TArray<FTACineAction>& Actions)
	{
		if (Actions.Num() == 0) { return; }
		TArray<TSharedPtr<FJsonValue>> Arr;
		for (const FTACineAction& A : Actions)
		{
			TSharedRef<FJsonObject> AO = MakeShared<FJsonObject>();
			AO->SetStringField(TEXT("do"), A.Do);
			if (!A.Arg.IsEmpty()) { AO->SetStringField(TEXT("arg"), A.Arg); }
			if (A.Value != 0.f) { AO->SetNumberField(TEXT("value"), A.Value); }
			if (A.bOnArrive) { AO->SetStringField(TEXT("when"), TEXT("arrive")); }
			Arr.Add(MakeShared<FJsonValueObject>(AO));
		}
		O->SetArrayField(Key, Arr);
	}

	static FTACinePose EndPoseOf(const FTACineShot& S)
	{
		FTACinePose P;
		P.Lat = S.Lat;
		P.Lon = S.Lon;
		P.AltM = S.AltM;
		P.DistanceM = S.DistanceM;
		P.HeadingDeg = S.HeadingDeg + S.OrbitDeg;
		P.PitchDeg = S.PitchDeg;
		return P;
	}

	static FTACinePose StartPoseOf(const FTACineShot& S)
	{
		FTACinePose P = EndPoseOf(S);
		P.HeadingDeg = S.HeadingDeg;
		return P;
	}
}

// ---------------------------------------------------------------------------------------------
// Script parsing
// ---------------------------------------------------------------------------------------------

bool FTACineScripts::Parse(const FString& Json, FTACineScript& Out, FString& Error, TArray<FString>* Warnings)
{
	using namespace TACineScriptPrivate;
	Out = FTACineScript();
	if (Json.Len() > FTACineLimits::MaxJsonChars)
	{
		Error = TEXT("The script file is too large");
		return false;
	}
	TSharedPtr<FJsonObject> Root;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) || !Root.IsValid())
	{
		Error = TEXT("The script is not valid JSON");
		return false;
	}
	FString Name;
	if (Root->TryGetStringField(TEXT("name"), Name))
	{
		Out.Name = CleanText(Name, 60);
	}
	if (Out.Name.IsEmpty())
	{
		Out.Name = TEXT("Tour");
	}
	Root->TryGetBoolField(TEXT("loop"), Out.bLoop);
	if (!ParseActions(Root, TEXT("endActions"), Out.EndActions, Error, -1)) { return false; }

	const TArray<TSharedPtr<FJsonValue>>* Shots = nullptr;
	if (!Root->TryGetArrayField(TEXT("shots"), Shots) || Shots->Num() == 0)
	{
		Error = TEXT("\"shots\" must be a non-empty array");
		return false;
	}
	if (Shots->Num() > FTACineLimits::MaxShots)
	{
		Error = FString::Printf(TEXT("Too many shots (%d, the limit is %d)"), Shots->Num(), FTACineLimits::MaxShots);
		return false;
	}

	auto Warn = [Warnings](const FString& Text)
	{
		if (Warnings && Warnings->Num() < 20)
		{
			Warnings->Add(Text);
		}
	};
	auto Clamped = [&Warn](double V, double Lo, double Hi, int32 Index, const TCHAR* What) -> float
	{
		const double C = FMath::Clamp(V, Lo, Hi);
		if (C != V)
		{
			Warn(FString::Printf(TEXT("shot %d: %s %.2f clamped to %.2f"), Index, What, V, C));
		}
		return static_cast<float>(C);
	};

	for (int32 i = 0; i < Shots->Num(); ++i)
	{
		const TSharedPtr<FJsonObject>* Obj = nullptr;
		if (!(*Shots)[i]->TryGetObject(Obj))
		{
			Error = FString::Printf(TEXT("shot %d is not an object"), i);
			return false;
		}
		FTACineShot Shot;
		double Lat = 0.0, Lon = 0.0, V = 0.0;
		if (!GetNumber(*Obj, TEXT("lat"), Lat) || !GetNumber(*Obj, TEXT("lon"), Lon))
		{
			Error = FString::Printf(TEXT("shot %d needs numeric \"lat\" and \"lon\""), i);
			return false;
		}
		if (!UTAGeoSubsystem::IsValidLatLon(Lat, Lon))
		{
			Error = FString::Printf(TEXT("shot %d: lat/lon (%.4f, %.4f) is not a valid location"), i, Lat, Lon);
			return false;
		}
		Shot.Lat = Lat;
		Shot.Lon = Lon;
		FString ShotName;
		if ((*Obj)->TryGetStringField(TEXT("name"), ShotName))
		{
			Shot.Name = CleanText(ShotName, 60);
		}
		if (GetNumber(*Obj, TEXT("altM"), V)) { Shot.AltM = FMath::Clamp(V, -500.0, 9000.0); }
		if (GetNumber(*Obj, TEXT("distanceM"), V)) { Shot.DistanceM = Clamped(V, FTACineLimits::MinDistanceM, FTACineLimits::MaxDistanceM, i, TEXT("distanceM")); }
		if (GetNumber(*Obj, TEXT("headingDeg"), V)) { Shot.HeadingDeg = static_cast<float>(FMath::Fmod(V, 360.0)); }
		if (GetNumber(*Obj, TEXT("pitchDeg"), V)) { Shot.PitchDeg = Clamped(V, -89.0, 10.0, i, TEXT("pitchDeg")); }
		if (GetNumber(*Obj, TEXT("travelSec"), V)) { Shot.TravelSec = Clamped(V, FTACineLimits::MinTravelSec, FTACineLimits::MaxTravelSec, i, TEXT("travelSec")); }
		if (GetNumber(*Obj, TEXT("holdSec"), V)) { Shot.HoldSec = Clamped(V, 0.0, FTACineLimits::MaxHoldSec, i, TEXT("holdSec")); }
		if (GetNumber(*Obj, TEXT("orbitDeg"), V)) { Shot.OrbitDeg = Clamped(V, -720.0, 720.0, i, TEXT("orbitDeg")); }
		FString Caption;
		if ((*Obj)->TryGetStringField(TEXT("caption"), Caption))
		{
			Shot.Caption = CleanText(Caption, FTACineLimits::MaxCaptionChars);
		}
		if (!ParseActions(*Obj, TEXT("actions"), Shot.Actions, Error, i)) { return false; }
		Out.Shots.Add(MoveTemp(Shot));
	}
	return true;
}

FString FTACineScripts::ToJson(const FTACineScript& Script)
{
	TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetStringField(TEXT("name"), Script.Name);
	Root->SetBoolField(TEXT("loop"), Script.bLoop);
	TArray<TSharedPtr<FJsonValue>> Shots;
	for (const FTACineShot& S : Script.Shots)
	{
		TSharedRef<FJsonObject> O = MakeShared<FJsonObject>();
		if (!S.Name.IsEmpty()) { O->SetStringField(TEXT("name"), S.Name); }
		O->SetNumberField(TEXT("lat"), S.Lat);
		O->SetNumberField(TEXT("lon"), S.Lon);
		O->SetNumberField(TEXT("altM"), S.AltM);
		O->SetNumberField(TEXT("distanceM"), S.DistanceM);
		O->SetNumberField(TEXT("headingDeg"), S.HeadingDeg);
		O->SetNumberField(TEXT("pitchDeg"), S.PitchDeg);
		O->SetNumberField(TEXT("travelSec"), S.TravelSec);
		O->SetNumberField(TEXT("holdSec"), S.HoldSec);
		O->SetNumberField(TEXT("orbitDeg"), S.OrbitDeg);
		if (!S.Caption.IsEmpty()) { O->SetStringField(TEXT("caption"), S.Caption); }
		TACineScriptPrivate::WriteActions(O, TEXT("actions"), S.Actions);
		Shots.Add(MakeShared<FJsonValueObject>(O));
	}
	Root->SetArrayField(TEXT("shots"), Shots);
	TACineScriptPrivate::WriteActions(Root, TEXT("endActions"), Script.EndActions);
	FString Out;
	FJsonSerializer::Serialize(Root, TJsonWriterFactory<>::Create(&Out));
	return Out;
}

FTACineScript FTACineScripts::MakeTour(const FTAGeoPoint& Overview, const TArray<FTACineTourStop>& Stops, bool bLoop, int32 MaxStops)
{
	FTACineScript Tour;
	Tour.Name = TEXT("Project tour");
	Tour.bLoop = bLoop;

	auto AddOverview = [&](const TCHAR* Name, float Hold, float Heading)
	{
		FTACineShot S;
		S.Name = Name;
		S.Lat = Overview.Lat;
		S.Lon = Overview.Lon;
		S.AltM = Overview.Alt;
		S.DistanceM = 3500.f;
		S.HeadingDeg = Heading;
		S.PitchDeg = -42.f;
		S.TravelSec = 4.f;
		S.HoldSec = Hold;
		S.OrbitDeg = 50.f;
		S.Caption = Name;
		Tour.Shots.Add(S);
	};
	AddOverview(TEXT("Overview"), 3.f, 0.f);

	const int32 Count = FMath::Min(Stops.Num(), FMath::Clamp(MaxStops, 0, FTACineLimits::MaxShots - 2));
	for (int32 i = 0; i < Count; ++i)
	{
		const FTACineTourStop& Stop = Stops[i];
		if (!UTAGeoSubsystem::IsValidLatLon(Stop.Point.Lat, Stop.Point.Lon))
		{
			continue;
		}
		FTACineShot S;
		S.Name = Stop.Name;
		S.Lat = Stop.Point.Lat;
		S.Lon = Stop.Point.Lon;
		S.AltM = Stop.Point.Alt;
		S.DistanceM = FMath::Clamp(Stop.RadiusM * 3.2f, 60.f, 3000.f);
		S.HeadingDeg = FMath::Fmod(25.f + 35.f * i, 360.f);
		S.PitchDeg = -32.f;
		S.TravelSec = 4.f;
		S.HoldSec = 3.5f;
		S.OrbitDeg = (i % 2 == 0) ? 35.f : -35.f;
		S.Caption = Stop.Name;
		Tour.Shots.Add(S);
	}
	AddOverview(TEXT("Overview"), 2.f, 0.f);
	return Tour;
}

// ---------------------------------------------------------------------------------------------
// Timeline
// ---------------------------------------------------------------------------------------------

float FTACineTimeline::Ease(float Alpha)
{
	const float T = FMath::Clamp(Alpha, 0.f, 1.f);
	return T < 0.5f ? 4.f * T * T * T : 1.f - FMath::Pow(-2.f * T + 2.f, 3.f) / 2.f;
}

double FTACineTimeline::MetresBetween(double LatA, double LonA, double LatB, double LonB)
{
	constexpr double MetresPerDegree = 111320.0;
	const double MeanLat = FMath::DegreesToRadians((LatA + LatB) * 0.5);
	const double North = (LatB - LatA) * MetresPerDegree;
	const double East = (LonB - LonA) * MetresPerDegree * FMath::Cos(MeanLat);
	return FMath::Sqrt(North * North + East * East);
}

float FTACineTimeline::ArcLiftM(double HopMetres)
{
	if (HopMetres < 1500.0)
	{
		return 0.f;
	}
	return static_cast<float>(FMath::Clamp(HopMetres * 0.4, 0.0, 20000.0));
}

void FTACineTimeline::Build(const FTACineScript& Script, const FTACinePose& StartPose)
{
	using namespace TACineScriptPrivate;
	Segments.Reset();
	TotalSec = 0.f;
	EndPose = StartPose;
	FTACinePose Previous = StartPose;
	for (const FTACineShot& Shot : Script.Shots)
	{
		FSegment Seg;
		Seg.Start = TotalSec;
		Seg.Travel = FMath::Clamp(Shot.TravelSec, FTACineLimits::MinTravelSec, FTACineLimits::MaxTravelSec);
		Seg.Hold = FMath::Clamp(Shot.HoldSec, 0.f, FTACineLimits::MaxHoldSec);
		Seg.From = Previous;
		Seg.To = StartPoseOf(Shot);
		Seg.OrbitDeg = Shot.OrbitDeg;
		Seg.Caption = Shot.Caption;
		Seg.Lift = ArcLiftM(MetresBetween(Previous.Lat, Previous.Lon, Shot.Lat, Shot.Lon));
		Segments.Add(Seg);
		TotalSec += Seg.Travel + Seg.Hold;
		Previous = EndPoseOf(Shot);
	}
	EndPose = Previous;
}

FTACineEval FTACineTimeline::Evaluate(float TimeSec) const
{
	FTACineEval Out;
	if (Segments.Num() == 0)
	{
		Out.bFinished = true;
		return Out;
	}
	const float T = FMath::Max(0.f, TimeSec);
	if (T >= TotalSec)
	{
		Out.Pose = EndPose;
		Out.ShotIndex = Segments.Num() - 1;
		Out.bHolding = true;
		Out.Caption = Segments.Last().Caption;
		Out.bFinished = true;
		Out.Progress = 1.f;
		return Out;
	}
	for (int32 i = 0; i < Segments.Num(); ++i)
	{
		const FSegment& S = Segments[i];
		if (T >= S.Start + S.Travel + S.Hold)
		{
			continue;
		}
		Out.ShotIndex = i;
		Out.Progress = TotalSec > 0.f ? T / TotalSec : 1.f;
		const float Local = T - S.Start;
		if (Local < S.Travel)
		{
			const float U = Local / S.Travel;
			const float E = Ease(U);
			Out.Pose.Lat = FMath::Lerp(S.From.Lat, S.To.Lat, static_cast<double>(E));
			Out.Pose.Lon = FMath::Lerp(S.From.Lon, S.To.Lon, static_cast<double>(E));
			Out.Pose.AltM = FMath::Lerp(S.From.AltM, S.To.AltM, static_cast<double>(E));
			Out.Pose.DistanceM = FMath::Lerp(S.From.DistanceM, S.To.DistanceM, E) + S.Lift * FMath::Sin(PI * E);
			Out.Pose.HeadingDeg = S.From.HeadingDeg + FMath::FindDeltaAngleDegrees(S.From.HeadingDeg, S.To.HeadingDeg) * E;
			Out.Pose.PitchDeg = FMath::Lerp(S.From.PitchDeg, S.To.PitchDeg, E);
			Out.bHolding = false;
			if (U >= 0.5f)
			{
				Out.Caption = S.Caption; // the caption appears as the camera settles
			}
		}
		else
		{
			const float V = S.Hold > 0.f ? (Local - S.Travel) / S.Hold : 1.f;
			const float O = 0.5f - 0.5f * FMath::Cos(PI * FMath::Clamp(V, 0.f, 1.f)); // eased, so the orbit never snaps
			Out.Pose = S.To;
			Out.Pose.HeadingDeg = S.To.HeadingDeg + S.OrbitDeg * O;
			Out.bHolding = true;
			Out.Caption = S.Caption;
		}
		return Out;
	}
	return Out;
}
