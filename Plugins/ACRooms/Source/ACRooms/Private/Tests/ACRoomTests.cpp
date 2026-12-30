#include "ACRoomGameInstance.h"
#include "ACRoomRules.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/ConfigCacheIni.h"
#include "NetDriverEOS.h"
#include "Online/OnlineSessionNames.h"

#if !UE_BUILD_SHIPPING
namespace
{
    // 로컬 다중 프로세스 검사에서 UI 버튼과 동일한 진입점 호출
    FAutoConsoleCommandWithWorldAndArgs RoomTestCommand(
        TEXT("ac.Room.Local"), TEXT("Loopback test: Host <title> | Find | Join <title> | Leave"),
        FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
        {
            UACRoomGameInstance* Rooms = World ? World->GetGameInstance<UACRoomGameInstance>() : nullptr;
            if (!Rooms || !Rooms->IsLocalTest() || Args.IsEmpty())
            {
                return;
            }
            if (Args[0] == TEXT("Host") && Args.Num() == 2)
            {
                Rooms->Host(Args[1]);
            }
            else if (Args[0] == TEXT("Find"))
            {
                Rooms->Find();
            }
            else if (Args[0] == TEXT("Join") && Args.Num() == 2)
            {
                for (const FACRoomEntry& Entry : Rooms->GetRooms())
                {
                    if (Entry.Title == Args[1])
                    {
                        Rooms->Join(Entry.Id);
                        return;
                    }
                }
                UE_LOG(LogACRooms, Display, TEXT("Event=TestRoomNotFound"));
            }
            else if (Args[0] == TEXT("Leave"))
            {
                Rooms->Leave();
            }
        }));
}
#endif

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FACRoomProfileTest, "AshenCrown.Rooms.EOSProfile",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FACRoomProfileTest::RunTest(const FString&)
{
    if (FConfigCacheIni::GetCustomConfigString() != TEXT("ACRooms"))
    {
        AddInfo(TEXT("Run with -CustomConfig=ACRooms to check the merged EOS configuration."));
        return true;
    }
    const FString DriverPath = UNetDriverEOS::StaticClass()->GetPathName();
    int32 Drivers = 0;
    for (const FNetDriverDefinition& Definition : GEngine->NetDriverDefinitions)
    {
        if (Definition.DefName == NAME_GameNetDriver)
        {
            ++Drivers;
            TestEqual(TEXT("EOS game driver"), Definition.DriverClassName.ToString(), DriverPath);
            TestEqual(TEXT("No IP fallback"), Definition.DriverClassNameFallback.ToString(), DriverPath);
        }
    }
    TestEqual(TEXT("Single game driver"), Drivers, 1);
    FString Connection;
    GConfig->GetString(*DriverPath, TEXT("NetConnectionClassName"), Connection, GEngineIni);
    TestEqual(TEXT("EOS connection class"), Connection, FString(TEXT("/Script/SocketSubsystemEOS.NetConnectionEOS")));
    TestNotNull(TEXT("Connection class loaded"), FindObject<UClass>(nullptr, *Connection));
    const TCHAR* Section = TEXT("/Script/OnlineSubsystemEOS.EOSSettings");
    bool bEAS = false;
    bool bConnect = false;
    GConfig->GetBool(Section, TEXT("bUseEAS"), bEAS, GEngineIni);
    GConfig->GetBool(Section, TEXT("bUseEOSConnect"), bConnect, GEngineIni);
    TestTrue(TEXT("Epic login and EOS Connect"), bEAS && bConnect);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FACRoomSettingsTest, "AshenCrown.Rooms.LobbySettings",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FACRoomSettingsTest::RunTest(const FString&)
{
    const FString Title(TEXT("원정대 01"));
    FOnlineSession Room;
    Room.SessionSettings = ACRooms::MakeSettings(Title, false);
    Room.NumOpenPublicConnections = 3;
    const auto& Settings = Room.SessionSettings;
    TestTrue(TEXT("Internet lobby"), Settings.bUseLobbiesIfAvailable && !Settings.bIsLANMatch && !Settings.bIsDedicated);
    TestTrue(TEXT("Advertised, joinable"), Settings.bShouldAdvertise && Settings.bAllowJoinInProgress);
    TestEqual(TEXT("Host included"), Settings.NumPublicConnections, 4);
    bool bMigration = true;
    TestTrue(TEXT("No lobby host migration"), Settings.Get(SETTING_HOST_MIGRATION, bMigration) && !bMigration);
    bool bLobbies = false;
    TestTrue(TEXT("Lobby discovery"), ACRooms::MakeSearch(false)->QuerySettings.Get(SEARCH_LOBBIES, bLobbies) && bLobbies);
    FString Name;
    TestTrue(TEXT("Reads compatible listing"), ACRooms::ReadRoom(Room, false, Name) && Name == Title);
    TestFalse(TEXT("Isolated from local tests"), ACRooms::ReadRoom(Room, true, Name));
    Room.NumOpenPublicConnections = 5;
    TestFalse(TEXT("Reject invalid counts"), ACRooms::ReadRoom(Room, false, Name));
    Room.NumOpenPublicConnections = 0;
    TestTrue(TEXT("Full room remains distinguishable"), ACRooms::ReadRoom(Room, false, Name));
    Room.SessionSettings.Settings.Empty();
    TestFalse(TEXT("Reject unrelated lobby"), ACRooms::ReadRoom(Room, false, Name));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FACRoomTravelTest, "AshenCrown.Rooms.Travel",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FACRoomTravelTest::RunTest(const FString&)
{
    const FString Address(TEXT("[EOS:0002abcdef0123456789abcdef012345]"));
    TestTrue(TEXT("UE 5.9 EOS resolved address"), ACRooms::IsAllowedAddress(Address, false));
    TestFalse(TEXT("Reject plain IP in EOS mode"), ACRooms::IsAllowedAddress(TEXT("127.0.0.1:7777"), false));
    TestFalse(TEXT("Local mode never uses EOS"), ACRooms::IsAllowedAddress(Address, true));
    TestTrue(TEXT("Loopback only in local mode"), ACRooms::IsAllowedAddress(TEXT("127.0.0.1:17771"), true));
    TestFalse(TEXT("Local mode rejects other interfaces"), ACRooms::IsAllowedAddress(TEXT("192.0.2.1:7777"), true));
    TestFalse(TEXT("Reject a local map override"), ACRooms::IsAllowedAddress(TEXT("127.0.0.1:7777/OtherMap"), true));
    TestFalse(TEXT("Unexpected travel options"), ACRooms::IsAllowedAddress(Address + TEXT("?listen"), false));
    TestFalse(TEXT("Invalid session ID"), ACRooms::IsValidId(TEXT("x?game=modified")));
    TestTrue(TEXT("Korean room title"), ACRooms::IsValidName(TEXT("테스트 방-01")));
    TestFalse(TEXT("Empty name"), ACRooms::IsValidName(TEXT("   ")));
    TestFalse(TEXT("Multiline name"), ACRooms::IsValidName(TEXT("a\nb")));
    TestFalse(TEXT("Excessively long name"), ACRooms::IsValidName(FString::ChrN(25, 'a')));
    return true;
}
#endif
