#pragma once

#include "CoreMinimal.h"

/** One place found by a name search. */
struct TWINARCHITECT_API FTAGeocodeCandidate
{
	FString Name;     // "West Bay, Doha, Qatar"
	double Lat = 0.0;
	double Lon = 0.0;
	double Score = 0.0; // 0..100, the service's own match score
};

/**
 * Place-name search for the Project location panel: Esri's World Geocoder (findAddressCandidates), called with the project's ArcGIS API key
 * (the key needs the "Geocoding" privilege). The request building and the reply parsing are plain functions so they are tested without a network.
 */
struct TWINARCHITECT_API FTAGeocoder
{
	static constexpr int32 MaxResults = 5;
	static constexpr int32 MaxQueryLength = 200;

	/** The query without control characters, trimmed and capped; empty if nothing useful is left. */
	static FString CleanQuery(const FString& Raw);
	/** The request URL (query percent-encoded). Empty if the query or the key is empty. The key goes in the URL because that is how the service takes it. */
	static FString BuildUrl(const FString& Query, const FString& ApiKey);
	/** Reads a findAddressCandidates reply. False with an Error text on a service error or a reply that is not JSON; an empty list with no error means "no match". */
	static bool ParseReply(const FString& Json, TArray<FTAGeocodeCandidate>& OutCandidates, FString& OutError);

	/** Sends the search; the callback runs on the game thread with the candidates or an error text. */
	static void Search(const FString& Query, const FString& ApiKey, TFunction<void(const TArray<FTAGeocodeCandidate>&, const FString& /*Error*/)> OnDone);
};
