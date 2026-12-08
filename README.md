# FPGA-Assisted CAN Bus Intrusion Detection System for EV Networks

![Language](https://img.shields.io/badge/Language-Embedded%20C-blue)
![Platform](https://img.shields.io/badge/Platform-STM32F446RE-green)
![Protocol](https://img.shields.io/badge/Protocol-CAN%202.0B-orange)
![Firmware](https://img.shields.io/badge/Firmware-Bare%20Metal-red)
![Status](https://img.shields.io/badge/STM32%20Prototype-Validated-brightgreen)
![FPGA](https://img.shields.io/badge/FPGA-Planned-lightgrey)

## 1. Project Overview

This project implements a bare-metal Controller Area Network (CAN) Intrusion Detection System (IDS) targeting automotive and Electric Vehicle (EV) communication networks.

The system monitors CAN traffic, learns normal message transmission behaviour, and detects anomalies related to message identifiers, transmission timing, payload integrity and message sequences.

A custom register-level bxCAN driver has been developed from scratch for the STM32F446RE using CMSIS, without relying on STM32 HAL or LL libraries.

An Arduino Uno interfaced with an MCP2515 CAN controller acts as an independent traffic generator, capable of generating both legitimate CAN traffic and controlled security anomaly scenarios.

The long-term objective is to integrate a PYNQ-Z2 FPGA for hardware-assisted security monitoring and compare its performance against the STM32-only implementation.

**Current milestone: STM32-based intrusion detection prototype implemented and demonstrated on physical CAN hardware.**

## 2. Project Objectives

- Develop a CAN peripheral driver using register-level embedded C.
- Establish communication between independent CAN controllers.
- Implement interrupt-driven CAN reception and efficient frame buffering.
- Develop lightweight intrusion detection algorithms suitable for resource-constrained microcontrollers.
- Detect timing, identifier, payload and sequence anomalies.
- Monitor CAN controller error states.
- Validate security detection using controlled hardware experiments.
- Establish a software-based baseline for future FPGA acceleration.

## 3. System Architecture

```mermaid
flowchart TD
    A["Arduino Uno - ATmega328P"]
    B["MCP2515 CAN Controller"]
    C["CAN Transceiver"]
    D["CAN Bus - 500 kbit/s"]
    E["SN65HVD230 Transceiver"]
    F["STM32F446RE - bxCAN"]
    G["RX Interrupt Handler"]
    H["Software Ring Buffer"]
    I["Intrusion Detection Engine"]
    J["Identifier Validation"]
    K["Timing Analysis"]
    L["Payload Validation"]
    M["Sequence Analysis"]
    N["CAN Error Monitoring"]
    O["Security Counters and Events"]
    P["USART2 - PuTTY Terminal"]

    A <-->|SPI| B
    B <--> C
    C <--> D
    D <--> E
    E <--> F
    F --> G
    G --> H
    H --> I
    I --> J
    I --> K
    I --> L
    I --> M
    F --> N
    J --> O
    K --> O
    L --> O
    M --> O
    N --> O
    O --> P
```

## 4. Hardware Components

| Component | Purpose |
|---|---|
| STM32 Nucleo-F446RE | Primary CAN monitoring and intrusion detection node |
| Arduino Uno | Programmable CAN traffic generator |
| MCP2515 CAN controller | External CAN controller interfaced through SPI |
| SN65HVD230 | 3.3 V CAN transceiver for STM32 |
| MCP2515 module transceiver | Physical CAN interface for Arduino |
| 120-ohm termination resistors | CAN bus termination |
| PYNQ-Z2 FPGA | Planned hardware-assisted security processing |

## 5. Communication Configuration

| Parameter | Configuration |
|---|---|
| CAN protocol | Classical CAN 2.0 |
| CAN bitrate | 500 kbit/s |
| Sample point | 62.5% |
| STM32 peripheral | CAN1 (bxCAN) |
| STM32 APB1 clock | 16 MHz |
| MCP2515 oscillator | 8 MHz |
| MCP2515 CNF1 | `0x00` |
| MCP2515 CNF2 | `0x90` |
| MCP2515 CNF3 | `0x02` |
| STM32 operating mode | Normal mode |
| STM32 UART baud rate | 115200 |
| Arduino UART baud rate | 9600 |

Normal mode is used in the current two-node test bench so that the STM32 can acknowledge received CAN frames.

### STM32 Pin Configuration

| STM32 Pin | Nucleo Pin | Function |
|---|---|---|
| PB9 | D14 | CAN1_TX |
| PB8 | D15 | CAN1_RX |
| PA2 | — | USART2_TX |
| 3.3 V | 3V3 | SN65HVD230 supply |

The CAN transceivers communicate through CANH and CANL, with appropriate bus termination and a suitable common ground reference.

## 6. Bare-Metal CAN Driver

The CAN driver directly configures and accesses STM32 peripheral registers through CMSIS device definitions.

### Implemented Features

- Register-level GPIO and CAN peripheral initialization.
- Configurable CAN bitrate and sample point calculation.
- Normal, loopback, silent and silent-loopback mode configuration.
- Standard 11-bit and extended 29-bit identifier support.
- CAN frame transmission and reception.
- Hardware transmit mailbox management.
- Interrupt-driven CAN reception using NVIC.
- Software ring buffer with 32-frame capacity.
- Receive-buffer overflow and FIFO overrun accounting.
- Configurable 16-bit and 32-bit acceptance filters.
- Mask-based and list-based filtering.
- Transmit and receive error counter monitoring.
- Error-warning, error-passive and bus-off state monitoring.
- Manual bus-off recovery interface.
- Hardware and software frame timestamping.

## 7. Intrusion Detection Engine

The intrusion detection engine combines rule-based validation with learned timing baselines.

### 7.1 Identifier-Based Detection

The CAN hardware acceptance filter is configured to accept all identifiers. Incoming frames are subsequently evaluated against a software-defined whitelist.

The current demonstration uses the following authorized identifier:

```text
CAN ID: 0x321
Identifier Type: Standard (11-bit)
```

Frames with unexpected identifiers are counted as security anomalies.

### 7.2 Timing-Based Detection

The system maintains independent timing statistics for up to 16 CAN identifiers.

For each tracked identifier, the first 100 inter-frame intervals are collected to establish a normal transmission-period baseline.

```text
Baseline Period = Sum of Initial Intervals / 100
```

A timing tolerance of ±20% is applied to the learned baseline.

```text
Early Threshold = Baseline Period × 0.8
Late Threshold  = Baseline Period × 1.2
```

Frames arriving outside these thresholds are classified as early or late timing anomalies.

This mechanism detects abnormal transmission rates, including increased-frequency traffic and delayed messages.

### 7.3 Payload Integrity Validation

The expected application-layer payload format is:

```text
CAN ID : 0x321
DLC    : 4

+----------+----------+----------+----------+
| Byte 0   | Byte 1   | Byte 2   | Byte 3   |
+----------+----------+----------+----------+
| Sequence |   0xBB   |   0xCC   |   0xDD   |
+----------+----------+----------+----------+
```

The first byte represents a variable sequence counter. The remaining three bytes are validated against the expected payload.

The system detects:

- Unexpected payload values.
- Application-level DLC mismatches.

### 7.4 Sequence-Based Detection

An 8-bit rolling sequence counter is used to monitor message ordering and continuity.

The sequence detection algorithm identifies:

- Duplicate sequence values.
- Skipped sequence values.
- Out-of-order sequence values.

Unsigned modular arithmetic handles the rollover from `0xFF` to `0x00`.

Sequence validation provides a lightweight mechanism for identifying suspicious message repetition, missing messages and ordering anomalies.

### 7.5 CAN Controller Error Monitoring

The system monitors both current controller status and cumulative error-state transitions.

- Transmit Error Counter (TEC).
- Receive Error Counter (REC).
- Last Error Code (LEC).
- Error-warning events.
- Error-passive events.
- Bus-off events.
- Bus-off recovery events.

## 8. Timestamping and Security Events

Two timestamp sources are implemented:

| Timestamp Source | Resolution | Purpose |
|---|---|---|
| TIM2 software timestamp | 1 µs | Frame and security event timestamps |
| bxCAN hardware timestamp | 2 µs at 500 kbit/s | Inter-frame timing analysis |

A bounded security event queue stores event types, timestamps, CAN identifiers and event-specific diagnostic information.

The current demonstration firmware consumes these events internally and displays cumulative security counters rather than printing every individual event.

Persistent event storage is not implemented in the current demonstration.

## 9. Automated Security Demonstration

The Arduino Uno generates a sequence of controlled CAN traffic scenarios using a custom SPI-based MCP2515 driver.

| Stage | Test Scenario | Duration |
|---|---|---:|
| 1 | Normal traffic and baseline learning | 10 s |
| 2 | Unauthorized CAN identifier | 5 s |
| 3 | Early-frame anomaly | 5 s |
| 4 | Late-frame anomaly | 5 s |
| 5 | Payload mismatch | 5 s |
| 6 | DLC mismatch | 5 s |
| 7 | Duplicate sequence | 5 s |
| 8 | Skipped sequence | 5 s |
| 9 | Out-of-order sequence | 5 s |
| 10 | Restoration of normal traffic | 10 s |

The complete demonstration takes approximately 60 seconds.

After completion, the Arduino returns to continuously transmitting legitimate CAN traffic.

All anomaly experiments are intended for an isolated laboratory CAN network.

## 10. Experimental Results

The STM32-based intrusion detection system was evaluated on a physical two-node CAN network operating at 500 kbit/s.

The following results were captured from the UART monitoring terminal after completion of the automated demonstration.

| Security Anomaly | Observed Counter | Result |
|---|---:|---|
| Unauthorized CAN ID | 952 | Detected |
| Early frames | 2,224 | Detected |
| Late frames | 347 | Detected |
| Payload mismatch | 952 | Detected |
| Malformed DLC | 958 | Detected |
| Duplicate sequence | 4 | Detected |
| Skipped sequence values | 1,002 | Detected |
| Out-of-order sequence | 1,960 | Detected |

### Hardware Setup

![Hardware Setup](Images/hardware_setup.jpeg)

### STM32 Security Monitoring

![Security Monitor](Images/security_monitor.png)



### CAN Controller Status

| Parameter | Observed Value |
|---|---:|
| Total received frames | 16,922 |
| Error-warning events | 2 |
| Error-passive events | 3 |
| Bus-off events | 0 |
| Bus-off recovery events | 0 |
| Current TEC | 0 |
| Current REC | 0 |
| Current LEC | 0 |

**All eight configured security anomaly categories produced nonzero detection counters during the hardware demonstration.**

After normal traffic resumed, the received-frame counter continued increasing while the security anomaly counters remained unchanged during the observed period.

These counters are cumulative and are not necessarily mutually exclusive. A single frame can trigger multiple detection rules. The results demonstrate functional detection rather than a statistically measured detection accuracy.

## 11. UART Monitoring Interface

The STM32 provides a lightweight UART-based monitoring interface through the ST-LINK virtual COM port.

The security summary is refreshed every five seconds using plain-text output compatible with PuTTY.

Representative output captured during hardware testing:

```text
================================================
       CAN BUS INTRUSION DETECTION SYSTEM
       STM32F446RE | Bare Metal | 500 kbps
================================================
 System Status       : ACTIVE
 Received Frames     : 16922

 SECURITY MONITOR
 ------------------------------------------------
 Unauthorized ID     : 952
 Early Frames        : 2224
 Late Frames         : 347
 Payload Mismatch    : 952
 Malformed DLC       : 958
 Duplicate Sequence  : 4
 Skipped Sequences   : 1002
 Out-of-Order        : 1960

 CAN CONTROLLER
 ------------------------------------------------
 Error Warning       : 2
 Error Passive       : 3
 Bus-Off             : 0
 Bus-Off Recovery    : 0

 TEC: 0    REC: 0    LEC: 0
================================================
```

## 12. Repository Structure

```text
CAN-bus-security-project/
│
├── Arduino/
│   ├── inc/
│   │   ├── mcp2515.h
│   │   ├── spi.h
│   │   ├── timer.h
│   │   └── usart.h
│   ├── src/
│   │   ├── main.c
│   │   ├── mcp2515.c
│   │   ├── spi.c
│   │   ├── timer.c
│   │   └── usart.c
│   └── Makefile
│
├── STM/
│   ├── CMSIS/
│   ├── FreeRTOS/
│   ├── inc/
│   ├── src/
│   │   ├── main.c
│   │   ├── can.c
│   │   ├── can_timing.c
│   │   ├── can_util.c
│   │   ├── can_monitor.c
│   │   ├── can_stats.c
│   │   ├── ringbuf.c
│   │   ├── timestamp.c
│   │   ├── security_log.c
│   │   └── startup_stm32f446xx.s
│   ├── tests/
│   ├── linker.ld
│   └── Makefile
│
└── README.md
```

The current firmware uses a bare-metal superloop architecture. FreeRTOS is present in the repository but is not used by the current firmware build.

## 13. Build and Flash

### Required Tools

- ARM GNU Toolchain.
- AVR GCC Toolchain.
- GNU Make.
- OpenOCD.
- AVRDUDE.
- GDB.
- PuTTY or an equivalent serial terminal.

### Clone the Repository

```bash
git clone https://github.com/Md-Gulab/CAN-bus-security-project.git
cd CAN-bus-security-project
```

### Build STM32 Firmware

```bash
cd STM
make build_can
make flash
```

The firmware is compiled using `arm-none-eabi-gcc` and programmed through ST-LINK using OpenOCD.

### Build Arduino Firmware

From the repository root:

```bash
cd Arduino
make
make flash
```

Update the serial port in the Arduino Makefile according to your system configuration.

### Run CAN Timing Unit Tests

From the STM directory:

```bash
make test
make runtest
```

### Run the Demonstration

1. Connect both CAN nodes to the isolated test network.
2. Flash the STM32 and Arduino firmware.
3. Open the STM32 serial terminal at 115200 baud.
4. Open the Arduino serial terminal at 9600 baud.
5. Reset the STM32, followed by the Arduino.
6. Allow the automated security demonstration to complete.
7. Observe the cumulative security counters.

## 14. Engineering Challenges and Limitations

- The current IDS is based on deterministic rules and learned timing thresholds rather than machine learning.
- Payload and sequence rules are specific to the demonstration message format.
- The timing baseline must be learned from legitimate traffic.
- The 16-bit bxCAN hardware timestamp limits unambiguous measurement of long inter-frame intervals.
- The statistics table supports a maximum of 16 tracked identifiers.
- UART output is blocking and may affect processing under high bus loads.
- The system detects anomalies but does not actively block malicious CAN traffic.
- Silent-mode operation on a multi-node network requires further validation.
- Hardware-induced bus-off recovery requires further experimental validation.
- Grounding-related communication instability observed during development requires further investigation.
- Detection latency, maximum sustainable bus load and statistical false-positive rates have not yet been formally benchmarked.

## 15. Project Roadmap

### Phase 1 — Bare-Metal CAN Driver

- [x] Register-level CAN peripheral configuration.
- [x] Bit timing calculation.
- [x] Loopback communication.
- [x] CAN transmission and reception.

### Phase 2 — Physical CAN Network

- [x] MCP2515 SPI driver.
- [x] STM32 and Arduino communication.
- [x] CAN transceiver integration.
- [x] Bidirectional communication testing.

### Phase 3 — Robust Driver Architecture

- [x] Interrupt-driven reception.
- [x] Software ring buffer.
- [x] Receive overflow monitoring.
- [x] Configurable acceptance filters.
- [x] CAN controller error monitoring.
- [x] Bus-off recovery interface.

### Phase 4 — STM32 Intrusion Detection System

- [x] Hardware and software timestamping.
- [x] Identifier whitelisting.
- [x] Per-identifier timing statistics.
- [x] Timing baseline learning.
- [x] Payload and DLC validation.
- [x] Sequence anomaly detection.
- [x] Timestamped security event generation.
- [x] Automated anomaly demonstration.
- [x] UART security monitoring interface.
- [x] Hardware demonstration of all eight anomaly categories.

### Phase 5 — FPGA-Assisted Intrusion Detection

- [ ] Define STM32 and FPGA processing responsibilities.
- [ ] Design hardware-based anomaly detection modules.
- [ ] Establish STM32-to-FPGA communication.
- [ ] Investigate bit-level CAN monitoring.
- [ ] Implement parallel security rule evaluation.
- [ ] Measure detection latency and processing throughput.
- [ ] Evaluate FPGA resource utilization.
- [ ] Compare FPGA-assisted and STM32-only implementations.

### Phase 6 — Final Evaluation

- [ ] Quantitative performance benchmarking.
- [ ] Extended hardware validation.
- [ ] Comparative analysis.
- [ ] Final technical documentation.

## 16. Technical Skills Demonstrated

- Bare-metal embedded C programming.
- ARM Cortex-M4 architecture.
- AVR ATmega328P programming.
- Peripheral register configuration.
- CMSIS and memory-mapped I/O.
- CAN protocol and physical-layer communication.
- SPI and UART communication.
- Interrupt handling and NVIC configuration.
- Ring buffer implementation.
- Hardware timers and timestamping.
- Embedded security and anomaly detection.
- Cross-compilation and firmware programming.
- Hardware debugging using GDB and OpenOCD.
- Makefile-based embedded development.
- Hardware-in-the-loop functional testing.

## Author

**Muhammad Gulab**

Embedded Systems | Firmware Development | Automotive Communication | Embedded Security

GitHub: [Md-Gulab](https://github.com/Md-Gulab)

---

*This project is an experimental embedded security prototype developed for educational and research purposes. It is not intended for deployment in production vehicles without further validation.*