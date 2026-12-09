#pragma once
// ALERTS: the beeper's sounds, each on or off (UiPreferences::beeps). Every
// receiver with a beeper asks before it plays one (beep_on).
namespace kestrel_ui {

constexpr int kBeepCraftBattery = 1;      // the craft's low and critical alarms (its flight controller's warning)
constexpr int kBeepKeys = 2;              // a click for each key pressed, BIND's too
constexpr int kBeepRecording = 4;         // one beep as a recording starts, two as it ends, three when it would not start
constexpr int kBeepPairing = 8;           // the pairing window's tones
constexpr int kBeepReceiverBattery = 16;  // this receiver's own supply running low, and critical
// Either battery: what the battery alarm is played under (BatteryAlarms gates each).
constexpr int kBeepBatteries = kBeepCraftBattery | kBeepReceiverBattery;
// All but the clicks: a key's own beep was too much on every press.
constexpr int kBeepDefault = kBeepCraftBattery | kBeepRecording | kBeepPairing | kBeepReceiverBattery;
constexpr int kBeepAll = kBeepDefault | kBeepKeys;

inline bool beep_on(int beeps, int kind) { return (beeps & kind) != 0; }

}  // namespace kestrel_ui
