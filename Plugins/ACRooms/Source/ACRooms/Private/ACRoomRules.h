#pragma once

#include "CoreMinimal.h"
#include "OnlineSessionSettings.h"

namespace ACRooms
{
    inline constexpr int32 Capacity = 4;
    inline constexpr int32 MaxNameLength = 24;
    inline constexpr TCHAR Map[] = TEXT("/Engine/Maps/Entry");

    bool IsValidName(const FString& Name);
    bool IsValidId(const FString& Id);
    FOnlineSessionSettings MakeSettings(const FString& Name, bool bLocalTest);
    TSharedRef<FOnlineSessionSearch> MakeSearch(bool bLocalTest);
    bool ReadRoom(const FOnlineSession& Session, bool bLocalTest, FString& OutName);

    // EOS 전용 실행에서 일반 IP로의 폴백 방지
    bool IsAllowedAddress(const FString& Address, bool bLocalTest);
}
