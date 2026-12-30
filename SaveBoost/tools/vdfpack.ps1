param(
    [Parameter(Mandatory)][string]$Root,     # folder whose content goes into the archive (e.g. ...\SYSTEM\AUTORUN\X.DLL)
    [Parameter(Mandatory)][string]$Out,      # .vdf file to write
    [string]$Comment = ""
)
# Packs a folder into a Gothic II VDF volume (the format Union and the game read from Data\ and Data\Plugins\):
# 256-byte comment (0x1A padded), signature "PSVDSC_V2.00\n\r\n\r", 6 header fields, then a catalog of 80-byte
# entries (directories: flag 0x80000000 and the index of their first child; files: data offset; the last entry of
# each directory level has flag 0x40000000), then the file data.
$ErrorActionPreference = 'Stop'
$Root = (Resolve-Path $Root).Path.TrimEnd('\')
$enc = [System.Text.Encoding]::GetEncoding(1252)

$entries = New-Object System.Collections.ArrayList
function Add-Block([string]$dir) {
    $start = $entries.Count
    $subdirs = @(Get-ChildItem -LiteralPath $dir -Directory | Sort-Object Name)
    $files = @(Get-ChildItem -LiteralPath $dir -File | Sort-Object Name)
    foreach ($d in $subdirs) { [void]$entries.Add([pscustomobject]@{ Name = $d.Name.ToUpper(); Dir = $true; Path = $d.FullName; Off = 0; Size = 0; Last = $false }) }
    foreach ($f in $files) { [void]$entries.Add([pscustomobject]@{ Name = $f.Name.ToUpper(); Dir = $false; Path = $f.FullName; Off = 0; Size = [uint32]$f.Length; Last = $false }) }
    if ($entries.Count -eq $start) { throw "empty folder in archive: $dir" }
    $entries[$entries.Count - 1].Last = $true
    return $start
}
$queue = New-Object System.Collections.Queue
$first = Add-Block $Root
for ($i = $first; $i -lt $entries.Count; $i++) { if ($entries[$i].Dir) { $queue.Enqueue($i) } }
while ($queue.Count) {
    $i = $queue.Dequeue()
    $s = Add-Block $entries[$i].Path
    $entries[$i].Off = [uint32]$s
    for ($k = $s; $k -lt $entries.Count; $k++) { if ($entries[$k].Dir -and -not $queue.Contains($k) -and $entries[$k].Off -eq 0) { $queue.Enqueue($k) } }
}
foreach ($e in $entries) { if ($e.Name.Length -gt 64) { throw "name too long: $($e.Name)" } }

$dataStart = 296 + 80 * $entries.Count
$pos = [uint32]$dataStart
$numFiles = 0
foreach ($e in $entries) { if (-not $e.Dir) { $e.Off = $pos; $pos += $e.Size; $numFiles++ } }
$dataSize = [uint32]($pos - $dataStart)
$now = Get-Date
$dosTime = [uint32]((($now.Year - 1980) -shl 25) -bor ($now.Month -shl 21) -bor ($now.Day -shl 16) -bor ($now.Hour -shl 11) -bor ($now.Minute -shl 5) -bor [int]($now.Second / 2))

$ms = New-Object System.IO.MemoryStream
$bw = New-Object System.IO.BinaryWriter($ms)
$c = New-Object byte[] 256
for ($i = 0; $i -lt 256; $i++) { $c[$i] = 0x1A }
$cb = $enc.GetBytes($Comment)
[Array]::Copy($cb, $c, [Math]::Min($cb.Length, 255))
$bw.Write($c)
$bw.Write($enc.GetBytes("PSVDSC_V2.00`n`r`n`r"))
$bw.Write([uint32]$entries.Count); $bw.Write([uint32]$numFiles); $bw.Write($dosTime)
$bw.Write($dataSize); $bw.Write([uint32]296); $bw.Write([uint32]80)
foreach ($e in $entries) {
    $n = New-Object byte[] 64
    for ($i = 0; $i -lt 64; $i++) { $n[$i] = 0x20 }
    $nb = $enc.GetBytes($e.Name)
    [Array]::Copy($nb, $n, $nb.Length)
    $bw.Write($n)
    $bw.Write([uint32]$e.Off)
    $bw.Write([uint32]$e.Size)
    $type = [uint32]0
    if ($e.Dir) { $type = $type -bor [uint32]2147483648 }
    if ($e.Last) { $type = $type -bor [uint32]1073741824 }
    $bw.Write([uint32]$type)
    $bw.Write([uint32]$(if ($e.Dir) { 0 } else { 0x20 }))
}
foreach ($e in $entries) { if (-not $e.Dir) { $bw.Write([System.IO.File]::ReadAllBytes($e.Path)) } }
$bw.Flush()
[System.IO.File]::WriteAllBytes($Out, $ms.ToArray())
"{0}: {1} entries, {2} files, {3} bytes" -f $Out, $entries.Count, $numFiles, $ms.Length
