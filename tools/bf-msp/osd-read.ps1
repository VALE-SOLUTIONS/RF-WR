# Read Betaflight OSD element positions over MSP (MSP_OSD_CONFIG = 84) and over the CLI.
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

# MSP v2 (16-bit length): $X< flag cmd(u16) size(u16) payload crc8
function Read-Msp([int]$cmd) {
    $p.DiscardInBuffer()
    [byte[]]$f = 0x24, 0x58, 0x3C, 0, ($cmd -band 0xFF), ($cmd -shr 8), 0, 0, 0
    $f[8] = Get-Crc8 $f 3 8
    $p.Write($f, 0, $f.Length)
    $buf = New-Object System.Collections.Generic.List[byte]
    $end = (Get-Date).AddSeconds(2)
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

$d = Read-Msp 84
$count = $d[7]
$items = for ($i = 0; $i -lt $count; $i++) { [int]$d[10 + 2*$i] -bor ([int]$d[11 + 2*$i] -shl 8) }
"MSP: flags=0x{0:X2} video={1} items={2}" -f $d[0], $d[1], $count
"MSP item[21] (warnings) = $($items[21])"
"MSP items[81..84] (custom msg 1-4) = $($items[81..84] -join ', ')"
$items -join ',' | Set-Content -Encoding ascii "$PSScriptRoot\osd-items.txt"

# CLI: names of the visible elements and their x,y (profile 1 bit = 0x800).
$p.Write("#`r`n"); Start-Sleep -Milliseconds 1200; $null = $p.ReadExisting()
$p.Write("get _pos`r`n"); $out = ''; $end = (Get-Date).AddSeconds(4)
while ((Get-Date) -lt $end) { $out += $p.ReadExisting(); Start-Sleep -Milliseconds 50 }
"--- visible elements (profile 1): name x,y"
foreach ($l in $out -split "`r?`n") {
    if ($l -match '^(osd_\w+_pos) = (\d+)') {
        $v = [int]$matches[2]
        if ($v -band 0x800) {
            $x = ($v -band 0x1F) -bor ((($v -shr 10) -band 1) -shl 5); $y = ($v -shr 5) -band 0x1F
            "{0,-30} {1,2},{2,2}" -f $matches[1], $x, $y
        }
    }
}
$p.Write("exit`r`n"); Start-Sleep 1
try { $p.Close() } catch {}
