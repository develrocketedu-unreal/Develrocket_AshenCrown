#include "ACMassSeparationSolver.h"

#include "ProfilingDebugging/CpuProfilerTrace.h"

namespace AC::Mass::Separation
{
	void FSolver::GatherPairs(double CellSize, double Dt, double Margin)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(ACMass_SeparationGrid);
		Heads.Reset();
		Pairs.Reset();
		for (int32 I = 0; I < Bodies.Num(); ++I)
		{
			FBody& A = Bodies[I];
			const FIntPoint Key(FMath::FloorToInt32(A.Position.X / CellSize), FMath::FloorToInt32(A.Position.Y / CellSize));
			// 먼저 넣은 이웃만 검사하여 청크 경계에서도 한 쌍을 한 번만 처리
			for (int32 Y = -1; Y <= 1; ++Y)
			{
				for (int32 X = -1; X <= 1; ++X)
				{
					const int32* Head = Heads.Find(Key + FIntPoint(X, Y));
					for (int32 J = Head ? *Head : INDEX_NONE; J != INDEX_NONE; J = Bodies[J].Next)
					{
						const FBody& B = Bodies[J];
						const FVector2D Delta = A.Position - B.Position;
						const double Reach = A.Radius + B.Radius + Margin + Dt * (A.Speed + B.Speed);
						if (Delta.SizeSquared() > Reach * Reach) continue;

						const double Distance = Delta.Size();
						const FVector2D Normal = Distance > UE_SMALL_NUMBER ? Delta / Distance : FVector2D(1., 0.);
						Pairs.Add(FPair{ I, J, Normal, Distance - A.Radius - B.Radius });
					}
				}
			}
			int32& Head = Heads.FindOrAdd(Key, INDEX_NONE);
			A.Next = Head;
			Head = I;
		}
	}

	static FVector2D LimitStep(const FVector2D Step, const double Limit)
	{
		const double Sq = Step.SizeSquared();
		return Sq > Limit * Limit ? Step * (Limit / FMath::Sqrt(Sq)) : Step;
	}

	void FSolver::Solve(double Dt, double Fraction, const FGroundRoutes* Routes, double Margin)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(ACMass_SeparationSolve);
		for (FBody& Body : Bodies) Body.Step = LimitStep(Body.Intent * Fraction, Body.Speed * Dt);

		// 이웃의 이동량을 함께 보정. 멈춰 있는 개체는 그대로 두고 다른 쪽만 양보
		for (int32 Pass = 0; Pass < 6; ++Pass)
		{
			bool bChanged = false;
			for (const FPair& Pair : Pairs)
			{
				FBody& A = Bodies[Pair.A];
				FBody& B = Bodies[Pair.B];
				const double Push = Margin - Pair.Gap + FVector2D::DotProduct(B.Step - A.Step, Pair.Normal);
				if (Push <= .001) continue;
				const FVector2D Shift = Pair.Normal * (A.Speed > 0. && B.Speed > 0. ? .5 * Push : Push);
				A.Step = LimitStep(A.Step + Shift, A.Speed * Dt);
				B.Step = LimitStep(B.Step - Shift, B.Speed * Dt);
				bChanged = true;
			}
			// 플레이어는 Mass가 밀 수 없으므로 다음 위치 주변에도 빈 공간 확보
			for (const FPlayerDisc& Player : Players)
			{
				const FVector2D Future = Player.Center + Player.Velocity * Dt;
				for (FBody& Body : Bodies)
				{
					const FVector2D Out = Body.Position + Body.Step - Future;
					const double KeepOut = Body.Radius + Player.Radius + 95.;
					if (Out.SizeSquared() >= KeepOut * KeepOut) continue;
					const double D = Out.Size();
					const FVector2D N = D > UE_SMALL_NUMBER ? Out / D : FVector2D(1., 0.);
					Body.Step = LimitStep(Body.Step + N * (KeepOut - D), Body.Speed * Dt);
					bChanged = true;
				}
			}
			if (!bChanged) break;
		}
		if (Routes)
		{
			for (FBody& Body : Bodies) Body.Step = Routes->RestrictStep(Body.Position, Body.Step, Body.Radius);
		}

		// 마지막에는 접근하는 성분만 여유 거리 안으로 제한. 상대가 후퇴할 거리에는 의존하지 않음
		// 이후 다른 쌍에서 한쪽의 이동량이 줄어도 이 축의 접근량 합은 늘지 않는다.
		for (const FPair& Pair : Pairs)
		{
			FBody& A = Bodies[Pair.A];
			FBody& B = Bodies[Pair.B];
			const double IntoA = -FVector2D::DotProduct(A.Step, Pair.Normal);
			const double IntoB = FVector2D::DotProduct(B.Step, Pair.Normal);
			const double Closing = FMath::Max(0., IntoA) + FMath::Max(0., IntoB);
			const double Allowed = FMath::Max(0., Pair.Gap - 1.);
			if (Closing <= Allowed) continue;
			const double Scale = Allowed / Closing;
			if (IntoA > 0.) A.Step *= Scale;
			if (IntoB > 0.) B.Step *= Scale;
		}
		for (FBody& Body : Bodies) Body.Position += Body.Step;
	}

	void FSolver::Advance(const double DeltaSeconds, const FGroundRoutes* Routes, bool bMarch)
	{
		if (Bodies.IsEmpty() || DeltaSeconds <= 0.) return;
		const double Duration = FMath::Min(DeltaSeconds, .1);
		const int32 Steps = FMath::Max(1, FMath::CeilToInt32(Duration * 30. - 1.e-5));
		const double Dt = Duration / Steps;
		const double Margin = bMarch ? 2. : (Players.IsEmpty() ? CommandClearance : 26.);
		// 칸 크기에 양쪽의 한 스텝 최대 이동 거리까지 포함하여 인접 9칸 밖 접촉 방지
		double Reach = 0.;
		for (const FBody& A : Bodies) Reach = FMath::Max(Reach, A.Radius + A.Speed * Dt);
		for (int32 Step = 0; Step < Steps; ++Step)
		{
			GatherPairs(2. * Reach + Margin, Dt, Margin);
			Solve(Dt, 1. / Steps, Routes, Margin);
		}
	}
}
