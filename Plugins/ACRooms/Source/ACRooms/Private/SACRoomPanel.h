#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

class UACRoomGameInstance;
class SVerticalBox;

class SACRoomPanel final : public SCompoundWidget
{
public:
    SLATE_BEGIN_ARGS(SACRoomPanel) {}
        SLATE_ARGUMENT(UACRoomGameInstance*, Rooms)
    SLATE_END_ARGS()

    void Construct(const FArguments& Args);
    void Refresh();

private:
    TWeakObjectPtr<UACRoomGameInstance> Rooms;
    TSharedPtr<SVerticalBox> Body;
    FString DraftName;
};
