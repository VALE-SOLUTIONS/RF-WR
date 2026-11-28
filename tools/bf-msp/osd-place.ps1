# Place Betaflight Custom message 1-4 (OSD elements 81-84) over MSP and save, then read back.
param([string]$Port = 'COM36')
$p = New-Object System.IO.Ports.SerialPort $Port, 115200
$p.ReadTimeout = 300; $p.WriteTimeout = 3000; $p.DtrEnable = $true
$p.Open()

function Get-Crc8([byte[]]$b, [int]$from, [int]$to) {
    $c = 0
    for ($i = $from; $i -lt $to; $i++) {
        $c = $c -bxor $b[$i]
        for ($j = 0; $j -lt 8; $j++) { if ($c -band 0x80) { $c = (($c -shl 1) -bxor 0xD5) -band 0xFF } else { $c = ($c -shl 1) -band 0xFF } }
    }
    $c
}

# MSP v2 request/response; returns the reply payload, throws on error or timeout.
function Invoke-Msp([int]$cmd, [byte[]]$payload = @()) {
    $p.DiscardInBuffer()
    $n = $payload.Length
    [byte[]]$f = New-Object byte[] (9 + $n)
    $f[0] = 0x24; $f[1] = 0x58; $f[2] = 0x3C; $f[3] = 0
    $f[4] = $cmd -band 0xFF; $f[5] = $cmd -shr 8; $f[6] = $n -band 0xFF; $f[7] = $n -shr 8
    [Array]::Copy($payload, 0, $f, 8, $n)
    $f[8 + $n] = Get-Crc8 $f 3 (8 + $n)
    $p.Write($f, 0, $f.Length)
    $buf = New-Object System.Collections.Generic.List[byte]
    $end = (Get-Date).AddSeconds(3)
    while ((Get-Date) -lt $end) {
        while ($p.BytesToRead) { $buf.Add([byte]$p.ReadByte()) }
        $s = -1
        for ($i = 0; $i + 2 -lt $buf.Count; $i++) { if ($buf[$i] -eq 0x24 -and $buf[$i+1] -eq 0x58 -and ($buf[$i+2] -eq 0x3E -or $buf[$i+2] -eq 0x21)) { $s = $i; break } }
        if ($s -ge 0 -and $buf.Count -ge $s + 8) {
            if ($buf[$s+2] -eq 0x21) { throw "MSP ${cmd}: FC returned an error" }
            $size = [int]$buf[$s+6] -bor ([int]$buf[$s+7] -shl 8)
            if ($buf.Count -ge $s + 9 + $size) {
                $arr = $buf.ToArray()
                if ((Get-Crc8 $arr ($s + 3) ($s + 8 + $size)) -ne $arr[$s+8+$size]) { throw "MSP ${cmd}: bad CRC" }
                return ,($buf.GetRange($s + 8, $size).ToArray())
            }
        }
        Start-Sleep -Milliseconds 20
    }
    throw "MSP ${cmd}: no reply"
}

function Get-OsdItems {
    $d = Invoke-Msp 84
    $count = $d[7]
    ,(@(for ($i = 0; $i -lt $count; $i++) { [int]$d[10 + 2*$i] -bor ([int]$d[11 + 2*$i] -shl 8) }))
}

$before = Get-OsdItems
if ($before.Count -ne 98 -or $before[21] -ne 14665) { throw "Unexpected OSD layout (items=$($before.Count), item21=$($before[21])); not writing." }

$profiles = 0x3800  # visible in OSD profiles 1-3, like the existing elements
$place = @(@(81, 1, 11), @(84, 17, 11), @(82, 1, 12), @(83, 17, 12))   # element, x, y
foreach ($e in $place) {
    $addr, $x, $y = $e
    if ($null -eq $x -or $null -eq $y) { throw "missing position for element $addr" }
    $v = ($x -band 0x1F) -bor (($y -band 0x1F) -shl 5) -bor $profiles
    [byte[]]$pl = $addr, ($v -band 0xFF), ($v -shr 8), 1   # element, position u16, screen 1 (in-flight OSD)
    $null = Invoke-Msp 85 $pl
    "set element $addr -> x=$x y=$y (value $v)"
}
$null = Invoke-Msp 250   # MSP_EEPROM_WRITE: save
"saved"

$after = Get-OsdItems
"read back 81..84: $($after[81..84] -join ', ')"
$changed = @(for ($i = 0; $i -lt $after.Count; $i++) { if ($after[$i] -ne $before[$i]) { $i } })
"elements changed: $($changed -join ', ')"
try { $p.Close() } catch {}
