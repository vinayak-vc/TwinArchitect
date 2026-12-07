#include "Decide/TABriefExport.h"
#include "Core/TATime.h"
#include "AI/TAAppGateway.h"
#include "Dom/JsonValue.h"
#include "Core/TALog.h"
#include "Core/TASecretStore.h"
#include "Core/TASettingsSubsystem.h"
#include "Dom/JsonObject.h"
#include "Engine/GameInstance.h"
#include "HAL/FileManager.h"
#include "HttpModule.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

namespace TABriefExportPrivate
{
	static FString ToJsonString(const TSharedRef<FJsonObject>& Obj)
	{
		FString Out;
		TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Out);
		FJsonSerializer::Serialize(Obj, Writer);
		return Out;
	}

	static FString CsvCell(const FString& S)
	{
		FString Safe = S.Replace(TEXT("\""), TEXT("\"\""));
		// A cell that starts like a formula would run in a spreadsheet: prefix it.
		if (Safe.StartsWith(TEXT("=")) || Safe.StartsWith(TEXT("+")) || Safe.StartsWith(TEXT("@")))
		{
			Safe = TEXT("'") + Safe;
		}
		return FString::Printf(TEXT("\"%s\""), *Safe);
	}

	static FString KpiLine(const FTAAgencyBrief& B)
	{
		TArray<FString> Parts;
		for (const FTABriefKpi& K : B.Kpis) { Parts.Add(FString::Printf(TEXT("%s %s"), *K.ValueText, *K.Caption.ToLower())); }
		return FString::Join(Parts, TEXT("; "));
	}
}

FString FTABriefExport::Slug(const FString& Text)
{
	FString Out;
	for (const TCHAR C : Text.ToLower())
	{
		if (FChar::IsAlnum(C) && C < 128) { Out.AppendChar(C); }
		else if (!Out.IsEmpty() && !Out.EndsWith(TEXT("-"))) { Out.AppendChar(TEXT('-')); }
	}
	while (Out.EndsWith(TEXT("-"))) { Out.LeftChopInline(1); }
	return Out.IsEmpty() ? FString(TEXT("project")) : Out.Left(40);
}

FString FTABriefExport::SafeRunId(const FString& RunId)
{
	FString Out;
	for (const TCHAR C : RunId)
	{
		if ((FChar::IsAlnum(C) && C < 128) || C == TEXT('-') || C == TEXT('_')) { Out.AppendChar(C); }
	}
	return Out.IsEmpty() ? FString(TEXT("run")) : Out.Left(48);
}

FString FTABriefExport::MakeRunDir(const FString& ProjectName, const FString& RunId)
{
	return FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Exports") / FString::Printf(TEXT("Flood_%s_%s"), *Slug(ProjectName), *SafeRunId(RunId)));
}

bool FTABriefExport::AtomicWrite(const FString& Path, const FString& Text)
{
	const FString Tmp = Path + TEXT(".tmp");
	if (!FFileHelper::SaveStringToFile(Text, *Tmp, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
	{
		return false;
	}
	if (!IFileManager::Get().Move(*Path, *Tmp, /*Replace=*/true))
	{
		IFileManager::Get().Delete(*Tmp);
		return false;
	}
	return true;
}

FString FTABriefExport::BriefToJson(const FTAAgencyBrief& B)
{
	TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetStringField(TEXT("simulationLabel"), FTAAgencyBrief::SimulationLabel());
	Root->SetBoolField(TEXT("simulation"), B.bSimulation);
	Root->SetStringField(TEXT("agencyId"), B.AgencyId);
	Root->SetStringField(TEXT("agencyName"), B.AgencyName);
	Root->SetBoolField(TEXT("draftAgency"), B.bDraftAgency);
	Root->SetStringField(TEXT("severity"), FTAAgencyBrief::SeverityLabel(B.Severity));
	Root->SetStringField(TEXT("action"), B.Action);
	Root->SetStringField(TEXT("runId"), B.RunId);
	Root->SetStringField(TEXT("runLabel"), B.RunLabel);
	Root->SetStringField(TEXT("createdUtc"), B.CreatedUtc.ToIso8601());
	TArray<TSharedPtr<FJsonValue>> Kpis;
	for (const FTABriefKpi& K : B.Kpis)
	{
		TSharedRef<FJsonObject> O = MakeShared<FJsonObject>();
		O->SetStringField(TEXT("caption"), K.Caption);
		O->SetStringField(TEXT("text"), K.ValueText);
		O->SetNumberField(TEXT("value"), K.Value);
		Kpis.Add(MakeShared<FJsonValueObject>(O));
	}
	Root->SetArrayField(TEXT("kpis"), Kpis);
	TSharedRef<FJsonObject> Lists = MakeShared<FJsonObject>();
	for (const TPair<FString, TArray<FTABriefEntity>>& L : B.Lists)
	{
		TArray<TSharedPtr<FJsonValue>> Arr;
		for (const FTABriefEntity& E : L.Value)
		{
			TSharedRef<FJsonObject> O = MakeShared<FJsonObject>();
			O->SetStringField(TEXT("kind"), E.Kind);
			O->SetStringField(TEXT("id"), E.Id);
			if (E.bHasPoint) { O->SetNumberField(TEXT("lat"), E.Lat); O->SetNumberField(TEXT("lon"), E.Lon); }
			O->SetStringField(TEXT("label"), E.Label);
			O->SetStringField(TEXT("sub"), E.Sub);
			O->SetNumberField(TEXT("depthM"), E.DepthM);
			Arr.Add(MakeShared<FJsonValueObject>(O));
		}
		Lists->SetArrayField(L.Key, Arr);
	}
	Root->SetObjectField(TEXT("lists"), Lists);
	return TABriefExportPrivate::ToJsonString(Root);
}

FString FTABriefExport::BriefToMarkdown(const FTAAgencyBrief& B)
{
	FString Md;
	Md += FString::Printf(TEXT("# %s - flood brief\n\n"), *B.AgencyName);
	Md += FString::Printf(TEXT("> %s\n\n"), *FTAAgencyBrief::SimulationLabel());
	Md += FString::Printf(TEXT("**Severity:** %s%s  \n**Run:** %s (%s)  \n**Created (IST):** %s\n\n"), FTAAgencyBrief::SeverityLabel(B.Severity),
		B.bDraftAgency ? TEXT(" (draft agency definition)") : TEXT(""), *B.RunLabel, *B.RunId, *TATime::FormatIst(B.CreatedUtc, TEXT("%Y-%m-%d %H:%M:%S")));
	Md += FString::Printf(TEXT("## Action\n\n%s\n\n## Key figures\n\n"), *B.Action);
	for (const FTABriefKpi& K : B.Kpis) { Md += FString::Printf(TEXT("- **%s:** %s\n"), *K.Caption, *K.ValueText); }
	for (const TPair<FString, TArray<FTABriefEntity>>& L : B.Lists)
	{
		if (L.Value.Num() == 0) { continue; }
		Md += FString::Printf(TEXT("\n## %s\n\n"), *L.Key.Replace(TEXT("_"), TEXT(" ")));
		for (const FTABriefEntity& E : L.Value)
		{
			Md += FString::Printf(TEXT("- %s - %s%s\n"), *E.Label, *E.Sub, E.DepthM > 0.0 ? *FString::Printf(TEXT(" (%.1f m)"), E.DepthM) : TEXT(""));
		}
	}
	Md += TEXT("\n---\nThe figures come from a simulation on real city data (OpenStreetMap). Building heights are estimates where marked. This is not an official alert.\n");
	return Md;
}

FString FTABriefExport::SummaryCsv(const TArray<FTAAgencyBrief>& Briefs)
{
	using namespace TABriefExportPrivate;
	FString Csv = TEXT("agency,severity,action,kpis,run,simulation\n");
	for (const FTAAgencyBrief& B : Briefs)
	{
		Csv += FString::Printf(TEXT("%s,%s,%s,%s,%s,%s\n"), *CsvCell(B.AgencyName), FTAAgencyBrief::SeverityLabel(B.Severity), *CsvCell(B.Action),
			*CsvCell(KpiLine(B)), *CsvCell(B.RunLabel), *CsvCell(FTAAgencyBrief::SimulationLabel()));
	}
	return Csv;
}

FString FTABriefExport::RunJson(const TArray<FTAAgencyBrief>& Briefs, const FString& RunId, const FString& RunLabel)
{
	TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetStringField(TEXT("simulationLabel"), FTAAgencyBrief::SimulationLabel());
	Root->SetStringField(TEXT("runId"), RunId);
	Root->SetStringField(TEXT("runLabel"), RunLabel);
	Root->SetStringField(TEXT("createdUtc"), FDateTime::UtcNow().ToIso8601());
	TArray<TSharedPtr<FJsonValue>> Ids;
	for (const FTAAgencyBrief& B : Briefs) { Ids.Add(MakeShared<FJsonValueString>(B.AgencyId)); }
	Root->SetArrayField(TEXT("agencies"), Ids);
	return TABriefExportPrivate::ToJsonString(Root);
}

bool FTABriefExport::WriteRunFiles(const FString& Dir, const TArray<FTAAgencyBrief>& Briefs, const FString& RunId, const FString& RunLabel,
	TMap<FString, FString>& OutJsonPaths, FString& OutError)
{
	OutJsonPaths.Reset();
	if (Briefs.Num() == 0)
	{
		OutError = TEXT("There are no briefs to write.");
		return false;
	}
	if (!IFileManager::Get().MakeDirectory(*Dir, /*Tree=*/true))
	{
		OutError = TEXT("Could not create the export folder.");
		return false;
	}
	for (const FTAAgencyBrief& B : Briefs)
	{
		const FString Id = Slug(B.AgencyId).Replace(TEXT("-"), TEXT("_"));
		const FString JsonPath = Dir / (Id + TEXT(".json"));
		if (!AtomicWrite(JsonPath, BriefToJson(B)) || !AtomicWrite(Dir / (Id + TEXT(".md")), BriefToMarkdown(B)))
		{
			OutError = FString::Printf(TEXT("Could not write the brief for %s."), *B.AgencyName);
			return false;
		}
		OutJsonPaths.Add(B.AgencyId, JsonPath);
	}
	if (!AtomicWrite(Dir / TEXT("summary.csv"), SummaryCsv(Briefs)) || !AtomicWrite(Dir / TEXT("run.json"), RunJson(Briefs, RunId, RunLabel)))
	{
		OutError = TEXT("Could not write the run summary.");
		return false;
	}
	return true;
}

FString FTABriefExport::BuildMessage(const FTAAgencyBrief& B, const FString& JsonPath, const FString& MdPath)
{
	FString Msg;
	Msg += FString::Printf(TEXT("TA-FLOOD-BRIEF %s agency=%s severity=%s\n"), *SafeRunId(B.RunId), *B.AgencyId, FTAAgencyBrief::SeverityLabel(B.Severity));
	Msg += FString::Printf(TEXT("%s: %s\n"), *B.AgencyName, *B.Action);
	Msg += FString::Printf(TEXT("KPIs: %s\n"), *TABriefExportPrivate::KpiLine(B));
	Msg += FString::Printf(TEXT("%s\n"), *FTAAgencyBrief::SimulationLabel());
	Msg += FString::Printf(TEXT("Brief file: %s\n"), *JsonPath);
	Msg += FString::Printf(TEXT("Readable: %s"), *MdPath);
	return Msg;
}

// ---------------------------------------------------------------------------------------------------------------------

int32 FTADisseminator::CountWithStatus(ETADisseminateStatus Status) const
{
	int32 N = 0;
	for (const FTADisseminateItem& I : Items) { if (I.Status == Status) { ++N; } }
	return N;
}

bool FTADisseminator::IsFinished() const
{
	for (const FTADisseminateItem& I : Items)
	{
		if (I.Status == ETADisseminateStatus::Queued || I.Status == ETADisseminateStatus::Writing || I.Status == ETADisseminateStatus::Sending) { return false; }
	}
	return true;
}

void FTADisseminator::Begin(const TArray<FTADisseminateItem>& InItems, bool bMailboxConfigured, FSendFn InSend)
{
	Items = InItems;
	Send = MoveTemp(InSend);
	Flying = 0;
	Peak = 0;
	for (FTADisseminateItem& I : Items)
	{
		I.Attempts = 0;
		if (!bMailboxConfigured)
		{
			I.Status = ETADisseminateStatus::Saved;
			I.Detail = TEXT("SAVED (mailbox not configured)");
		}
		else
		{
			I.Status = ETADisseminateStatus::Queued;
			I.Detail.Reset();
		}
	}
	Changed();
	Pump();
}

void FTADisseminator::RetryFailed()
{
	for (FTADisseminateItem& I : Items)
	{
		if (I.Status == ETADisseminateStatus::Failed)
		{
			I.Status = ETADisseminateStatus::Queued;
			I.Attempts = 0;
			I.Detail.Reset();
		}
	}
	Changed();
	Pump();
}

void FTADisseminator::Pump()
{
	if (!Send)
	{
		return;
	}
	for (int32 Index = 0; Index < Items.Num() && Flying < MaxParallel; ++Index)
	{
		if (Items[Index].Status != ETADisseminateStatus::Queued)
		{
			continue;
		}
		Items[Index].Status = ETADisseminateStatus::Sending;
		++Items[Index].Attempts;
		++Flying;
		Peak = FMath::Max(Peak, Flying);
		const TWeakPtr<FTADisseminator> Weak = AsShared();
		const FString Id = Items[Index].AgencyId;
		Send(Id, Items[Index].Body, [Weak, Id](bool bOk, const FString& Reason)
		{
			const TSharedPtr<FTADisseminator> Self = Weak.Pin();
			if (!Self) { return; }
			for (FTADisseminateItem& I : Self->Items)
			{
				if (I.AgencyId != Id || I.Status != ETADisseminateStatus::Sending) { continue; }
				--Self->Flying;
				if (bOk) { I.Status = ETADisseminateStatus::Sent; I.Detail.Reset(); }
				else if (I.Attempts < MaxAttempts) { I.Status = ETADisseminateStatus::Queued; I.Detail = Reason; }
				else { I.Status = ETADisseminateStatus::Failed; I.Detail = Reason; }
				break;
			}
			Self->Changed();
			Self->Pump();
		});
	}
}

bool FTADisseminator::IsMailboxConfigured(UGameInstance* GI)
{
	const UTAAppGatewaySubsystem* Gateway = GI ? GI->GetSubsystem<UTAAppGatewaySubsystem>() : nullptr;
	return Gateway && Gateway->IsConfigured();
}

FTADisseminator::FSendFn FTADisseminator::MakeGatewaySender(UGameInstance* GI)
{
	const TWeakObjectPtr<UGameInstance> WeakGI = GI;
	return [WeakGI](const FString& AgencyId, const FString& Body, TFunction<void(bool, const FString&)> Done)
	{
		UGameInstance* Game = WeakGI.Get();
		UTAAppGatewaySubsystem* Gateway = Game ? Game->GetSubsystem<UTAAppGatewaySubsystem>() : nullptr;
		if (!Gateway || !Gateway->IsConfigured())
		{
			Done(false, TEXT("MailSocket is not configured"));
			return;
		}
		Gateway->SendRequest(TEXT("agency-brief"), MakeShared<FJsonValueString>(Body), [Done, AgencyId](const FTAGatewayResult& R)
		{
			if (R.bOk)
			{
				Done(true, FString());
				return;
			}
			UE_LOG(LogTwinArchitect, Warning, TEXT("Disseminate: brief for %s failed (%s)"), *AgencyId, *R.Code);
			Done(false, R.Message);
		});
	};
}
