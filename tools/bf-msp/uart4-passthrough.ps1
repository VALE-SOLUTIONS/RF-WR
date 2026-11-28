# Bridge the FC's USB to UART4 (serialpassthrough), then test each wire direction separately.
$fc = New-Object System.IO.Ports.SerialPort COM36, 115200
$fc.ReadTimeout = 200; $fc.WriteTimeout = 3000; $fc.DtrEnable = $true
$fc.Open()
$fc.Write("#`r`n"); Start-Sleep -Milliseconds 1200; $null = $fc.ReadExisting()
# A numeric id is Betaflight's 0-based port number (4 = UART5), so name the port.
$fc.Write("serialpassthrough UART4 115200`r`n"); Start-Sleep -Milliseconds 800
$reply = $fc.ReadExisting()
"CLI: " + (($reply -split "`r?`n" | Where-Object { $_ -match 'assthrough|Port|Fail|Invalid|UART' }) -join ' / ')

# 1. XIAO -> FC RX4: collect 5 s of whatever the XIAO transmits.
$buf = New-Object System.Collections.Generic.List[byte]
$end = (Get-Date).AddSeconds(5)
while ((Get-Date) -lt $end) { while ($fc.BytesToRead) { $buf.Add([byte]$fc.ReadByte()) }; Start-Sleep -Milliseconds 20 }
$a = $buf.ToArray()
$v2 = 0; $v1 = 0
for ($i = 0; $i + 2 -lt $a.Length; $i++) {
    if ($a[$i] -eq 0x24 -and $a[$i+1] -eq 0x58 -and $a[$i+2] -eq 0x3C) { $v2++ }
    if ($a[$i] -eq 0x24 -and $a[$i+1] -eq 0x4D -and $a[$i+2] -eq 0x3C) { $v1++ }
}
"XIAO -> FC: {0} bytes in 5 s, {1} MSP2 text frames, {2} VTX requests" -f $a.Length, $v2, $v1
if ($a.Length) { $txt = -join ($a | ForEach-Object { if ($_ -ge 32 -and $_ -lt 127) { [char]$_ } else { '.' } }); "  sample: " + $txt.Substring(0, [Math]::Min(120, $txt.Length)) }

# 2. FC TX4 -> XIAO: send a valid MSP_VTX_CONFIG reply claiming 5800 MHz, SmartAudio.
[byte[]]$pl = 3, 0, 0, 0, 0, 0xA8, 0x16, 1, 0      # type, band, ch, power, pit, freq 5800 LE, ready, lpd
[byte[]]$f = New-Object byte[] (6 + $pl.Length)
$f[0] = 0x24; $f[1] = 0x4D; $f[2] = 0x3E; $f[3] = $pl.Length; $f[4] = 88
[Array]::Copy($pl, 0, $f, 5, $pl.Length)
$crc = 0; for ($k = 3; $k -lt 5 + $pl.Length; $k++) { $crc = $crc -bxor $f[$k] }
$f[5 + $pl.Length] = $crc
for ($n = 0; $n -lt 3; $n++) { $fc.Write($f, 0, $f.Length); Start-Sleep -Milliseconds 300 }
$fc.Close()

$x = New-Object System.IO.Ports.SerialPort COM34, 115200
$x.DtrEnable = $false; $x.RtsEnable = $false; $x.ReadTimeout = 300; $x.WriteTimeout = 3000
$x.Open(); $x.Write("RWR OWN?`n")
$end = (Get-Date).AddSeconds(3)
while ((Get-Date) -lt $end) { try { $r = $x.ReadLine(); if ($r -match 'RWR OWN') { "FC -> XIAO: $r" } } catch {} }
$x.Close()
