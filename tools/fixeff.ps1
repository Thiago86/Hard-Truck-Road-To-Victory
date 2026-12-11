param([string]$Path)
# Liga a opcao "Drops" (gotas de chuva, bit 2) em [EFFECTS] eff= do truck.ini, sem mexer nas outras opcoes
if (-not (Test-Path -LiteralPath $Path)) { exit 0 }
$lines = @(Get-Content -LiteralPath $Path)
$out = New-Object System.Collections.Generic.List[string]
$inEff = $false; $done = $false; $sawEff = $false
foreach ($l in $lines) {
  if ($l -match '^\s*\[(.+?)\]') {
    if ($inEff -and -not $done) { $out.Add("eff=1023"); $done = $true }
    $inEff = ($Matches[1].Trim() -ieq 'EFFECTS'); if ($inEff) { $sawEff = $true }
  } elseif ($inEff -and $l -match '^\s*eff\s*=\s*(\d+)') {
    $v = [int]$Matches[1] -bor 2
    $out.Add("eff=$v"); $done = $true
    continue
  }
  $out.Add($l)
}
if ($inEff -and -not $done) { $out.Add("eff=1023"); $done = $true }
if (-not $sawEff) { $out.Add("[EFFECTS]"); $out.Add("eff=1023") }
Set-Content -LiteralPath $Path -Value $out -Encoding ASCII
