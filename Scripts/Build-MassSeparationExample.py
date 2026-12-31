"""UE 5.9 Python 커맨드릿. 기존 행군, 전투 및 플레이어 에셋을 변경하지 않고 추적 맵만 생성."""
import unreal as u

ROOT = "/Game/Developers/dnj45/"
LEVEL = ROOT + "MassEffect_Separation"
CONFIG = ROOT + "Mass/Config/DA_Mass_Separation"
BASE = ROOT + "Mass/Config/DA_Mass_Combat_Animated"
ASSETS = u.EditorAssetLibrary


def separation_config():
    if ASSETS.does_asset_exist(CONFIG):
        asset = u.load_asset(CONFIG)
        traits = asset.get_editor_property("config").get_editor_property("traits")
        if not any(isinstance(t, u.ACMassSeparationTrait) for t in traits):
            raise RuntimeError("기존 설정에 분리 Trait이 없습니다. " + CONFIG)
        return asset
    asset = ASSETS.duplicate_asset(BASE, CONFIG)
    if not asset or not asset.get_path_name().startswith(CONFIG + "."):
        raise RuntimeError("먼저 UVCS에서 DA_Mass_Combat_Animated를 동기화하세요.")
    config = asset.get_editor_property("config")
    traits = list(config.get_editor_property("traits"))
    anim, = [t for t in traits if isinstance(t, u.ACMassAnimationTrait)]
    settings = anim.get_editor_property("settings")
    settings.set_editor_property("mode", u.ACMassMotion.BY_SPEED)
    anim.set_editor_property("settings", settings)
    visual, = [t for t in traits if isinstance(t, u.MassMovableVisualizationTrait)]
    desc = visual.get_editor_property("static_mesh_instance_desc")
    near, far = [m.copy() for m in desc.get_editor_property("meshes")]
    near.set_editor_property("max_lod_significance", 2.9)
    far.set_editor_property("min_lod_significance", 2.9)
    desc.set_editor_property("meshes", [near, far])
    visual.set_editor_property("static_mesh_instance_desc", desc)
    traits.append(u.new_object(u.ACMassSeparationTrait, outer=asset))
    config.set_editor_property("traits", traits)
    asset.set_editor_property("config", config)
    if not ASSETS.save_loaded_asset(asset, only_if_is_dirty=False):
        raise RuntimeError(CONFIG)
    return asset


def create():
    if ASSETS.does_asset_exist(LEVEL):
        raise RuntimeError("기존 레벨을 덮어쓰지 않습니다. " + LEVEL)
    if not ASSETS.does_asset_exist("/Game/_Game/Blueprints/Characters/Player/BP_Warrior"):
        raise RuntimeError("BP_Warrior를 먼저 동기화하세요.")
    world = u.EditorLoadingAndSavingUtils.new_blank_map(False)
    actors = u.get_editor_subsystem(u.EditorActorSubsystem)
    settings = u.GameplayStatics.get_actor_of_class(world, u.WorldSettings)
    settings.set_editor_property("default_game_mode", u.ACMassChaseGameMode.static_class())

    def spawn(cls, name, x, y, z, yaw=0, pitch=0):
        obj = actors.spawn_actor_from_class(cls, u.Vector(x, y, z), u.Rotator(yaw=yaw, pitch=pitch))
        if not obj:
            raise RuntimeError(name + " 생성 실패")
        obj.set_actor_label(name)
        return obj

    def tile(name, x, y, z, width, length, height, material, solid=False):
        obj = spawn(u.StaticMeshActor, name, x, y, z)
        obj.static_mesh_component.set_static_mesh(u.load_asset("/Engine/BasicShapes/Cube"))
        obj.static_mesh_component.set_material(0, material)
        obj.set_actor_scale3d(u.Vector(width / 100, length / 100, height / 100))
        obj.set_actor_enable_collision(solid)

    # 방향과 이동 거리를 식별할 수 있도록 10m 단위 눈금을 바닥 가장자리에만 배치
    floor = u.load_asset(ROOT + "Mass/Movement/MI_FlowGround")
    accent = u.load_asset(ROOT + "Mass/Movement/MI_FlowFinish")
    mark = u.load_asset(ROOT + "Mass/Movement/MI_FlowBarrier")
    if not all((floor, accent, mark)):
        raise RuntimeError("기존 MassEffect_Movement 맵의 바닥 머티리얼이 필요합니다.")
    tile("ChaseFloor", 0, 0, -50, 30000, 30000, 100, floor, True)
    for side in (-1, 1):
        tile("Side", side * 4250, 0, 0, 8, 8500, 1, accent)
        tile("Edge", 0, side * 4250, 0, 8500, 8, 1, accent)
        for i in range(-4, 5):
            tile("RulerX", i * 1000, side * 4310, 0, 20, 110, 1, mark)
            tile("RulerY", side * 4310, i * 1000, 0, 110, 20, 1, mark)
    spawn(u.PlayerStart, "WarriorStart", 0, -720, 115)
    goal = spawn(u.ACMassFlowGoal, "ChasePlayers", 0, 0, 0)
    goal.set_editor_property("chase_players", True)
    sun = spawn(u.DirectionalLight, "Sun", 0, 0, 600, 32, -55)
    sun.light_component.set_mobility(u.ComponentMobility.MOVABLE)
    sun.light_component.set_intensity(4)
    spawn(u.SkyAtmosphere, "Atmosphere", 0, 0, 0)
    sky = spawn(u.SkyLight, "SkyLight", 0, 0, 500)
    sky.light_component.set_mobility(u.ComponentMobility.MOVABLE)

    # 네 방향의 250명씩이 같은 플레이어를 추적. 출발 후에는 열이나 도착 슬롯을 사용하지 않음
    asset = separation_config()
    for index, (x, y, yaw) in enumerate([(-3200, 0, 0), (3200, 0, 180), (0, -3200, 90), (0, 3200, -90)]):
        spawner = spawn(u.MassSpawner, "ChaseGroup_" + str(index), x, y, 0, yaw)
        generator = u.new_object(u.ACMassGridSpawnGenerator, outer=spawner)
        generator.set_editor_property("columns", 25)
        generator.set_editor_property("spacing", 128)
        generator.set_editor_property("height_offset", 0)
        spec = u.MassSpawnDataGenerator()
        spec.set_editor_property("generator_instance", generator)
        entry = u.MassSpawnedEntityType()
        entry.set_editor_property("entity_config", asset)
        spawner.set_editor_property("count", 250)
        spawner.set_editor_property("entity_types", [entry])
        spawner.set_editor_property("spawn_data_generators", [spec])
    if not u.EditorLoadingAndSavingUtils.save_map(world, LEVEL):
        raise RuntimeError("추적 레벨 저장 실패")
    u.log("MassSeparationExample saved " + LEVEL + " 1000 " + CONFIG)


create()
