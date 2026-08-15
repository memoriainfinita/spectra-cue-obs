# SPDX-License-Identifier: GPL-3.0
# The other end of the wire for the serial live smoke, driven a line at a time
# over stdin so it can stay open across the plugin's actions. Four of the checks
# need that: holding a port so the host's open fails, holding RTS low so the
# host's write times out, receiving what the host wrote, and sending what the
# host must receive.
#
# One line in, exactly one line out, always: the smoke reads a single line per
# command, and a command that printed two would desynchronise every command
# after it.
$ErrorActionPreference = "Stop"
$ports = @{}

function Reply($text) { Write-Output $text; [Console]::Out.Flush() }

while ($true) {
    $line = [Console]::In.ReadLine()
    if ($null -eq $line) { break }
    $line = $line.Trim()
    if (-not $line) { continue }
    $parts = $line.Split(" ", 3)
    $cmd = $parts[0]

    try {
        switch ($cmd) {
            "quit" {
                foreach ($p in $ports.Values) { if ($p.IsOpen) { $p.Close() } }
                Reply "BYE"
                exit 0
            }
            "open" {
                # open <PORT> [handshake]
                $name = $parts[1]
                $hs = if ($parts.Count -gt 2) { $parts[2] } else { "None" }
                $p = New-Object System.IO.Ports.SerialPort($name, 115200, "None", 8, "One")
                $p.Handshake = $hs
                $p.ReadTimeout = 500
                $p.WriteTimeout = 1000
                $p.Open()
                $ports[$name] = $p
                Reply "OPENED $name"
            }
            "close" {
                $name = $parts[1]
                if ($ports.ContainsKey($name)) {
                    if ($ports[$name].IsOpen) { $ports[$name].Close() }
                    $ports[$name].Dispose()
                    $ports.Remove($name)
                    Reply "CLOSED $name"
                } else { Reply "CLOSED $name (no estaba abierto)" }
            }
            "write" {
                # write <PORT> <text>
                $name = $parts[1]
                $ports[$name].Write($parts[2])
                Reply "WROTE $($parts[2].Length)"
            }
            "read" {
                # Whatever arrived so far, as decimal byte codes: the host sends
                # bytes and the smoke asserts bytes.
                $name = $parts[1]
                $n = $ports[$name].BytesToRead
                if ($n -eq 0) { Reply "BYTES" }
                else {
                    $buf = New-Object byte[] $n
                    [void]$ports[$name].Read($buf, 0, $n)
                    Reply ("BYTES " + ($buf -join ","))
                }
            }
            "rts" {
                # rts <PORT> <0|1> -- drives the other end's CTS through the
                # pair's null-modem crossover, verified before this smoke existed.
                $name = $parts[1]
                $ports[$name].RtsEnable = ($parts[2] -eq "1")
                Reply "RTS $($parts[2])"
            }
            "cts" {
                $name = $parts[1]
                Reply "CTS $($ports[$name].CtsHolding)"
            }
            "tryopen" {
                # Can this process take the port right now? Used after the host
                # is meant to have let go of it -- an assertion about the handle
                # being released, not about anything the panel says.
                $name = $parts[1]
                try {
                    $t = New-Object System.IO.Ports.SerialPort($name, 115200, "None", 8, "One")
                    $t.Open(); $t.Close(); $t.Dispose()
                    Reply "TRYOPEN ok"
                } catch { Reply "TRYOPEN denied" }
            }
            default { Reply "ERR unknown command: $cmd" }
        }
    } catch {
        Reply ("ERR " + ($_.Exception.Message -replace "`r?`n", " "))
    }
}
