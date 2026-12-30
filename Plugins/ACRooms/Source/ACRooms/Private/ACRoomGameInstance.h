#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Engine/GameInstance.h"
#include "Interfaces/OnlineIdentityInterface.h"
#include "Interfaces/OnlineSessionInterface.h"
#include "OnlineSessionSettings.h"
#include "ACRoomGameInstance.generated.h"

class SACRoomPanel;

DECLARE_LOG_CATEGORY_EXTERN(LogACRooms, Log, All);

enum class EACRoomPhase : uint8
{
    Setup, SignIn, SigningIn, Idle, Searching, Opening, Creating, Joining, Connecting, Connected, Leaving, Returning,
    Expired, Restart
};

struct FACRoomEntry
{
    FString Id;
    FString Title;
    int32 Occupied;
};

struct FACRoomPlayer
{
    int32 PlayerId;
    FString Name;
    bool bLocal;
    bool bHost;

    bool operator==(const FACRoomPlayer&) const = default;
};

// 전용 실행 프로필에만 생성. Entry 맵을 다시 열어도 세션과 비동기 요청 유지
UCLASS()
class UACRoomGameInstance final : public UGameInstance
{
    GENERATED_BODY()

public:
    virtual void Init() override;
    virtual void OnStart() override;
    virtual void Shutdown() override;

    void SignIn();
    void Host(FString Name);
    void Find();
    void Join(const FString& Id);
    void Leave();
    bool CanAcceptPlayer(const FString& Id) const;

    EACRoomPhase GetPhase() const { return Phase; }
    bool IsLocalTest() const { return bLocalTest; }
    const FString& GetMessage() const { return Message; }
    const FString& GetRoomName() const { return RoomName; }
    const TArray<FACRoomEntry>& GetRooms() const { return Rooms; }
    const TArray<FACRoomPlayer>& GetPlayers() const { return Players; }

private:
    bool TickRooms(float DeltaSeconds);
    void SetPhase(EACRoomPhase Next, FString Text, float Timeout = 0);
    void UpdatePlayers();
    void RefreshPanel();
    bool IsSignedIn() const;
    bool UsingRoomDriver() const;
    void Publish();
    void CloseRoom(FString Reason);
    void ReturnToMenu();
    void FinishReturn();

    void OnLogin(int32 User, bool bSuccess, const FUniqueNetId& Id, const FString& Error);
    void OnCreated(FName Session, bool bSuccess);
    void OnFound(bool bSuccess);
    void OnJoined(FName Session, EOnJoinSessionCompleteResult::Type Result);
    void OnDestroyed(FName Session, bool bSuccess);
    void OnNetworkError(UWorld* World, UNetDriver* Driver, ENetworkFailure::Type Type, const FString& Detail);
    void OnTravelError(UWorld* World, ETravelFailure::Type Type, const FString& Detail);

    IOnlineIdentityPtr Identity;
    IOnlineSessionPtr Sessions;
    TSharedPtr<FOnlineSessionSearch> Search;
    TArray<FACRoomEntry> Rooms;
    TArray<FACRoomPlayer> Players;
    TSharedPtr<SACRoomPanel> Panel;
    TWeakObjectPtr<APlayerController> InputOwner;
    FTSTicker::FDelegateHandle TickHandle;
    EACRoomPhase Phase = EACRoomPhase::Setup;
    FString RoomName;
    FString RoomId;
    FString Message;
    FString ReturnMessage;
    double Deadline = 0;
    bool bLocalTest = false;
    bool bHost = false;
};
