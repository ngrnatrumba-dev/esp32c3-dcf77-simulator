# esp32c3-dcf77-simulator
Simulatore segnale DCF77 utilizzando ESP32C3 Supermini
# 📡 ESP32-C3 DCF77 Bench Simulator

A simple, robust, and validated DCF77 (77.5 kHz) AM signal generator, specifically designed for the **ESP32-C3 SuperMini**. Ideal for bench-testing radio-controlled clocks, custom DCF77 receivers, or IoT projects without relying on real-world propagation conditions.

## ✨ Key Features
- **ESP32-C3 Optimized**: Tailored for the SuperMini form factor using the latest ESP32 Core 3.x native `ledc` APIs.
- **Zero Dependencies**: No external libraries required.
- **Strict Input Validation**: Rejects malformed or out-of-range inputs (e.g., minute 97) to prevent unpredictable behavior.
- **Custom Frame Injection**: Inject arbitrary 59-bit frames to stress-test receiver robustness.
- **Clean Serial Logging**: Aligned bit-position ruler for easy visual debugging.
- **Visual Feedback**: The integrated LED blinks in perfect sync with the 100ms/200ms DCF77 pulses.
- **Simple Hardware**: Uses a standard BC237 transistor driver with a resonant LC circuit.

## 🔌 Hardware Setup (BC237 Driver)

The circuit generates a magnetic field for short-range inductive coupling (1-5 cm) with the receiver's ferrite antenna.

```text
                         +3.3V
                            |
                   +--------+--------+
                   |                 |
                L 580 µH          C 6.8 nF  (Tuned to ~77.5 kHz)
                   |                 |
                   +--------+--------+------ BC237 Collector
                                                          |
ESP32 GPIO4 ----- 1.5 kΩ ----- Base BC237            Emitter
                                 |                        |
                               47 kΩ                   330 Ω
                                 |                        |
GND ESP32 ----------------------+------------------------+---- GND
