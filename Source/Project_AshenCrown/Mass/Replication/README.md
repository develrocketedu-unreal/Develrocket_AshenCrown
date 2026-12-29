# Mass 엔티티 복제와 이동 연동

UE 5.9 · `/Game/Developers/dnj45/MassEffect_Test` · 기본 설정 `DA_Mass_Cube`

## 이동 담당자가 연결할 지점

1. 이동 Processor는 `EProcessorExecutionFlags::Server | EProcessorExecutionFlags::Standalone`에서 실행한다. 리슨 호스트도 서버 경로를 사용한다. 이동 대상은 팀에서 정의한 이동용 Tag나 Fragment로 한정한다.
2. 서버에서 `FTransformFragment`의 월드 위치(cm)와 회전(Yaw)을 갱신한다. 엔진의 `UMassReplicationProcessor`가 PostPhysics에서 읽는다. 같은 프레임에 반영하려면 PrePhysics 등 더 이른 단계에서 쓰거나 실행 순서를 지정한다.
3. 원격 클라이언트의 `FTransformFragment`는 복제 수신기가 갱신한다. 클라이언트에서 AI나 경로 계산을 중복 실행하면 수신 위치를 덮어쓴다. 추후 보간을 추가할 때는 `FACMassClientBubbleHandler::ApplyChange`에서 수신 목표를 별도 Fragment에 전달하고 표시 위치를 갱신하는 방식으로 한 곳에서 조정한다.

개별 RPC, 이동 전용 베이스 클래스, 복제 함수 직접 호출은 필요 없다. 네트워크 ID는 생성된 엔티티의 수명 동안 사용한다. 슬롯 번호, ISM 인덱스, `FMassEntityHandle`은 기기 사이에서 같은 값이라는 보장이 없다. Standalone에서는 복제 Trait이 생략되므로 이동 쿼리에 네트워크 Fragment를 필수로 넣지 않는다.

## 엔티티 설정과 생명주기

- 기본 Spawner가 서버에서 Entity Config와 생성 위치를 결정한다. 클라이언트는 같은 설정 에셋으로 템플릿을 등록하고 수신한 TemplateID로 엔티티를 생성한다. 중도 접속자는 현재 관련 범위의 목록을 받는다.
- 다른 설정을 사용할 때는 `FTransformFragment`와 원하는 시각화 Trait을 준비하고, `DA_Mass_Cube`의 **Replication** Trait 설정을 복사한다. Bubble Info Class는 `ACMassClientBubbleInfo`, Replicator Class는 `ACMassReplicator`다. 서버와 클라이언트가 동일한 에셋을 로드할 수 있어야 한다. 레벨 Spawner의 **Entity Types**에서 교체한다.
- 서버에서 한 개체를 제거할 때는 Spawner가 관리하는 엔티티라면 `AMassSpawner::DespawnEntity`를 Mass 처리 밖의 게임 스레드에서 사용한다. 전체 초기화는 `DoDespawning`을 사용한다. Processor 실행 중에는 직접 파괴하지 않고 안전한 시점에 처리한다. 제거 Observer가 해당 클라이언트의 Fast Array와 이전 전송 상태를 정리한다.
- 복제 범위를 벗어나 클라이언트에서 제거된 개체는 서버에 남을 수 있다. 피해나 사망 판단은 서버 상태를 따른다.

## 월드 로딩과 시각화

- 테스트 맵의 `MassSpawner_Cube`는 World Partition의 **Is Spatially Loaded**를 꺼서 접속할 때부터 템플릿을 등록한다. 이 구성을 다른 맵에 옮길 때도 클라이언트가 첫 복제 데이터를 받기 전에 모든 대상 템플릿을 등록해야 한다. 스포너를 공간 스트리밍에 포함한다면 항상 로드되는 별도 등록 경로를 먼저 준비한다.
- `Config/DefaultMass.ini`는 프로젝트 공통 설정이다. `MassVisualizationLODProcessor`와 `MassVisualizationProcessor`에 `ExecutionFlags=7`을 사용해 원격 클라이언트에서도 표시 처리를 실행한다. 기본 큐브의 시각화 Trait은 전용 서버에서 렌더링 데이터를 만들지 않는다.

## 전송 범위

| 설정 | 테스트 에셋의 값 |
| --- | --- |
| 근거리 / 중거리 / 원거리 | 0–10m / 10–30m / 30–120m |
| 변경 검사 목표 간격 | 0.05초 / 0.1초 / 0.2초 |
| 접속자별 LOD 최대 수 | 각 1,000개. 한 격자 전체를 검증하기 위한 값 |
| 전송 정보 | NetworkID, TemplateID, 위치 XYZ, Yaw |
| 위치와 방향의 전송 정밀도 | 0.1cm 단위 위치, 16비트 방향 |
| 변경 감지 | UE 5.9 Transform Handler의 기본 허용치인 축별 1cm, Yaw 약 0.25도 |

검사 간격은 수신 주기를 보장하지 않는다. 시각화 LOD와 복제 LOD는 독립적이다. 스케일, Pitch/Roll, 속도, 경로, 보간, 전투 상태는 전송하지 않는다. 여러 스포너와 설정이 같은 Bubble을 공유할 수 있다. 1,000개를 넘기기 전에는 한 연결에 동시에 보낼 초기 목록 크기와 대역폭을 다시 측정한다.

## 개발 중 문제 추적

PIE에서 플레이 중인 창의 콘솔이나 에디터의 Output Log에서 명령을 실행하고 `LogACMass`로 필터링한다. 명령과 로그는 Shipping 빌드에서 제외한다. 평소에는 추적이 꺼져 있다.

| 명령 | 확인할 내용 |
| --- | --- |
| `ac.Mass.Dump` | 현재 월드의 수량과 연결별 목록을 한 번 조회한다. `ExampleID`에서 추적할 ID를 고른다. |
| `ac.Mass.Dump 1` | ID 1의 실제 좌표(`Entity`)와 연결별 복제 좌표(`BubblePose`)를 비교한다. |
| `ac.Mass.TraceID 1` | 지금부터 ID 1의 추가·변경·제거 이벤트를 기록한다. 숫자를 생략하면 현재 설정을 보여 준다. |
| `ac.Mass.TraceID 0` | 추적을 끈다. |
| `Log LogACMass Verbose` | 이후의 클래스 등록과 격자 생성 내역을 출력한다. `Log LogACMass Log`로 기본 수준으로 돌아간다. |

`1`은 예시다. 재생성하면 ID가 달라질 수 있다. 추적은 프로세스 단위로 설정되므로 한 프로세스의 PIE 월드에는 함께 적용되고, 별도 프로세스의 서버와 클라이언트에서는 각각 설정한다. `World`, `Mode`, `NetID`로 비교하고 `Frame`은 해당 프로세스 안에서만 순서를 판단하는 데 쓴다. 시작 시점부터 생성 내역을 보려면 실행 인자에 `-LogCmds="LogACMass Verbose"`를 추가한다.

- `Transforms`는 월드에서 조회한 Transform 보유 개체 수다. `Replicated`는 그중 유효한 NetworkID와 템플릿 Fragment가 있는 개체 수다. 다른 Mass 개체도 포함되며 Standalone에서 `Replicated=0`은 정상이다.
- `InvalidTransforms`는 유효하지 않은 Transform 수다. ID를 지정하면 `Matches`는 일치하는 개체 수, `Found`는 해당 연결의 목록에 ID가 있는지를 나타낸다. `Items`의 합계는 같은 ID가 여러 연결에 있으면 중복 집계한다. `Client=-1`은 서버 연결 슬롯을 알 수 없다는 뜻이다.

**원격에서만 이동이 보이지 않을 때**

1. 서버에서 `ac.Mass.Dump 1`로 해당 ID의 `Entity`가 바뀌는지 본다. 그대로라면 서버 이동 처리와 실행 순서를 확인한다.
2. 서버의 `ServerAdd`와 `ServerDirty`는 연결별 목록에 새 항목이나 변경이 생긴 시점이다. 누락되면 해당 연결의 `Found`, 복제 거리, 갱신 간격과 허용치를 확인한다.
3. 원격의 `ClientAdd`와 `ClientChange`는 수신 시점이다. 이후 `ac.Mass.Dump 1`로 실제 반영 여부를 확인한다. 양쪽 위치와 Yaw를 비교할 때는 전송 정밀도를 고려한다. 실제 좌표가 맞으면 시각화 LOD를 확인한다.
4. `ServerRemove`는 연결별 목록에서 빠지는 경로이고 `ServerDestroy`는 서버 엔티티 파괴에 따른 연결별 정리다. 원격에서는 두 경우 모두 `ClientRemove`가 발생할 수 있다.

`Dump`는 월드를 한 번 순회하므로 확인할 때만 실행한다. CPU 비용은 Unreal Insights에서 `-trace=cpu`로 기록하고 `ACMass_GenerateGrid`, `ACMass_ReplicateChunk`, `ACMass_CleanupDestroyed`, `ACMass_ClientAdd`, `ACMass_ClientChange` 구간을 찾는다.

## 에디터에서 복제 확인

개인 작업 사본에서 `MassSpawner_Cube`의 Count를 1로 설정하고 **Play As Listen Server**와 **Number of Players = 2**로 실행한다. 호스트와 원격 창에 같은 위치의 큐브가 보이는지 확인한 뒤 1,000개로 늘려 반복한다. 원격에 아무것도 보이지 않으면 서버 로그의 `LogNetPartialBunch` 오류와 클라이언트의 템플릿 등록 상태를 확인한다.

## 팀 공유

Git 변경과 함께 UVCS에서 다음 두 에셋을 동기화한다. 레벨의 Spawner는 World Partition 외부 액터라서 `.umap`만 전달하면 해당 설정이 누락된다.

- `Content/Developers/dnj45/Mass/Config/DA_Mass_Cube.uasset`
- `Content/__ExternalActors__/Developers/dnj45/MassEffect_Test/5/4Z/EC82GGV4JY2HGRCV27X2ZY.uasset`
