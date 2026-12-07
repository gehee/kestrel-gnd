#pragma once
// What the box needs around the analog receiver, done in-process instead of by
// AnalogAscention's analogascention-ctl: the radio reloaded with the analog
// image and a radio config made from the box's own, the CPU at full clock and
// the busy interrupts off core 0 while the receiver runs; all of it put back
// when leaving.
//
// Everything is saved before it is changed and restored by leave(), also after
// a failed enter().
#include <string>
#include <vector>

namespace analog {

struct SystemState {
    std::vector<std::pair<std::string, std::string>> governors;   // file, value before
    std::vector<std::pair<std::string, std::string>> irqs;        // smp_affinity file, value before
    bool fwpath_saved = false;
    std::string fwpath;                                           // firmware_class.path before
};

// Paths and names, fpvOS's by default.
struct SystemPaths {
    std::string bringup = "/ar8030soc/bb_only.sh";
    std::string firmware_dir = "/lib/firmware";                   // where the radio's images are
    std::string image = "analogascention.img";                    // in firmware_dir
    std::string hd_config = "/lib/firmware/bb_config_gnd_open8030.json";
    std::string state_dir = "/run/kestrel-analog";                // the radio config made for analog
    std::string config_name = "analogascention.json";
    std::string radio_log = "/var/log/ar8030-boot.log";
    // The system's own files the switch reads and changes (a test points
    // them elsewhere).
    std::string fw_path = "/sys/module/firmware_class/parameters/path";   // the firmware loader's extra directory
    std::string fw_name = "/sys/module/arlink/parameters/fw_name";        // the image the radio came up with
    std::string cpufreq = "/sys/devices/system/cpu/cpufreq";              // policy*/scaling_governor
    std::string interrupts = "/proc/interrupts";
    std::string irq_dir = "/proc/irq";                                     // <n>/smp_affinity
};

// The image is installed and the HD config is there: analog can be offered.
bool installed(const SystemPaths& p = SystemPaths());

// The radio config for analog: the HD config with its one "freq" list replaced
// by [start_khz], nothing else changed (checked), at most 16 KiB. "" = made,
// else why not.
std::string make_radio_config(const std::string& src, const std::string& dst, int start_khz);

// The radio on the analog image (the HD link must have closed /dev/arlink*
// first), the governors at performance, the interrupts moved. "" = done, else
// why not (and everything is back as it was, the radio included).
std::string enter(SystemState& st, int start_khz, const SystemPaths& p = SystemPaths());
// Back: interrupts, governors and the firmware path as they were, the radio
// reloaded with its normal firmware. "" = done.
std::string leave(SystemState& st, const SystemPaths& p = SystemPaths());

}  // namespace analog
