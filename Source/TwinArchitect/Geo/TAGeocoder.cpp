#include "Geo/TAGeocoder.h"
#include "Dom/JsonObject.h"
#include "GenericPlatform/GenericPlatformHttp.h"
#include "HttpModule.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

FString FTAGeocoder::CleanQuery(const FString& Raw)
{
	FString Out;
	for (const TCHAR C : Raw)
	{
		Out.AppendChar(C < 32 ? TEXT(' ') : C); // no control characters, no new lines
	}
	Out.TrimStartAndEndInline();
	if (Out.Len() > MaxQueryLength) { Out.LeftInline(MaxQueryLength); }
	return Out;
}

FString FTAGeocoder::BuildUrl(const FString& Query, const FString& ApiKey)
{
	const FString Clean = CleanQuery(Query);
	if (Clean.IsEmpty() || ApiKey.IsEmpty()) { return FString(); }
	return FString::Printf(TEXT("https://geocode-api.arcgis.com/arcgis/rest/services/World/GeocodeServer/findAddressCandidates?f=json&maxLocations=%d&outFields=PlaceName,Place_addr&SingleLine=%s&token=%s"),
		MaxResults, *FGenericPlatformHttp::UrlEncode(Clean), *FGenericPlatformHttp::UrlEncode(ApiKey));
}

bool FTAGeocoder::ParseReply(const FString& Json, TArray<FTAGeocodeCandidate>& OutCandidates, FString& OutError)
{
	OutCandidates.Reset();
	OutError.Reset();
	TSharedPtr<FJsonObject> Root;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) || !Root.IsValid())
	{
		OutError = TEXT("The search service sent a reply that could not be read.");
		return false;
	}
	const TSharedPtr<FJsonObject>* Err = nullptr;
	if (Root->TryGetObjectField(TEXT("error"), Err) && Err)
	{
		int32 Code = 0;
		(*Err)->TryGetNumberField(TEXT("code"), Code);
		OutError = (Code == 498 || Code == 499 || Code == 403)
			? TEXT("The ArcGIS key was refused for searching (it needs the Geocoding privilege).")
			: FString::Printf(TEXT("The search service reported an error (%d)."), Code);
		return false;
	}
	const TArray<TSharedPtr<FJsonValue>>* List = nullptr;
	if (!Root->TryGetArrayField(TEXT("candidates"), List) || !List) { return true; } // no list = no match
	for (const TSharedPtr<FJsonValue>& V : *List)
	{
		const TSharedPtr<FJsonObject> O = V.IsValid() ? V->AsObject() : nullptr;
		const TSharedPtr<FJsonObject>* Loc = nullptr;
		if (!O.IsValid() || !O->TryGetObjectField(TEXT("location"), Loc) || !Loc) { continue; }
		FTAGeocodeCandidate C;
		if (!(*Loc)->TryGetNumberField(TEXT("y"), C.Lat) || !(*Loc)->TryGetNumberField(TEXT("x"), C.Lon)) { continue; }
		if (!FMath::IsFinite(C.Lat) || !FMath::IsFinite(C.Lon) || FMath::Abs(C.Lat) > 90.0 || FMath::Abs(C.Lon) > 180.0) { continue; }
		O->TryGetStringField(TEXT("address"), C.Name);
		O->TryGetNumberField(TEXT("score"), C.Score);
		if (C.Name.IsEmpty()) { C.Name = FString::Printf(TEXT("%.4f, %.4f"), C.Lat, C.Lon); }
		OutCandidates.Add(C);
		if (OutCandidates.Num() >= MaxResults) { break; }
	}
	return true;
}

void FTAGeocoder::Search(const FString& Query, const FString& ApiKey, TFunction<void(const TArray<FTAGeocodeCandidate>&, const FString&)> OnDone)
{
	const FString Url = BuildUrl(Query, ApiKey);
	if (Url.IsEmpty())
	{
		OnDone({}, ApiKey.IsEmpty() ? TEXT("Searching needs the ArcGIS API key (Settings).") : TEXT("Type a place name first."));
		return;
	}
	TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Req = FHttpModule::Get().CreateRequest();
	Req->SetURL(Url);
	Req->SetVerb(TEXT("GET"));
	Req->SetTimeout(10.f);
	Req->OnProcessRequestComplete().BindLambda([OnDone](FHttpRequestPtr, FHttpResponsePtr Resp, bool bOk)
	{
		TArray<FTAGeocodeCandidate> Found;
		FString Error;
		if (!bOk || !Resp.IsValid()) { Error = TEXT("The search service could not be reached."); }
		else if (Resp->GetResponseCode() != 200) { Error = FString::Printf(TEXT("The search service answered %d."), Resp->GetResponseCode()); }
		else { ParseReply(Resp->GetContentAsString(), Found, Error); }
		OnDone(Found, Error);
	});
	Req->ProcessRequest();
}
