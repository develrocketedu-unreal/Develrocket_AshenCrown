"""UE 5.9 Python 커맨드릿에서 1,000명 동시 행군 레벨과 이동 설정 생성."""
import unreal as u

ROOT = "/Game/Developers/dnj45/"
LEVEL = ROOT + "MassEffect_Movement"
BASE = ROOT + "Mass/Config/DA_Mass_Combat_Animated"
CONFIG = ROOT + "Mass/Config/DA_Mass_Movement"
ASSETS = u.EditorAssetLibrary


def configure():
    # 전투용 메시·복제·스탯을 복사하고 새 에셋에만 이동 Trait 추가
    if not ASSETS.does_asset_exist(BASE):
        raise RuntimeError("먼저 UVCS에서 DA_Mass_Combat_Animated를 동기화하세요.")
    asset = ASSETS.duplicate_asset(BASE, CONFIG)
    if not asset or not asset.get_path_name().startswith(CONFIG + "."):
        raise RuntimeError("이동 설정 복제 실패")
    config = asset.get_editor_property("config")
    traits = list(config.get_editor_property("traits"))
    stats, = [t for t in traits if isinstance(t, u.ACMassStatTrait)]
    animation, = [t for t in traits if isinstance(t, u.ACMassAnimationTrait)]
    settings = animation.get_editor_property("settings")
    keys = {str(clip.get_editor_property("key")) for clip in settings.get_editor_property("clips")}
    if not stats.get_editor_property("stat_row").get_editor_property("data_table") or not {"Idle", "Walk", "Jog"} <= keys:
        raise RuntimeError("원본 스탯과 이동 동작 확인 필요")
    settings.set_editor_property("mode", u.ACMassMotion.BY_SPEED)
    animation.set_editor_property("settings", settings)
    # 높은 관전 카메라에서도 병사의 실루엣이 사라지지 않도록 이 맵의 메시 전환 거리만 확장
    visual, = [t for t in traits if isinstance(t, u.MassMovableVisualizationTrait)]
    desc = visual.get_editor_property("static_mesh_instance_desc")
    near, far = [m.copy() for m in desc.get_editor_property("meshes")]
    near.set_editor_property("max_lod_significance", 2.9)
    far.set_editor_property("min_lod_significance", 2.9)
    desc.set_editor_property("meshes", [near, far])
    visual.set_editor_property("static_mesh_instance_desc", desc)
    traits.append(u.new_object(u.ACMassFlowMovementTrait, outer=asset))
    config.set_editor_property("traits", traits)
    asset.set_editor_property("config", config)
    if not ASSETS.save_loaded_asset(asset, only_if_is_dirty=False):
        raise RuntimeError("이동 설정 저장 실패")
    return asset


def color(name, rgb):
    directory = ROOT + "Mass/Movement"
    path = directory + "/" + name
    if ASSETS.does_asset_exist(path):
        return u.load_asset(path)
    tools = u.AssetToolsHelpers.get_asset_tools()
    instance = tools.create_asset(name, directory, u.MaterialInstanceConstant, u.MaterialInstanceConstantFactoryNew())
    u.MaterialEditingLibrary.set_material_instance_parent(instance, u.load_asset("/Engine/BasicShapes/BasicShapeMaterial"))
    if not u.MaterialEditingLibrary.set_material_instance_vector_parameter_value(instance, "Color", u.LinearColor(*rgb, 1.0)):
        raise RuntimeError("기본 머티리얼 색상 설정 실패")
    if not ASSETS.save_loaded_asset(instance, only_if_is_dirty=False):
        raise RuntimeError("머티리얼 저장 실패")
    return instance


def create():
    if ASSETS.does_asset_exist(LEVEL):
        raise RuntimeError("기존 MassEffect_Movement 맵은 덮어쓰지 않습니다.")
    world = u.EditorLoadingAndSavingUtils.new_blank_map(False)
    actors = u.get_editor_subsystem(u.EditorActorSubsystem)

    def spawn(cls, label, x, y, z, pitch=0, yaw=0):
        actor = actors.spawn_actor_from_class(cls, u.Vector(x, y, z), u.Rotator(pitch=pitch, yaw=yaw))
        if not actor:
            raise RuntimeError(label + " 생성 실패")
        actor.set_actor_label(label)
        return actor

    def shape(label, pos, scale, material, mesh="Cube", solid=False):
        actor = spawn(u.StaticMeshActor, label, *pos)
        component = actor.static_mesh_component
        component.set_static_mesh(u.load_asset("/Engine/BasicShapes/" + mesh))
        component.set_material(0, material)
        actor.set_actor_scale3d(u.Vector(*scale))
        actor.set_actor_enable_collision(solid)
        return actor

    ground = color("MI_FlowGround", (.012, .023, .042))
    barrier = color("MI_FlowBarrier", (.74, .21, .055))
    finish = color("MI_FlowFinish", (.025, .58, .36))
    mark = u.load_asset("/Engine/BasicShapes/BasicShapeMaterial")
    shape("Floor", (0, 0, -50), (280, 280, 1), ground, solid=True)
    # 직진 시 40열 모두 벽에 닿는 57m 중앙 장벽과 양측 통로
    shape("CentralBarrier", (0, 0, 110), (57, 3, 2.2), barrier, solid=True)
    for sign in (-1, 1):
        side = "Left" if sign < 0 else "Right"
        shape(side + "Barrier", (sign * 5770, 0, 110), (7.4, 3, 2.2), barrier, solid=True)
        for name, y, mat in [("Entry", -600, mark), ("Exit", 600, finish)]:
            shape(side + name, (sign * 2600, y, 1), (2.5, 2.5, .01), mat, "Cylinder")
            shape(side + name + "Inset", (sign * 2600, y, 2), (1.95, 1.95, .005), ground, "Cylinder")

    for name, center, mat in [("Start", -6500, mark), ("Finish", 6500, finish)]:
        for sign in (-1, 1):
            shape(name + "Side" + str(sign), (sign * 2820, center, 1), (.22, 35.62, .01), mat)
            shape(name + "Edge" + str(sign), (0, center + sign * 1770, 1), (56.62, .22, .01), mat)

    # 장애물 양옆의 실제 ACFlowField 목표와 최종 집결지 분리
    goal = spawn(u.ACMassFlowGoal, "RallyPoint", 0, 6500, 0)
    for name, sign, origin, entry_x in [("left", -1, -2950, 3), ("right", 1, 2350, 2)]:
        target = spawn(u.TargetPoint, name + "ExitGoal", sign * 2600, 600, 0)
        target.set_editor_property("tags", [name.title() + "FlowExit"])
        field = spawn(u.ACFlowField, name + "FlowField", origin, -650, 0)
        field.set_editor_property("goal", target)
        field.set_editor_property("draw_field", False)
        goal.set_editor_property(name + "_field", field)
        goal.set_editor_property(name + "_entry_cell", u.IntPoint(entry_x, 0))

    spawn(u.PlayerStart, "PlayerStart", 0, -400, 130)
    camera = spawn(u.CameraActor, "MovementOverview", -6830, 0, 12700, -66)
    camera.set_editor_property("auto_activate_for_player", u.AutoReceiveInput.PLAYER0)
    camera.camera_component.set_field_of_view(75)
    camera.camera_component.set_editor_property("constrain_aspect_ratio", False)
    sun = spawn(u.DirectionalLight, "Sun", 0, 0, 600, -52, 32)
    sun.light_component.set_mobility(u.ComponentMobility.MOVABLE)
    sun.light_component.set_intensity(4)
    spawn(u.SkyAtmosphere, "Atmosphere", 0, 0, 0)
    sky = spawn(u.SkyLight, "SkyLight", 0, 0, 500)
    sky.light_component.set_mobility(u.ComponentMobility.MOVABLE)

    # 40열 × 25행을 한 스포너로 배치해 같은 프레임에 출발
    spawner = spawn(u.MassSpawner, "MassMovement_1000", 0, -6500, 0, yaw=90)
    goal.set_editor_property("formation_origin", spawner)
    generator = u.new_object(u.ACMassGridSpawnGenerator, outer=spawner)
    generator.set_editor_property("columns", 40)
    generator.set_editor_property("spacing", 140)
    generator.set_editor_property("height_offset", 0)
    spec = u.MassSpawnDataGenerator()
    spec.set_editor_property("generator_instance", generator)
    entry = u.MassSpawnedEntityType()
    asset = u.load_asset(CONFIG) if ASSETS.does_asset_exist(CONFIG) else configure()
    if not any(isinstance(t, u.ACMassFlowMovementTrait) for t in asset.get_editor_property("config").get_editor_property("traits")):
        raise RuntimeError("기존 DA_Mass_Movement에 이동 Trait이 없습니다. 다른 설정은 덮어쓰지 않습니다.")
    entry.set_editor_property("entity_config", asset)
    spawner.set_editor_property("count", 1000)
    spawner.set_editor_property("entity_types", [entry])
    spawner.set_editor_property("spawn_data_generators", [spec])
    if not u.EditorLoadingAndSavingUtils.save_map(world, LEVEL):
        raise RuntimeError("이동 레벨 저장 실패")
    u.log("MassMovementExample saved " + LEVEL + " 1000 " + CONFIG)


create()
