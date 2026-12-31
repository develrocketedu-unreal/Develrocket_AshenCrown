#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS

#include "Camera/CameraActor.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "InputKeyEventArgs.h"
#include "Mass/Movement/ACMassFlowMovement.h"
#include "Mass/Movement/ACMassObserver.h"
#include "Mass/Movement/ACMassSeparationProcessor.h"
#include "Mass/Stats/ACMassStatTrait.h"
#include "MassCommonFragments.h"
#include "MassEntityManager.h"
#include "MassEntityUtils.h"
#include "MassExecutionContext.h"
#include "Misc/CommandLine.h"
#include "Player/ACPlayerCharacter.h"

namespace AC::Mass::SeparationTest
{
	static void Input(APlayerController& PC, FKey Key, bool bPress)
	{
		PC.InputKey(FInputKeyEventArgs(nullptr, FInputDeviceId::CreateFromInternalId(0), Key, bPress ? IE_Pressed : IE_Released, FPlatformTime::Cycles64()));
	}

	struct FUnit
	{
		FVector2D Point;
		FVector2D Prior;
		double Radius;

		double Left() const { return FMath::Min(Point.X, Prior.X) - Radius; }
		double Right() const { return FMath::Max(Point.X, Prior.X) + Radius; }
	};

	struct FProbe
	{
		FDelegateHandle Handle;
		TMap<FMassEntityHandle,FVector2D> Previous;
		TArray<FUnit> Units;
		double Seconds = 0., LogAt = 0., MinGap = 1000., MinPlayerGap = 1.e9;
		double Travel = 0., InitialMean = 0., BestMean = 1.e9;
		double RestAcross = 0., RestBack = 0.;
		FVector LastPlayer = FVector::ZeroVector;
		FVector PausedPlayer = FVector::ZeroVector;
		FVector FirstEye = FVector::ZeroVector;
		FRotator FirstLook = FRotator::ZeroRotator;
		int32 Frames = 0, Overlaps = 0, Walls = 0, Errors = 0, MaxMoving = 0, Bodies = 0;
		int32 Across = 0, Back = 0, Orders = 0, Inputs = 0;
		bool bCamera = false, bPossess = false, bBodyHit = false;
		bool bChase = false, bReleaseReset = false, bEdge = false;
		int32 Inspect = 0, AutoStep = 0;

		// 이동 코드의 격자와 독립된 X축 정렬 검사. 두 프레임 사이 선분의 최근접 거리까지 포함
		void CheckPairs()
		{
			Units.Sort([](const FUnit& A, const FUnit& B) { return A.Left() < B.Left(); });
			for (int32 I = 0; I < Units.Num(); ++I)
			{
				const FUnit& A = Units[I];
				for (int32 J = I + 1; J < Units.Num(); ++J)
				{
					const FUnit& B = Units[J];
					if (B.Left() > A.Right() + MinGap) break;
					const FVector2D From = A.Prior - B.Prior;
					const FVector2D Delta = A.Point - B.Point - From;
					const double Sq = Delta.SizeSquared();
					const double T = Sq > 0. ? FMath::Clamp(-FVector2D::DotProduct(From, Delta) / Sq, 0., 1.) : 0.;
					const double Gap = (From + T * Delta).Size() - A.Radius - B.Radius;
					MinGap = FMath::Min(MinGap, FMath::Max(Gap, 0.));
					if (Gap < -.001) ++Overlaps;
				}
			}
		}

		void ExerciseInput(APlayerController& PC, UACMassObserverComponent& View, AACMassFlowGoal& Goal)
		{
			auto* Camera = View.GetCamera();
			auto Key = [&](FKey K, bool bPress) { Input(PC, K, bPress); };
			if (Frames == 1)
			{
				FirstEye = Camera->GetActorLocation();
				FirstLook = Camera->GetActorRotation();
				Key(EKeys::D, true);
				Key(EKeys::SpaceBar, true);
				Key(EKeys::C, true);
				PC.InputKey(FInputKeyEventArgs(nullptr, FInputDeviceId::CreateFromInternalId(0), EKeys::MouseX, 35.f, .02f, 1, FPlatformTime::Cycles64()));
			}
			if (Frames == 8)
			{
				const FVector Diff = Camera->GetActorLocation() - FirstEye;
				const double Yaw = Camera->GetActorRotation().Yaw - FirstLook.Yaw;
				bCamera = PC.GetViewTarget() == Camera && Diff.Z > 30. && Diff.Size2D() > 30. && FMath::Abs(Yaw) > .1;
				UE_LOG(LogTemp, Display, TEXT("SeparationInput Free=%d XY=%.1f Up=%.1f Yaw=%.2f"), bCamera, Diff.Size2D(), Diff.Z, Yaw);
				Key(EKeys::D, false);
				Key(EKeys::SpaceBar, false);
				if (!View.ShowsCollision()) ++Errors;
				Key(EKeys::C, false);
				Key(EKeys::R, true);
			}
			if (Frames == 10)
			{
				Key(EKeys::R, false);
				Key(EKeys::C, true);
				bCamera &= Camera->GetActorLocation().Equals(FirstEye, bChase ? 250. : .5);
			}
			if (Frames == 12)
			{
				Key(EKeys::C, false);
				if (View.ShowsCollision()) ++Errors;
			}
			if (bChase)
			{
				if (Frames == 14 || Frames == 25) Key(EKeys::F, true);
				if (Frames == 16 || Frames == 27) Key(EKeys::F, false);
				if (Frames == 18)
				{
					bPossess = !View.IsFreeView() && PC.GetViewTarget() == PC.GetPawn();
					Key(EKeys::W, true);
				}
				if (Frames == 24) Key(EKeys::W, false);
				if (Frames == 31) bPossess &= View.IsFreeView() && PC.GetViewTarget() == Camera;
				if (Seconds >= 25. && AutoStep == 0)
				{
					Key(EKeys::T, true);
					++AutoStep;
				}
				else if (Seconds >= 26. && AutoStep == 1)
				{
					Key(EKeys::T, false);
					if (View.IsAutoRunning()) ++Errors;
					PausedPlayer = PC.GetPawn()->GetActorLocation();
					++AutoStep;
				}
				else if (Seconds >= 28. && AutoStep == 2)
				{
					if (FVector::Dist2D(PausedPlayer, PC.GetPawn()->GetActorLocation()) > 1.) ++Errors;
					Key(EKeys::T, true);
					++AutoStep;
				}
				else if (Seconds >= 29. && AutoStep == 3)
				{
					Key(EKeys::T, false);
					if (!View.IsAutoRunning() || FVector::Dist2D(PausedPlayer, PC.GetPawn()->GetActorLocation()) < 50.) ++Errors;
					++AutoStep;
				}
				return;
			}

			// 실제 입력 경로로 벽, 하늘, 두 차례 방향 변경, 다시 반대편 이동
			if (bReleaseReset)
			{
				Key(EKeys::R, false);
				bReleaseReset = false;
			}
			static const double Times[] = { 1., 1.5, 2., 5., 65. };
			const FVector Points[] = {{0.,0.,0.}, {0.,0.,20000.}, {-850.,-3400.,0.},
				bEdge ? FVector(0.,1050.,0.) : FVector(600.,3700.,0.),
				bEdge ? FVector(13980.,5500.,0.) : FVector(800.,-3900.,0.)};
			// 집결 후 근접 관찰 및 유효한 명령이 있는 상태에서 벽을 다시 지정
			if (Seconds >= 56. && Inspect == 0)
			{
				const FVector LookAt = Points[3] + FVector(900.,-450.,0.);
				const FVector Eye = LookAt + FVector(-800.,0.,1200.);
				Camera->SetActorLocationAndRotation(Eye, (LookAt - Eye).Rotation());
				Key(EKeys::C, true);
				++Inspect;
			}
			else if (Inspect == 1)
			{
				Key(EKeys::C, false);
				++Inspect;
			}
			else if (Seconds >= 60. && Inspect == 2)
			{
				if (!View.ShowsCollision()) ++Errors;
				Key(EKeys::C, true);
				const FVector Eye(-1400.,-1100.,4400.);
				Camera->SetActorLocationAndRotation(Eye, (-Eye).Rotation());
				Key(EKeys::E, true);
				++Inspect;
			}
			else if (Seconds >= 60.3 && Inspect == 3)
			{
				Key(EKeys::C, false);
				Key(EKeys::E, false);
				if (Goal.GetOrder() != 2 || !Goal.GetDestination().Equals(Points[3], 2.)) ++Errors;
				Key(EKeys::R, true);
				bReleaseReset = true;
				++Inspect;
			}
			if (Inputs >= UE_ARRAY_COUNT(Times) || Seconds < Times[Inputs]) return;
			if (Seconds < Times[Inputs] + .16)
			{
				if (Orders == Inputs)
				{
					const FVector Eye(-1600., -1100., 7200.);
					if (bEdge && Inputs == 3) Camera->SetActorLocationAndRotation(FirstEye, FirstLook);
					else Camera->SetActorLocationAndRotation(Eye, (Points[Inputs] - Eye).Rotation());
					Key(EKeys::E, true);
					++Orders;
				}
				return;
			}
			Key(EKeys::E, false);
			const int32 Expected = FMath::Max(0, Inputs - 1);
			if (Goal.GetOrder() != Expected || (Expected && !Goal.GetDestination().Equals(Points[Inputs], 2.))) ++Errors;
			++Inputs;
			if (Inputs == 4 || Inputs == 5)
			{
				Key(EKeys::R, true);
				bReleaseReset = true;
			}
		}

		// 별도 클라이언트에서 실제 병사를 조준. 일반 트레이스는 몸에, E 명령은 발밑 바닥에 맞아야 한다.
		FVector RemotePoint = FVector::ZeroVector;
		bool SampleRemote(APlayerController& PC, UACMassObserverComponent& View, AACMassFlowGoal& Goal, float Dt)
		{
			if (!Frames && Goal.GetBodyCount() != 1000) return false;
			++Frames;
			Seconds += Dt;
			if (Frames == 1)
			{
				TInlineComponentArray<UCapsuleComponent*> Capsules(&Goal);
				const auto* Body = Capsules[0];
				RemotePoint = Body->GetComponentLocation() - FVector(0., 0., Body->GetScaledCapsuleHalfHeight());
				const FVector Eye = RemotePoint + FVector(-250., 0., 6000.);
				View.GetCamera()->SetActorLocationAndRotation(Eye, (RemotePoint - Eye).Rotation());
				FHitResult Hit;
				bBodyHit = PC.GetWorld()->LineTraceSingleByChannel(Hit, Eye, RemotePoint, ECC_Visibility) && Hit.GetComponent() == Body;
				Input(PC, EKeys::E, true);
			}
			if (Frames == 3) Input(PC, EKeys::E, false);
			if (Seconds < 1. || (!Goal.GetOrder() && Seconds < 5.)) return false;
			const bool bOk = bBodyHit && PC.GetViewTarget() == View.GetCamera() && Goal.GetOrder() == 1 &&
				Goal.GetDestination().Equals(RemotePoint, 2.) && Goal.GetBodyCount() == 1000;
			UE_LOG(LogTemp, Display, TEXT("SeparationRemote Bodies=%d Trace=%d Order=%d Point=%s Result=%s"),
				Goal.GetBodyCount(), bBodyHit, Goal.GetOrder(), *Goal.GetDestination().ToString(), bOk ? TEXT("PASS") : TEXT("FAIL"));
			return true;
		}

		bool Sample(UWorld& World, float Dt)
		{
			auto* PC = World.GetFirstPlayerController();
			auto* View = PC ? PC->FindComponentByClass<UACMassObserverComponent>() : nullptr;
			auto* Goal = View ? View->GetGoal() : nullptr;
			if (!Goal || !View->GetCamera() || !PC->GetPawn() || Dt <= 0.f) return false;
			if (World.IsNetMode(NM_Client)) return SampleRemote(*PC, *View, *Goal, Dt);

			FMassEntityManager& Manager = UE::Mass::Utils::GetEntityManagerChecked(World);
			FMassEntityQuery Query(Manager.AsShared());
			Query.AddRequirement<FTransformFragment>(EMassFragmentAccess::ReadOnly);
			Query.AddRequirement<FACMassSeparationFragment>(EMassFragmentAccess::ReadOnly);
			Query.AddConstSharedRequirement<FACMassStatParameters>();
			FMassExecutionContext Context(Manager);
			const FVector Player = PC->GetPawn()->GetActorLocation();
			const FVector Target = bChase ? Player : Goal->GetDestination();
			const double PlayerRadius = PC->GetCharacter() ? PC->GetCharacter()->GetCapsuleComponent()->GetScaledCapsuleRadius() : 0.;
			Units.Reset();
			int32 Moving = 0, Close = 0;
			double Mean = 0., MaxDistance = 0., Nearest = 1.e9;
			FVector2D Sum = FVector2D::ZeroVector;
			const FCollisionObjectQueryParams StaticGeometry(ECC_WorldStatic);
			Query.ForEachEntityChunk(Context, [&](FMassExecutionContext& Chunk)
			{
				const auto Positions = Chunk.GetFragmentView<FTransformFragment>();
				const auto& Stats = Chunk.GetConstSharedFragment<FACMassStatParameters>().Stats;
				const auto Shape = FCollisionShape::MakeCapsule(Stats.CollisionRadius, 96.f);
				for (auto It = Chunk.CreateEntityIterator(); It; ++It)
				{
					const FVector2D P(Positions[It].GetTransform().GetLocation());
					const auto Entity = Chunk.GetEntity(It);
					FVector2D& Last = Previous.FindOrAdd(Entity, P);
					const double Step = FVector2D::Distance(P, Last);
					if (P.ContainsNaN() || Step > Stats.MoveSpeed * Dt + .1) ++Errors;
					if (Step > .01) ++Moving;
					if (World.SweepTestByObjectType(FVector(Last, 97.), FVector(P, 97.), FQuat::Identity, StaticGeometry, Shape)) ++Walls;
					const double Distance = FVector2D::Distance(P, FVector2D(Target));
					if (bChase)
					{
						const FVector2D From = Last - FVector2D(Frames ? LastPlayer : Player);
						const FVector2D Delta = P - FVector2D(Player) - From;
						const double T = Delta.IsNearlyZero() ? 0. : FMath::Clamp(-FVector2D::DotProduct(From, Delta) / Delta.SizeSquared(), 0., 1.);
						MinPlayerGap = FMath::Min(MinPlayerGap, (From + T * Delta).Size() - Stats.CollisionRadius - PlayerRadius);
					}
					Mean += Distance;
					Sum += P;
					MaxDistance = FMath::Max(MaxDistance, Distance);
					Nearest = FMath::Min(Nearest, Distance);
					if (!Goal->GetFloor().ExpandBy(-Stats.CollisionRadius).IsInside(P)) ++Errors;
					if (Distance < (bEdge ? 3800. : 2450.)) ++Close;
					Units.Add(FUnit{P, Last, Stats.CollisionRadius});
					Last = P;
					if (!bBodyHit && Frames > 3)
					{
						FHitResult Hit;
						bBodyHit = World.LineTraceSingleByChannel(Hit, FVector(P, 400.), FVector(P, 4.), ECC_Visibility) &&
							Goal->FindBody(Hit.GetComponent()) == Entity;
					}
				}
			});
			if (Units.Num() != 1000)
			{
				if (Frames) ++Errors;
				return false;
			}
			++Frames;
			Seconds += Dt;
			Mean /= Units.Num();
			if (Frames == 1) InitialMean = Mean;
			else if (bChase) Travel += FVector::Dist2D(LastPlayer, Player);
			LastPlayer = Player;
			BestMean = FMath::Min(BestMean, Mean);
			MaxMoving = FMath::Max(MaxMoving, Moving);
			if (Goal->GetOrder() == 2)
			{
				Across = FMath::Max(Across, Close);
				RestAcross = Goal->IsGathered() && !Moving && Close == 1000 ? RestAcross + Dt : 0.;
			}
			else if (Goal->GetOrder() == 3)
			{
				Back = FMath::Max(Back, Close);
				RestBack = Goal->IsGathered() && !Moving && Close == 1000 ? RestBack + Dt : 0.;
			}
			CheckPairs();
			ExerciseInput(*PC, *View, *Goal);

			const bool bEnd = Seconds >= (bChase ? 48. : 130.);
			if (Seconds >= LogAt || bEnd)
			{
				TInlineComponentArray<UCapsuleComponent*> Capsules(Goal);
				TSet<FMassEntityHandle> Mapped;
				Bodies = 0;
				for (const auto* Body : Capsules)
				{
					if (!Body->IsQueryCollisionEnabled()) continue;
					const FMassEntityHandle Entity = Goal->FindBody(Body);
					Mapped.Add(Entity);
					const FVector2D* Point = Previous.Find(Entity);
					if (!Point || !Point->Equals(FVector2D(Body->GetComponentLocation()), .01) || Body->GetCollisionResponseToChannel(ECC_Pawn) != ECR_Block ||
						Body->GetCollisionResponseToChannel(ECC_Visibility) != ECR_Block || Body->GetCollisionObjectType() != ECC_Pawn ||
						!FMath::IsNearlyEqual(Body->GetScaledCapsuleRadius(), 40.f)) ++Errors;
					++Bodies;
				}
				if (Bodies != Units.Num() || Mapped.Num() != Units.Num()) ++Errors;
				UE_LOG(LogTemp, Display, TEXT("SeparationSample T=%.2f N=%d Moving=%d Order=%d Near=%d Mean=%.1f Max=%.1f Closest=%.1f Center=%.1f Gap=%.3f PlayerGap=%.1f Travel=%.0f Bad=%d Wall=%d"),
					Seconds, Units.Num(), Moving, Goal->GetOrder(), Close, Mean, MaxDistance, Nearest, (Sum / Units.Num() - FVector2D(Target)).Size(), MinGap, bChase ? MinPlayerGap : 0., Travel, Errors, Walls);
				LogAt = Seconds + 3.;
			}
			if (bEnd)
			{
				const bool bTargets = bChase ? (PC->GetPawn()->IsA<AACPlayerCharacter>() && bPossess && AutoStep == 4 && Travel > 4500. && BestMean < InitialMean * .65 && MinPlayerGap >= 0. && Close == 1000)
					: (Inputs == 5 && Inspect == 4 && Goal->GetOrder() == 3 && Across == 1000 && Back == 1000 && RestAcross > .5 && RestBack > .5);
				UE_LOG(LogTemp, Display, TEXT("SeparationRest Across=%.2f Back=%.2f Travel=%.1f"), RestAcross, RestBack, Travel);
				const bool bOk = bTargets && bCamera && !Errors && !Overlaps && !Walls &&
					MaxMoving == 1000 && Bodies == 1000 && bBodyHit && Previous.Num() == 1000;
				UE_LOG(LogTemp, Display, TEXT("SeparationResult Mode=%s Frames=%d Active=%d AllMoving=%d Bodies=%d Trace=%d Camera=%d PlayerMode=%d Orders=%d Across=%d Back=%d Gap=%.3f PlayerGap=%.1f Overlaps=%d Walls=%d Errors=%d Result=%s"),
					bChase ? TEXT("Chase") : TEXT("Command"), Frames, Previous.Num(), MaxMoving, Bodies, bBodyHit, bCamera, bPossess, Goal->GetOrder(), Across, Back, MinGap, bChase ? MinPlayerGap : 0., Overlaps, Walls, Errors, bOk ? TEXT("PASS") : TEXT("FAIL"));
			}
			return bEnd;
		}
	};

	static void Start(const FActorsInitializedParams& Params)
	{
		UWorld* World = Params.World;
		if (!World || !World->IsGameWorld()) return;
		const FString Map = World->GetMapName();
		if (Map != TEXT("MassEffect_Movement") && Map != TEXT("MassEffect_Separation")) return;
		auto Test = MakeShared<FProbe>();
		Test->bChase = Map == TEXT("MassEffect_Separation");
		Test->bEdge = FParse::Param(FCommandLine::Get(), TEXT("ACMassFloorEdgeTest"));
		Test->Handle = FWorldDelegates::OnWorldPostActorTick.AddLambda([Test, Target = TWeakObjectPtr<UWorld>(World)](UWorld* Current, ELevelTick, float Delta)
		{
			if (!Target.IsValid() || (Current == Target.Get() && Test->Sample(*Current, Delta)))
				FWorldDelegates::OnWorldPostActorTick.Remove(Test->Handle);
		});
	}

	struct FRegistration
	{
		FDelegateHandle Handle;
		FRegistration()
		{
			if (FCommandLine::IsInitialized() && FParse::Param(FCommandLine::Get(), TEXT("ACMassSeparationTest")))
				Handle = FWorldDelegates::OnWorldInitializedActors.AddStatic(&Start);
		}
		~FRegistration()
		{
			if (Handle.IsValid()) FWorldDelegates::OnWorldInitializedActors.Remove(Handle);
		}
	};
	static FRegistration Registration;
}
#endif
