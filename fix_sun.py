import unreal
ls = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
ls.load_level("/Game/Maps/WW3_Main")
sub = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
for a in sub.get_all_level_actors():
    if isinstance(a, unreal.DirectionalLight):
        a.set_actor_rotation(unreal.Rotator(0.0, -45.0, 35.0), False)
ls.save_current_level()
