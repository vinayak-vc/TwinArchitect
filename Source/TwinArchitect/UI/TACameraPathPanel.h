#pragma once

#include "CoreMinimal.h"
#include "Core/TAProjectTypes.h"
#include "UI/TAWidgetBase.h"
#include "TACameraPathPanel.generated.h"

class UVerticalBox;

/**
 * BT-140: the small "Camera paths" panel: the project's recorded fly-through paths with Record (the one K adds keyframes to), Play,
 * rename and delete, plus New path. Glass card at the top right. The owner supplies the data and does the work.
 */
UCLASS()
class TWINARCHITECT_API UTACameraPathPanel : public UTAWidgetBase
{
	GENERATED_BODY()

public:
	TFunction<TArray<FTACameraPath>()> PathsProvider;
	TFunction<void()> OnNewPath;
	TFunction<void()> OnAddKey;
	TFunction<void(const FGuid&)> OnPlay;
	TFunction<void(const FGuid&)> OnRecordOn;
	TFunction<void(const FGuid&)> OnDelete;
	TFunction<void(const FGuid&, const FString&)> OnRename;
	TFunction<void()> OnStop;

	void Open();
	void Close();
	void Toggle() { if (bOpen) { Close(); } else { Open(); } }
	bool IsOpen() const { return bOpen; }
	/** The path K adds keyframes to (invalid = none yet: the next keyframe starts a new path). */
	void SetRecordingId(const FGuid& Id) { RecordingId = Id; if (bOpen) { Refresh(); } }
	const FGuid& GetRecordingId() const { return RecordingId; }
	void Refresh();
	int32 GetRowCount() const { return RowCount; }

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;

private:
	void BuildTree();

	UPROPERTY(Transient)
	TObjectPtr<UVerticalBox> Body;

	FGuid RecordingId;
	int32 RowCount = 0;
	bool bOpen = false;
};
