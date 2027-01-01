#include "Player/ACPlayerController.h"

#include "AbilitySystem/ACAbilitySystemComponent.h"
#include "AbilitySystem/Tags/ACGameplayTags.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "EnhancedPlayerInput.h"
#include "Engine/LocalPlayer.h"
#include "InputAction.h"
#include "InputActionValue.h"
#include "InputCoreTypes.h"
#include "InputMappingContext.h"
#include "Player/ACPlayerCharacter.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

DEFINE_LOG_CATEGORY_STATIC(LogACPlayerController, Log, All);


// 로컬 플레이어의 입력 매핑 및 어빌리티 입력 초기화
void AACPlayerController::SetupInputComponent()
{
    Super::SetupInputComponent();

    ULocalPlayer* LocalPlayer = GetLocalPlayer();

    // 리슨 서버에서 원격 플레이어의 입력 시스템 초기화 제외
    if (!LocalPlayer)
    {
        return;
    }

    UEnhancedInputComponent* Input =
        Cast<UEnhancedInputComponent>(InputComponent);

    UEnhancedInputLocalPlayerSubsystem* Subsystem =
        LocalPlayer->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>();

    // 프로젝트의 Enhanced Input 설정 검사
    if (!Input || !Subsystem || !Subsystem->GetPlayerInput())
    {
        UE_LOG(
            LogACPlayerController,
            Error,
            TEXT("%s requires Enhanced Input."),
            *GetName()
        );

        return;
    }

    // 플레이어 공통 매핑 컨텍스트 설정 검사
    if (!IsValid(PlayerMappingContext))
    {
        UE_LOG(
            LogACPlayerController,
            Error,
            TEXT("PlayerMappingContext is missing: %s"),
            *GetName()
        );

        return;
    }

    // 기존 UI 및 다른 시스템의 입력 매핑 유지
    if (!Subsystem->HasMappingContext(PlayerMappingContext))
    {
        Subsystem->AddMappingContext(PlayerMappingContext, 0);

        RegisteredInputSubsystem = Subsystem;
    }

    // 동일 InputComponent에 대한 중복 연결 방지
    if (BoundInputComponent.Get() == Input)
    {
        return;
    }

    BindAbilityInputs(Input);

    BoundInputComponent = Input;
}


const UInputAction* AACPlayerController::GetOrCreateDefaultWalkAction()
{
    ULocalPlayer* LocalPlayer = GetLocalPlayer();
    auto* Subsystem = LocalPlayer ? LocalPlayer->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>() : nullptr;
    if (!Subsystem)
    {
        return nullptr;
    }

    // 양쪽 Ctrl을 하나의 액션으로 묶어 마지막 키를 놓을 때 걷기 종료
    if (!DefaultWalkContext)
    {
        DefaultWalkAction = NewObject<UInputAction>(this, NAME_None, RF_Transient);
        DefaultWalkAction->ValueType = EInputActionValueType::Boolean;
        DefaultWalkContext = NewObject<UInputMappingContext>(this, NAME_None, RF_Transient);
        DefaultWalkContext->MapKey(DefaultWalkAction, EKeys::LeftControl);
        DefaultWalkContext->MapKey(DefaultWalkAction, EKeys::RightControl);
    }

    if (!Subsystem->HasMappingContext(DefaultWalkContext))
    {
        Subsystem->AddMappingContext(DefaultWalkContext, 0);
        WalkInputSubsystem = Subsystem;
    }

    return DefaultWalkAction.Get();
}


const UInputAction* AACPlayerController::GetLegacySprintAction() const
{
    const FACAbilityInputBinding* Binding = AbilityInputBindings.FindByPredicate(
        [](const FACAbilityInputBinding& Entry)
        {
            return Entry.InputTag == ACGameplayTags::Input_Sprint;
        }
    );

    return Binding ? Binding->InputAction.Get() : nullptr;
}


// 어빌리티 입력 액션과 Gameplay Tag 연결
void AACPlayerController::BindAbilityInputs(
    UEnhancedInputComponent* Input
)
{
    TRACE_CPUPROFILER_EVENT_SCOPE_STR("AC.Player.Input.BindAbilities");

    const FGameplayTag InputRoot =
        FGameplayTag::RequestGameplayTag(FName(TEXT("Input")), false);

    TSet<const UInputAction*> UsedActions;
    TSet<FGameplayTag> UsedTags;

    for (const FACAbilityInputBinding& Binding : AbilityInputBindings)
    {
        const UInputAction* Action = Binding.InputAction.Get();
        const FGameplayTag Tag = Binding.InputTag;

        // 이전 입력 설정이 남아 있어도 Shift는 캐릭터에서 한 번만 바인딩
        if (Tag == ACGameplayTags::Input_Sprint)
        {
            continue;
        }

        // 버튼 입력 및 Input 하위 태그만 연결
        if (!IsValid(Action) ||
            Action->ValueType != EInputActionValueType::Boolean ||
            !Tag.IsValid() ||
            Tag == InputRoot ||
            !Tag.MatchesTag(InputRoot))
        {
            UE_LOG(
                LogACPlayerController,
                Error,
                TEXT("Invalid ability input: Action=%s Tag=%s"),
                *GetNameSafe(Action),
                *Tag.ToString()
            );

            continue;
        }

        // 하나의 입력 액션과 태그에 대한 중복 연결 방지
        if (UsedActions.Contains(Action) || UsedTags.Contains(Tag))
        {
            UE_LOG(
                LogACPlayerController,
                Error,
                TEXT("Duplicate ability input: Action=%s Tag=%s"),
                *GetNameSafe(Action),
                *Tag.ToString()
            );

            continue;
        }

        UsedActions.Add(Action);
        UsedTags.Add(Tag);

        // 입력 시작 시 어빌리티 활성화 요청
        Input->BindAction(
            Action,
            ETriggerEvent::Started,
            this,
            &AACPlayerController::ForwardAbilityInput,
            Tag,
            true
        );

        // 정상적인 입력 종료 시 어빌리티에 해제 전달
        Input->BindAction(
            Action,
            ETriggerEvent::Completed,
            this,
            &AACPlayerController::ForwardAbilityInput,
            Tag,
            false
        );

        // 트리거 평가 취소 시 입력 상태가 남지 않도록 해제
        Input->BindAction(
            Action,
            ETriggerEvent::Canceled,
            this,
            &AACPlayerController::ForwardAbilityInput,
            Tag,
            false
        );
    }
}


// 현재 조종 중인 캐릭터의 ASC에 입력 전달
void AACPlayerController::ForwardAbilityInput(
    FGameplayTag InputTag,
    bool bPressed
)
{
    const AACPlayerCharacter* PlayerCharacter =
        GetPawn<AACPlayerCharacter>();

    // 빙의 해제 및 캐릭터 교체 중 입력 전달 방지
    if (!IsValid(PlayerCharacter) ||
        PlayerCharacter->GetController() != this)
    {
        return;
    }

    UACAbilitySystemComponent* ASC =
        PlayerCharacter->GetACAbilitySystemComponent();

    // PlayerState와 Avatar가 연결된 이후에만 입력 처리
    if (!IsValid(ASC))
    {
        return;
    }

    if (bPressed)
    {
        ASC->AbilityInputTagPressed(InputTag);
    }
    else
    {
        ASC->AbilityInputTagReleased(InputTag);
    }
}


// 컨트롤러 종료 시 등록한 입력 매핑 정리
void AACPlayerController::EndPlay(
    const EEndPlayReason::Type EndPlayReason
)
{
    // 이 컨트롤러에서 직접 만든 Ctrl 매핑만 별도로 해제
    if (UEnhancedInputLocalPlayerSubsystem* WalkSubsystem = WalkInputSubsystem.Get())
    {
        WalkSubsystem->RemoveMappingContext(DefaultWalkContext);
    }
    WalkInputSubsystem.Reset();

    UEnhancedInputLocalPlayerSubsystem* Subsystem =
        RegisteredInputSubsystem.Get();

    // 컨트롤러 교체 이후 새 플레이어 입력 매핑의 해제 방지
    if (Subsystem &&
        PlayerInput &&
        Subsystem->GetPlayerInput() == PlayerInput.Get() &&
        IsValid(PlayerMappingContext))
    {
        Subsystem->RemoveMappingContext(PlayerMappingContext);
    }

    RegisteredInputSubsystem.Reset();
    BoundInputComponent.Reset();

    Super::EndPlay(EndPlayReason);
}
