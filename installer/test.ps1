# Installs, starts, updates and removes a trial version in a scratch folder. Nothing appears on the screen or in the Start menu.
$ErrorActionPreference = 'Stop'
$base = (Resolve-Path "$PSScriptRoot\..").Path
if (!$env:Qt6_ROOT) { . "$base\..\local.ps1" }
$offscreen = "$env:Qt6_ROOT\plugins\platforms"
$work = "$base\build\trial-$([guid]::NewGuid())"
New-Item -ItemType Directory -Path "$work\profile\Lichess Downloader" -Force | Out-Null
$app = "$work\app"
$key = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\{BF5F6469-2C68-43AA-9243-9834690648B6}_is1'
$script:bad = 0
function Assert($what, [bool]$ok) { if ($ok) { "ok    $what" } else { $script:bad++; "FAIL  $what" } }
function Invoke-Quietly($program, $arguments) { (Start-Process $program $arguments -PassThru -Wait -WindowStyle Hidden).ExitCode }
$setup = & "$PSScriptRoot\build.ps1" -Trial -Out $work
$quiet = "/VERYSILENT /SUPPRESSMSGBOXES /NORESTART /DIR=`"$app`""
try {
    # Open: nothing is changed.
    $mutex = [Threading.Mutex]::new($false, 'Oberon.LichessDownloader.Test')
    $code = Invoke-Quietly $setup $quiet
    Assert 'refuses while the program is open' ($code -ne 0 -and !(Test-Path "$app\LichessDownloader.exe"))
    $mutex.Dispose()

    Assert 'installs' ((Invoke-Quietly $setup $quiet) -eq 0 -and (Test-Path "$app\LichessDownloader.exe"))
    foreach ($f in 'LICENSE.txt', 'NOTICE.md', 'LGPL-3.0-only.txt', 'GPL-3.0-only.txt', 'Qt-third-party.txt', 'Zstandard.txt') {
        Assert "licences\$f" (Test-Path "$app\licences\$f")
    }
    $entry = Get-ItemProperty $key
    $version = (Get-Item "$app\LichessDownloader.exe").VersionInfo.ProductVersion
    Assert 'is listed among the installed apps' ($entry.DisplayName -eq 'Lichess Downloader Test' -and $entry.DisplayVersion -eq $version)
    $link = (New-Object -ComObject WScript.Shell).CreateShortcut("$app\start\Lichess Downloader Test.lnk")
    Assert 'the shortcut opens it' ($link.TargetPath -eq "$app\LichessDownloader.exe" -and $link.WorkingDirectory -eq $app)
    $folder = (New-Object -ComObject Shell.Application).Namespace("$app\start")
    Assert 'the shortcut has its identity' ($folder.ParseName('Lichess Downloader Test.lnk').ExtendedProperty('System.AppUserModel.ID') -eq 'Oberon.LichessDownloader.Test')

    # Without developer tools, as on another computer. Only the off-screen part of Qt comes from outside.
    $before = $env:Path, $env:LOCALAPPDATA
    try {
        $env:Path = "$env:SystemRoot\System32;$env:SystemRoot"
        $env:QT_QPA_PLATFORM_PLUGIN_PATH = $offscreen
        $env:QT_QPA_PLATFORM = 'offscreen:configfile=screen.json'
        $env:QT_QPA_FONTDIR = "$base\build\windows-msvc-release\fonts"
        $env:LOCALAPPDATA = "$work\profile"
        $p = Start-Process "$app\LichessDownloader.exe" "--smoke-test `"$work\pictures`"" -WorkingDirectory "$base\tests" -PassThru -Wait
        Assert 'works, off screen, with nothing else on the path' ($p.ExitCode -eq 0)
        Assert 'a check leaves the settings alone' (!(Get-ChildItem "$work\profile\Lichess Downloader"))
        $found = & "$app\lichess-cli.exe" count "$base\tests\data\games.pgn.zst" --mate
        Assert 'the command line unpacks and filters' ("$found" -match 'of 9 games')
    } finally { $env:Path, $env:LOCALAPPDATA = $before; Remove-Item Env:QT_QPA_PLATFORM_PLUGIN_PATH, Env:QT_QPA_PLATFORM, Env:QT_QPA_FONTDIR }
    Assert 'has the part of Qt for a real window' (Test-Path "$app\platforms\qwindows.dll")

    # An update repairs what is damaged and clears out what is old.
    Set-Content "$work\profile\Lichess Downloader\settings.ini" '[General]'
    Remove-Item "$app\Qt6Core.dll"
    Set-Content "$app\licences\old.txt" 'x'
    Assert 'updates' ((Invoke-Quietly $setup $quiet) -eq 0 -and (Test-Path "$app\Qt6Core.dll") -and !(Test-Path "$app\licences\old.txt"))

    $mutex = [Threading.Mutex]::new($false, 'Oberon.LichessDownloader.Test')
    Invoke-Quietly "$app\unins000.exe" '/VERYSILENT /SUPPRESSMSGBOXES /NORESTART' | Out-Null
    Assert 'is not removed while it is open' (Test-Path "$app\LichessDownloader.exe")
    $mutex.Dispose()
    Invoke-Quietly "$app\unins000.exe" '/VERYSILENT /SUPPRESSMSGBOXES /NORESTART' | Out-Null
    for ($i = 0; $i -lt 50 -and (Test-Path $app); $i++) { Start-Sleep -Milliseconds 200 }
    Assert 'is removed completely' (!(Test-Path $app) -and !(Test-Path $key))
    Assert 'settings stay' (Test-Path "$work\profile\Lichess Downloader\settings.ini")
} finally {
    if (Test-Path "$app\unins000.exe") { Invoke-Quietly "$app\unins000.exe" '/VERYSILENT /SUPPRESSMSGBOXES /NORESTART' | Out-Null; Start-Sleep 2 }
    Remove-Item -LiteralPath $work -Recurse -ErrorAction SilentlyContinue
}
if ($script:bad) { throw "$($script:bad) failed." }
'All as expected.'
