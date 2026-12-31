#include "ACMassSeparationSolver.h"

namespace AC::Mass::Separation
{
	static bool Crosses(const FBox2D& Box, const FVector2D& Start, const FVector2D& End)
	{
		const FBox Volume(FVector(Box.Min, -1.), FVector(Box.Max, 1.));
		return FMath::LineBoxIntersection(Volume, FVector(Start, 0.), FVector(End, 0.), FVector(End - Start, 0.));
	}

	bool FGroundRoutes::Clear(const FVector2D& Start, const FVector2D& End) const
	{
		for (const FBox2D& Box : Inflated) if (Crosses(Box, Start, End)) return false;
		return true;
	}

	void FGroundRoutes::Build(const FBox2D& Floor, TConstArrayView<FBox2D> Obstacles, FVector2D Goal, double Radius)
	{
		Bounds = Floor;
		Walls.Reset();
		Walls.Append(Obstacles.GetData(), Obstacles.Num());
		Inflated.Reset();
		Corners.Reset();
		const FBox2D Walkable = Bounds.ExpandBy(-Radius - 1.);
		Goal = Walkable.GetClosestPointTo(Goal);
		for (const FBox2D& Wall : Walls)
		{
			const FBox2D Box = Wall.ExpandBy(Radius);
			Inflated.Add(Box);
			// 벽 바로 옆을 클릭해도 몸통 반경이 들어갈 수 있는 가장 가까운 지점 사용
			if (Box.IsInside(Goal))
			{
				const FVector2D Local = Goal - Box.GetCenter();
				const FVector2D Room = Box.GetExtent() - Local.GetAbs();
				const int32 Axis = Room.X < Room.Y ? 0 : 1;
				Goal[Axis] = Local[Axis] < 0. ? Box.Min[Axis] - 1. : Box.Max[Axis] + 1.;
			}
		}

		// 한 번의 명령마다 목표에서 보이는 모서리들의 최단 잔여 거리 공유
		Corners.Add(FCorner{Goal, 0.});
		for (const FBox2D& Wall : Inflated)
		{
			const FBox2D Box = Wall.ExpandBy(75.);
			for (const double X : {Box.Min.X, Box.Max.X})
			{
				for (const double Y : {Box.Min.Y, Box.Max.Y})
				{
					const FVector2D P(X, Y);
					if (Walkable.IsInside(P) && Clear(P, P)) Corners.Add(FCorner{P});
				}
			}
		}
		for (int32 Pass = 0; Pass < Corners.Num(); ++Pass)
		{
			FCorner* Best = nullptr;
			for (FCorner& Node : Corners)
			{
				if (!Node.bSettled && (!Best || Node.Cost < Best->Cost)) Best = &Node;
			}
			if (!Best || Best->Cost == TNumericLimits<double>::Max()) break;
			Best->bSettled = true;
			for (FCorner& Node : Corners)
			{
				if (Node.bSettled || !Clear(Best->Point, Node.Point)) continue;
				Node.Cost = FMath::Min(Node.Cost, Best->Cost + FVector2D::Distance(Best->Point, Node.Point));
			}
		}
	}

	void FGroundRoutes::Distribute(TArray<FBody>& Bodies) const
	{
		for (FBody& Body : Bodies) Body.Passage = {};
		if (Inflated.Num() < 2) return;
		// 행군 맵의 같은 줄에 놓인 장벽 사이를 실제 폭에 비례해 배분
		TArray<FBox2D> Row = Inflated;
		Row.Sort([](const FBox2D& A, const FBox2D& B){ return A.Min.X < B.Min.X; });
		TArray<FVector2D> Gaps;
		double Total = 0., Low = Row[0].Min.Y, High = Row[0].Max.Y;
		for (int32 I = 1; I < Row.Num(); ++I)
		{
			if (Row[I].Min.Y >= High || Row[I].Max.Y <= Low) return;
			Low = FMath::Min(Low, Row[I].Min.Y);
			High = FMath::Max(High, Row[I].Max.Y);
			const double Left = Row[I-1].Max.X + 70., Right = Row[I].Min.X - 70.;
			if (Right <= Left) continue;
			Gaps.Emplace(Left, Right);
			Total += Right - Left;
		}
		const FVector2D End = Corners[0].Point;
		if (Gaps.IsEmpty() || (End.Y >= Low && End.Y <= High) || End.X < Gaps[0].X || End.X > Gaps.Last().Y) return;
		const bool bNorth = End.Y > High;
		TArray<int32> Crossing;
		for (int32 I = 0; I < Bodies.Num(); ++I)
		{
			const FVector2D P = Bodies[I].Position;
			if ((bNorth ? P.Y < Low : P.Y > High) && P.X > Row[0].Min.X && P.X < Row.Last().Max.X) Crossing.Add(I);
		}
		Crossing.Sort([&](int32 A, int32 B){ return Bodies[A].Position.X < Bodies[B].Position.X; });
		for (int32 I = 0; I < Crossing.Num(); ++I)
		{
			double Along = Total * (I + .5) / Crossing.Num();
			for (const auto& Gap : Gaps)
			{
				if (Along < Gap.Y - Gap.X)
				{
					const double X = Gap.X + Along;
					auto& Passage = Bodies[Crossing[I]].Passage;
					Passage.Entry = FVector2D(X, bNorth ? Low - 130. : High + 130.);
					Passage.Exit = FVector2D(X, bNorth ? High + 130. : Low - 130.);
					break;
				}
				Along -= Gap.Y - Gap.X;
			}
		}
	}

	FVector2D FGroundRoutes::Next(const FBody& Body) const
	{
		const FVector2D Start = Body.Position;
		if (Corners.IsEmpty()) return Start;
		if (Clear(Start, Corners[0].Point)) return Corners[0].Point;
		const auto& Gate = Body.Passage;
		const double Forward = Gate.Exit.Y - Gate.Entry.Y;
		if ((Gate.Exit.Y - Start.Y) * Forward > 0.)
		{
			if (Clear(Start, Gate.Exit)) return Gate.Exit;
			if (Clear(Start, Gate.Entry)) return Gate.Entry;
		}
		double Best = TNumericLimits<double>::Max();
		FVector2D Choice = Start;
		for (int32 I = 1; I < Corners.Num(); ++I)
		{
			const FCorner& Node = Corners[I];
			const double Distance = FVector2D::Distance(Start, Node.Point);
			if (!Node.bSettled || Distance < 2. || Distance + Node.Cost >= Best || !Clear(Start, Node.Point)) continue;
			Best = Distance + Node.Cost;
			Choice = Node.Point;
		}
		return Choice;
	}

	bool FGroundRoutes::GuideArrival(TArrayView<FBody> Bodies, double Dt) const
	{
		if (Bodies.IsEmpty() || Corners.IsEmpty()) return false;
		// 전원이 하나의 좌표로 수렴할 수 없으므로, 각 원판의 면적 합으로 집결 반경 추정
		const FVector2D End = GetEnd();
		FVector2D Sum = FVector2D::ZeroVector;
		double OuterSq = 0., Area = 0.;
		for (const FBody& Body : Bodies)
		{
			const FVector2D Offset = Body.Position - End;
			Sum += Offset;
			OuterSq = FMath::Max(OuterSq, Offset.SizeSquared());
			Area += FMath::Square(Body.Radius + .5 * CommandClearance);
		}
		const double Radius = FMath::Sqrt(Area);
		// 경계 근처에서는 집결할 수 있는 쪽으로 중심이 밀리는 만큼 여유를 둔다.
		const FVector2D Edge = (Bounds.GetExtent() - (End - Bounds.GetCenter()).GetAbs());
		double Room = FMath::Min(Edge.X, Edge.Y);
		for (const FBox2D& Box : Inflated) Room = FMath::Min(Room, FVector2D::Distance(End, Box.GetClosestPointTo(End)));
		const double Extra = FMath::Max(0., Radius - Room);
		if (OuterSq > FMath::Square(2. * Radius + Extra)) return false;
		for (const FBody& Body : Bodies) if (!Clear(Body.Position, End)) return false;

		// 마지막 병사까지 통로를 빠져나오면 대열 중심도 함께 보정하여 밀집 시의 미끄러짐 방지
		const FVector2D Offset = Sum / Bodies.Num();
		const FVector2D Shift = Offset.GetSafeNormal() * FMath::Min(175., Offset.Size()) * Dt;
		for (FBody& Body : Bodies) Body.Intent -= Shift;
		return OuterSq <= FMath::Square(1.4 * Radius + Extra) && Offset.Size() <= .08 * Radius + Extra;
	}

	FVector2D FGroundRoutes::RestrictStep(const FVector2D& Start, const FVector2D& Step, double Radius) const
	{
		// 움직임 전체 구간에서 각 병사 반경을 더한 장벽과 검사. 접선 방향 이동은 유지
		FVector2D End = Bounds.ExpandBy(-Radius - .5).GetClosestPointTo(Start + Step);
		for (const FBox2D& Wall : Walls)
		{
			const FBox2D Box = Wall.ExpandBy(Radius + .5);
			if (!Crosses(Box, Start, End)) continue;
			for (int32 Axis = 0; Axis < 2; ++Axis)
			{
				if (Start[Axis] <= Box.Min[Axis]) End[Axis] = FMath::Min(End[Axis], Box.Min[Axis]);
				if (Start[Axis] >= Box.Max[Axis]) End[Axis] = FMath::Max(End[Axis], Box.Max[Axis]);
			}
		}
		return End - Start;
	}
}
