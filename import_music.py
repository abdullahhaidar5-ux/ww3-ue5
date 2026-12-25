import unreal, glob
tasks = []
for wav in glob.glob(r'C:\WW3_Build\_WavStaging\Music\*.wav'):
    t = unreal.AssetImportTask()
    t.filename = wav
    t.destination_path = '/Game/Audio/Music'
    t.automated = True
    t.save = True
    tasks.append(t)
if tasks: unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks(tasks)
unreal.log(f'WW3_WAV_IMPORTED: {len(tasks)}')
