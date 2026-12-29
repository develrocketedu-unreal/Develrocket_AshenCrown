#include "ACUnitController.h"

#include "ACUnitPawn.h"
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
    if (!Unit || !Unit->GetBehaviorTree())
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
    GetWorldTimerManager().SetTimer(TargetSearchTimerHandle, this,
        &AACUnitController::UpdateTarget, TargetSearchInterval, true);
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

    APawn* CurrentTarget = Cast<APawn>(
        BlackboardComp->GetValueAsObject(ACUnitBlackboard::TargetActor));

    // 더 가까운 상대가 나타나도 기존 타겟이 유효하면 유지
    if (Unit->IsHostileTo(CurrentTarget))
    {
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
        UE_LOG(LogTemp, Display, TEXT("[AC AI] %s -> %s"),
            *GetNameSafe(Unit), *GetNameSafe(NewTarget));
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
    // 다음 유닛 제어 전에 기존 탐색 타이머와 이동 요청, 타겟 정리
    GetWorldTimerManager().ClearTimer(TargetSearchTimerHandle);
    StopMovement();
    if (UBlackboardComponent* BlackboardComp = GetBlackboardComponent())
    {
        BlackboardComp->ClearValue(ACUnitBlackboard::TargetActor);
    }

    Super::OnUnPossess();
}