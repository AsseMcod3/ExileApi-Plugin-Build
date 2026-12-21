// enhancements.hpp — single entry that runs v2 stealth & forensic upgrades.
#pragma once

#include "edid_spoof.hpp"
#include "forensics_clean.hpp"
#include "network_full.hpp"
#include "obf.hpp"
#include "ram_spoof.hpp"
#include "identity_coherence.hpp"
#include "spoof_verify.hpp"
#include "disk_reg_sync.hpp"

#include <functional>
#include <string>
#include <vector>

namespace enhancements {

struct Report {
    int  ram_modules    = 0;
    int  ram_swaps      = 0;
    bool ram_mirror     = false;
    int  disk_nodes     = 0;
    int  disk_nodes_synced = 0;
    int  coherence_fail = 0;
    int  coherence_warn = 0;
    bool verify_ok      = false;
    std::vector<std::string> verify_lines;
    int  edid_patched   = 0;
    int  prefetch_wiped = 0;
    int  bam_cleared    = 0;
    int  mui_cleared    = 0;
    bool shimcache_cleared = false;
    bool amcache_rotated   = false;
    bool network_wiped     = false;
};

inline Report run_all(const std::function<void(const std::string&)>& log = {},
                      bool run_edid = true,
                      bool run_forensics = true,
                      bool run_network = true,
                      bool run_ram = true,
                      bool run_verify = true,
                      bool run_diskreg = true) {
    Report r{};
    auto say = [&](const std::string& s){ if (log) log(s); };

    auto get_self_stem = []() -> std::wstring {
        wchar_t mod[MAX_PATH]{};
        if (GetModuleFileNameW(nullptr, mod, MAX_PATH) == 0) return {};
        std::wstring p(mod);
        size_t sl = p.find_last_of(L"\\/");
        std::wstring fn = (sl == std::wstring::npos) ? p : p.substr(sl + 1);
        size_t dot = fn.find_last_of(L'.');
        return (dot == std::wstring::npos) ? fn : fn.substr(0, dot);
    };

    // The spoofed MachineGuid is the identity seed: every derived value below
    // stays stable between runs and changes only when the identity changes.
    const std::string seed = vesper::coherence::reg_str(
        HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Cryptography", L"MachineGuid");

    if (run_ram) {
        say("[+] RAM identity (SMBIOS Type 17 + WMI mirror)...");
        auto rr = vesper::ram::apply(seed);
        r.ram_modules = rr.modules;
        r.ram_swaps   = rr.swapped;
        r.ram_mirror  = rr.mirror_written;
        if (!rr.error.empty()) say("[!] RAM: " + rr.error);
        else say("[+] RAM: " + std::to_string(rr.modules) + " module(s), " +
                 std::to_string(rr.swapped) + " value(s) rotated");
    }

    // The device stack is spoofed by the kernel filter; this closes the second
    // copy EAC reads, HKLM\HARDWARE\DEVICEMAP\Scsi, so both agree.
    if (run_diskreg) {
        say("[+] Disk registry (DEVICEMAP\\Scsi) sync...");
        auto dr = vesper::diskreg::sync(false);
        r.disk_nodes = dr.nodes;
        r.disk_nodes_synced = dr.updated;
        say(std::string(dr.updated > 0 ? "[+] " : "[!] ") + "Disk registry: " + dr.note);
    }

    if (run_edid) {
        say("[+] EDID rewrite...");
        r.edid_patched = edid_spoof::patch_all();
    }

    if (run_forensics) {
        say("[+] ShimCache (AppCompatCache) clear...");
        r.shimcache_cleared = forensics::clear_shimcache();

        const std::wstring self_stem = get_self_stem();

        say("[+] BAM / DAM scrub...");
        std::vector<std::wstring> bam_needles = {
            VSP_OBFW(L"loader"),
            VSP_OBFW(L"PublicSpoofer"),
            VSP_OBFW(L"spofniger"),
            VSP_OBFW(L"NyxSpoofer"),
            VSP_OBFW(L"VesperSpoofer"),
            VSP_OBFW(L"Vesper"),
            VSP_OBFW(L"VesperSpoofer"),
            VSP_OBFW(L"kdmapper")
        };
        if (!self_stem.empty()) bam_needles.push_back(self_stem);
        r.bam_cleared = forensics::clear_bam(bam_needles);

        say("[+] MUICache scrub...");
        std::vector<std::wstring> mui_needles = {
            VSP_OBFW(L"loader"),
            VSP_OBFW(L"PublicSpoofer"),
            VSP_OBFW(L"spofniger"),
            VSP_OBFW(L"NyxSpoofer"),
            VSP_OBFW(L"VesperSpoofer"),
            VSP_OBFW(L"Vesper"),
            VSP_OBFW(L"VesperSpoofer")
        };
        if (!self_stem.empty()) mui_needles.push_back(self_stem);
        r.mui_cleared = forensics::clear_muicache(mui_needles);

        say("[+] Amcache.hve rotate (next boot)...");
        r.amcache_rotated = forensics::rotate_amcache();
    }

    if (run_network) {
        say("[+] Network & DNS/ARP cache wipe...");
        netwipe::full_wipe();
        r.network_wiped = true;
    }

    if (run_forensics) {
        const std::wstring self_stem = get_self_stem();

        say("[+] Prefetch wipe (post-network & tool traces)...");
        std::vector<std::wstring> pf_needles = {
            VSP_OBFW(L"LOADER"),
            VSP_OBFW(L"PUBLICSPOOFER"),
            VSP_OBFW(L"SPOFNIGER"),
            VSP_OBFW(L"NYXSPOOFER"),
            VSP_OBFW(L"VESPERSPOOFER"),
            VSP_OBFW(L"VESPER"),
            VSP_OBFW(L"VESPERSPOOFER"),
            VSP_OBFW(L"KDMAPPER"),
            VSP_OBFW(L"NYXO"),
            VSP_OBFW(L"CHEATENGINE"),
            VSP_OBFW(L"IPCONFIG"),
            VSP_OBFW(L"NETSH"),
            VSP_OBFW(L"NBTSTAT"),
            VSP_OBFW(L"ARP.EXE"),
            VSP_OBFW(L"POWERSHELL"),
            VSP_OBFW(L"CERTUTIL"),
            VSP_OBFW(L"WEVTUTIL"),
            VSP_OBFW(L"SCHTASKS"),
            VSP_OBFW(L"NET.EXE"),
            VSP_OBFW(L"CONHOST"),
            VSP_OBFW(L"CMD.EXE")
        };
        if (!self_stem.empty()) {
            std::wstring up = self_stem;
            for (auto& c : up) c = static_cast<wchar_t>(towupper(c));
            pf_needles.push_back(up);
        }
        r.prefetch_wiped = forensics::wipe_prefetch(pf_needles);

        say("[+] Event logs clear (in-process)...");
        forensics::clear_eventlogs();
    }

    if (run_verify) {
        say("[+] Coherence audit...");
        auto lines = vesper::coherence::audit_live();
        r.coherence_fail = vesper::coherence::count(lines, "FAIL");
        r.coherence_warn = vesper::coherence::count(lines, "WARN");
        for (const auto& l : lines) {
            if (l.verdict == "FAIL" || l.verdict == "WARN")
                say("    [" + l.verdict + "] " + l.name + ": " + l.note);
        }

        say("[+] Cross-path verification...");
        auto checks = vesper::verify::run_all();
        r.verify_ok = vesper::verify::all_ok(checks);
        for (const auto& c : checks) {
            std::string s = std::string("    ") + (c.applicable ? (c.ok ? "[PASS] " : "[FAIL] ") : "[N/A ] ") +
                            c.name + " - " + c.detail;
            r.verify_lines.push_back(s);
            say(s);
        }
        say(r.verify_ok ? "[+] Verification: all applicable paths agree."
                        : "[!] Verification found a disagreement - do not launch yet.");
    }

    return r;
}

} // namespace enhancements
