# Reproduction guide

Run commands from the repository root. The verified platform is Windows. The tests and plotting code use portable interfaces, but Linux end-to-end reproduction was not verified in this preparation.

## A. Analysis without hardware

Install Python 3.13 and use a virtual environment. Download all three ZIP assets from the v1.0.0 release when published. The final and pilot archives are sufficient for Phase 9 analysis. Files unpack into their original results paths, with the two campaigns distinct.

~~~powershell
py -3 -m venv .venv
.\.venv\Scripts\python.exe -m pip install -r requirements.txt
$assets = 'C:\path\to\downloaded\release-assets'
$manifest = Get-Content docs/manifests/release-assets.json -Raw | ConvertFrom-Json
foreach ($release in $manifest.PSObject.Properties.Value) {
    $archive = Join-Path $assets $release.filename
    if ((Get-FileHash -Algorithm SHA256 $archive).Hash.ToLowerInvariant() -ne $release.sha256) { throw "Hash mismatch: $archive" }
    Expand-Archive -LiteralPath $archive -DestinationPath . -Force
}
.\.venv\Scripts\python.exe -B tools/verify_release_data.py
$env:STM32_PHASE9_OUTPUT = 'reproduction/analysis'
.\.venv\Scripts\python.exe -B results/phase9/scripts/analyze.py
.\.venv\Scripts\python.exe -B results/phase9/scripts/plot.py
~~~

Expect the three manifests to verify and analysis to report 550 final runs and 390 successful server replays. Output includes the tables, verification JSON, and 12 figures in three formats. Allow a few minutes for extraction, hashing, reconstruction and plotting. A hash failure usually indicates incomplete extraction, a mismatched release, or files additionally placed in the strict final directory. Use a clean checkout and extract the matching archive again. The original local checksum list is provenance, and the sanitized final checksum list is the one used by the public analyzer.

## B. Host-side verification

Install native GCC for Windows (for example w64devkit), CMake, Ninja and Python 3.13. Put the native compiler on PATH alongside CMake and Ninja. The native compiler must target Windows.

~~~powershell
gcc --version
cmake --version
ninja --version
py -3 -B tools/verify_host.py --cc gcc
~~~

The runner compiles and executes Phase 4 through 7 native harnesses and runs the Python audit, stream decoder and experiment-matrix tests. Allow roughly a minute. If CMake caches a different compiler, use a fresh checkout or remove only the generated build/host-verification directory before retrying. A compiler named arm-none-eabi-gcc is for the MCU and cannot run these tests.

## C. Hardware reproduction

Install Arm GNU GCC, CMake, Ninja, STM32CubeProgrammer, the ST-LINK driver, Python and the requirements above. Connect the board as shown in the hardware guide. The archived campaign used GCC 14.3.1, CMake 4.2.3, Ninja 1.13.2, STM32CubeProgrammer 2.24.0 and Release experiment firmware. The software can generate a plan with no board attached.

~~~powershell
cmake --preset Debug
cmake --build --preset Debug
.\.venv\Scripts\python.exe -B results/phase8/campaign.py --output reproduction/full
~~~

To run one release configuration, replace the example probe and port with those on the local board. Programming requires authorization for that board.

~~~powershell
STM32_Programmer_CLI -l
[System.IO.Ports.SerialPort]::GetPortNames()
$probe = 'YOUR_STLINK_SERIAL'
$port = 'YOUR_COM_PORT'
.\.venv\Scripts\python.exe -B tools/phase8.py run --output reproduction/single --id A-10000-ssa --probe $probe --serial $port --approve-flash
~~~

The run command builds, programs if needed, independently compares flash bytes, resets with UART acquisition active, and validates the decoded result. For the full 550-capture campaign, use the same local settings and output directory as the plan:

~~~powershell
.\.venv\Scripts\python.exe -B results/phase8/campaign.py --output reproduction/full --probe $probe --serial $port --approve-flash
~~~

Plan for about 70 minutes on the reference Windows host and additional time for any diagnostics. The runner retains independent flash readbacks, raw UART captures, calibration and job records. It uses verified windows, the fixed matrix ordering seed and paired Poisson seeds. Keep GDB detached and close other programs using the serial port. If a safety or measurement gate fails, inspect the retained attempt and resolve the interface or telemetry issue before resuming. Existing captures should remain in place. New runs can differ numerically from the archived observations.

For an authorized standalone flash of the default Debug firmware instead of a research capture, use the explicit probe and enable verification and reset:

~~~powershell
STM32_Programmer_CLI -c port=SWD sn=$probe -w build/Debug/Realtime_Project.elf -v -rst
~~~
