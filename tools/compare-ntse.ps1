<#
Eagle Ear C vs NTSE parakeet-c: transcript byte-identity check.
Runs both executables on every WAV with the same model and thread count,
captures stdout as raw bytes, and compares SHA256 per file. With -NumDump
it also compares mel / encoder / token hashes from the two numdump probes.
Writes only hashes to the summary; transcripts stay in -OutDir.

  .\tools\compare-ntse.ps1 -Ref ..\_work\ref\parakeet-c.exe -Model D:\models\parakeet-tdt-0.6b-v2 `
      -Wav (Get-ChildItem D:\models\parakeet-tdt-0.6b-v2\samples\*.wav) -Threads 1,4 -OutDir ..\_work\cmp
#>
param(
  [Parameter(Mandatory)] [string]$Ref,
  [string]$Ee = "$PSScriptRoot\..\bin\eagle_ear_c.exe",
  [Parameter(Mandatory)] [string]$Model,
  [Parameter(Mandatory)] [string[]]$Wav,
  [int[]]$Threads = @(4),
  [Parameter(Mandatory)] [string]$OutDir,
  [string]$RefNumDump = "",
  [string]$EeNumDump = "$PSScriptRoot\..\bin\ee_numdump.exe",
  [switch]$NumDump,
  [switch]$Quiet
)
$ErrorActionPreference = 'Stop'
$Ref = (Resolve-Path $Ref).Path; $Ee = (Resolve-Path $Ee).Path; $EeNumDump = (Resolve-Path $EeNumDump).Path
if ($RefNumDump) { $RefNumDump = (Resolve-Path $RefNumDump).Path }
$Wav = @($Wav | ForEach-Object { (Resolve-Path -LiteralPath $_).Path })
New-Item -ItemType Directory -Force $OutDir | Out-Null
$OutDir = (Resolve-Path $OutDir).Path
function Run-Raw([string]$exe, [string[]]$a, [string]$outFile) {
  $psi = New-Object Diagnostics.ProcessStartInfo $exe
  $psi.Arguments = ($a | ForEach-Object { '"' + $_ + '"' }) -join ' '
  $psi.UseShellExecute = $false; $psi.CreateNoWindow = $true
  $psi.RedirectStandardOutput = $true; $psi.RedirectStandardError = $true
  $p = [Diagnostics.Process]::Start($psi)
  try { $p.PriorityClass = 'BelowNormal' } catch {}
  $ms = New-Object IO.MemoryStream
  $errTask = $p.StandardError.ReadToEndAsync()
  $p.StandardOutput.BaseStream.CopyTo($ms); $p.WaitForExit()
  [IO.File]::WriteAllBytes($outFile, $ms.ToArray())
  [pscustomobject]@{ Exit = $p.ExitCode; Err = $errTask.Result }
}
function Sha([string]$f) { (Get-FileHash -Algorithm SHA256 $f).Hash }
$rows = @(); $i = 0
foreach ($t in $Threads) {
  foreach ($w in $Wav) {
    $i++; $tag = '{0:D3}-t{1}' -f $i, $t
    $ro = Join-Path $OutDir "$tag.ref.txt"; $eo = Join-Path $OutDir "$tag.ee.txt"
    $r = Run-Raw $Ref @('--model', $Model, '--threads', "$t", '--timing', $w) $ro
    $e = Run-Raw $Ee  @('--model', $Model, '--threads', "$t", '--timing', $w) $eo
    $rh = Sha $ro; $eh = Sha $eo
    $rt = if ($r.Err -match 'total ([0-9.]+)s') { [double]$Matches[1] } else { $null }
    $et = if ($e.Err -match 'total ([0-9.]+)s') { [double]$Matches[1] } else { $null }
    $rows += [pscustomobject]@{ Wav = (Split-Path $w -Leaf); Threads = $t; RefExit = $r.Exit; EeExit = $e.Exit
      Bytes = (Get-Item $eo).Length; Identical = ($rh -eq $eh); RefSha = $rh; EeSha = $eh; RefTotalS = $rt; EeTotalS = $et }
  }
}
if ($NumDump -and $RefNumDump) {
  foreach ($t in $Threads) {
    $rn = Join-Path $OutDir "numdump-t$t.ref.txt"; $en = Join-Path $OutDir "numdump-t$t.ee.txt"
    Run-Raw $RefNumDump (@($Model, "$t") + $Wav) $rn | Out-Null
    Run-Raw $EeNumDump  (@($Model, "$t") + $Wav) $en | Out-Null
    $same = (Sha $rn) -eq (Sha $en)
    Write-Output ("numdump threads={0}: {1}" -f $t, $(if ($same) { 'IDENTICAL (audio, mel, encoder, tokens, frame stamps)' } else { 'DIFFERENT' }))
    if (-not $same) { Compare-Object (Get-Content $rn) (Get-Content $en) | Out-String | Write-Output }
  }
}
$rows | Export-Csv -NoTypeInformation (Join-Path $OutDir 'summary.csv')
if (-not $Quiet) { $rows | Format-Table Wav, Threads, RefExit, EeExit, Bytes, Identical, EeSha, RefTotalS, EeTotalS -AutoSize | Out-String -Width 250 | Write-Output }
$bad = @($rows | Where-Object { -not $_.Identical -or $_.RefExit -ne 0 -or $_.EeExit -ne 0 }).Count
Write-Output ("{0} runs, {1} byte-identical, {2} different or failed" -f $rows.Count, ($rows.Count - $bad), $bad)
exit $(if ($bad) { 1 } else { 0 })
