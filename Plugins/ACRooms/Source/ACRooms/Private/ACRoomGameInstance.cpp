#include "ACRoomGameInstance.h"

#include "ACRoomRules.h"
#include "SACRoomPanel.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/NetDriver.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/ConfigCacheIni.h"
#include "NetDriverEOS.h"
#include "OnlineSubsystem.h"
#include "OnlineSubsystemNames.h"
#include "OnlineSubsystemUtils.h"

DEFINE_LOG_CATEGORY(LogACRooms);

using EPhase = EACRoomPhase;

void UACRoomGameInstance::Init()
{
    Super::Init();

    IOnlineSubsystem* OSS = Online::GetSubsystem(GetWorld());
#if !UE_BUILD_SHIPPING
    FString BindAddress;
    bLocalTest = FConfigCacheIni::GetCustomConfigString() == TEXT("ACRoomsLocal")
        && FParse::Value(FCommandLine::Get(), TEXT("MULTIHOME="), BindAddress)
        && BindAddress == TEXT("127.0.0.1");
#endif

    const FName Expected = bLocalTest ? NULL_SUBSYSTEM : EOS_SUBSYSTEM;
    if (!OSS || OSS->GetSubsystemName() != Expected)
    {
        UE_LOG(LogACRooms, Display, TEXT("Event=SetupRequired Expected=%s"), *Expected.ToString());
        SetPhase(EPhase::Setup, TEXT("제품 등록 후 Scripts/Set-ACRoomsEOS.ps1로 설정하세요.\n이 PC에서 먼저 시험하려면 Scripts/Preview-ACRooms.cmd를 실행하세요."));
        return;
    }

    Identity = OSS->GetIdentityInterface();
    Sessions = OSS->GetSessionInterface();
    if (!Identity || !Sessions)
    {
        SetPhase(EPhase::Setup, TEXT("온라인 서비스를 초기화하지 못했습니다. EOS 설정을 확인하세요."));
        return;
    }

    Identity->AddOnLoginCompleteDelegate_Handle(0, FOnLoginCompleteDelegate::CreateUObject(this, &ThisClass::OnLogin));
    Sessions->AddOnCreateSessionCompleteDelegate_Handle(FOnCreateSessionCompleteDelegate::CreateUObject(this, &ThisClass::OnCreated));
    Sessions->AddOnFindSessionsCompleteDelegate_Handle(FOnFindSessionsCompleteDelegate::CreateUObject(this, &ThisClass::OnFound));
    Sessions->AddOnJoinSessionCompleteDelegate_Handle(FOnJoinSessionCompleteDelegate::CreateUObject(this, &ThisClass::OnJoined));
    Sessions->AddOnDestroySessionCompleteDelegate_Handle(FOnDestroySessionCompleteDelegate::CreateUObject(this, &ThisClass::OnDestroyed));
    GEngine->OnNetworkFailure().AddUObject(this, &ThisClass::OnNetworkError);
    GEngine->OnTravelFailure().AddUObject(this, &ThisClass::OnTravelError);

    UE_LOG(LogACRooms, Display, TEXT("Event=Initialized Service=%s"), *OSS->GetSubsystemName().ToString());
    SetPhase(IsSignedIn() ? EPhase::Idle : EPhase::SignIn, IsSignedIn()
        ? TEXT("방을 만들거나 열려 있는 방을 검색하세요.") : TEXT("각자 다른 Epic 계정으로 로그인하세요."));
}

void UACRoomGameInstance::OnStart()
{
    Super::OnStart();
    if (UGameViewportClient* Viewport = GetGameViewportClient())
    {
        Panel = SNew(SACRoomPanel).Rooms(this);
        Viewport->AddViewportWidgetContent(Panel.ToSharedRef(), 100);
    }

    // 레벨 전환 중에도 유지되는 타이머로 접속 응답과 실제 PlayerState 수신을 구분
    TickHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &ThisClass::TickRooms), 0.2f);
}

void UACRoomGameInstance::Shutdown()
{
    FTSTicker::GetCoreTicker().RemoveTicker(TickHandle);
    if (GEngine)
    {
        GEngine->OnNetworkFailure().RemoveAll(this);
        GEngine->OnTravelFailure().RemoveAll(this);
    }
    if (Panel && GetGameViewportClient())
    {
        GetGameViewportClient()->RemoveViewportWidgetContent(Panel.ToSharedRef());
    }
    Panel.Reset();
    if (Identity)
    {
        Identity->ClearOnLoginCompleteDelegates(0, this);
    }
    if (Sessions)
    {
        Sessions->ClearOnCreateSessionCompleteDelegates(this);
        Sessions->ClearOnFindSessionsCompleteDelegates(this);
        Sessions->ClearOnJoinSessionCompleteDelegates(this);
        Sessions->ClearOnDestroySessionCompleteDelegates(this);
        if (Phase == EPhase::Searching)
        {
            Sessions->CancelFindSessions();
        }
        if (Phase != EPhase::Leaving && Phase != EPhase::Creating && Phase != EPhase::Joining && Phase != EPhase::Expired
            && Sessions->GetNamedSession(NAME_GameSession))
        {
            Sessions->DestroySession(NAME_GameSession);
        }
    }
    Search.Reset();
    Sessions.Reset();
    Identity.Reset();
    Super::Shutdown();
}

void UACRoomGameInstance::SetPhase(EPhase Next, FString Text, float Timeout)
{
    Phase = Next;
    Message = MoveTemp(Text);
    Deadline = Timeout > 0 ? FPlatformTime::Seconds() + Timeout : 0;
    RefreshPanel();
}

void UACRoomGameInstance::RefreshPanel()
{
    if (Panel)
    {
        Panel->Refresh();
    }
}

bool UACRoomGameInstance::IsSignedIn() const
{
    return Identity && Identity->GetLoginStatus(0) == ELoginStatus::LoggedIn
        && Identity->GetUniquePlayerId(0).IsValid();
}

void UACRoomGameInstance::SignIn()
{
    if (Phase != EPhase::SignIn)
    {
        return;
    }
    SetPhase(EPhase::SigningIn, TEXT("브라우저에서 Epic 로그인을 완료하세요."), 180);
    const FOnlineAccountCredentials Credentials(TEXT("accountportal"), TEXT(""), TEXT(""));
    if (!Identity->Login(0, Credentials) && Phase == EPhase::SigningIn)
    {
        SetPhase(EPhase::SignIn, TEXT("로그인 창을 열지 못했습니다. 다시 시도하세요."));
    }
}

void UACRoomGameInstance::OnLogin(int32 User, bool bSuccess, const FUniqueNetId&, const FString&)
{
    if (User != 0 || Phase != EPhase::SigningIn)
    {
        return;
    }
    if (!bSuccess || !IsSignedIn())
    {
        SetPhase(EPhase::SignIn, TEXT("로그인에 실패했습니다. Epic 계정과 테스트 권한을 확인하세요."));
        return;
    }

    if (ULocalPlayer* Player = GetFirstGamePlayer())
    {
        Player->SetCachedUniqueNetId(FUniqueNetIdRepl(Identity->GetUniquePlayerId(0)));
    }
    UE_LOG(LogACRooms, Display, TEXT("Event=LoginComplete"));
    SetPhase(EPhase::Idle, TEXT("로그인했습니다. 방을 만들거나 검색하세요."));
}

void UACRoomGameInstance::Host(FString Name)
{
    if (Phase != EPhase::Idle || !IsSignedIn())
    {
        return;
    }
    Name.TrimStartAndEndInline();
    if (!ACRooms::IsValidName(Name))
    {
        SetPhase(EPhase::Idle, TEXT("방 이름은 1~24자의 글자, 숫자, 공백, - 또는 _ 로 입력하세요."));
        return;
    }
    Rooms.Reset();
    Search.Reset();
    RoomName = MoveTemp(Name);
    bHost = true;

    // 실제 리슨 소켓이 준비된 뒤에만 방을 검색 결과에 공개
    SetPhase(EPhase::Opening, TEXT("리슨 서버를 여는 중입니다."), 30);
    UGameplayStatics::OpenLevel(this, ACRooms::Map, true, TEXT("listen"));
}

bool UACRoomGameInstance::UsingRoomDriver() const
{
    const UNetDriver* Driver = GetWorld() ? GetWorld()->GetNetDriver() : nullptr;
    const UNetDriverEOS* EOSDriver = Cast<UNetDriverEOS>(Driver);
    return bLocalTest ? Driver && !EOSDriver : EOSDriver && !EOSDriver->bIsPassthrough;
}

void UACRoomGameInstance::Publish()
{
    if (!UsingRoomDriver())
    {
        CloseRoom(TEXT("접속용 네트워크 드라이버를 열지 못했습니다."));
        return;
    }
    FOnlineSessionSettings Settings = ACRooms::MakeSettings(RoomName, bLocalTest);
    SetPhase(EPhase::Creating, TEXT("방을 등록하는 중입니다."), 45);
    if (!Sessions->CreateSession(0, NAME_GameSession, Settings) && Phase == EPhase::Creating)
    {
        CloseRoom(TEXT("방 생성 요청에 실패했습니다."));
    }
}

void UACRoomGameInstance::OnCreated(FName Session, bool bSuccess)
{
    if (Session == NAME_GameSession && Phase == EPhase::Expired && bHost)
    {
        CloseRoom(TEXT("방 생성 시간이 초과되었습니다. 다시 시도하세요."));
        return;
    }
    if (Session != NAME_GameSession || Phase != EPhase::Creating)
    {
        return;
    }
    const FNamedOnlineSession* Named = Sessions->GetNamedSession(Session);
    if (!bSuccess || !UsingRoomDriver() || !Named || !Named->OwningUserId.IsValid() || !Named->SessionInfo.IsValid()
        || !Named->SessionInfo->IsValid() || !ACRooms::IsValidId(Named->GetSessionIdStr()))
    {
        CloseRoom(TEXT("방을 등록하지 못했습니다. 잠시 후 다시 시도하세요."));
        return;
    }
    RoomId = Named->GetSessionIdStr();
    // 월드 생성 시점에는 세션이 없으므로 앞서 접속한 호스트도 등록
    if (APlayerController* PC = GetFirstLocalPlayerController(); PC && PC->PlayerState)
    {
        PC->PlayerState->RegisterPlayerWithSession(false);
    }
    UE_LOG(LogACRooms, Display, TEXT("Event=RoomCreated Driver=%s"), *GetWorld()->GetNetDriver()->GetClass()->GetName());
    SetPhase(EPhase::Connected, TEXT("방을 열었습니다. 팀원이 방 목록에서 참가할 수 있습니다."));
    UpdatePlayers();
}

bool UACRoomGameInstance::CanAcceptPlayer(const FString& Id) const
{
    return bHost && Phase == EPhase::Connected && !Id.IsEmpty() && Id == RoomId;
}

void UACRoomGameInstance::Find()
{
    if (Phase != EPhase::Idle || !IsSignedIn())
    {
        return;
    }
    Rooms.Reset();
    Search = ACRooms::MakeSearch(bLocalTest);
    SetPhase(EPhase::Searching, TEXT("참가할 방을 찾는 중입니다."), 25);
    if (!Sessions->FindSessions(0, Search.ToSharedRef()) && Phase == EPhase::Searching)
    {
        OnFound(false);
    }
}

void UACRoomGameInstance::OnFound(bool bSuccess)
{
    if (Phase != EPhase::Searching || !Search)
    {
        return;
    }
    if (!bSuccess)
    {
        Search.Reset();
        SetPhase(EPhase::Idle, TEXT("검색에 실패했습니다. 네트워크를 확인하고 다시 시도하세요."));
        return;
    }

    for (const FOnlineSessionSearchResult& Result : Search->SearchResults)
    {
        FString Title;
        if (Result.IsValid() && ACRooms::IsValidId(Result.GetSessionIdStr())
            && ACRooms::ReadRoom(Result.Session, bLocalTest, Title))
        {
            Rooms.Add({Result.GetSessionIdStr(), Title, ACRooms::Capacity - Result.Session.NumOpenPublicConnections});
        }
    }
    UE_LOG(LogACRooms, Display, TEXT("Event=SearchComplete Count=%d"), Rooms.Num());
    SetPhase(EPhase::Idle, Rooms.IsEmpty()
        ? TEXT("검색된 방이 없습니다. 방을 만든 뒤 다시 검색하세요.") : TEXT("참가할 방을 선택하세요."));
}

void UACRoomGameInstance::Join(const FString& Id)
{
    if (Phase != EPhase::Idle || !IsSignedIn() || !Search)
    {
        return;
    }
    const FACRoomEntry* Entry = Rooms.FindByPredicate([&Id](const FACRoomEntry& Row) { return Row.Id == Id; });
    const FOnlineSessionSearchResult* Result = Search->SearchResults.FindByPredicate(
        [&Id](const FOnlineSessionSearchResult& Candidate) { return Candidate.GetSessionIdStr() == Id; });
    if (!Entry || Entry->Occupied >= ACRooms::Capacity || !Result)
    {
        SetPhase(EPhase::Idle, TEXT("참가할 수 없는 방입니다. 목록을 새로고침하세요."));
        return;
    }

    RoomName = Entry->Title;
    RoomId = Entry->Id;
    bHost = false;
    SetPhase(EPhase::Joining, TEXT("방에 참가하는 중입니다."), 45);
    if (!Sessions->JoinSession(0, NAME_GameSession, *Result) && Phase == EPhase::Joining)
    {
        CloseRoom(TEXT("참가 요청에 실패했습니다. 목록을 다시 검색하세요."));
    }
}

void UACRoomGameInstance::OnJoined(FName Session, EOnJoinSessionCompleteResult::Type Result)
{
    if (Session == NAME_GameSession && Phase == EPhase::Expired && !bHost)
    {
        CloseRoom(TEXT("참가 시간이 초과되었습니다. 다시 검색하세요."));
        return;
    }
    if (Session != NAME_GameSession || Phase != EPhase::Joining)
    {
        return;
    }
    if (Result != EOnJoinSessionCompleteResult::Success)
    {
        CloseRoom(Result == EOnJoinSessionCompleteResult::SessionIsFull
            ? TEXT("방이 가득 찼습니다.") : TEXT("방에 참가하지 못했습니다. 다시 검색하세요."));
        return;
    }

    FString Address;
    APlayerController* PC = GetFirstLocalPlayerController();
    const FNamedOnlineSession* Named = Sessions->GetNamedSession(Session);
    if (!PC || !Named || !Named->OwningUserId.IsValid() || Named->GetSessionIdStr() != RoomId || !ACRooms::IsValidId(RoomId) ||
        !Sessions->GetResolvedConnectString(Session, Address) || !ACRooms::IsAllowedAddress(Address, bLocalTest))
    {
        CloseRoom(TEXT("방장의 접속 주소를 확인할 수 없습니다."));
        return;
    }

    // EOS 로비 가입 이후 실제 게임 소켓 연결과 서버의 PlayerState 복제까지 확인
    SetPhase(EPhase::Connecting, TEXT("방장과 연결하는 중입니다."), 45);
    // 메뉴의 임시 PlayerState가 월드 정리 중 방금 가입한 세션에서 로컬 계정을 해제하지 않도록 분리
    if (PC->PlayerState && GetWorld()->GetNetMode() == NM_Standalone)
    {
        PC->PlayerState->SetUniqueId(FUniqueNetIdRepl());
    }
    UE_LOG(LogACRooms, Display, TEXT("Event=TravelToHost"));
    PC->ClientTravel(Address + TEXT("?ACRoom=") + RoomId, TRAVEL_Absolute);
}

void UACRoomGameInstance::UpdatePlayers()
{
    APlayerController* PC = GetFirstLocalPlayerController();
    const AGameStateBase* State = GetWorld()->GetGameState();
    const FNamedOnlineSession* Session = Sessions->GetNamedSession(NAME_GameSession);
    if (!PC || !PC->PlayerState || !State || !State->PlayerArray.Contains(PC->PlayerState)
        || !Session || !Session->OwningUserId.IsValid())
    {
        return;
    }

    TArray<FACRoomPlayer> Current;
    for (const APlayerState* Player : State->PlayerArray)
    {
        if (IsValid(Player) && !Player->IsOnlyASpectator() && Player->GetPlayerId() > 0)
        {
            const bool bOwner = Player->GetUniqueId() == *Session->OwningUserId;
            Current.Add({Player->GetPlayerId(), Player->GetPlayerName(), Player == PC->PlayerState, bOwner});
        }
    }
    // 늦게 입장하면 다른 참가자의 PlayerState가 방장보다 먼저 복제될 수 있음
    Current.Sort([](const FACRoomPlayer& A, const FACRoomPlayer& B)
    {
        return A.bHost != B.bHost ? A.bHost : A.PlayerId < B.PlayerId;
    });

    if (Phase == EPhase::Connecting)
    {
        if (Current.Num() < 2 || !Current[0].bHost || Current[0].bLocal ||
            !Current.ContainsByPredicate([](const FACRoomPlayer& Player) { return Player.bLocal; }))
        {
            return;
        }
        if (!UsingRoomDriver())
        {
            CloseRoom(TEXT("올바른 연결 방식이 아닙니다. 다시 참가하세요."));
            return;
        }
        UE_LOG(LogACRooms, Display, TEXT("Event=ClientConnected Driver=%s"), *GetWorld()->GetNetDriver()->GetClass()->GetName());
        SetPhase(EPhase::Connected, TEXT("방장과 연결되었습니다."));
    }

    if (Current != Players)
    {
        Players = MoveTemp(Current);
        FString PlayerIds;
        for (const FACRoomPlayer& Player : Players)
        {
            PlayerIds += FString::Printf(TEXT("%s%d"), PlayerIds.IsEmpty() ? TEXT("") : TEXT(","), Player.PlayerId);
        }
        UE_LOG(LogACRooms, Display, TEXT("Event=Roster Role=%s Count=%d Ids=%s"), bHost ? TEXT("Host") : TEXT("Client"), Players.Num(), *PlayerIds);
        RefreshPanel();
    }
}

void UACRoomGameInstance::Leave()
{
    if (Phase == EPhase::Connected || Phase == EPhase::Connecting)
    {
        CloseRoom(bHost ? TEXT("방을 닫았습니다.") : TEXT("방에서 나왔습니다."));
    }
}

void UACRoomGameInstance::CloseRoom(FString Reason)
{
    if (Phase == EPhase::Leaving || Phase == EPhase::Returning)
    {
        return;
    }
    ReturnMessage = MoveTemp(Reason);
    SetPhase(EPhase::Leaving, TEXT("연결을 정리하고 있습니다."), 20);
    if (!Sessions || !Sessions->GetNamedSession(NAME_GameSession))
    {
        ReturnToMenu();
    }
    else if (!Sessions->DestroySession(NAME_GameSession) && Phase == EPhase::Leaving)
    {
        OnDestroyed(NAME_GameSession, false);
    }
}

void UACRoomGameInstance::OnDestroyed(FName Session, bool bSuccess)
{
    if (Session != NAME_GameSession || Phase != EPhase::Leaving)
    {
        return;
    }
    if (!bSuccess)
    {
        ReturnMessage = TEXT("방 종료를 확인하지 못했습니다. 잠시 후 다시 검색하세요.");
    }
    ReturnToMenu();
}

void UACRoomGameInstance::ReturnToMenu()
{
    Rooms.Reset();
    Search.Reset();
    Players.Reset();
    RoomId.Reset();
    RoomName.Reset();
    bHost = false;

    // 진행 중인 ClientTravel도 취소할 수 있도록 절대 경로로 독립 월드 복귀
    SetPhase(EPhase::Returning, TEXT("방 목록으로 돌아가는 중입니다."), 30);
    UGameplayStatics::OpenLevel(this, ACRooms::Map, true);
}

void UACRoomGameInstance::FinishReturn()
{
    if (Sessions->GetNamedSession(NAME_GameSession))
    {
        // 비동기 파괴가 확인되지 않은 세션의 이름을 재사용하지 않음
        SetPhase(EPhase::Restart, TEXT("이전 방을 정리하지 못했습니다. 접속 테스트를 다시 실행하세요."));
        return;
    }
    UE_LOG(LogACRooms, Display, TEXT("Event=ReturnedToMenu"));
    SetPhase(IsSignedIn() ? EPhase::Idle : EPhase::SignIn, MoveTemp(ReturnMessage));
}

void UACRoomGameInstance::OnNetworkError(UWorld* World, UNetDriver* Driver, ENetworkFailure::Type Type, const FString& Detail)
{
    if ((World && World != GetWorld()) || (Driver && Driver->NetDriverName != NAME_GameNetDriver &&
        Driver->NetDriverName != NAME_PendingNetDriver))
    {
        return;
    }
    // 개별 참가자의 연결 종료로 방 전체가 닫히는 상황 방지
    if (bHost && (Type == ENetworkFailure::ConnectionLost || Type == ENetworkFailure::ConnectionTimeout ||
        Type == ENetworkFailure::NetGuidMismatch || Type == ENetworkFailure::NetChecksumMismatch))
    {
        return;
    }
    if (Phase == EPhase::Connected || Phase == EPhase::Connecting || Phase == EPhase::Opening)
    {
        UE_LOG(LogACRooms, Display, TEXT("Event=NetworkFailure Type=%d"), static_cast<int32>(Type));
        if (Detail == TEXT("Server full."))
        {
            UE_LOG(LogACRooms, Display, TEXT("Event=RoomFull"));
            CloseRoom(TEXT("방이 가득 찼습니다. 빈자리가 생기면 다시 검색하세요."));
        }
        else if (Detail == TEXT("AC_ROOM_CLOSED") || Detail == TEXT("Host closed the connection."))
        {
            CloseRoom(TEXT("방이 닫혔습니다. 다른 방을 검색하거나 새 방을 만드세요."));
        }
        else
        {
            CloseRoom(TEXT("방과의 연결이 끊어졌습니다. 방을 다시 검색하세요."));
        }
    }
}

void UACRoomGameInstance::OnTravelError(UWorld* World, ETravelFailure::Type, const FString&)
{
    if ((!World || World == GetWorld()) && (Phase == EPhase::Opening || Phase == EPhase::Connecting))
    {
        CloseRoom(TEXT("접속용 맵을 열지 못했습니다."));
    }
}

bool UACRoomGameInstance::TickRooms(float)
{
    UWorld* World = GetWorld();
    if (!World)
    {
        return true;
    }
    APlayerController* PC = GetFirstLocalPlayerController();
    if (PC && PC != InputOwner.Get() && Panel)
    {
        InputOwner = PC;
        PC->SetShowMouseCursor(true);
        PC->SetInputMode(FInputModeUIOnly().SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock));
    }

    const ENetMode Mode = World->GetNetMode();
    if (Deadline > 0 && FPlatformTime::Seconds() >= Deadline)
    {
        UE_LOG(LogACRooms, Warning, TEXT("Event=Timeout Phase=%d"), static_cast<int32>(Phase));
        if (Phase == EPhase::Searching)
        {
            Sessions->CancelFindSessions();
            Search.Reset();
            SetPhase(EPhase::Idle, TEXT("검색 시간이 초과되었습니다. 다시 검색하세요."));
        }
        else if (Phase == EPhase::Leaving)
        {
            ReturnToMenu();
        }
        else if (Phase == EPhase::Connecting || Phase == EPhase::Opening)
        {
            CloseRoom(TEXT("접속 시간이 초과되었습니다. 다시 시도하세요."));
        }
        else if (Phase == EPhase::Creating || Phase == EPhase::Joining)
        {
            // EOS에서 취소할 수 없는 요청은 응답이 도착하면 정리하고, 리슨 소켓부터 종료
            SetPhase(EPhase::Expired, TEXT("응답이 지연되어 연결을 중단했습니다. 잠시 기다리거나 다시 실행하세요."));
            if (bHost)
            {
                UGameplayStatics::OpenLevel(this, ACRooms::Map, true);
            }
        }
        else if (Phase == EPhase::SigningIn)
        {
            SetPhase(EPhase::SigningIn, TEXT("브라우저에서 로그인을 마치거나 접속 테스트를 다시 실행하세요."));
        }
        else
        {
            SetPhase(EPhase::Restart, TEXT("메뉴로 돌아가지 못했습니다. 접속 테스트를 다시 실행하세요."));
        }
        return true;
    }

    if (Phase == EPhase::Opening && Mode == NM_ListenServer && PC && PC->PlayerState)
    {
        Publish();
    }
    else if (Phase == EPhase::Returning && Mode == NM_Standalone && PC && World->HasBegunPlay())
    {
        FinishReturn();
    }
    else if (Phase == EPhase::Connected || (Phase == EPhase::Connecting && Mode == NM_Client))
    {
        if (Mode == NM_Standalone || !IsSignedIn() || !Sessions->GetNamedSession(NAME_GameSession))
        {
            CloseRoom(TEXT("접속이 종료되었습니다."));
        }
        else
        {
            UpdatePlayers();
        }
    }
    else if (Phase == EPhase::Idle && !IsSignedIn())
    {
        Rooms.Reset();
        Search.Reset();
        SetPhase(EPhase::SignIn, TEXT("로그인이 만료되었습니다. 다시 로그인하세요."));
    }
    return true;
}
