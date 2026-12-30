#include "ACRoomGameMode.h"

#include "ACRoomGameInstance.h"
#include "ACRoomRules.h"
#include "GameFramework/GameSession.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Kismet/GameplayStatics.h"

AACRoomGameMode::AACRoomGameMode()
{
    DefaultPawnClass = nullptr;
    SpectatorClass = nullptr;
    bPauseable = false;
}

void AACRoomGameMode::InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage)
{
    Super::InitGame(MapName, Options, ErrorMessage);
    GameSession->MaxPlayers = ACRooms::Capacity;
    GameSession->MaxSpectators = 0;
    GameSession->MaxSplitscreensPerConnection = 1;
}

bool AACRoomGameMode::UpdatePlayerStartSpot(AController*, const FString&, FString& OutErrorMessage)
{
    // 빈 Entry 맵은 PlayerStart와 캐릭터 스폰 위치가 불필요
    OutErrorMessage.Reset();
    return true;
}

void AACRoomGameMode::PreLogin(const FString& Options, const FString& Address, const FUniqueNetIdRepl& UniqueId, FString& ErrorMessage)
{
    Super::PreLogin(Options, Address, UniqueId, ErrorMessage);
    if (!ErrorMessage.IsEmpty())
    {
        return;
    }

    const UACRoomGameInstance* Rooms = GetGameInstance<UACRoomGameInstance>();
    if (!Rooms || !Rooms->CanAcceptPlayer(UGameplayStatics::ParseOption(Options, TEXT("ACRoom"))) || !UniqueId.IsValid())
    {
        ErrorMessage = TEXT("AC_ROOM_CLOSED");
    }
}

void AACRoomGameMode::PostLogin(APlayerController* NewPlayer)
{
    Super::PostLogin(NewPlayer);
    if (GetNetMode() == NM_ListenServer)
    {
        // 로컬 검사의 기본 닉네임에는 PC 이름과 장치 식별자가 포함됨
        if (const UACRoomGameInstance* Rooms = GetGameInstance<UACRoomGameInstance>(); Rooms && Rooms->IsLocalTest())
        {
            ChangeName(NewPlayer, FString::Printf(TEXT("Player %d"), NewPlayer->PlayerState->GetPlayerId()), false);
        }
        UE_LOG(LogACRooms, Display, TEXT("Event=PostLogin Local=%d Players=%d"), NewPlayer->IsLocalController(), GetNumPlayers());
    }
}

void AACRoomGameMode::Logout(AController* Exiting)
{
    Super::Logout(Exiting);
    if (GetNetMode() == NM_ListenServer)
    {
        UE_LOG(LogACRooms, Display, TEXT("Event=Logout"));
    }
}
