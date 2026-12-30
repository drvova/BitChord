# Opens the packed app as a person does, on Windows:  opens.ps1 FOLDER PICTURES
# From a double click; after a try that broke down; and without the parts that belong beside it.
param($folder, $seen)
Add-Type -AssemblyName System.Windows.Forms, System.Drawing
$folder = (Resolve-Path $folder).Path
$kept = "$env:LOCALAPPDATA\BitChord"
$script:bad = 0
New-Item -ItemType Directory -Force $seen | Out-Null
$seen = (Resolve-Path $seen).Path
function Should($what, $so) { if ($so) { "ok    $what" } else { "BAD   $what"; $script:bad++ } }
function Shot($name) {
    try {
        $b = [System.Windows.Forms.SystemInformation]::VirtualScreen
        $i = New-Object System.Drawing.Bitmap $b.Width, $b.Height
        [System.Drawing.Graphics]::FromImage($i).CopyFromScreen($b.Location, [System.Drawing.Point]::Empty, $b.Size)
        $i.Save("$seen\$name.png")
    } catch { "no picture: $_" }
}
function Open($name, $exe) {
    $script:p = Start-Process $exe -PassThru
    $null = $p.Handle
    Start-Sleep 9
    Shot $name
    $p.Refresh()
    "-- ${name}: $(if ($p.HasExited) { "ended with $($p.ExitCode)" } else { "runs, '$($p.MainWindowTitle)'" })"
    Get-Content "$kept\log.txt"
}
function Mark { if (Test-Path "$kept\opening") { "$(Get-Content "$kept\opening" -Raw)" } else { "none" } }

Open "click" "$folder\bitchord.exe"
Should "the window comes" (!$p.HasExited -and $p.MainWindowTitle -eq "BitChord")
Should "the log says so" ((Get-Content "$kept\log.txt" -Raw) -match "the window is there")
Should "nothing is held against it" ((Mark) -eq "")
if (!$p.HasExited) { $p.CloseMainWindow() | Out-Null; $p.WaitForExit(8000) | Out-Null }
Should "it closes" ($p.HasExited)
Should "and as it should" ((Get-Content "$kept\log.txt" -Raw) -match "closed")

Set-Content "$kept\opening" "!" -NoNewline
Open "after" "$folder\bitchord.exe"
Should "after breaking down it draws without the graphics card" ((Get-Content "$kept\log.txt" -Raw) -match "without the graphics card")
Should "and the window comes" (!$p.HasExited -and $p.MainWindowTitle -eq "BitChord")
Should "a few times" ((Mark) -eq "5")
if (!$p.HasExited) { Stop-Process $p; $p.WaitForExit() }
Remove-Item "$kept\opening"

New-Item -ItemType Directory -Force "$env:RUNNER_TEMP\alone" | Out-Null
Copy-Item "$folder\bitchord.exe" "$env:RUNNER_TEMP\alone"
Open "alone" "$env:RUNNER_TEMP\alone\bitchord.exe"
Should "on its own it says what is missing" ((Get-Content "$kept\log.txt" -Raw) -match "no fonts beside it")
if (!$p.HasExited) { Stop-Process $p }
exit $script:bad
