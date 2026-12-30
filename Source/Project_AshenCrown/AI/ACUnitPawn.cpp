#include "ACUnitPawn.h"

#include "ACUnitController.h"
#include "CollisionQueryParams.h"
#include "Engine/World.h"
#include "Components/CapsuleComponent.h"
#include "DrawDebugHelpers.h"
#include "GameFramework/FloatingPawnMovement.h"
#include "GameFramework/Controller.h"
#include "Kismet/GameplayStatics.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

// 공용 소스가 합쳐지기 전에도 개인 PIE 시험 허용
#if __has_include("Mass/Stats/ACMassStatTrait.h")
#include "Mass/Stats/ACMassStatTrait.h"
#endif

AACUnitPawn::AACUnitPawn()
{
    // 벽 충돌 판정을 위한 루트 캡슐 설정
    Capsule = CreateDefaultSubobject<UCapsuleComponent>(TEXT("Capsule"));
    SetRootComponent(Capsule);
    Capsule->InitCapsuleSize(42.0f, 96.0f);
    Capsule->SetCollisionProfileName(TEXT("Pawn"));
    Capsule->SetCanEverAffectNavigation(false);

    // 이동 범위를 수평면으로 제한
    PawnMovement = CreateDefaultSubobject<UFloatingPawnMovement>(TEXT("PawnMovement"));
    PawnMovement->SetUpdatedComponent(Capsule.Get());
    PawnMovement->SetPlaneConstraintNormal(FVector::UpVector);
    PawnMovement->SetPlaneConstraintEnabled(true);

    // 배치·스폰 시 AI 자동 제어 및 컨트롤러의 Yaw 회전 적용
    AIControllerClass = AACUnitController::StaticClass();
    AutoPossessAI = EAutoPossessAI::PlacedInWorldOrSpawned;
    bUseControllerRotationYaw = true;
    bReplicates = true;
    SetReplicateMovement(true);
    PrimaryActorTick.bCanEverTick = true;
}

UPawnMovementComponent* AACUnitPawn::GetMovementComponent() const
{
    return PawnMovement.Get();
}

FVector AACUnitPawn::GetNavAgentLocation() const
{
    // 캡슐 하단을 NavMesh 경로 탐색의 기준점으로 사용
    return Capsule ? GetActorLocation() - FVector::UpVector * Capsule->GetScaledCapsuleHalfHeight()
                   : GetActorLocation();
}

bool AACUnitPawn::LoadUnitStats()
{
    TRACE_CPUPROFILER_EVENT_SCOPE(AC_AI_LoadStats);

#if WITH_EDITOR
    // 두 칸 모두 비어 있는 PIE만 예제 값 허용
    if (GetWorld()->WorldType == EWorldType::PIE &&
        !StatRow.DataTable && StatRow.RowName.IsNone())
    {
        UE_LOG(LogTemp, Display, TEXT("[AC Stats] %s Source=Preview"), *GetActorNameOrLabel());
        return true;
    }
#endif

#if __has_include("Mass/Stats/ACMassStatTrait.h")
    // 구조체와 행 이름을 검사한 뒤 공용 검증 규칙 재사용
    const UDataTable* Table = StatRow.DataTable;
    if (!Table || Table->GetRowStruct() != FACMassStatRow::StaticStruct())
    {
        return false;
    }
    const FACMassStatRow* Row = Table->FindRow<FACMassStatRow>(
        StatRow.RowName, TEXT("ACUnitPawn"), false);
    if (!Row || Row->GetInvalidField())
    {
        return false;
    }

    // 시작 시 한 번 복사하고 전투 중에는 테이블 재조회 생략
    MaxHealth = Row->MaxHealth;
    AttackPower = Row->AttackPower;
    Defense = Row->Defense;
    MoveSpeed = Row->MoveSpeed;
    AttackSpeed = Row->AttackSpeed;
    AttackRange = Row->AttackRange;
    StatCollisionRadius = Row->CollisionRadius;
    ExpReward = Row->ExpReward;
    UE_LOG(LogTemp, Display, TEXT("[AC Stats] %s Source=Table %s/%s"),
        *GetActorNameOrLabel(), *Table->GetName(), *StatRow.RowName.ToString());
    return true;
#else
    // 행이 지정된 상태에서 공용 소스 누락 시 초기화 거부
    return false;
#endif
}

void AACUnitPawn::PostInitializeComponents()
{
    // 부모 함수 안에서 자동 빙의가 시작되므로 먼저 초기화
    if (GetWorld() && GetWorld()->IsGameWorld() && HasAuthority() && GetNetMode() != NM_Client)
    {
        if (LoadUnitStats())
        {
            CurrentHealth = MaxHealth;
            UE_LOG(LogTemp, Display,
                TEXT("[AC Stats] %s HP=%.2f ATK=%.2f DEF=%.2f Speed=%.1f Rate=%.2f Range=%.1f Radius=%.1f XP=%d"),
                *GetActorNameOrLabel(), CurrentHealth, AttackPower, Defense, MoveSpeed,
                AttackSpeed, AttackRange, StatCollisionRadius, ExpReward);
        }
        else
        {
            // 잘못된 설정을 사망이나 처치로 집계하지 않음
            UE_LOG(LogTemp, Error, TEXT("[AC Stats] Invalid Stat Row on %s"), *GetActorNameOrLabel());
            bIsAlive = false;
            AutoPossessAI = EAutoPossessAI::Disabled;
            SetActorEnableCollision(false);
            SetActorHiddenInGame(true);
        }
    }
    Super::PostInitializeComponents();
}

void AACUnitPawn::BeginPlay()
{
    Super::BeginPlay();

    // 자식 BP의 최대 속도 적용 및 배치 높이에 이동 평면 고정
    PawnMovement->MaxSpeed = MoveSpeed;
    PawnMovement->SetPlaneConstraintOrigin(GetActorLocation());

    // 이번 경로 실험에서만 유닛끼리 막히는 현상 분리
    if (bUseFlowField)
    {
        Capsule->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
    }

#if ENABLE_DRAW_DEBUG
    SetActorTickEnabled(bShowDebugShape && GetNetMode() != NM_DedicatedServer);
#else
    SetActorTickEnabled(false);
#endif
}

bool AACUnitPawn::IsHostileTo(const APawn* Target) const
{
    // 유효하지 않은 대상과 자기 자신 제외
    if (!IsValid(Target) || Target == this)
    {
        return false;
    }

    // 플레이어가 조종하는 Pawn은 아군으로 취급
    if (Target->IsPlayerControlled())
    {
        return Faction == EACUnitFaction::Enemy;
    }

    const AACUnitPawn* Other = Cast<AACUnitPawn>(Target);
    return Other && Other->IsAlive() && Other->Faction != Faction;
}

void AACUnitPawn::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);

#if ENABLE_DRAW_DEBUG
    // 캡슐과 전방 화살표의 디버그 드로잉 요청 비용 측정
    TRACE_CPUPROFILER_EVENT_SCOPE(AC_AI_DebugDraw);

    const auto DrawMarker = [](const APawn& Unit, const UCapsuleComponent& Shape, const FColor& Color)
    {
        const FVector Center = Shape.GetComponentLocation();
        DrawDebugCapsule(Unit.GetWorld(), Center, Shape.GetScaledCapsuleHalfHeight(),
            Shape.GetScaledCapsuleRadius(), Shape.GetComponentQuat(), Color, false, -1.0f, 0, 2.0f);
        DrawDebugDirectionalArrow(Unit.GetWorld(), Center, Center + Unit.GetActorForwardVector() * 120.0f,
            30.0f, FColor::Yellow, false, -1.0f, 0, 3.0f);
    };

    // 살아 있는 유닛은 진영색, 사망한 유닛은 회색
    const FColor TeamColor = Faction == EACUnitFaction::Enemy ? FColor::Red : FColor::Blue;
    DrawMarker(*this, *Capsule.Get(), bIsAlive ? TeamColor : FColor(120, 120, 120));
    if (bMarkPlayer)
    {
        if (APawn* Player = UGameplayStatics::GetPlayerPawn(this, 0))
        {
            if (UCapsuleComponent* Shape = Player->FindComponentByClass<UCapsuleComponent>())
            {
                DrawMarker(*Player, *Shape, FColor::Green);
            }
        }
    }
#endif
}

bool AACUnitPawn::CanMeleeHit(const APawn* Target) const
{
    TRACE_CPUPROFILER_EVENT_SCOPE(AC_AI_MeleeCheck);

    // 평지에서 두 캡슐 중심 사이의 수평 거리 검사
    if (!HasAuthority() || !IsAlive() || !IsHostileTo(Target))
    {
        return false;
    }
    const FVector From = GetActorLocation();
    const FVector To = Target->GetActorLocation();
    if (FVector::DistSquared2D(From, To) > FMath::Square(AttackRange))
    {
        return false;
    }

    // 양쪽 캡슐을 제외하고 그 사이의 차단물 검사
    FCollisionQueryParams Params;
    Params.AddIgnoredActor(this);
    Params.AddIgnoredActor(Target);
    const bool bBlocked = GetWorld()->LineTraceTestByChannel(From, To, ECC_Pawn, Params);

#if ENABLE_DRAW_DEBUG
    // 노랑은 사거리, 빨강은 차단, 초록은 타격 가능
    if (bShowDebugShape && GetNetMode() != NM_DedicatedServer)
    {
        DrawDebugCircle(GetWorld(), From, AttackRange, 32, FColor::Yellow,
            false, 0.55f, 0, 1.0f, FVector::ForwardVector, FVector::RightVector, false);
        DrawDebugLine(GetWorld(), From, To, bBlocked ? FColor::Red : FColor::Green,
            false, 0.55f, 0, 4.0f);
    }
#endif
    return !bBlocked;
}

void AACUnitPawn::TakeTestHit()
{
    TRACE_CPUPROFILER_EVENT_SCOPE(AC_AI_TestHit);
    if (!HasAuthority() || !bIsAlive)
    {
        return;
    }

    // 두 번째 피격에서 사망
    --HitsLeft;
    UE_LOG(LogTemp, Display, TEXT("[AC Hit] %s left=%d"), *GetName(), HitsLeft);
    if (HitsLeft > 0)
    {
        return;
    }

    // 사망한 액터를 남긴 채 추적·이동·충돌만 중단
    bIsAlive = false;
    if (AController* OwnerController = GetController())
    {
        OwnerController->UnPossess();
    }
    ConsumeMovementInputVector();
    PawnMovement->StopMovementImmediately();
    SetActorEnableCollision(false);
}