"""새 독립 레벨에서 서버 전투와 복제를 확인한다. 기존 레벨과 스포너는 수정하지 않는다."""
import unreal as u

ROOT = "/Game/Developers/dnj45/"
LEVEL = ROOT + "MassEffect_Combat"
CONFIG = ROOT + "Mass/Config/DA_Mass_Combat_Animated"


def create():
    if u.EditorAssetLibrary.does_asset_exist(LEVEL):
        raise RuntimeError("기존 전투 테스트 레벨이 있습니다.")
    config = u.load_asset(CONFIG)
    if not config:
        raise ValueError("전투용 Mass 설정을 먼저 생성하세요.")
    traits = config.get_editor_property("config").get_editor_property("traits")
    stats, = [x for x in traits if isinstance(x, u.ACMassStatTrait)]
    animation, = [x for x in traits if isinstance(x, u.ACMassAnimationTrait)]
    clips = animation.get_editor_property("settings").get_editor_property("clips")
    keys = [str(c.get_editor_property("key")) for c in clips]
    if not stats.get_editor_property("stat_row").get_editor_property("data_table") or keys[-2:] != ["Hit", "Death"]:
        raise ValueError("스탯 테이블과 전투 동작을 확인하세요.")

    world = u.EditorLoadingAndSavingUtils.new_blank_map(False)
    actors = u.get_editor_subsystem(u.EditorActorSubsystem)

    def spawn(cls, x, y, z, pitch=0, yaw=0):
        return actors.spawn_actor_from_class(cls, u.Vector(x, y, z), u.Rotator(pitch=pitch, yaw=yaw))

    floor = spawn(u.StaticMeshActor, 1200, 0, -50)
    floor.static_mesh_component.set_static_mesh(u.load_asset("/Engine/BasicShapes/Cube"))
    floor.set_actor_scale3d(u.Vector(60, 60, 1))
    spawn(u.PlayerStart, 0, 0, 125)
    sun = spawn(u.DirectionalLight, 0, 0, 600, -48, 28)
    sun.light_component.set_mobility(u.ComponentMobility.MOVABLE)
    sun.light_component.set_intensity(5)
    spawn(u.SkyAtmosphere, 0, 0, 0)
    sky = spawn(u.SkyLight, 0, 0, 500)
    sky.light_component.set_mobility(u.ComponentMobility.MOVABLE)

    spawner = spawn(u.MassSpawner, 1200, 0, 0, 0, 180)
    entry = u.MassSpawnedEntityType()
    entry.set_editor_property("entity_config", config)
    generator = u.new_object(u.ACMassGridSpawnGenerator, outer=spawner)
    generator.set_editor_property("columns", 9)
    generator.set_editor_property("spacing", 180)
    generator.set_editor_property("height_offset", 0)
    spec = u.MassSpawnDataGenerator()
    spec.set_editor_property("generator_instance", generator)
    spawner.set_editor_property("count", 81)
    spawner.set_editor_property("entity_types", [entry])
    spawner.set_editor_property("spawn_data_generators", [spec])
    if not u.EditorLoadingAndSavingUtils.save_map(world, LEVEL):
        raise RuntimeError("테스트 레벨을 저장하지 못했습니다.")
    u.log(f"CombatExample saved {LEVEL} {keys} {CONFIG}")


create()
