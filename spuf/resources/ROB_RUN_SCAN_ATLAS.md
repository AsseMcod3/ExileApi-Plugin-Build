# ROB RUN — Anti-Cheat Scan Atlas
### What it reads, which process reads it, and when.
Compiled 2026-12-17 from the installed `Rob Run` build, the EAC/EOS teardown
(`EAC_Analysis.md`, `EAC_Kernel_Driver_Complete_Analysis.md`,
`EAC_Complete_Spoofing_Guide.md`, `ROB_RUN_MASTER_PLAN.md`) and the Steam
announcements listed at the bottom.

---

## 1. The stack on the machine (verified in the current install)

| Component | Path | Role |
|---|---|---|
| Launcher | `Rob Run\start_protected_game.exe` | Steam launches this; starts the game through EAC |
| Game | `Rob Run\ROB RUN.exe` + `GameAssembly.dll` (148 MB, Unity IL2CPP) + `UnityPlayer.dll` | Unity client, `EOSSDK-Win64-Shipping.dll` loaded from `ROB RUN_Data\Plugins\x86_64` |
| Crash/telemetry | `sentry.dll`, `crashpad_handler.exe`, `crashpad_wer.dll` | Sentry crash reporter, per-run id in `%APPDATA%\Sentry` |
| Analytics | DevToDev database under `%USERPROFILE%\AppData\LocalLow\Kefir`, `HKCU\Software\Kefir` | Device id + session events |
| EAC setup | `Rob Run\EasyAntiCheat\EasyAntiCheat_EOS_Setup.exe` (986 KB) | install/repair/uninstall; reads `Settings.json` |
| EAC config | `Rob Run\EasyAntiCheat\Settings.json` | `productid 7bac88ee604f45689f68596156b03a67`, `sandboxid 6e439349f57d46d583e3ef43827245de`, `deploymentid ad3b9ef1c6fb44d1b5339d9dbb2033e9`, `wait_for_game_process_exit: true` |
| EAC certs | `EasyAntiCheat\Certificates\{base.bin, base.cer, runtime.conf}` | signed product/deployment data |
| EAC service | `C:\Program Files (x86)\EasyAntiCheat_EOS\EasyAntiCheat_EOS.exe` (1,043,896 B) | "Easy Anti-Cheat Service (EOS)"; SCM, K32EnumProcesses/GetModuleFileNameExW, IsDebuggerPresent, TBS (TPM), CRYPT32/NCrypt, WinHTTP+libcurl |
| EAC driver | `C:\Program Files (x86)\EasyAntiCheat_EOS\EasyAntiCheat_EOS.sys` (48,115,352 B) | kernel side: only static import `FLTMGR!FltRegisterFilter`; callbacks, VAD/handle walks, HWID, telemetry assembly |

EAC telemetry endpoints embedded in the service: `api.epicgames.dev/telemetry/data/datarouter/...`
(`AppID=EOSSDK.AntiCheatExt.Service`) and `datarouter.ol.epicgames.com/...&AppID=easyanticheat`.
The game's own HardWare API is Unity IL2CPP code (`WindowsHardwareApi`), so every
hardware field below is read a second time in-process by the game, not only by EAC.

Rob Run's own announcements: EAC plus **in-house cheat-detection tools** and
**hardware bans** (200,000+ accounts blocked, ban waves). Restricted servers
require **TPM 2.0 + Secure Boot**; the same anti-cheat runs on all server types.

---

## 2. What it reads — by surface

### 2.1 Hardware identity (read by the kernel driver, re-read in usermode by the game)

| # | Value | Read path | When |
|---|---|---|---|
| 1 | Raw SMBIOS table — Type 0/1/2/3/17 (vendor, board, BIOS, UUID, DIMM serials) | `ZwQuerySystemInformation(SystemFirmwareTableInformation, 'RSMB')` from Ring 0 | Game start (comprehensive snapshot), full scan ~30 s, on report |
| 2 | SMBIOS WMI mirror | `HKLM\SYSTEM\CurrentControlSet\Services\mssmbios\Data\SMBiosData` | Game start, ~30 s |
| 3 | Disk / NVMe serial | `IOCTL_STORAGE_QUERY_PROPERTY` (StorageDeviceProperty, StorageDeviceIdProperty), `IOCTL_ATA_PASS_THROUGH`, `IOCTL_SCSI_MINIPORT` (identify), SMART, WWN, `HARDWARE\DEVICEMAP\Scsi` | Game start, ~30 s |
| 4 | Volume serial / VBR | `GetVolumeInformationW`, VPB / boot record | Game start |
| 5 | NIC permanent MAC | `OID_802_3_PERMANENT_ADDRESS` via NDIS miniport | Game start, ~30 s |
| 6 | GPU / PCIe model IDs | PCIe ECAM walk (ACPI `MCFG`), PnP, registry `Control\Video`, `DEVICEMAP\VIDEO` | Game start |
| 7 | Monitor EDID | `EnumDisplayDevices`, EDID blocks from the display device | Game start, game-detect res change |
| 8 | CPU identity + MSRs | 20 CPUID leaves, 6 RDMSR, Ring-0 bytecode interpreter (`rdtsc/rdtscp/sgdt/sidt/CR0-8`) | Game start, ~30 s |
| 9 | TPM 2.0 EK cert + EAC attestation key | `Tbsi_GetDeviceInfo` → `TpmRetrieveEkCertificate`; `Services\EasyAntiCheat_EOS\Attestation\AttestationKey` (magic `0x1eac92f3`), `Tpm\PlatformQuoteKeys\EacQuoteKey` | Game start, restricted-server gate |
| 10 | Measured boot log / UEFI paths | TCG log (`Spec ID Event03`), Type 1/3/4 device paths | Game start |
| 11 | Boot GUID | `SystemBootEnvironmentInformation (0x5a)` | Game start |
| 12 | Registry identity set | `MachineGuid`, `ProductId`, `InstallDate`, `BuildGUID`, `HardwareConfig`, `ComputerHardwareId(s)`, `WAT\AdminObject\Store\MachineId`, `SQMClient\MachineId`, `SusClientId`, `HwProfileGuid`, `NetworkCards`, `DEVICEMAP\Scsi`, NVIDIA `ClientUUID` | Game start, ~30 s |
| 13 | Pool tags | `SystemBigPoolInformation` vs 45-tag ASCII table at `blob1.sys+0x2ee8e0` | Game start, periodic |
| 14 | Kernel integrity | 3.3 KB x86-64 length disassembler walking kernel prologues; SSDT verify; module dispatch tables; physical `MZ/PE` scan vs `PsLoadedModuleList` | Game start, periodic DPC |
| 15 | OS state | `CurrentVersion\UBR`, `ProductsInstalled`, test signing, DSE, Driver Verifier, kernel debug, DTrace, HVCI | Game start, ~30 s |

### 2.2 Processes and memory (kernel, callback-driven)

| Surface | Mechanism | When |
|---|---|---|
| New process: image name, parent PID, path, command line | `PsSetCreateProcessNotifyRoutine(Ex)` | Every process start while EAC is loaded |
| Loaded DLL / driver | `PsSetLoadImageNotifyRoutine`; on-disk hash vs in-memory hash; Authenticode in kernel (`sub_...C1EAD280`, X.509/DER parser) | Every image load |
| Game threads: start address inside module? | `PsSetCreateThreadNotifyRoutine`; `LoadLibraryA/W` start address = injection flag | Every thread create |
| Handles to game process (`PROCESS_VM_READ/WRITE/OPERATION`, `ALL_ACCESS`) | Handle-table walk via `EPROCESS.ObjectTable` (`MiLookupSystemHandle`-style) | Game start, ~30 s, on suspicious event |
| Game process VAD tree: private+exec, RWX, no-file-backing, PE headers in private memory | VAD walk from `EPROCESS+240` | Game start, ~30 s, periodic |
| Module list vs VAD cross-check (hidden module) | PEB `InLoadOrder/InMemoryOrder` vs VAD | Game start, ~30 s |
| Thread RIP / debug registers / APC queue | Thread scan, `DR0-7`, APC list | Periodic |
| Process list blacklist (cheat tools, debuggers, injectors) | `K32EnumProcesses` (service) + kernel process walk | Game start, periodic |
| Overlay windows (`WS_EX_TOPMOST|TRANSPARENT|LAYERED`, `TOOLWINDOW`) | `EnumWindows` in EAC.exe | Game start, periodic |
| Screen capture clients, clipboard, macro input devices, VPN adapters | EAC.exe ring-3 checks | Game start, periodic |
| Known cheat driver signatures | 512-byte tables `aBin` / `aBin_0` | On module load |

### 2.3 Files and registry on disk

| Path | Purpose | When |
|---|---|---|
| `Rob Run\EasyAntiCheat\*`, `EasyAntiCheat_EOS\*` | hash/version/tamper check of EAC files; self-repair | Launch, periodic |
| Game binaries (`ROB RUN.exe`, `GameAssembly.dll`, `UnityPlayer.dll`, plugin DLLs) | manifest hash from EAC servers | Launch, after update |
| `C:\Program Files (x86)\EasyAntiCheat_EOS\EasyAntiCheat_EOS.sys` | driver file vs loaded image | Driver load, periodic |
| `%APPDATA%\EasyAntiCheat`, `%TEMP%\EasyAntiCheat_EOS_Setup.exe` | cached modules/setup | Launch, install/repair |
| `%USERPROFILE%\AppData\LocalLow\Kefir\*` | DevToDev database (previous device id) | Game start (game writes it, EAC bundle reads it) |
| `%APPDATA%\Sentry\*`, `%TEMP%\Sentry\*` | crash reporter install id, run dirs | Game start, on crash |
| `HKLM\Software\Wow6432Node\EasyAntiCheat_EOS` (`ProductsInstalled`, `ErrRpt_*`) | error reporter state | Game start, exit |
| `HKLM\SYSTEM\CurrentControlSet\Services\EasyAntiCheat_EOS\*` | service config, `Attestation`, `Tpm\PlatformQuoteKeys` | Driver load, attestation |
| `HKLM\SYSTEM\HardwareConfig`, `HARDWARE\DEVICEMAP\Scsi`, `HARDWARE\DESCRIPTION\System\BIOS` | hardware mirrors | Game start, ~30 s |
| Prefetch / AmCache / ShimCache / BAM / UserAssist / MUICache / `setupapi.dev.log` / USN journal / event logs | forensic traces of what ran | EAC/heuristics, server-side correlation (days) |

### 2.4 Network

| Surface | When |
|---|---|
| TLS 1.2/1.3 to `*.easyanticheat.net` + Epic DataRouter, cert pinning, Oodle/zstd-compressed + P-256 ECDSA-signed telemetry packets | Handshake at launch, uploads on heartbeat and events |
| Per-match packet integrity / desync checks | During play, server side |

---

## 3. Timeline — when each scan runs

```
boot ──────────► EasyAntiCheat_EOS service start (demand; starts with game)
steam launch ──► start_protected_game.exe → EasyAntiCheat_EOS_Setup.exe (repair if needed)
                 → EAC service opens device, driver loads (FltRegisterFilter)
                 → handshake IOCTL, game PID registered, heartbeat loop starts (~5 s)

process start ─► create-process callback: name, path, parent, command line
image load ────► load-image callback: DLL/sys, on-disk hash, Authenticode
file touch ────► minifilter: create / write / set-information on game + EAC paths

game start ────► COMPREHENSIVE snapshot:
                 SMBIOS RSMB, disk multi-IOCTL, MAC perm, CPUID/MSR, PCIe, EDID,
                 TPM EK + quote, boot log, registry identity set,
                 module list, VAD tree, handle table, process list, windows
                 → signed packet upload

in game ───────► heartbeat  ~5 s
                 full system scan  ~30 s (timer DPC)
                 DPC periodic callbacks (pool tags, integrity, threads)
                 event-driven: any suspicious event reported immediately

game exit ─────► driver unload, telemetry flush; service stays
afterwards ────► server-side correlation over days (ban waves, hardware bans)
```

---

## 4. Frequency table (from the kernel teardown, §8.8)

| Event | Interval | Source |
|---|---|---|
| Heartbeat | ~5 s | service ↔ driver IOCTL |
| Full system scan | ~30 s | timer DPC |
| Suspicious event | immediate | callbacks |
| Game start | comprehensive | snapshot before session |
| Crash / exception | immediate | Sentry + EAC error reporter |

---

## 5. What this means for the spoof (one line each)

- Everything in §2.1 must be changed **together and coherently** — a mismatch
  between any two read paths is the primary signal (kernel reads raw RSMB, WMI
  reads the `mssmbios` mirror, usermode reads registry + `GetSystemFirmwareTable`).
- Permanent MAC must be patched in the miniport, not just `NetworkAddress`.
- Trace cleaning must remove what is read at game start: LocalLow\Kefir,
  `HKCU\Software\Kefir`, Sentry dirs, EAC appdata, WER, Steam cloud cache.
- Leave no spoofer artifacts: pool tags, PiDDB, unloaded driver list, driver
  objects, test signing, Driver Verifier.
- Everything silicon-rooted (TPM EK, measured boot, Secure Boot state) stays
  untouched; only EAC's own derived key is rotated.

---

## 6. Sources

- Installed files: `C:\Program Files (x86)\Steam\steamapps\common\Rob Run`,
  `C:\Program Files (x86)\EasyAntiCheat_EOS` (sizes/hashes read 2026-12-17).
- `resources/EAC_Analysis.md`, `EAC_Kernel_Driver_Complete_Analysis.md`,
  `EAC_Complete_Spoofing_Guide.md`, `ROB_RUN_MASTER_PLAN.md`.
- https://store.steampowered.com/news/app/4262460/view/712292668328117294 —
  "ROB RUN - Anti-Cheat Measures and Servers" (ban wave, EAC team, in-house
  detection, hardware bans, restricted servers).
- Steam news API `GetNewsForApp(4262460)`: "ROB RUN: Update" (2026-12-01,
  TPM 2.0 + Secure Boot on restricted servers), "Update" (2026-12-04 /
  2026-12-10, "technical improvements to the anti-cheat").
- https://www.easy.ac/support/articles — EAC support FAQ.
- https://steamdb.info/tech/AntiCheat/EasyAntiCheat/ — ROB RUN listed under EAC.
