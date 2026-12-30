#include "SACRoomPanel.h"

#include "ACRoomGameInstance.h"
#include "ACRoomRules.h"
#include "Brushes/SlateColorBrush.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SDPIScaler.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
    const FLinearColor Ink = FLinearColor::FromSRGBColor(FColor(16, 19, 25));
    const FLinearColor Surface = FLinearColor::FromSRGBColor(FColor(28, 33, 42));
    const FLinearColor Ivory = FLinearColor::FromSRGBColor(FColor(246, 239, 222));
    const FLinearColor Gold = FLinearColor::FromSRGBColor(FColor(236, 194, 125));
    const FLinearColor Muted = FLinearColor::FromSRGBColor(FColor(182, 190, 201));

    TSharedRef<STextBlock> Label(const FString& Text, int32 Size, FLinearColor Color, bool bBold = false)
    {
        return SNew(STextBlock)
            .Text(FText::FromString(Text))
            .OverflowPolicy(ETextOverflowPolicy::Ellipsis)
            .Font(FCoreStyle::GetDefaultFontStyle(bBold ? "Bold" : "Regular", Size))
            .ColorAndOpacity(Color);
    }

    TSharedRef<SButton> Action(const FString& Text, TFunction<void()> Fn, bool bPrimary = false)
    {
        static const FButtonStyle Primary = FButtonStyle()
            .SetNormal(FSlateColorBrush(Gold)).SetHovered(FSlateColorBrush(Ivory))
            .SetPressed(FSlateColorBrush(Gold * 0.8f));
        static const FButtonStyle Secondary = FButtonStyle()
            .SetNormal(FSlateColorBrush(FLinearColor(0.068f, 0.084f, 0.115f)))
            .SetHovered(FSlateColorBrush(FLinearColor(0.12f, 0.145f, 0.19f)))
            .SetPressed(FSlateColorBrush(Ink));
        return SNew(SButton)
            .ButtonStyle(bPrimary ? &Primary : &Secondary)
            .ContentPadding(FMargin(18, 10))
            .HAlign(HAlign_Center)
            .VAlign(VAlign_Center)
            .OnClicked_Lambda([Fn = MoveTemp(Fn)]() { Fn(); return FReply::Handled(); })
            [ Label(Text, 12, bPrimary ? Ink : Ivory, true) ];
    }

    TSharedRef<SBorder> SurfaceBox(TSharedRef<SWidget> Content, FLinearColor Color, FMargin Padding)
    {
        return SNew(SBorder)
            .BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
            .BorderBackgroundColor(Color)
            .Padding(Padding)
            [ Content ];
    }
}

void SACRoomPanel::Construct(const FArguments& Args)
{
    Rooms = Args._Rooms;
    DraftName = TEXT("원정대");
    ChildSlot
    [
        SNew(SBorder)
        .BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
        .BorderBackgroundColor(Ink)
        .Padding(24)
        .HAlign(HAlign_Center)
        .VAlign(VAlign_Center)
        [
            SNew(SDPIScaler).DPIScale(1.3f)
            [
                SNew(SBox).WidthOverride(680)
                [
                    SNew(SScrollBox)
                    + SScrollBox::Slot()
                    [
                        SNew(SVerticalBox)
                        + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 12)
                        [
                            SNew(SHorizontalBox)
                            + SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
                            [ Label(TEXT("A S H E N   C R O W N"), 14, Gold, true) ]
                            + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
                            [ Label(Rooms->IsLocalTest() ? TEXT("LOCAL TEST") : TEXT("EPIC ONLINE SERVICES"), 10, Muted) ]
                        ]
                        + SVerticalBox::Slot().AutoHeight()
                        [ SurfaceBox(SAssignNew(Body, SVerticalBox), Surface, FMargin(30, 24)) ]
                        + SVerticalBox::Slot().AutoHeight().Padding(0, 14, 0, 0)
                        [
                            SNew(SHorizontalBox)
                            + SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
                            [ Label(TEXT("연결 테스트   /   최대 4인"), 11, Muted) ]
                            + SHorizontalBox::Slot().AutoWidth()
                            [
                                Action(TEXT("종료"), [this]()
                                {
                                    if (Rooms.IsValid())
                                    {
                                        UKismetSystemLibrary::QuitGame(Rooms.Get(), nullptr, EQuitPreference::Quit, false);
                                    }
                                })
                            ]
                        ]
                    ]
                ]
            ]
        ]
    ];
    Refresh();
}

void SACRoomPanel::Refresh()
{
    if (!Rooms.IsValid())
    {
        return;
    }
    const EACRoomPhase Phase = Rooms->GetPhase();
    const bool bConnected = Phase == EACRoomPhase::Connected;
    const FString Title = bConnected ? Rooms->GetRoomName() :
        Phase == EACRoomPhase::Setup ? TEXT("EOS 설정 필요") :
        Phase == EACRoomPhase::Expired || Phase == EACRoomPhase::Restart ? TEXT("연결 중단") :
        Phase == EACRoomPhase::SignIn || Phase == EACRoomPhase::SigningIn ? TEXT("원정대 로그인") : TEXT("원정대 모집");

    Body->ClearChildren();
    Body->AddSlot().AutoHeight()[ Label(Title, 23, Ivory, true) ];
    Body->AddSlot().AutoHeight().Padding(0, 8, 0, 20)
    [ SNew(STextBlock).Text(FText::FromString(Rooms->GetMessage()))
        .Font(FCoreStyle::GetDefaultFontStyle("Regular", 12)).ColorAndOpacity(Muted).AutoWrapText(true) ];

    const TWeakObjectPtr<UACRoomGameInstance> Service = Rooms;
    if (Phase == EACRoomPhase::SignIn)
    {
        Body->AddSlot().AutoHeight()
        [ Action(TEXT("Epic 계정으로 로그인"), [Service]() { if (Service.IsValid()) Service->SignIn(); }, true) ];
    }
    else if (Phase == EACRoomPhase::Idle)
    {
        Body->AddSlot().AutoHeight()
        [
            SNew(SHorizontalBox)
            + SHorizontalBox::Slot().FillWidth(1).Padding(0, 0, 10, 0)
            [
                SNew(SEditableTextBox)
                .Text(FText::FromString(DraftName))
                .HintText(FText::FromString(TEXT("방 이름 입력")))
                .Font(FCoreStyle::GetDefaultFontStyle("Regular", 13))
                .Padding(FMargin(10, 8))
                .OnTextChanged_Lambda([this](const FText& Text) { DraftName = Text.ToString(); })
            ]
            + SHorizontalBox::Slot().AutoWidth()
            [ Action(TEXT("방 만들기"), [this]() { if (Rooms.IsValid()) Rooms->Host(DraftName); }, true) ]
        ];
        Body->AddSlot().AutoHeight().Padding(0, 24, 0, 4)
        [
            SNew(SHorizontalBox)
            + SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
            [ Label(TEXT("열린 방"), 14, Ivory, true) ]
            + SHorizontalBox::Slot().AutoWidth()
            [ Action(TEXT("방 검색"), [Service]() { if (Service.IsValid()) Service->Find(); }) ]
        ];
        for (const FACRoomEntry& Entry : Rooms->GetRooms())
        {
            auto Row = SNew(SHorizontalBox);
            Row->AddSlot().FillWidth(1).VAlign(VAlign_Center)
            [ Label(Entry.Title, 13, Ivory) ];
            Row->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(12, 0)
            [ Label(FString::Printf(TEXT("%d / %d"), Entry.Occupied, ACRooms::Capacity), 12, Muted) ];
            if (Entry.Occupied < ACRooms::Capacity)
            {
                Row->AddSlot().AutoWidth()
                [ Action(TEXT("참가"), [Service, Id = Entry.Id]() { if (Service.IsValid()) Service->Join(Id); }, true) ];
            }
            else
            {
                Row->AddSlot().AutoWidth().Padding(14, 8)[ Label(TEXT("정원 마감"), 12, Muted) ];
            }
            Body->AddSlot().AutoHeight().Padding(0, 8, 0, 0)[ SurfaceBox(Row, Ink, FMargin(14, 8)) ];
        }
    }
    else if (bConnected)
    {
        const TArray<FACRoomPlayer>& Players = Rooms->GetPlayers();
        Body->AddSlot().AutoHeight().Padding(0, 0, 0, 6)
        [ Label(FString::Printf(TEXT("접속 인원   %d / %d"), Players.Num(), ACRooms::Capacity), 12, Gold, true) ];
        for (int32 Index = 0; Index < ACRooms::Capacity; ++Index)
        {
            const bool bPresent = Players.IsValidIndex(Index);
            const bool bOwner = bPresent && Players[Index].bHost;
            const FString Role = bOwner ? TEXT("방장") : TEXT("참가자");
            const FString Name = bPresent ? Players[Index].Name + (Players[Index].bLocal ? TEXT("  (나)") : TEXT("")) : TEXT("빈 자리");
            auto Row = SNew(SHorizontalBox)
                + SHorizontalBox::Slot().FillWidth(1)[ Label(Name, 13, bPresent ? Ivory : Muted) ]
                + SHorizontalBox::Slot().AutoWidth()[ Label(bPresent ? Role : TEXT(""), 12, bOwner ? Gold : Muted) ];
            Body->AddSlot().AutoHeight().Padding(0, 4)[ SurfaceBox(Row, Ink, FMargin(14, 10)) ];
        }
    }

    if (bConnected || Phase == EACRoomPhase::Connecting)
    {
        const bool bHost = bConnected && Rooms->GetWorld()->GetNetMode() == NM_ListenServer;
        Body->AddSlot().AutoHeight().Padding(0, 16, 0, 0)
        [ Action(bHost ? TEXT("방 닫기") : bConnected ? TEXT("방 나가기") : TEXT("연결 취소"),
            [Service]() { if (Service.IsValid()) Service->Leave(); }) ];
    }
}
