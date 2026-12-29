#include "Character/ACCharacterBase.h"

#include "AbilitySystem/ACAbilitySystemComponent.h"
#include "Animation/AnimInstance.h"
#include "Character/Data/ACCharacterDefinition.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Player/ACPlayerState.h"

DEFINE_LOG_CATEGORY_STATIC(LogACCharacter, Log, All);


// 플레이어 전용 캐릭터 기본 설정
AACCharacterBase::AACCharacterBase(
    const FObjectInitializer& ObjectInitializer
)
    : Super(ObjectInitializer)
{
    AutoPossessAI = EAutoPossessAI::Disabled;
}


// 캐릭터 정의 데이터 기반 외형 초기화
void AACCharacterBase::PostInitializeComponents()
{
    Super::PostInitializeComponents();

    USkeletalMeshComponent* MeshComponent = GetMesh();

    if (!IsValid(CharacterDefinition) || !IsValid(MeshComponent))
    {
        return;
    }

    // 직업별 스켈레탈 메시 적용
    if (CharacterDefinition->CharacterMesh)
    {
        MeshComponent->SetSkeletalMesh(
            CharacterDefinition->CharacterMesh
        );
    }

    // 변경된 메시에 대응하는 애니메이션 블루프린트 적용
    if (CharacterDefinition->AnimInstanceClass)
    {
        MeshComponent->SetAnimInstanceClass(
            CharacterDefinition->AnimInstanceClass
        );
    }
}


// PlayerState가 소유한 GAS 조회
UAbilitySystemComponent* AACCharacterBase::GetAbilitySystemComponent() const
{
    return GetACAbilitySystemComponent();
}


UACAbilitySystemComponent* AACCharacterBase::GetACAbilitySystemComponent() const
{
    const AACPlayerState* PS = BoundPlayerState.Get();

    // PlayerState 교체 이후 이전 연결을 통한 접근 방지
    if (!PS || PS != GetPlayerState())
    {
        return nullptr;
    }

    UACAbilitySystemComponent* ASC =
        PS->GetACAbilitySystemComponent();

    // 캐릭터 교체 이후 현재 Avatar만 ASC 접근 허용
    return IsValid(ASC) && ASC->GetAvatarActor() == this
        ? ASC
        : nullptr;
}


const UACAttributeSet* AACCharacterBase::GetACAttributeSet() const
{
    return GetACAbilitySystemComponent()
        ? BoundPlayerState->GetACAttributeSet()
        : nullptr;
}


// PlayerState 변경에 따른 GAS 연결 및 초기화
void AACCharacterBase::OnPlayerStateChanged(
    APlayerState* NewPlayerState,
    APlayerState* OldPlayerState
)
{
    Super::OnPlayerStateChanged(NewPlayerState, OldPlayerState);

    // 새로운 PlayerState 연결 전 기존 Avatar 연결 해제
    if (BoundPlayerState.Get() != NewPlayerState)
    {
        UnbindAbilitySystem();
    }

    // 빙의 해제 또는 PlayerState 제거 시 초기화 제외
    if (!IsValid(NewPlayerState))
    {
        return;
    }

    AACPlayerState* PS = Cast<AACPlayerState>(NewPlayerState);

    // GameMode의 PlayerState 클래스 및 캐릭터 정의 데이터 설정 검사
    if (!PS || !IsValid(CharacterDefinition))
    {
        UE_LOG(
            LogACCharacter,
            Error,
            TEXT("%s requires AACPlayerState and CharacterDefinition. State=%s Definition=%s"),
            *GetName(),
            *GetNameSafe(NewPlayerState),
            *GetNameSafe(CharacterDefinition.Get())
        );

        return;
    }

    BoundPlayerState = PS;

    // 서버와 클라이언트에서 현재 캐릭터를 ASC의 Avatar로 연결
    if (!PS->BindAvatar(this))
    {
        UE_LOG(
            LogACCharacter,
            Error,
            TEXT("BindAvatar failed for %s"),
            *GetName()
        );

        UnbindAbilitySystem();

        return;
    }

    // 서버 최초 초기화 시 기본 능력치 적용 및 어빌리티 부여
    if (HasAuthority() &&
        !PS->InitializeCharacterData(CharacterDefinition))
    {
        UE_LOG(
            LogACCharacter,
            Error,
            TEXT("GAS initialization failed for %s"),
            *GetName()
        );

        // 초기화에 실패한 캐릭터의 GAS 접근 방지
        UnbindAbilitySystem();
    }
}


// 소유 클라이언트의 컨트롤러 연결 이후 ActorInfo 갱신
void AACCharacterBase::PawnClientRestart()
{
    Super::PawnClientRestart();

    if (UACAbilitySystemComponent* ASC = GetACAbilitySystemComponent())
    {
        ASC->RefreshAbilityActorInfo();
    }
}


// 기존 PlayerState와의 Avatar 연결 해제
void AACCharacterBase::UnbindAbilitySystem()
{
    AACPlayerState* PS = BoundPlayerState.Get();

    // 어빌리티 취소 콜백에서 기존 연결을 다시 참조하지 않도록 선제 해제
    BoundPlayerState.Reset();

    if (PS)
    {
        PS->UnbindAvatar(this);
    }
}


// 캐릭터 종료 시 남아 있는 GAS 연결 정리
void AACCharacterBase::EndPlay(
    const EEndPlayReason::Type EndPlayReason
)
{
    UnbindAbilitySystem();

    Super::EndPlay(EndPlayReason);
}