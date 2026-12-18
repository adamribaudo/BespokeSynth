<#
.SYNOPSIS
Render a Bespoke project offline into mix.wav plus one wav per sound source, in parallel.

.DESCRIPTION
Asks Bespoke for the project's sound sources (enabled modules that send audio and receive none: synths,
samplers, instrument plugins), then renders the mix and each source alone, each in its own Bespoke with no
audio device, several at once, using Bespoke's --list-sources, --render and --solo options. A stem is its source through everything it feeds, shared effects included.
Writes 32-bit float wavs and stems.txt, which says which chain each file is.

Every render starts from the project as saved, so the files line up. Modules with randomness in them (some
resonators, chance sequencers) make each render a little different, so the stems add up to the mix only
roughly. Sound from the sound card's inputs, untrusted scripts and things that wait for a click (sample
players, loopers you record into) come out silent.

.EXAMPLE
scripts\windows\render-stems.cmd "$env:USERPROFILE\Documents\BespokeSynth\savestate\song.bsk" 16bars

.EXAMPLE
scripts\windows\render-stems.cmd song.bsk 30 -Out D:\stems\song -Jobs 4 -Prefs userprefs-48k.json
#>
param(
   [Parameter(Mandatory)] [string] $Patch,
   # seconds ("30") or bars at the project's tempo ("16bars")
   [Parameter(Mandatory)] [string] $Length,
   # default: <Bespoke data folder>\recordings\<project name> stems
   [string] $Out,
   # how many Bespokes run at once (default: half the cpu cores)
   [int] $Jobs = [Math]::Max(1, [int]([Environment]::ProcessorCount / 2)),
   # seconds before a render that hasn't finished is stopped
   [int] $Timeout = 600,
   # a prefs file other than userprefs.json (its sample rate, buffer size and oversampling apply; no device opens)
   [string] $Prefs,
   # default: this checkout's Release build
   [string] $Exe
)
$ErrorActionPreference = "Stop"

$Data = if ($env:BESPOKE_DATA_DIR) { $env:BESPOKE_DATA_DIR } else { Join-Path $env:USERPROFILE "Documents\BespokeSynth" }
# windows powershell doesn't set $PSScriptRoot yet when parameter defaults are worked out
if (-not $Exe) { $Exe = Join-Path $PSScriptRoot "..\..\build\Source\BespokeSynth_artefacts\Release\BespokeSynth.exe" }
if (-not (Test-Path $Exe)) { throw "No Bespoke at ${Exe}: build it, or give its path with -Exe" }
$Exe = (Resolve-Path $Exe).Path

$Patch = (Resolve-Path $Patch).Path
if (-not $Out) { $Out = Join-Path $Data ("recordings\" + [IO.Path]::GetFileNameWithoutExtension($Patch) + " stems") }
New-Item -ItemType Directory -Force $Out | Out-Null
$Out = (Resolve-Path $Out).Path

# bespoke looks a relative prefs path up in its data folder
$PrefsArg = @()
if ($Prefs) { $PrefsArg = @("`"$Prefs`"") }

$Meanings = @{ 0 = "ok"; 1 = "failed"; 2 = "silent"; 3 = "no such source"; 4 = "project didn't load" }
function Start-Bespoke([string[]] $RenderArgs) {
   $quoted = @($RenderArgs | ForEach-Object { '"' + $_ + '"' }) + $PrefsArg + @("`"$Patch`"")
   $proc = Start-Process $Exe -ArgumentList $quoted -WindowStyle Minimized -PassThru
   $null = $proc.Handle # hold the handle now, or ExitCode can come back empty once it has exited
   $proc
}
function Get-Outcome($Process) {
   if (-not $Process.HasExited) { return "timed out" }
   $code = $Process.ExitCode
   if ($Meanings.ContainsKey($code)) { return $Meanings[$code] }
   return "crashed (0x{0:X8})" -f $code
}

$started = Get-Date
$list = Join-Path $Out "sources.tmp"
Remove-Item $list -ErrorAction SilentlyContinue
$p = Start-Bespoke @("--list-sources", $list)
if (-not $p.WaitForExit($Timeout * 1000)) { Stop-Process -Id $p.Id -Force }
$outcome = Get-Outcome $p
if ($outcome -ne "ok" -or -not (Test-Path $list)) { throw "Couldn't list the sound sources of ${Patch}: $outcome" }
$sources = @(Get-Content $list | Where-Object { $_ } | ForEach-Object {
   $path, $chain = $_ -split "`t", 2
   [pscustomobject]@{ Path = $path; Chain = $chain }
})
Remove-Item $list

$renders = @([pscustomobject]@{ File = "mix.wav"; Solo = $null; Chain = "everything" })
$n = 0
foreach ($s in $sources) {
   $n++
   $safe = ($s.Path -replace '~', '-') -replace '[\\/:*?"<>|]', '_'
   $renders += [pscustomobject]@{ File = ("{0:D2}_{1}.wav" -f $n, $safe); Solo = $s.Path; Chain = $s.Chain }
}
Write-Host "$($sources.Count) sound sources in $([IO.Path]::GetFileName($Patch)); rendering $($renders.Count) files, $Jobs at a time"

$queue = [Collections.Generic.Queue[object]]::new($renders)
$running = @()
while ($queue.Count -gt 0 -or $running.Count -gt 0) {
   while ($queue.Count -gt 0 -and $running.Count -lt $Jobs) {
      $r = $queue.Dequeue()
      $renderArgs = @("--render", $Length, (Join-Path $Out $r.File))
      if ($r.Solo) { $renderArgs += @("--solo", $r.Solo) }
      $r | Add-Member -NotePropertyName Process -NotePropertyValue (Start-Bespoke $renderArgs) -Force
      $r | Add-Member -NotePropertyName Started -NotePropertyValue (Get-Date) -Force
      $running += $r
   }
   Start-Sleep -Milliseconds 250
   foreach ($r in @($running)) {
      if (-not $r.Process.HasExited -and ((Get-Date) - $r.Started).TotalSeconds -gt $Timeout) {
         Stop-Process -Id $r.Process.Id -Force
         $r.Process.WaitForExit()
      }
      if ($r.Process.HasExited) {
         $r | Add-Member -NotePropertyName Outcome -NotePropertyValue (Get-Outcome $r.Process) -Force
         Write-Host ("  {0,-28} {1}" -f $r.File, $r.Outcome)
         $running = @($running | Where-Object { $_ -ne $r })
      }
   }
}

$lines = @("project: $Patch", "length: $Length")
foreach ($r in $renders) {
   $note = if ($r.Outcome -eq "ok") { "" } else { "  [$($r.Outcome)]" }
   $lines += "$($r.File): $($r.Chain)$note"
}
[IO.File]::WriteAllLines((Join-Path $Out "stems.txt"), $lines)
Write-Host ("Done in {0:N0} s: {1}" -f ((Get-Date) - $started).TotalSeconds, $Out)
if (@($renders | Where-Object { $_.Outcome -notin "ok", "silent" }).Count -gt 0) { exit 1 }
