#include "Rules/TARuleActions.h"

#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

// ---------------------------------------------------------------------------------------------------------------------
// Catalogue
// ---------------------------------------------------------------------------------------------------------------------

static FTABlockDescriptor MakeTrigger(const TCHAR* Id, const TCHAR* Title, const TCHAR* Caption, const TCHAR* Tooltip, ETARuleTriggerKind Kind)
{
	FTABlockDescriptor D;
	D.Id = Id; D.Title = Title; D.Caption = Caption; D.Tooltip = Tooltip; D.TriggerKind = Kind;
	return D;
}

static FTABlockDescriptor MakeActionDesc(const TCHAR* Id, const TCHAR* Title, const TCHAR* Caption, const TCHAR* Tooltip, ETARuleActionKind Kind, TArray<FTAActionParam> Params)
{
	FTABlockDescriptor D;
	D.Id = Id; D.Title = Title; D.Caption = Caption; D.Tooltip = Tooltip;
	D.bIsAction = true; D.ActionKind = Kind; D.bSimulated = true; D.Params = MoveTemp(Params);
	return D;
}

const TArray<FTABlockDescriptor>& FTARuleCatalogue::GetTriggers()
{
	static const TArray<FTABlockDescriptor> Triggers = {
		MakeTrigger(TEXT("sensor_threshold"), TEXT("Sensor threshold"), TEXT("When a live reading crosses a value"),
			TEXT("Fires when a sensor or data feed rises above, falls below or crosses a value (or rises by an amount within a time window)."), ETARuleTriggerKind::SensorThreshold),
		MakeTrigger(TEXT("schedule"), TEXT("Schedule"), TEXT("On a recurring time"),
			TEXT("Fires every N minutes, or once a day at a set time (project local time)."), ETARuleTriggerKind::Schedule),
		MakeTrigger(TEXT("system_event"), TEXT("System event"), TEXT("When another system raises an event"),
			TEXT("Fires when the app raises a named event, for example flood.sim.complete."), ETARuleTriggerKind::SystemEvent),
		MakeTrigger(TEXT("manual"), TEXT("Manual trigger"), TEXT("Started by an operator"),
			TEXT("Fires only when an operator presses Run now."), ETARuleTriggerKind::Manual),
	};
	return Triggers;
}

const TArray<FTABlockDescriptor>& FTARuleCatalogue::GetActions()
{
	static const TArray<FTABlockDescriptor> Actions = {
		MakeActionDesc(TEXT("send_alert"), TEXT("Send alert"), TEXT("to the operations command centre"),
			TEXT("Adds an alert to the notification bell with a severity and a link to the use case."), ETARuleActionKind::SendAlert,
			{ { TEXT("severity"), TEXT("Severity"), TEXT("High") }, { TEXT("message"), TEXT("Message"), TEXT("{sensor} reached {value} in {district}") } }),
		MakeActionDesc(TEXT("raise_work_order"), TEXT("Raise work order"), TEXT("auto-assigned to field crew"),
			TEXT("Creates a work order for a field crew at the sensor's location (or the district)."), ETARuleActionKind::RaiseWorkOrder,
			{ { TEXT("title"), TEXT("Title"), TEXT("Inspect {sensor} in {district}") }, { TEXT("crew"), TEXT("Crew"), TEXT("Field crew A") }, { TEXT("priority"), TEXT("Priority"), TEXT("High") } }),
		MakeActionDesc(TEXT("notify_team"), TEXT("Notify team"), TEXT("email / SMS to a distribution list"),
			TEXT("Writes a notification file and posts a text message with its path. Only a team NAME is stored; contact details live in Settings."), ETARuleActionKind::NotifyTeam,
			{ { TEXT("team"), TEXT("Team"), TEXT("Ops duty") } }),
		MakeActionDesc(TEXT("run_simulation"), TEXT("Run simulation"), TEXT("on the 3D twin for impact forecast"),
			TEXT("Starts the flood model on the 3D twin with the given rainfall."), ETARuleActionKind::RunSimulation,
			{ { TEXT("rainfallMm"), TEXT("Rainfall (mm)"), TEXT("150") } }),
		MakeActionDesc(TEXT("update_dashboard"), TEXT("Update dashboard"), TEXT("push live status to a dashboard"),
			TEXT("Pushes a status entry to the Deploy & Monitor panel and the Console status chips."), ETARuleActionKind::UpdateDashboard,
			{ { TEXT("status"), TEXT("Status text"), TEXT("{usecase}: triggered at {time}") } }),
		MakeActionDesc(TEXT("send_control_command"), TEXT("Send control command"), TEXT("to a connected actuator / system"),
			TEXT("Logs a SIMULATED command. No network call is made."), ETARuleActionKind::SendControlCommand,
			{ { TEXT("target"), TEXT("Target"), TEXT("Pump station 1") }, { TEXT("command"), TEXT("Command"), TEXT("START") } }),
		MakeActionDesc(TEXT("public_advisory"), TEXT("Public advisory"), TEXT("publish a citizen-facing notice"),
			TEXT("Drafts the notice into a file and a preview. It is never published without an operator's Approve."), ETARuleActionKind::PublicAdvisory,
			{ { TEXT("text"), TEXT("Advisory text"), TEXT("Heavy rain expected in {district}. Avoid low-lying roads.") } }),
	};
	return Actions;
}

const FTABlockDescriptor* FTARuleCatalogue::FindAction(ETARuleActionKind Kind)
{
	return GetActions().FindByPredicate([Kind](const FTABlockDescriptor& D) { return D.ActionKind == Kind; });
}

const FTABlockDescriptor* FTARuleCatalogue::FindTrigger(ETARuleTriggerKind Kind)
{
	return GetTriggers().FindByPredicate([Kind](const FTABlockDescriptor& D) { return D.TriggerKind == Kind; });
}

FTARuleAction FTARuleCatalogue::MakeAction(ETARuleActionKind Kind)
{
	FTARuleAction A;
	A.Id = FGuid::NewGuid();
	A.Kind = Kind;
	if (const FTABlockDescriptor* D = FindAction(Kind))
	{
		for (const FTAActionParam& P : D->Params)
		{
			A.Params.Add(P.Key, P.Default);
		}
	}
	return A;
}

FString FTARuleCatalogue::ExpandTemplate(const FString& Template, const TMap<FString, FString>& Vars)
{
	FString Out = Template;
	for (const TPair<FString, FString>& V : Vars)
	{
		Out = Out.Replace(*FString::Printf(TEXT("{%s}"), *V.Key), *V.Value, ESearchCase::CaseSensitive);
	}
	return Out;
}

// ---------------------------------------------------------------------------------------------------------------------
// Handlers
// ---------------------------------------------------------------------------------------------------------------------

FString FTARuleActionHandlers::SanitiseForFileName(const FString& Text)
{
	FString Out;
	for (const TCHAR C : Text)
	{
		if (FChar::IsAlnum(C) && C < 128) { Out.AppendChar(C); }
		else if (C == TEXT('-') || C == TEXT('_')) { Out.AppendChar(C); }
		else if (C == TEXT(' ')) { Out.AppendChar(TEXT('_')); }
	}
	if (Out.Len() > 40) { Out.LeftInline(40); }
	return Out.IsEmpty() ? FString(TEXT("team")) : Out;
}

namespace TARuleActionsPrivate
{
	static FString Param(const FTARuleActionContext& C, const TCHAR* Key, const TCHAR* Fallback = TEXT(""))
	{
		if (C.Action)
		{
			if (const FString* V = C.Action->Params.Find(Key)) { return FTARuleCatalogue::ExpandTemplate(*V, C.Vars); }
		}
		return Fallback;
	}

	static FString Stamp(const FDateTime& T) { return T.ToString(TEXT("%Y%m%d_%H%M%S")); }

	static FTARuleActionResult Ok(const FString& M) { return { FTARuleActionResult::EStatus::Ok, M }; }
	static FTARuleActionResult Fail(const FString& M) { return { FTARuleActionResult::EStatus::Failed, M }; }

	/** A file under <ExportDir>/<SubDir>; refuses anything that would leave the export folder. */
	static bool WriteExport(const ITARuleActionSink& Sink, const FString& SubDir, const FString& FileName, const FString& Text, FString& OutPath)
	{
		const FString Root = FPaths::ConvertRelativePathToFull(Sink.GetExportDir());
		const FString Dir = Root / SubDir;
		OutPath = FPaths::ConvertRelativePathToFull(Dir / FileName);
		FString Normalised = OutPath;
		FPaths::NormalizeFilename(Normalised);
		FString RootN = Root;
		FPaths::NormalizeFilename(RootN);
		if (!Normalised.StartsWith(RootN))
		{
			return false;
		}
		IFileManager::Get().MakeDirectory(*Dir, true);
		return FFileHelper::SaveStringToFile(Text, *OutPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	}

	class FHandlerBase : public ITARuleActionHandler
	{
	public:
		explicit FHandlerBase(const TSharedRef<ITARuleActionSink>& InSink) : Sink(InSink) {}
	protected:
		TSharedRef<ITARuleActionSink> Sink;
	};

	class FSendAlert : public FHandlerBase
	{
	public:
		using FHandlerBase::FHandlerBase;
		ETARuleActionKind GetKind() const override { return ETARuleActionKind::SendAlert; }
		void Execute(const FTARuleActionContext& C, TFunction<void(FTARuleActionResult)> OnDone) override
		{
			const FString Severity = Param(C, TEXT("severity"), TEXT("High"));
			const FString Message = Param(C, TEXT("message"), *C.TriggerSummary);
			if (C.bDryRun) { OnDone(Ok(FString::Printf(TEXT("Would send a %s alert: %s"), *Severity, *Message))); return; }
			Sink->PostAlert(Severity, Message + TEXT(" [") + FTARuleActionHandlers::SimulationLabel + TEXT("]"), C.UseCase ? C.UseCase->Id : FGuid());
			OnDone(Ok(FString::Printf(TEXT("Send alert (%s)"), *Severity)));
		}
	};

	class FRaiseWorkOrder : public FHandlerBase
	{
	public:
		using FHandlerBase::FHandlerBase;
		ETARuleActionKind GetKind() const override { return ETARuleActionKind::RaiseWorkOrder; }
		void Execute(const FTARuleActionContext& C, TFunction<void(FTARuleActionResult)> OnDone) override
		{
			FTAWorkOrder O;
			O.Id = FGuid::NewGuid();
			O.UseCaseId = C.UseCase ? C.UseCase->Id : FGuid();
			O.Title = Param(C, TEXT("title"), TEXT("Work order"));
			O.Crew = Param(C, TEXT("crew"), TEXT("Field crew A"));
			O.Priority = Param(C, TEXT("priority"), TEXT("High"));
			O.CreatedUtc = Sink->GetNowUtc();
			FString Lat, Lon;
			if (const FString* L = C.Vars.Find(TEXT("lat"))) { O.Lat = FCString::Atod(**L); }
			if (const FString* L = C.Vars.Find(TEXT("lon"))) { O.Lon = FCString::Atod(**L); }
			if (C.bDryRun) { OnDone(Ok(FString::Printf(TEXT("Would raise work order \"%s\" for %s"), *O.Title, *O.Crew))); return; }
			Sink->AddWorkOrder(O);
			OnDone(Ok(FString::Printf(TEXT("Raise work order \"%s\" (%s)"), *O.Title, *O.Crew)));
		}
	};

	class FNotifyTeam : public FHandlerBase
	{
	public:
		using FHandlerBase::FHandlerBase;
		ETARuleActionKind GetKind() const override { return ETARuleActionKind::NotifyTeam; }
		void Execute(const FTARuleActionContext& C, TFunction<void(FTARuleActionResult)> OnDone) override
		{
			const FString Team = Param(C, TEXT("team"), TEXT("Ops duty"));
			if (C.bDryRun) { OnDone(Ok(FString::Printf(TEXT("Would notify team \"%s\" with a file and a text message"), *Team))); return; }
			const FString Body = FString::Printf(TEXT("# Notification for %s\n\n%s\n\nUse case: %s\n\n%s\n"), *Team, *C.TriggerSummary,
				C.UseCase ? *C.UseCase->Name : TEXT(""), FTARuleActionHandlers::SimulationLabel);
			FString Path;
			if (!WriteExport(*Sink, TEXT("Notifications"), Stamp(Sink->GetNowUtc()) + TEXT("_") + FTARuleActionHandlers::SanitiseForFileName(Team) + TEXT(".md"), Body, Path))
			{
				OnDone(Fail(TEXT("Could not write the notification file")));
				return;
			}
			const bool bPosted = Sink->PostMailText(FString::Printf(TEXT("Team \"%s\" notified: %s (%s)"), *Team, *C.TriggerSummary, FTARuleActionHandlers::SimulationLabel), Path);
			OnDone(bPosted ? Ok(FString::Printf(TEXT("Notify team \"%s\" (file written, message posted)"), *Team))
				: Ok(FString::Printf(TEXT("Notify team \"%s\" (file written; message could not be posted)"), *Team)));
		}
	};

	class FRunSimulation : public FHandlerBase
	{
	public:
		using FHandlerBase::FHandlerBase;
		ETARuleActionKind GetKind() const override { return ETARuleActionKind::RunSimulation; }
		void Execute(const FTARuleActionContext& C, TFunction<void(FTARuleActionResult)> OnDone) override
		{
			const double Mm = FCString::Atod(*Param(C, TEXT("rainfallMm"), TEXT("150")));
			if (!(Mm > 0.0 && Mm <= 2000.0)) { OnDone(Fail(TEXT("Rainfall must be between 0 and 2000 mm"))); return; }
			if (C.bDryRun) { OnDone(Ok(FString::Printf(TEXT("Would run the flood simulation with %.0f mm of rain"), Mm))); return; }
			OnDone(Sink->StartFloodSimulation(Mm) ? Ok(FString::Printf(TEXT("Run simulation (%.0f mm)"), Mm)) : Fail(TEXT("No flood simulation is available")));
		}
	};

	class FUpdateDashboard : public FHandlerBase
	{
	public:
		using FHandlerBase::FHandlerBase;
		ETARuleActionKind GetKind() const override { return ETARuleActionKind::UpdateDashboard; }
		void Execute(const FTARuleActionContext& C, TFunction<void(FTARuleActionResult)> OnDone) override
		{
			const FString Status = Param(C, TEXT("status"), *C.TriggerSummary);
			if (C.bDryRun) { OnDone(Ok(FString::Printf(TEXT("Would update the dashboard: %s"), *Status))); return; }
			Sink->PushDashboardStatus(C.UseCase ? C.UseCase->Id : FGuid(), Status);
			OnDone(Ok(TEXT("Update dashboard")));
		}
	};

	class FSendControlCommand : public FHandlerBase
	{
	public:
		using FHandlerBase::FHandlerBase;
		ETARuleActionKind GetKind() const override { return ETARuleActionKind::SendControlCommand; }
		void Execute(const FTARuleActionContext& C, TFunction<void(FTARuleActionResult)> OnDone) override
		{
			const FString Target = Param(C, TEXT("target"), TEXT("target"));
			const FString Command = Param(C, TEXT("command"), TEXT("command"));
			// Never a network call: a log line with a SIMULATED badge, also in a real run.
			OnDone(Ok(FString::Printf(TEXT("%sSimulated command %s -> %s [SIMULATED]"), C.bDryRun ? TEXT("Would log: ") : TEXT(""), *Command, *Target)));
		}
	};

	class FPublicAdvisory : public FHandlerBase
	{
	public:
		FPublicAdvisory(const TSharedRef<ITARuleActionSink>& InSink, const TSharedRef<FTAAdvisoryQueue>& InQueue) : FHandlerBase(InSink), Queue(InQueue) {}
		ETARuleActionKind GetKind() const override { return ETARuleActionKind::PublicAdvisory; }
		void Execute(const FTARuleActionContext& C, TFunction<void(FTARuleActionResult)> OnDone) override
		{
			const FString Text = Param(C, TEXT("text"), TEXT("Advisory"));
			if (C.bDryRun) { OnDone(Ok(TEXT("Would draft a public advisory (needs operator approval before anything is posted)"))); return; }
			const FString Body = FString::Printf(TEXT("# Public advisory (DRAFT, not published)\n\n%s\n\n%s\n"), *Text, FTARuleActionHandlers::SimulationLabel);
			FString Path;
			if (!WriteExport(*Sink, TEXT("Advisories"), Stamp(Sink->GetNowUtc()) + TEXT("_draft.md"), Body, Path))
			{
				OnDone(Fail(TEXT("Could not write the advisory draft")));
				return;
			}
			// Drafted only: the operator's Approve (FTAAdvisoryQueue::Approve) is the one thing that posts it.
			Queue->AddDraft(C.UseCase ? C.UseCase->Id : FGuid(), Text, Path);
			OnDone(Ok(TEXT("Public advisory drafted, awaiting operator approval")));
		}
	private:
		TSharedRef<FTAAdvisoryQueue> Queue;
	};
}

TArray<TSharedRef<ITARuleActionHandler>> FTARuleActionHandlers::MakeAll(const TSharedRef<ITARuleActionSink>& Sink, const TSharedRef<FTAAdvisoryQueue>& Advisories)
{
	using namespace TARuleActionsPrivate;
	TArray<TSharedRef<ITARuleActionHandler>> Out;
	Out.Add(MakeShared<FSendAlert>(Sink));
	Out.Add(MakeShared<FRaiseWorkOrder>(Sink));
	Out.Add(MakeShared<FNotifyTeam>(Sink));
	Out.Add(MakeShared<FRunSimulation>(Sink));
	Out.Add(MakeShared<FUpdateDashboard>(Sink));
	Out.Add(MakeShared<FSendControlCommand>(Sink));
	Out.Add(MakeShared<FPublicAdvisory>(Sink, Advisories));
	return Out;
}

FGuid FTAAdvisoryQueue::AddDraft(const FGuid& UseCaseId, const FString& Text, const FString& FilePath)
{
	FDraft D;
	D.Id = FGuid::NewGuid();
	D.UseCaseId = UseCaseId;
	D.Text = Text;
	D.FilePath = FilePath;
	Drafts.Add(D);
	return D.Id;
}

bool FTAAdvisoryQueue::Approve(const FGuid& DraftId, ITARuleActionSink& Sink)
{
	FDraft* D = Drafts.FindByPredicate([&DraftId](const FDraft& X) { return X.Id == DraftId; });
	if (!D || D->bApproved)
	{
		return false;
	}
	if (!Sink.PostMailText(FString::Printf(TEXT("Public advisory approved: %s (%s)"), *D->Text, FTARuleActionHandlers::SimulationLabel), D->FilePath))
	{
		return false;
	}
	D->bApproved = true;
	return true;
}
