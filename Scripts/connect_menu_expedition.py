"""Bind the current prototype menu GameMode explicitly to the existing TEST route.
Only two defaults of BP_DungeonBattleGameMode are changed. No maps or saves are reset.
Run using UnrealEditor-Cmd -EnablePlugins=PythonScriptPlugin -run=pythonscript.
"""
import unreal as u

route = u.load_asset('/Game/Tests/ExpeditionRoute/DA_TEST_Route')
mode = u.load_asset('/Game/Core/BP_DungeonBattleGameMode')
if not route or not mode:
    raise RuntimeError('Prototype GameMode or TEST route missing.')
floors = route.get_editor_property('floors')
if len(floors) != 3:
    raise RuntimeError('Expected exactly three TEST floors.')
first = u.load_asset('/Game/Tests/ExpeditionRoute/DA_TEST_Floor_1')
if not first:
    raise RuntimeError('First TEST floor missing.')
defaults = u.get_default_object(mode.generated_class())
defaults.set_editor_property('expedition_definition', route)
defaults.set_editor_property('floor_definition', first)
u.EditorAssetLibrary.save_loaded_asset(mode)
if defaults.get_editor_property('expedition_definition') != route:
    raise RuntimeError('GameMode route binding failed.')
u.log('MENU ROUTE BOUND: BP_DungeonBattleGameMode -> DA_TEST_Route (3 floors). Restart an already-open editor to reload the asset.')
