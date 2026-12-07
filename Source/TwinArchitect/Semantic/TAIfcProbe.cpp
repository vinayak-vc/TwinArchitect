#include "Semantic/TAIfcImport.h"

#include "Containers/Ticker.h"
#include "Core/TALog.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformMemory.h"

// G2-11 (BT-106): "ta.ifc.probe <path>" loads one IFC file off the game thread and prints one summary line (or one readable failure
// sentence). Developer tool: it does not spawn anything (the 3D viewer is a separate card); it proves parse speed, counts and geolocation.
namespace TAIfcProbePrivate
{
	static TSharedPtr<FTAIfcImportJob> GJob;
	static FTSTicker::FDelegateHandle GTick;
	static double GStart = 0.0;
	static uint64 GMemBefore = 0;
	static double GLastLog = 0.0;

	static void Poll()
	{
		if (!GJob.IsValid()) { return; }
		const FTAIfcImportJob::EState S = GJob->Poll();
		if (S == FTAIfcImportJob::EState::Running)
		{
			if (FPlatformTime::Seconds() - GLastLog >= 2.0)
			{
				GLastLog = FPlatformTime::Seconds();
				UE_LOG(LogTwinArchitect, Log, TEXT("IFC probe: %s (%.0f %%)"), *GJob->GetStageText(), GJob->GetProgress() * 100.f);
			}
			return;
		}
		const FTAIfcImportResult& R = GJob->GetResult();
		if (S == FTAIfcImportJob::EState::Done && R.Model.IsValid())
		{
			const FTAIfcModel& M = *R.Model;
			int32 Categories = 0;
			for (const FTAIfcCategorySummary& C : M.Categories) { Categories += C.Elements > 0 ? 1 : 0; }
			const int64 MemMb = (static_cast<int64>(FPlatformMemory::GetStats().UsedPhysical) - static_cast<int64>(GMemBefore)) / (1024 * 1024);
			FString Site = TEXT("none");
			if (M.bHasGeolocation) { Site = FString::Printf(TEXT("%.4f,%.4f"), M.Latitude, M.Longitude); }
			UE_LOG(LogTwinArchitect, Display, TEXT("IFC probe: schema=%s elements=%d categories=%d tris=%lld parse=%.1fs mesh=%.1fs mem=%+lldMB site=%s"),
				*M.Schema, M.Elements.Num(), Categories, M.TotalTriangles, R.ParseSeconds, R.MeshSeconds, MemMb, *Site);
		}
		else if (S == FTAIfcImportJob::EState::Cancelled)
		{
			UE_LOG(LogTwinArchitect, Display, TEXT("IFC probe cancelled."));
		}
		else
		{
			UE_LOG(LogTwinArchitect, Display, TEXT("IFC probe failed: %s"), *R.Error);
		}
		GJob.Reset();
		FTSTicker::GetCoreTicker().RemoveTicker(GTick);
	}
}

static FAutoConsoleCommand GTAIfcProbeCmd(
	TEXT("ta.ifc.probe"),
	TEXT("Developer: ta.ifc.probe <path to an .ifc file>. Parses it on a worker thread and prints one summary line (or why it failed)."),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
	{
		using namespace TAIfcProbePrivate;
		if (Args.Num() < 1)
		{
			UE_LOG(LogTwinArchitect, Display, TEXT("IFC probe failed: give the path of an .ifc file."));
			return;
		}
		if (GJob.IsValid() && GJob->IsRunning())
		{
			UE_LOG(LogTwinArchitect, Display, TEXT("IFC probe failed: another probe is still running."));
			return;
		}
		GJob = MakeShared<FTAIfcImportJob>();
		GMemBefore = FPlatformMemory::GetStats().UsedPhysical;
		GStart = GLastLog = FPlatformTime::Seconds();
		FTAIfcImportOptions Options; // no project folder: nothing is copied
		GJob->Start(Args[0], Options);
		UE_LOG(LogTwinArchitect, Display, TEXT("IFC probe: parsing %s ..."), *FPaths::GetCleanFilename(Args[0]));
		GTick = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([](float) { Poll(); return true; }), 0.25f);
	}));
