# 3DMicroFlight Thor: widen the 0.5 m photo area by RINGS rings of 2 km tiles
# around the 3DS corridor, then rebuild trees/buildings, the APK and (if the
# Thor is connected) copy the new data. One heavy step at a time.
#
#   powershell -File outputs/CanyonFlight/tools/thor_overnight.ps1 [-Rings 2]
#
# Logs: $env:CF_DATA\thor_overnight.log (steps) and one log per step.
# Rough times for 2 rings (1,689 new tiles): download ~6 h, encode ~5.5 h,
# objects ~0.5 h, APK ~2 min, copy to the Thor ~10-20 min.
param([int]$Rings = 2)
$ErrorActionPreference = 'Continue'
# Keep the PC from idle-sleeping while this script runs (per-process request,
# ends with the script; no power settings are changed).
Add-Type -Namespace Win32 -Name Power -MemberDefinition '[DllImport("kernel32.dll")] public static extern uint SetThreadExecutionState(uint flags);'
[void][Win32.Power]::SetThreadExecutionState([uint32]'0x80000001')   # ES_CONTINUOUS | ES_SYSTEM_REQUIRED
$tools = $PSScriptRoot
$data = if ($env:CF_DATA) { $env:CF_DATA } else { 'CirrusFlightData' }
$log = Join-Path $data 'thor_overnight.log'
function Step($name, [scriptblock]$body) {
    "$(Get-Date -Format s) START $name" | Out-File -Append -Encoding utf8 $log
    & $body
    "$(Get-Date -Format s) END   $name (exit $LASTEXITCODE)" | Out-File -Append -Encoding utf8 $log
}
Step 'photos: download' { python -P "$tools\build_thor_fine_tiles.py" --fetch --rings $Rings --workers 6 *> "$data\overnight_fetch.log" }
Step 'photos: encode + index' { python -P "$tools\build_thor_fine_tiles.py" --encode --index --rings $Rings --workers 4 *> "$data\overnight_encode.log" }
Step 'trees and buildings' { python -P "$tools\build_thor_objects.py" --workers 4 *> "$data\overnight_objects.log" }
Step 'APK' { python -P "$tools\build_android.py" *> "$data\overnight_apk.log" }
$sdk = if ($env:ANDROID_SDK) { $env:ANDROID_SDK } else { $env:ANDROID_HOME }
$adb = Join-Path $sdk 'platform-tools\adb.exe'
$devices = (& $adb devices) | Select-String -Pattern "`tdevice$"
if ($devices) {
    $apk = Join-Path (Split-Path $tools) 'build\android\3DMicroFlight-thor.apk'
    Step 'Thor: install + photos' { python -P "$tools\push_android_data.py" --only stream32 --install $apk *> "$data\overnight_push_photos.log" }
    Step 'Thor: objects' { python -P "$tools\push_android_data.py" --only objects *> "$data\overnight_push_objects.log" }
} else {
    "$(Get-Date -Format s) Thor not connected: copy later with push_android_data.py --only stream32 / objects and install the APK" | Out-File -Append -Encoding utf8 $log
}
"$(Get-Date -Format s) DONE" | Out-File -Append -Encoding utf8 $log
