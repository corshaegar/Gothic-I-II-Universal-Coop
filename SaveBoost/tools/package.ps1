# Builds the release folders from bin\ and config\:
#   dist\SaveBoost-Union\        Data\Plugins\SaveBoost.vdf (+ System\SaveBoost.ini) - for Gothic with Union
#   dist\SaveBoost-ohne-Union\   System\SaveBoostLauncher.exe, SaveBoost.dll, SaveBoost.ini - without Union
$ErrorActionPreference = 'Stop'
$base = Split-Path -Parent $PSScriptRoot
$bin = Join-Path $base "bin"
$dist = Join-Path $base "dist"
$ini = Join-Path $base "config\SaveBoost.ini"
$readme = Join-Path $base "config\LIESMICH.txt"

if (Test-Path $dist) { Remove-Item -LiteralPath $dist -Recurse -Force }
$union = Join-Path $dist "SaveBoost-Union"
$plain = Join-Path $dist "SaveBoost-ohne-Union"
$stage = Join-Path $base "obj\vdfroot"
if (Test-Path $stage) { Remove-Item -LiteralPath $stage -Recurse -Force }

# Union plugin: the DLL inside a VDF under SYSTEM\AUTORUN, settings as a normal file in System\
New-Item -ItemType Directory -Force (Join-Path $stage "SYSTEM\AUTORUN") | Out-Null
Copy-Item (Join-Path $bin "SaveBoost.dll") (Join-Path $stage "SYSTEM\AUTORUN\SAVEBOOST.DLL")
# the menu script (compiled by Union's zParserExtender into the menu scripts): source in UTF-8, the game reads
# Windows-1252 (umlauts) with Windows line ends. It must lie directly in SYSTEM\AUTORUN: only scripts there make
# Union load zParserExtender (SystemPack.ini [CORE] ParserExtenderAlwaysOn = false), like the scripts of other plugins.
$menuText = [IO.File]::ReadAllText((Join-Path $base "src\menu\SaveBoost_Menu.d"), [Text.Encoding]::UTF8)
$menuText = ($menuText -replace "`r`n", "`n") -replace "`n", "`r`n"
$cp1252 = [Text.Encoding]::GetEncoding(1252)
$menuBytes = $cp1252.GetBytes($menuText)
if ($cp1252.GetString($menuBytes) -ne $menuText) { throw "SaveBoost_Menu.d contains characters that Windows-1252 cannot hold" }
[IO.File]::WriteAllBytes((Join-Path $stage "SYSTEM\AUTORUN\SAVEBOOST_MENU.D"), $menuBytes)
New-Item -ItemType Directory -Force (Join-Path $union "Data\Plugins"), (Join-Path $union "System") | Out-Null
& (Join-Path $PSScriptRoot "vdfpack.ps1") -Root $stage -Out (Join-Path $union "Data\Plugins\SaveBoost.vdf") -Comment "SaveBoost - schnelleres Speichern fuer Gothic II"
Copy-Item $ini (Join-Path $union "System\SaveBoost.ini")

# without Union: launcher + DLL + settings in System\
New-Item -ItemType Directory -Force (Join-Path $plain "System") | Out-Null
Copy-Item (Join-Path $bin "SaveBoostLauncher.exe"), (Join-Path $bin "SaveBoost.dll") (Join-Path $plain "System")
Copy-Item $ini (Join-Path $plain "System\SaveBoost.ini")

Copy-Item $readme (Join-Path $dist "LIESMICH.txt")
Get-ChildItem $dist -Recurse -File | ForEach-Object { "{0,9}  {1}" -f $_.Length, $_.FullName.Substring($dist.Length + 1) }
