<#
Eagle Ear C: --stdio protocol smoke test (no window, no microphone).
Starts eagle_ear_c.exe --stdio hidden at BelowNormal, waits for READY, sends
PING, FILE <wav> (checks RESULT against -Expect when given), SIMFILE <wav>
(replays the WAV through the live dictation path in real time) then STOP,
and QUIT. Prints the protocol transcript minus LEVEL lines.
  .\tests\stdio_smoke.ps1 -Model models\parakeet-tdt-0.6b-v2 -Wav <wav> [-Expect <ref.txt>] [-Threads 4]
#>
param(
  [string]$Exe = "$PSScriptRoot\..\bin\eagle_ear_c.exe",
  [Parameter(Mandatory)] [string]$Model,
  [Parameter(Mandatory)] [string]$Wav,
  [string]$Expect = "",
  [int]$Threads = 4,
  [int]$TimeoutS = 120
)
$ErrorActionPreference = 'Stop'
$Exe = (Resolve-Path $Exe).Path; $Wav = (Resolve-Path -LiteralPath $Wav).Path
$psi = New-Object Diagnostics.ProcessStartInfo $Exe
$psi.Arguments = "--stdio --threads $Threads --model `"$Model`""
$psi.UseShellExecute = $false; $psi.CreateNoWindow = $true
$psi.RedirectStandardInput = $true; $psi.RedirectStandardOutput = $true; $psi.RedirectStandardError = $true
$psi.StandardOutputEncoding = [Text.Encoding]::UTF8
$p = [Diagnostics.Process]::Start($psi)
try { $p.PriorityClass = 'BelowNormal' } catch {}
$t0 = [Diagnostics.Stopwatch]::StartNew(); $fails = 0
function Wait-For([string]$prefix) {
  while ($t0.Elapsed.TotalSeconds -lt $TimeoutS) {
    $task = $p.StandardOutput.ReadLineAsync()
    if (-not $task.Wait([TimeSpan]::FromSeconds($TimeoutS))) { break }
    $l = $task.Result; if ($null -eq $l) { break }
    if (-not $l.StartsWith('LEVEL')) { Write-Output ('{0,7:N2}s <- {1}' -f $t0.Elapsed.TotalSeconds, $l) }
    if ($l.StartsWith($prefix)) { return $l }
  }
  Write-Output "TIMEOUT waiting for $prefix"; $script:fails++; return $null
}
# raw UTF-8 without a BOM (Windows PowerShell's StandardInput may add one)
function Send([string]$c) { Write-Output ('{0,7:N2}s -> {1}' -f $t0.Elapsed.TotalSeconds, $c); $b = (New-Object Text.UTF8Encoding $false).GetBytes($c + "`n"); $p.StandardInput.BaseStream.Write($b, 0, $b.Length); $p.StandardInput.BaseStream.Flush() }
Wait-For 'READY' | Out-Host
Send 'PING' | Out-Host; Wait-For 'PONG' | Out-Host
Send "FILE $Wav" | Out-Host
$res = Wait-For 'RESULT'; $res | Out-Host; Wait-For 'STAT' | Out-Host
if ($Expect) {
  $want = ([IO.File]::ReadAllText((Resolve-Path -LiteralPath $Expect).Path)).Trim()
  $last = @($res)[-1]   # Wait-For also echoes the line it read
  $got = if ($last -and $last.StartsWith('RESULT')) { $last.Substring(7).Trim() } else { '' }
  if ($got -ceq $want) { Write-Output 'PASS FILE result equals the reference text' } else { Write-Output "FAIL FILE result differs from the reference`n  want: $want`n  got:  $got"; $fails++ }
}
Send "SIMFILE $Wav" | Out-Host; Wait-For 'REC' | Out-Host
$audioS = (Get-Item -LiteralPath $Wav).Length / 32000.0
Start-Sleep -Milliseconds ([int](($audioS + 2.0) * 1000))
Send 'STOP' | Out-Host; Wait-For 'DONE' | Out-Host
Send 'QUIT' | Out-Host
if (-not $p.WaitForExit(15000)) { $p.Kill(); Write-Output 'FAIL did not exit after QUIT'; $fails++ } else { Write-Output "exit $($p.ExitCode)" }
Write-Output $(if ($fails) { "stdio smoke: $fails failure(s)" } else { 'stdio smoke: PASS' })
exit $fails
