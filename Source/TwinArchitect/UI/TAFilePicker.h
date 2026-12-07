#pragma once

#include "CoreMinimal.h"

enum class ETAFilePickResult : uint8
{
	/** OutPath holds the chosen file. */
	Picked,
	/** The user closed the dialog without choosing. */
	Cancelled,
	/** No native file dialog on this platform / build. */
	Unavailable
};

/**
 * One "choose a file" call for the whole app (BT-47).
 *  - Editor: IDesktopPlatform::OpenFileDialog (the same dialog the image attachments use).
 *  - Packaged Windows build: the system Open File dialog (comdlg32; no plugin, no extra module).
 * FileTypes uses the engine's format: "GeoJSON (*.geojson;*.json)|*.geojson;*.json".
 * The picked path is only a path: callers still validate the file's size and content before trusting it.
 */
namespace TAFilePicker
{
	TWINARCHITECT_API ETAFilePickResult PickFile(const FString& Title, const FString& FileTypes, FString& OutPath);

	/** The Windows implementation, public so it is compiled in the editor build too (it is only called from packaged builds). */
	TWINARCHITECT_API ETAFilePickResult PickFileWin32(const FString& Title, const FString& FileTypes, FString& OutPath);

	/** Splits "Description|*.a;*.b|Description2|*.c" into the double-null-terminated list the Win32 dialog wants. Pure, tested. */
	TWINARCHITECT_API TArray<TCHAR> BuildWin32Filter(const FString& FileTypes);
}
