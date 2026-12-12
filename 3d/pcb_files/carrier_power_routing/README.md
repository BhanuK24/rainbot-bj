# ECE453 MCU Carrier Board

The **ECE453 MCU Carrier Board** is a hardware development platform used in the University of Wisconsin-Madison ECE453 course. The board serves as a breakout and expansion platform for the **CY8CPROTO-063-BLE PSoC™ 6 Development Kit**, providing a standardized environment for student hardware and firmware development.

The carrier board exposes common microcontroller interfaces through two expansion module sites, allowing students to rapidly prototype, test, and integrate custom hardware peripherals. The board is intended to be used throughout the design process, from initial proof-of-concept work. 

---

## Overview

The carrier board hosts a **CY8CPROTO-063-BLE** development kit and routes MCU peripherals to two identical expansion connectors:

- **Module Site 0**
- **Module Site 1**

Each module site provides access to commonly used digital and analog interfaces, enabling students to develop custom daughter boards without needing to modify the MCU development kit directly.

The carrier board also serves as the reference platform for hardware modules developed using the companion project:

> **ece453-mcu-module**

Students should use the `ece453-mcu-module` project as the starting point when designing new hardware modules intended for use with this carrier board.

---

## Features

- Compatible with the **CY8CPROTO-063-BLE PSoC™ 6 Development Kit**
- Two standardized expansion module sites
- Access to common MCU communication interfaces
- Simplified hardware prototyping and testing
- Supports rapid iteration of student-designed peripherals
- Standardized hardware platform for ECE453 projects

---
## Getting the Repository

This project uses Git submodules. To ensure all required design files and dependencies are downloaded, clone the repository with the `--recurse-submodules` option.

### Recommended Method

```bash
git clone --recurse-submodules https://git.doit.wisc.edu/engr/ece/cmpe_courses/public/ece453/altium/ece453-mcu-carrier.git 
cd <repository-directory>
```

### If You Already Cloned the Repository

If you cloned the repository without the `--recurse-submodules` option, initialize and download the submodules with:

```bash
git submodule update --init --recursive
```

### Updating Submodules

If the repository is updated and includes changes to a submodule, pull the latest changes and update the submodules:

```bash
git pull
git submodule update --init --recursive
```

### Verifying the Checkout

You can verify that all submodules have been downloaded correctly by running:

```bash
git submodule status
```

If the command displays commit hashes for the submodules without leading error messages, the checkout was successful.

## Parts Library Usage

This project includes a `staff_parts` directory containing Altium schematic and PCB libraries developed and maintained by the ECE453 instructional staff.

> **Important:** Do not modify any files within the `staff_parts` directory.

The staff libraries may be updated throughout the semester to fix symbols, footprints, or other library issues. Modifying these libraries in your local copy can create merge conflicts and may prevent Git from successfully incorporating future updates.

### If You Need a New Part

If your project requires a component that is not available in the staff libraries:

1. Create a new schematic library (`.SchLib`) in your project.
2. Create a new PCB footprint library (`.PcbLib`) in your project.
3. Add your custom symbols and footprints to those libraries.
4. Link the symbol and footprint using standard Altium library practices.
5. Commit your custom libraries to your project repository.

### If You Need to Modify an Existing Part

Do **not** edit components in the `staff_parts` libraries directly.

Instead:

1. Copy the symbol and/or footprint into your own project library.
2. Make any required modifications in your project-specific libraries.
3. Use the modified version from your library in your design.

This approach ensures that:
- Staff library updates can be pulled without conflicts.
- Your customizations remain isolated from course-maintained libraries.
- Other team members receive a consistent set of approved library components.
- Future projects can continue to benefit from updates to the ECE453 staff libraries.
## System Architecture

```text
+--------------------------+
| CY8CPROTO-063-BLE        |
| PSoC 6 Development Kit   |
+------------+-------------+
             |
             |
      +------+------+
      |   Carrier   |
      |    Board    |
      +------+------+
             |
   +---------+---------+
   |                   |
   |                   |
+--+--+             +--+--+
|Site |             |Site |
|  0  |             |  1  |
+-----+             +-----+
```

The CY8CPROTO-063-BLE provides processing, communication, and peripheral functionality. The carrier board routes selected MCU signals to the module sites, allowing custom hardware modules to interface directly with the microcontroller.

---

## Module Sites

The carrier board contains two identical expansion module sites:

### Module Site 0

Primary expansion location for student-designed hardware modules.

### Module Site 1

Secondary expansion location for additional peripherals or multi-board projects.

Both module sites provide the same interface capabilities and electrical connectivity.

---

## Supported Interfaces

Each module site supports the following MCU interfaces:

### I²C

Two-wire serial communication interface commonly used for:

- Sensors
- EEPROMs
- GPIO expanders
- Low-speed peripherals

### SPI

High-speed synchronous serial interface commonly used for:

- Displays
- Memory devices
- Data converters
- High-performance sensors

### UART

Asynchronous serial communication interface commonly used for:

- Debug output
- Host communication
- External controllers
- Wireless modules

### ADC

Analog input connections that support:

- Sensor measurements
- Analog signal acquisition
- Voltage monitoring
- General-purpose analog experimentation

Refer to the schematic and connector pinout documentation for exact signal assignments.

---

## Developing New Hardware Modules

Students should use the companion repository:

```text
ece453-mcu-module
```

The module project provides the mechanical footprint, connector interface, and design framework necessary to create hardware that is compatible with the carrier board.

### Recommended Workflow

1. Create a new module design using the `ece453-mcu-module` project.
2. Implement the required circuitry for the project.
3. Connect the module to Module Site 0 or Module Site 1.
4. Develop firmware targeting the CY8CPROTO-063-BLE.
5. Test hardware and software functionality
