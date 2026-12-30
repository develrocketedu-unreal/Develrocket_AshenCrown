#include "ACRoomRules.h"

#include "Engine/EngineBaseTypes.h"
#include "Modules/ModuleManager.h"
#include "Online/OnlineSessionNames.h"

IMPLEMENT_MODULE(FDefaultModuleImpl, ACRooms)

namespace ACRooms
{
    const FName ProtocolKey(TEXT("ACROOMPROTO"));
    const FName TitleKey(TEXT("ACROOMNAME"));
    const FString Protocol(TEXT("AshenCrown-Rooms-1"));

    bool IsValidName(const FString& Name)
    {
        if (Name.IsEmpty() || Name.Len() > MaxNameLength || Name != Name.TrimStartAndEnd())
        {
            return false;
        }
        for (const TCHAR Ch : Name)
        {
            if (!FChar::IsAlnum(Ch) && !(Ch >= 0xAC00 && Ch <= 0xD7A3) &&
                !(Ch >= 0x3131 && Ch <= 0x318E) && Ch != ' ' && Ch != '-' && Ch != '_')
            {
                return false;
            }
        }
        return true;
    }

    bool IsValidId(const FString& Id)
    {
        // URL 옵션으로 전달 가능한 세션 ID만 허용
        for (const TCHAR Ch : Id)
        {
            if (!FChar::IsAlnum(Ch) && Ch != '-' && Ch != '_')
            {
                return false;
            }
        }
        return !Id.IsEmpty() && Id.Len() <= 128;
    }

    FOnlineSessionSettings MakeSettings(const FString& Name, bool bLocalTest)
    {
        FOnlineSessionSettings Settings;
        Settings.NumPublicConnections = Capacity;
        Settings.NumPrivateConnections = 0;
        Settings.bIsLANMatch = bLocalTest;
        Settings.bIsDedicated = false;
        Settings.bShouldAdvertise = true;
        Settings.bAllowJoinInProgress = true;
        Settings.bAllowInvites = false;
        Settings.bUsesPresence = false;
        Settings.bAllowJoinViaPresence = false;
        Settings.bUseLobbiesIfAvailable = !bLocalTest;
        Settings.bUseLobbiesVoiceChatIfAvailable = false;
        Settings.Set(SETTING_HOST_MIGRATION, false, EOnlineDataAdvertisementType::DontAdvertise);
        Settings.Set(ProtocolKey, Protocol, EOnlineDataAdvertisementType::ViaOnlineService);
        Settings.Set(TitleKey, Name, EOnlineDataAdvertisementType::ViaOnlineService);
        return Settings;
    }

    TSharedRef<FOnlineSessionSearch> MakeSearch(bool bLocalTest)
    {
        TSharedRef<FOnlineSessionSearch> Search = MakeShared<FOnlineSessionSearch>();
        Search->MaxSearchResults = 50;
        Search->bIsLanQuery = bLocalTest;
        Search->TimeoutInSeconds = 12;
        if (!bLocalTest)
        {
            Search->QuerySettings.Set(SEARCH_LOBBIES, true, EOnlineComparisonOp::Equals);
            Search->QuerySettings.Set(ProtocolKey, Protocol, EOnlineComparisonOp::Equals);
        }
        return Search;
    }

    bool ReadRoom(const FOnlineSession& Session, bool bLocalTest, FString& OutName)
    {
        const FOnlineSessionSettings& Settings = Session.SessionSettings;
        FString Version;
        return Settings.bIsLANMatch == bLocalTest && (bLocalTest || Settings.bUseLobbiesIfAvailable)
            && Settings.Get(ProtocolKey, Version) && Version == Protocol
            && Settings.NumPublicConnections == Capacity && Settings.NumPrivateConnections == 0
            && Session.NumOpenPublicConnections >= 0 && Session.NumOpenPublicConnections <= Capacity
            && Settings.Get(TitleKey, OutName) && IsValidName(OutName);
    }

    bool IsAllowedAddress(const FString& Address, bool bLocalTest)
    {
        // UE 5.9에서는 EOS 로비 주소가 [EOS:ProductUserId] 형태로 전달됨
        const FURL Url(nullptr, *Address, TRAVEL_Absolute);
        if (!Url.Valid || !Url.Op.IsEmpty())
        {
            return false;
        }
        if (bLocalTest)
        {
            return Url.Host == TEXT("127.0.0.1") && Url.Port > 0 && Url.Port <= 65535
                && Address == FString::Printf(TEXT("127.0.0.1:%d"), Url.Port);
        }
        return Url.Host.StartsWith(TEXT("EOS:"), ESearchCase::CaseSensitive)
            && IsValidId(Url.Host.Mid(4)) && Address == FString::Printf(TEXT("[%s]"), *Url.Host);
    }
}
