# Release Notes - p64h-opensbi v2.3.0

<!-- (c) 2026 Microchip Technology Inc. NOTE: this file is auto-generated. -->

## p64h-opensbi New Features - 2.3.0 (2026.10)

### Build Environment

####  6860 - Generate .lst disassembly listings during the build

- The build now produces `fw_dynamic.lst` and `fw_jump.lst` alongside the ELF files in
  `platform/generic/firmware/`, to aid debugging and crash-address lookup.
- Listings are generated with `objdump -D -S`, using the objdump from the toolchain sourced by the build so the disassembly always matches the toolchain that produced the firmware. Set the `OBJDUMP` environment variable to override.

### Toolchain

####  5905 - Upgraded the toolchain to LLVM 22.1.8 and GCC 16.1.0

- The toolchain, `P64hTools-2.3.0-x86_64-linux`, is automatically installed through the build.sh script or can be downloaded from https://github.com/pic64-hpsc-hx/p64h-toolchain/releases (under the Assets section) or from https://www.microchip.com/en-us/products/microprocessors/64-bit-mpus/pic64-hpsc/toolchain 
- If the toolchain is pre-installed, set the TOOLS_BASE_DIR environment variable to the pre-installed directory before running the build.sh script.



<!-- end p64h-opensbi v2.3.0 -->

# Release Notes - p64h-opensbi v1.8.0

<!-- (c) 2025 Microchip Technology Inc. NOTE: this file is auto-generated. -->

## p64h-opensbi New Features - 1.8.0 (2025.11)

### Summary

#### What's New

- Upgraded OpenSBI to version 1.7.0 
- Applied patches specific to PIC64H (see `p64h/patches` directory)
- Upgraded the toolchain to LLVM 21.1.0 and GCC 15.1.0

### Build Environment

####  4587 - Updated the common bash scripts under tools/bin

### P64H IPC support

####  5034 - Upgraded OpenSBI to version 1.7 and added support for IPC on P64H Hardware 

- Added ecall for interrupts check and status

### Toolchain

####  6655 - Upgraded the toolchain to LLVM 21.1.0 and GCC 15.1.0

- The toolchain, `P64hTools-1.8.0-x86_64-linux`, is automatically installed through the build.sh script or can be downloaded from https://www.microchip.com/en-us/products/microprocessors/64-bit-mpus/pic64-hpsc/toolchain 
- If the toolchain is pre-installed, set the TOOLS_BASE_DIR environment variable to the pre-installed directory before running the build.sh script.

## p64h-opensbi Bug Fixes - 1.8.0 (2025.11)

### Misc. Updates



<!-- end p64h-opensbi v1.8.0 -->

# Release Notes - p64h-opensbi v1.7.0

<!-- (c) 2025 Microchip Technology Inc. NOTE: this file is auto-generated. -->

## p64h-opensbi New Features - 1.7.0 (2025.05)

### Summary

#### Updated to upstream OpenSBI Version 1.6

### Misc. Updates

#### 3947 - Addition of install.sh script  

P64h repositories now contain an install.sh script. This bash script is used by other p64h projects to install release artifacts to the local workspace for compiling binaries and flash images as needed. These install scripts are also usable independently for manually installing artifacts, cloning, or linking a local workspace of its respective repository type. Please see ./tools/bin/REPO_NAME_install.sh for more detailed information.

<!-- end p64h-opensbi v1.7.0 -->
