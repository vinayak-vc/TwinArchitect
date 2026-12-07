#include "UI/TAFilePicker.h"
#include "Framework/Application/SlateApplication.h"
#include "Misc/Paths.h"

#if WITH_EDITOR
#include "DesktopPlatformModule.h"
#include "IDesktopPlatform.h"
#endif

#if PLATFORM_WINDOWS
#include "Windows/AllowWindowsPlatformTypes.h"
#include <commdlg.h>
#include "Windows/HideWindowsPlatformTypes.h"
#endif

namespace TAFilePicker
{
	TArray<TCHAR> BuildWin32Filter(const FString& FileTypes)
	{
		TArray<TCHAR> Filter;
		TArray<FString> Parts;
		FileTypes.ParseIntoArray(Parts, TEXT("|"), true);
		for (const FString& Part : Parts)
		{
			Filter.Append(*Part, Part.Len());
			Filter.Add(TEXT('\0'));
		}
		Filter.Add(TEXT('\0'));
		if (Filter.Num() < 2)
		{
			Filter.Add(TEXT('\0')); // the list always ends with two NULs, even when it is empty
		}
		return Filter;
	}

	ETAFilePickResult PickFileWin32(const FString& Title, const FString& FileTypes, FString& OutPath)
	{
		OutPath.Reset();
#if PLATFORM_WINDOWS
		const TArray<TCHAR> Filter = BuildWin32Filter(FileTypes);
		WCHAR Buffer[1024] = {};

		OPENFILENAMEW Ofn = {};
		Ofn.lStructSize = sizeof(Ofn);
		Ofn.hwndOwner = static_cast<HWND>(const_cast<void*>(FSlateApplication::IsInitialized()
			? FSlateApplication::Get().FindBestParentWindowHandleForDialogs(nullptr) : nullptr));
		Ofn.lpstrFilter = Filter.GetData();
		Ofn.lpstrFile = Buffer;
		Ofn.nMaxFile = UE_ARRAY_COUNT(Buffer);
		Ofn.lpstrTitle = *Title;
		// OFN_NOCHANGEDIR: the dialog must not move the process working directory (the engine resolves relative paths from it).
		Ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_EXPLORER | OFN_HIDEREADONLY;
		if (GetOpenFileNameW(&Ofn))
		{
			OutPath = Buffer;
			FPaths::NormalizeFilename(OutPath);
			return ETAFilePickResult::Picked;
		}
		return ETAFilePickResult::Cancelled;
#else
		return ETAFilePickResult::Unavailable;
#endif
	}

	ETAFilePickResult PickFile(const FString& Title, const FString& FileTypes, FString& OutPath)
	{
		OutPath.Reset();
#if WITH_EDITOR
		if (IDesktopPlatform* DesktopPlatform = FDesktopPlatformModule::Get())
		{
			TArray<FString> Files;
			const void* ParentHandle = FSlateApplication::IsInitialized()
				? FSlateApplication::Get().FindBestParentWindowHandleForDialogs(nullptr) : nullptr;
			if (DesktopPlatform->OpenFileDialog(ParentHandle, Title, FString(), FString(), FileTypes, EFileDialogFlags::None, Files) && Files.Num() > 0)
			{
				OutPath = Files[0];
				return ETAFilePickResult::Picked;
			}
			return ETAFilePickResult::Cancelled;
		}
		return ETAFilePickResult::Unavailable;
#elif PLATFORM_WINDOWS
		return PickFileWin32(Title, FileTypes, OutPath);
#else
		return ETAFilePickResult::Unavailable;
#endif
	}
}
