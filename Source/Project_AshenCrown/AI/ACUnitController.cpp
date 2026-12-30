#include "ACUnitController.h"

#include "ACUnitPawn.h"
#include "ACFlowField.h"
#include "GameFramework/PawnMovementComponent.h"
#include "BehaviorTree/BehaviorTree.h"
#include "BehaviorTree/BlackboardComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"


// BB_Unit과 동일한 블랙보드 키 이름
namespace ACUnitBlackboard
{
    const FName TargetActor(TEXT("TargetActor"));
    const FName AttackRange(TEXT("AttackRange"));
}

void AACUnitController::OnPossess(APawn* InPawn)
{
    Super::OnPossess(InPawn);

    // 서버에서만 타겟 탐색과 이동 처리
    if (!HasAuthority())
    {
        return;
    }

    AACUnitPawn* Unit = Cast<AACUnitPawn>(InPawn);
    bHasFlowPoint = false;
    if (!Unit)
    {
        return;
    }

    // 필드가 누락돼도 NavMesh 추적으로 넘어가지 않도록 먼저 분기
    if (Unit->UsesFlowField())
    {
        // 필드가 먼저 갱신되도록 실행 순서 지정
        SeenRevision = 0;
        if (IsValid(Unit->GetFlowField()))
        {
            AddTickPrerequisiteActor(Unit->GetFlowField());
        }
        
        GetWorldTimerManager().ClearTimer(TargetSearchTimerHandle);
        StopMovement();
        Unit->ConsumeMovementInputVector();
        if (UPawnMovementComponent* Move = Unit->GetMovementComponent())
        {
            Move->StopMovementImmediately();
        }
        if (!IsValid(Unit->GetFlowField()))
        {
            UE_LOG(LogTemp, Warning, TEXT("[AC Flow] Missing field on %s"), *GetNameSafe(Unit));
        }
        return;
    }

    if (!Unit->GetBehaviorTree())
    {
        UE_LOG(LogTemp, Warning, TEXT("Check ACUnitPawn and its Behavior Tree on %s"), *GetNameSafe(InPawn));
        return;
    }

    // 행동 트리에 지정된 블랙보드 초기화 후 트리 실행
    if (!RunBehaviorTree(Unit->GetBehaviorTree()))
    {
        UE_LOG(LogTemp, Warning, TEXT("Failed to run Behavior Tree on %s"), *GetNameSafe(Unit));
        return;
    }

    UBlackboardComponent* BlackboardComp = GetBlackboardComponent();
    if (!BlackboardComp)
    {
        UE_LOG(LogTemp, Warning, TEXT("Assign BB_Unit to the Behavior Tree"));
        return;
    }

    // 유닛별 정지 거리 저장 후 즉시 첫 타겟 탐색
    BlackboardComp->SetValueAsFloat(ACUnitBlackboard::AttackRange, Unit->GetAttackRange());
    UpdateTarget();

    // 늦게 생성된 플레이어도 찾기 위한 타겟 검사 타이머 등록
    GetWorldTimerManager().SetTimer(TargetSearchTimerHandle, this, &AACUnitController::UpdateTarget, TargetSearchInterval, true);
}

void AACUnitController::UpdateTarget()
{
    // 기존 타겟 확인부터 필요 시 재탐색까지의 전체 비용
    TRACE_CPUPROFILER_EVENT_SCOPE(AC_AI_UpdateTarget);

    AACUnitPawn* Unit = Cast<AACUnitPawn>(GetPawn());
    UBlackboardComponent* BlackboardComp = GetBlackboardComponent();
    if (!BlackboardComp)
    {
        return;
    }

    // 제어 중인 유닛이 사라지거나 사망하면 이동 중단 및 타겟 해제
    if (!IsValid(Unit) || !Unit->IsAlive())
    {
        StopMovement();
        BlackboardComp->ClearValue(ACUnitBlackboard::TargetActor);
        return;
    }

    APawn* CurrentTarget = Cast<APawn>(BlackboardComp->GetValueAsObject(ACUnitBlackboard::TargetActor));

    // 현재 타겟을 유지하며 시험 타격 중복 예약 방지
    if (Unit->IsHostileTo(CurrentTarget))
    {
        AACUnitPawn* Victim = Cast<AACUnitPawn>(CurrentTarget);
        if (Unit->CanMeleeHit(CurrentTarget) && Unit->IsTestMeleeEnabled() && Victim && !GetWorldTimerManager().IsTimerActive(HitTimer))
        {
            PendingVictim = Victim;
            GetWorldTimerManager().SetTimer(HitTimer, this, &AACUnitController::ResolveTestHit, 0.25f, false);
        }
        return;
    }

    // 기존 이동 중단 및 타겟 해제 후 새 후보 탐색
    StopMovement();
    BlackboardComp->ClearValue(ACUnitBlackboard::TargetActor);
    APawn* NewTarget = FindNearestTarget(Unit);

    if (NewTarget)
    {
        BlackboardComp->SetValueAsObject(ACUnitBlackboard::TargetActor, NewTarget);

        // 새 타겟 선택 시에만 확인용 로그 출력
        UE_LOG(LogTemp, Display, TEXT("[AC AI] %s -> %s"), *GetNameSafe(Unit), *GetNameSafe(NewTarget));
    }
}

APawn* AACUnitController::FindNearestTarget(const AACUnitPawn* Unit) const
{
    // 타겟 재선택 시 전체 Pawn 순회와 거리 비교 비용
    TRACE_CPUPROFILER_EVENT_SCOPE(AC_AI_FindNearestTarget);

    APawn* NearestTarget = nullptr;
    double NearestDistanceSquared = TNumericLimits<double>::Max();
    const FVector UnitLocation = Unit->GetActorLocation();

    // 소규모 테스트용 전체 Pawn 순회
    for (TActorIterator<APawn> It(GetWorld()); It; ++It)
    {
        APawn* Candidate = *It;
        if (!Unit->IsHostileTo(Candidate))
        {
            continue;
        }

        // 높이 차이를 제외한 XY 평면 거리의 제곱 비교
        const double DistanceSquared =
            FVector::DistSquared2D(UnitLocation, Candidate->GetActorLocation());
        if (DistanceSquared < NearestDistanceSquared)
        {
            NearestDistanceSquared = DistanceSquared;
            NearestTarget = Candidate;
        }
    }

    return NearestTarget;
}

void AACUnitController::OnUnPossess()
{
    // 제어를 잃은 유닛의 예약 타격 취소
    GetWorldTimerManager().ClearTimer(HitTimer);
    PendingVictim.Reset();
    
    // 이전 필드와의 실행 순서 연결 해제
    if (const AACUnitPawn* Unit = Cast<AACUnitPawn>(GetPawn()))
    {
        if (Unit->UsesFlowField() && IsValid(Unit->GetFlowField()))
        {
            RemoveTickPrerequisiteActor(Unit->GetFlowField());
        }
    }
    
    // 다음 유닛 제어 전에 기존 탐색 타이머와 이동 요청, 타겟 정리
    GetWorldTimerManager().ClearTimer(TargetSearchTimerHandle);
    StopMovement();
    if (UBlackboardComponent* BlackboardComp = GetBlackboardComponent())
    {
        BlackboardComp->ClearValue(ACUnitBlackboard::TargetActor);
    }

    Super::OnUnPossess();
}

void AACUnitController::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);

    AACUnitPawn* Unit = Cast<AACUnitPawn>(GetPawn());
    if (!HasAuthority() || !IsValid(Unit) || !Unit->UsesFlowField())
    {
        return;
    }

    // 필드 조회부터 유닛별 이동 입력까지의 비용
    TRACE_CPUPROFILER_EVENT_SCOPE(AC_Flow_Follow);
    UPawnMovementComponent* Move = Unit->GetMovementComponent();
    if (!Move || DeltaSeconds <= 0.0f)
    {
        return;
    }

    // 잘못된 경로에서 이전 입력과 관성 제거
    const auto Halt = [&]()
    {
        bHasFlowPoint = false;
        Unit->ConsumeMovementInputVector();
        Move->StopMovementImmediately();
    };

    AACFlowField* Field = Unit->GetFlowField();
    
    // 경로가 바뀌면 이전 경유점과 이동 관성 폐기
    if (IsValid(Field) && SeenRevision != Field->GetRevision())
    {
        Halt();
        SeenRevision = Field->GetRevision();
    }
    
    const FVector Feet = Unit->GetNavAgentLocation();
    FVector Direction, CellCenter;
    if (!Unit->IsAlive() || !IsValid(Field) || !Field->Sample(Feet, Direction, CellCenter))
    {
        Halt();
        return;
    }

    // 경유점 도착 허용 오차(cm)
    constexpr double Tolerance = 2.0;
    if (!bHasFlowPoint || FVector::DistSquared2D(Feet, FlowPoint) <= FMath::Square(Tolerance))
    {
        // 셀 경계에서 바로 꺾지 않고 중심에 도달한 뒤 방향 전환
        FlowPoint = CellCenter;
        if (FVector::DistSquared2D(Feet, CellCenter) <= FMath::Square(Tolerance))
        {
            if (Direction.IsNearlyZero())
            {
                Halt();
                return;
            }
            // 8방향 단위 벡터를 축별 한 칸 이동량(-1, 0, 1)으로 복원
            const FVector Step(FMath::RoundToInt(Direction.X),FMath::RoundToInt(Direction.Y), 0.0);
            FlowPoint = CellCenter + Step * static_cast<double>(AACFlowField::CellSize);
        }
        bHasFlowPoint = true;
    }

    // 회전할 때만 이전 방향의 관성 제거
    const FVector Delta = FlowPoint - Feet;
    const FVector Input = Delta.GetSafeNormal2D();
    if (FVector::DotProduct(Move->Velocity, Input) < 0.99 * Move->Velocity.Size2D())
    {
        Move->StopMovementImmediately();
    }

    // 경유점을 지나치지 않도록 현재 속도와 입력 크기를 함께 제한
    const double MaxSpeed = Move->GetMaxSpeed();
    if (MaxSpeed <= 0.0)
    {
        Halt();
        return;
    }
    const double Limit = FMath::Min(MaxSpeed, Delta.Size2D() / DeltaSeconds);
    Move->Velocity = Move->Velocity.GetClampedToMaxSize(Limit);
    const float Scale = static_cast<float>(Limit / MaxSpeed);
    SetControlRotation(Input.Rotation());
    Unit->FaceRotation(GetControlRotation(), DeltaSeconds);
    Unit->AddMovementInput(Input, Scale);
}

void AACUnitController::ResolveTestHit()
{
    TRACE_CPUPROFILER_EVENT_SCOPE(AC_AI_ResolveTestHit);

    // 예약 시점의 상대와 실제 타격 시점의 상대 대조
    AACUnitPawn* Unit = Cast<AACUnitPawn>(GetPawn());
    AACUnitPawn* Victim = PendingVictim.Get();
    PendingVictim.Reset();
    UBlackboardComponent* Board = GetBlackboardComponent();
    if (!HasAuthority() || !IsValid(Unit) || !Unit->IsTestMeleeEnabled()
        || !IsValid(Victim) || !Board
        || Board->GetValueAsObject(ACUnitBlackboard::TargetActor) != Victim)
    {
        return;
    }

    // 공격 준비 중 사망·이탈·벽 차단 시 타격 무효
    if (Unit->CanMeleeHit(Victim))
    {
        Victim->TakeTestHit();
        if (IsValid(Victim) && !Victim->IsAlive())
        {
            UpdateTarget();
        }
    }
}