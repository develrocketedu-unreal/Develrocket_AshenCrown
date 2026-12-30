"""Manny용 피격·사망 모션을 30fps 일반 시퀀스로 준비한다. 기존 시퀀스는 유지한다."""
import unreal as u

ROOT = "/Game/Developers/m00nhyunw00/Characters/Mannequins/Anims/"
FOLDER = "/Game/Developers/dnj45/Mass/Animated"
POSE = u.AnimPoseExtensions


def sample_hit(idle, tracks):
    hit = u.load_asset(ROOT + "Rifle/HitReact/MM_HitReact_Front_Med_01")
    if not idle or not hit or idle.get_editor_property("skeleton") != hit.get_editor_property("skeleton"):
        raise ValueError("동일한 스켈레톤의 대기와 피격 시퀀스가 필요합니다.")
    if hit.get_editor_property("additive_anim_type") != u.AdditiveAnimationType.AAT_LOCAL_SPACE_BASE:
        raise ValueError("로컬 가산 시퀀스가 필요합니다.")

    options = u.AnimPoseEvaluationOptions()
    options.retrieve_additive_as_full_pose = False
    count = u.AnimationLibrary.get_num_frames(hit)
    duration = u.AnimationLibrary.get_num_frames(idle)
    if not tracks or not duration or abs(hit.get_play_length() * 30 - count) > .01:
        raise ValueError("대기 트랙과 30fps 피격 시퀀스를 확인하세요.")
    keys = {bone: ([], [], []) for bone in tracks}
    for frame in range(count + 1):
        base = POSE.get_anim_pose_at_frame(idle, frame % duration, options)
        offset = POSE.get_anim_pose_at_frame(hit, frame, options)
        for bone, (positions, rotations, scales) in keys.items():
            a = POSE.get_bone_pose(base, bone, u.AnimPoseSpaces.LOCAL)
            b = POSE.get_bone_pose(offset, bone, u.AnimPoseSpaces.LOCAL)
            # 엔진 AccumulateWithAdditiveScale과 같은 로컬 회전 순서와 스케일 기준
            positions.append(a.translation + b.translation)
            rotations.append(b.rotation * a.rotation)
            scales.append(a.scale3d * (u.Vector(1, 1, 1) + b.scale3d))

    return keys, count


def sample_death(idle, tracks):
    # 같은 기준 자세를 가진 UE5 마네킹의 60fps 사망 동작을 30fps로 가져온다.
    clip = u.load_asset("/Game/_Assets/Sword_and_Shield/Animations/Sequence2/08_Hit/01_Hit/Hit_Death_Seq")
    options = u.AnimPoseEvaluationOptions()
    count = u.AnimationLibrary.get_num_frames(clip)
    if count % 2 or abs(clip.get_play_length() * 60 - count) > .01:
        raise ValueError("짝수 길이의 60fps 사망 시퀀스가 필요합니다.")
    source = POSE.get_anim_pose_at_frame(clip, 0, options)
    target = POSE.get_anim_pose_at_frame(idle, 0, options)
    missing = set(tracks) - set(POSE.get_bone_names(source))
    if missing:
        raise ValueError(f"사망 클립에 필요한 뼈가 없습니다. {missing}")
    for bone in tracks:
        a = POSE.get_ref_bone_pose(source, bone, u.AnimPoseSpaces.LOCAL)
        b = POSE.get_ref_bone_pose(target, bone, u.AnimPoseSpaces.LOCAL)
        dot = sum(getattr(a.rotation, k) * getattr(b.rotation, k) for k in "xyzw")
        dist_sq = sum(getattr(a.translation - b.translation, k) ** 2 for k in "xyz")
        if abs(dot) < .9999 or dist_sq > .25:
            raise ValueError(f"{bone} 기준 자세가 다릅니다. 원본을 리타겟하세요.")
    keys = {bone: ([], [], []) for bone in tracks}
    for frame in range(0, count + 1, 2):
        pose = POSE.get_anim_pose_at_frame(clip, frame, options)
        for bone, (positions, rotations, scales) in keys.items():
            value = POSE.get_bone_pose(pose, bone, u.AnimPoseSpaces.LOCAL)
            # 월드 위치는 Mass가 관리하므로 메시의 루트 이동은 고정
            positions.append(u.Vector(0, 0, 0) if str(bone) == "root" else value.translation)
            rotations.append(value.rotation)
            scales.append(value.scale3d)
    return keys, count // 2


def build(idle, name, sample):
    if u.EditorAssetLibrary.does_asset_exist(FOLDER + "/" + name):
        u.log(f"MassCombat kept {name}")
        return
    tracks = u.AnimationLibrary.get_animation_track_names(idle)
    keys, count = sample(idle, tracks)
    asset = u.AssetToolsHelpers.get_asset_tools().duplicate_asset(name, FOLDER, idle)
    if not asset:
        raise RuntimeError(f"{name} 복사본을 만들지 못했습니다.")
    control = asset.controller
    control.open_bracket("Bake Mass Combat", False)
    try:
        control.set_number_of_frames(u.FrameNumber(count), False)
        for bone, values in keys.items():
            if not control.set_bone_track_keys(bone, *values, False):
                raise RuntimeError(f"{bone} 트랙에 키를 기록하지 못했습니다.")
    finally:
        control.close_bracket(False)
    if u.AnimationLibrary.get_num_frames(asset) != count or not u.EditorAssetLibrary.save_loaded_asset(asset, False):
        raise RuntimeError(f"{name} 저장에 실패했습니다.")
    u.log(f"MassCombat saved {asset.get_path_name()} frames={count} tracks={len(keys)}")


base_idle = u.load_asset(ROOT + "Unarmed/MM_Idle")
build(base_idle, "MM_Mass_Unarmed_Hit", sample_hit)
build(base_idle, "MM_Mass_Unarmed_Death", sample_death)
