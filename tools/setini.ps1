param([string]$Path,[string]$Key,[string]$Value)
# Define (ou remove, se Value vazio) uma chave dentro da secao [ENV] do truck.ini
if (-not (Test-Path -LiteralPath $Path)) { exit 0 }
$lines = @(Get-Content -LiteralPath $Path)
$out = New-Object System.Collections.Generic.List[string]
$inEnv = $false; $done = $false; $sawEnv = $false
foreach ($l in $lines) {
  if ($l -match '^\s*\[(.+?)\]') {
    if ($inEnv -and -not $done -and $Value) { $out.Add("$Key=$Value"); $done = $true }
    $inEnv = ($Matches[1].Trim() -ieq 'ENV'); if ($inEnv) { $sawEnv = $true }
  } elseif ($inEnv -and $l -match ('^\s*' + [regex]::Escape($Key) + '\s*=')) {
    if ($Value -and -not $done) { $out.Add("$Key=$Value"); $done = $true }
    continue
  }
  $out.Add($l)
}
if ($inEnv -and -not $done -and $Value) { $out.Add("$Key=$Value"); $done = $true }
if (-not $sawEnv -and $Value) { $out.Insert(0, "[ENV]"); $out.Insert(1, "$Key=$Value") }
Set-Content -LiteralPath $Path -Value $out -Encoding ASCII
