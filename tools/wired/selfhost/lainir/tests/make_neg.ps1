param(
  [string]$BasePath = "build/sum.lir",
  [string]$OutDir = "build/neg"
)
$ErrorActionPreference = "Stop"
function Add-Var($b, [uint64]$v) {
  while ($v -ge 128) {
    $b.Add([byte](($v -band 127) -bor 128))
    $v = $v -shr 7
  }
  $b.Add([byte]$v)
}
function Add-Str($b, [string]$s) {
  $bytes = [System.Text.Encoding]::ASCII.GetBytes($s)
  Add-Var $b ([uint64]$bytes.Length)
  foreach ($x in $bytes) { $b.Add($x) }
}
function Add-Ty($b, $t) {
  if ($t -is [int]) { $b.Add([byte]$t) } else {
    $b.Add([byte]$t[0]); Add-Var $b ([uint64]$t[1])
  }
}
function Make-Inst([int]$op, $ty, [uint64]$dst, [uint64]$a, [uint64]$b, [uint64]$c, [uint64]$imm, [uint64]$aux) {
  $f = 0
  if ($null -ne $ty) { $f = $f -bor 1 }
  if ($dst -ne 0) { $f = $f -bor 2 }
  if ($a -ne 0) { $f = $f -bor 4 }
  if ($b -ne 0) { $f = $f -bor 8 }
  if ($c -ne 0) { $f = $f -bor 16 }
  if ($imm -ne 0) { $f = $f -bor 32 }
  if ($aux -ne 0) { $f = $f -bor 64 }
  return @{ op = $op; f = $f; ty = $ty; dst = $dst; a = $a; b = $b; c = $c; imm = $imm; aux = $aux }
}
function Make-Module($insts, [uint64]$valCount, $retTy = 0, [uint64]$entry = 0) {
  $raw = New-Object System.Collections.Generic.List[byte]
  Add-Var $raw $entry
  Add-Var $raw 0
  Add-Var $raw 1
  Add-Str $raw "m"
  Add-Str $raw ""
  $raw.Add(0)
  Add-Ty $raw $retTy
  Add-Var $raw $valCount
  Add-Var $raw 0
  Add-Var $raw ([uint64]$insts.Count)
  foreach ($s in $insts) {
    $raw.Add([byte]$s.op)
    $raw.Add([byte]$s.f)
    if (($s.f -band 1) -ne 0) { Add-Ty $raw $s.ty }
    if (($s.f -band 2) -ne 0) { Add-Var $raw $s.dst }
    if (($s.f -band 4) -ne 0) { Add-Var $raw $s.a }
    if (($s.f -band 8) -ne 0) { Add-Var $raw $s.b }
    if (($s.f -band 16) -ne 0) { Add-Var $raw $s.c }
    if (($s.f -band 32) -ne 0) { Add-Var $raw $s.imm }
    if (($s.f -band 64) -ne 0) { Add-Var $raw $s.aux }
  }
  Add-Var $raw 0
  Add-Var $raw 0
  $magic = [System.Text.Encoding]::ASCII.GetBytes("LAINIR02")
  $all = New-Object System.Collections.Generic.List[byte]
  foreach ($x in $magic) { $all.Add($x) }
  $all.AddRange($raw)
  return $all.ToArray()
}
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
$baseBytes = [System.IO.File]::ReadAllBytes($BasePath)
$bad = [byte[]]$baseBytes.Clone(); $bad[0]=88; $bad[1]=88; $bad[2]=88; $bad[3]=88
[System.IO.File]::WriteAllBytes((Join-Path $OutDir "bad_magic.lir"), $bad)
[System.IO.File]::WriteAllBytes((Join-Path $OutDir "truncated.lir"), [byte[]]$baseBytes[0..9])
[System.IO.File]::WriteAllBytes((Join-Path $OutDir "truncated_compressed.lir"), [byte[]]$baseBytes[0..12])
[System.IO.File]::WriteAllBytes((Join-Path $OutDir "invalid_opcode.lir"), (Make-Module @((Make-Inst 250 $null 0 0 0 0 0 0)) 1))
[System.IO.File]::WriteAllBytes((Join-Path $OutDir "bad_jump.lir"), (Make-Module @((Make-Inst 70 $null 0 1 5 0 0 0)) 1))
[System.IO.File]::WriteAllBytes((Join-Path $OutDir "bad_slot.lir"), (Make-Module @((Make-Inst 0 9 5 0 0 0 7 0)) 1))
[System.IO.File]::WriteAllBytes((Join-Path $OutDir "div0.lir"), (Make-Module @(
  (Make-Inst 0 9 1 0 0 0 10 0),
  (Make-Inst 0 9 2 0 0 0 0 0),
  (Make-Inst 14 9 3 1 2 0 0 0),
  (Make-Inst 83 $null 0 3 0 0 0 0)
) 3))
[System.IO.File]::WriteAllBytes((Join-Path $OutDir "mem_oob.lir"), (Make-Module @(
  (Make-Inst 0 9 1 0 0 0 5000 0),
  (Make-Inst 52 9 2 1 0 0 1 0)
) 2))
[System.IO.File]::WriteAllBytes((Join-Path $OutDir "stack_overflow.lir"), (Make-Module @(
  (Make-Inst 60 $null 0 0 0 0 0 0)
) 0))
Write-Output "generated $OutDir"
Get-ChildItem $OutDir | ForEach-Object { Write-Output ($_.Name + " " + $_.Length) }
