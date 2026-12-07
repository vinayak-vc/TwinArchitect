#pragma once

#include "CoreMinimal.h"
#include "Misc/DateTime.h"
#include "Misc/Timespan.h"

/**
 * The app shows every clock time in IST (India Standard Time, UTC+05:30, no daylight saving). Stored times (project files, exports'
 * machine-readable fields, run ids) stay in UTC; only what the user reads is converted, through these helpers.
 * The sun and the day/night cycle of a project keep using the solar time of the project's own location: that is physics, not a clock.
 */
namespace TATime
{
	constexpr double IstOffsetHours = 5.5;

	inline FDateTime ToIst(const FDateTime& Utc) { return Utc + FTimespan::FromHours(IstOffsetHours); }
	inline FDateTime NowIst() { return ToIst(FDateTime::UtcNow()); }

	/** A UTC time as an IST string with the given FDateTime format (FDateTime has no %b, so month names go through FormatIstLabel). */
	inline FString FormatIst(const FDateTime& Utc, const TCHAR* Format = TEXT("%Y-%m-%d %H:%M")) { return ToIst(Utc).ToString(Format); }

	/** "08 Dec 2026, 00:30": a UTC time as an IST date and time with the month's short name. */
	inline FString FormatIstLabel(const FDateTime& Utc, bool bWithTime = true)
	{
		static const TCHAR* const Months[] = { TEXT("Jan"), TEXT("Feb"), TEXT("Mar"), TEXT("Apr"), TEXT("May"), TEXT("Jun"), TEXT("Jul"), TEXT("Aug"), TEXT("Sep"), TEXT("Oct"), TEXT("Nov"), TEXT("Dec") };
		const FDateTime I = ToIst(Utc);
		const FString Date = FString::Printf(TEXT("%02d %s %d"), I.GetDay(), Months[FMath::Clamp(I.GetMonth() - 1, 0, 11)], I.GetYear());
		return bWithTime ? FString::Printf(TEXT("%s, %02d:%02d"), *Date, I.GetHour(), I.GetMinute()) : Date;
	}

	/** "IST 17:43". */
	inline FString FormatIstClock(const FDateTime& Utc)
	{
		const FDateTime I = ToIst(Utc);
		return FString::Printf(TEXT("IST %02d:%02d"), I.GetHour(), I.GetMinute());
	}
}
