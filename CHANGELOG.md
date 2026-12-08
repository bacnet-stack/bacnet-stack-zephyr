# BACnet Stack Zephry OS ChangeLog

BACnet open source protocol stack C library module used with Zephyr OS

All notable changes to this project will be documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

The git repository is hosted at the following site:
* https://github.com/bacnet-stack/bacnet-stack-zephyr

## [Unreleased]

### Security

### Removed
* Removed zephyr copy of the BACnet basic objects and server framework
  and placed them into BACnet Protocol Stack library.

### Fixed
* Fixed `bacnet_storage_handler.name` to use `BACNET_STORAGE_BASE_NAME`
  instead of `"bacnet"` so `settings_load_subtree()` matches stored keys.
  Set the Kconfig default of `BACNET_SETTINGS_BASE_NAME` to
  `BACNET_STORAGE_BASE_NAME` and added unit tests for the handler name and
  storage roundtrip. (#97)
* Fixed Zephyr unit test `CMakeLists.txt` files to match upstream
  `bacnet-stack` test changes. Added `property_test.c` and its include path to
  the `calendar`, `color_object`, `color_temperature`, and `lsp` tests. Added
  missing compile definitions to the `av`, `awf`, `bacdevobjpropref`, `lo`,
  and `netport` tests. (#92)
* Fixed BACnet/IP datalink startup to use an existing IPv4 address, or wait
  for the address-added event on the selected interface (subscribing before
  starting DHCP so the event is not missed). Fixed the b-asc sample to build
  for native_sim on Zephyr versions using either the ETH_NATIVE_POSIX or
  ETH_NATIVE_TAP Ethernet driver.
* Fixed pipeline unit test and samples build by adding shed_level and
  timer_value source files to various CMakeLists. Also fixed the
  workspace path in the Docker container for building and save
  the build logs as artifacts for debugging failures. (#61)
* Fixed bacnet shell property value JSON for empty arrays and lists. (#55)
* Fixed bacnet shell property value JSON for arrays and lists. (#54)
* Fixed missing config defines. Added Loop object and MAX_APDU
  to BACnet Kconfig options and CMakeLists.txt defines. (#53)
* Fixed compile in BACnet/IP subsys using CONFIG_POSIX_API=y. (#47)
* Fixed missing const in bip6-init.c and used zsock API.
  Replaced inet_ntoa with net_addr_ntop. Removed unnecessary select NET_SOCKETS_POSIX_NAMES. (#46)
* Fixed the BACnet light override clear shell command. (#44)
* Fixed our interface to Zephyr net manager API changes in v4.2.0. (#40)
* Fixed samples: subsys: nvs: stm32 overlays fixup.
  Don't try to delete storage partitions that doesn't exist anymore. (#39)
* Fixed warning from using FD_ISSET instead of ZSOCK_FD_ISSET. (#37)
* Fixed readme for sample projects. Fixed JSON for bacnet objects
  sub command in shell. (#31)
* Fixed network port object all datalink builds. (#26)
* Fixed basic device object to support fixes from upstream for
  BACnetARRAY and DCC and RD names.
* Fixed BACnet Basic server application thread by increasing stack size
  to avoid stack overflow.

### Changed
* Changed default Kconfig limits in `zephyr/Kconfig` to reduce RAM usage:
  `BACNET_FILE_ALLOWED_DIRS_MAX` to 2, `BACNET_FILE_ALLOWED_DIR_LEN_MAX` to
  64, `MAX_TREND_LOGS` to 1, and `TL_MAX_ENTRIES` to 32. Reduced IPv6 defaults
  in `zephyr/subsys/bacnet_datalink/Kconfig`: `MAX_BBMD6_ENTRIES` to 5,
  `MAX_FD6_ENTRIES` to 5, and `BVLC6_PENDING_PDU_MAX` to 1.
* Change the settings restore to load only BACnet settings by using
  bacnet_storage_handler.name feature.
* Changed the number of sample board builds for twister to reduce minutes.
* Changed pipeline to use container ghcr.io/zephyrproject-rtos/ci:v0.26-branch
  and build tests and samples using twister for Zephyr OS version 3.7 LTS
  which is built on ubuntu 22.04 image.
* Changed clang-format and pre-commit to use the style of the
  BACnet Stack library.
* Changed .gitignore with settings from Zephyr OS project.
* Changed gitignore to ignore the build folder.

### Added
* Added Kconfig options and CMake compile definitions for BACnet stack limits
  and `BACAPP_*` datatype flags. Included limits for object creation,
  write-property nesting, file paths, RAMFS padding, state name lists,
  IPv6 BBMD and VMAC tables, and basic object arrays. Fixed the
  `CONFIG_BACAPP_LOG_RECORD` macro mapping in `zephyr/CMakeLists.txt`. (#96)
* Added the `bacnet light blink set`, `blink get`, `blink enable`,
  `egress set`, and `egress get` shell commands with an optional blink count
  that defaults to 65535. Changed `blink warn`, `warn_off`, and
  `warn_relinquish` to take only `<instance> [priority]` and use the stored
  blink and egress values. Replaced `strtoul()` and `strtod()` in the lighting
  output shell with `shell_strtoul()`-based range-checked argument parsers.
  (#94, #95)
* Added the `BZLL_RECEIVE_PACKET_COUNT` and `DLMSTP_MAX_INFO_FRAMES` Kconfig
  options and their compile definitions in `zephyr/CMakeLists.txt`. Removed
  the `BACNET_DATALINK_SETTINGS` menuconfig wrapper and unused `cobs.c` test
  source entry. (#93)
* Added the `bacnet_lock()` and `bacnet_unlock()` recursive mutex functions
  and shell lock wrapper macros in `bacnet_shell.h`. Updated all BACnet shell
  handlers and profile samples to hold the lock around stack access. Added a
  `native_sim` concurrency test. (#91)
* Added bacnet_storage_erase() regression tests for recovery from corrupt
  storage, preservation of flash outside the settings partition, flash error
  propagation, and the refusal to erase the XIP firmware image, using the
  flash simulator on native_sim and qemu_cortex_m3.
* Added optional `bacnet file` shell commands for listing and inspecting File
  objects, hex stream reads and writes, xxd-compatible dumps, chunked JSON
  import/export with CRC32, and read-only JSON decoding of configured backup
  files with typed CreateObject initial values.
  Backup decoding accepts the concatenated CreateObject service-request
  parameter encodings written by `Device_Start_Backup()` (without APDU headers
  or per-record length prefixes); POSIX truncation remains unsupported.
* Added "bacnet property" shell command with list, size, and value options.
  The value option can list all the property values of any internal object,
  and read or write any specific property values that are writable.
  The output is in JSON format.(#52)
* Added all the basic object property value data types supported
  for B-ASC sample. (#52)
* Added BACnet Application Specific Control (B-ASC) sample. (#51)
* Added timer and audit-log objects to basic server. (#51)
* Added Model_Name config to the Kconfig for basic BACnet device. (#50)
* Added KERNEL_VERSION_MAJOR check in samples DTS overlay files to handle
  changes in Zephyr OS version 4. (#48)
* Added shell command for lighting output overridden and tracking value. (#41)
* Added BACnet zephyr shell for device date, time, and lighting
  output object. (#36)
* Added BACDL ZIGBEE and BSC datalink defines to Kconfig & CMakeLists.txt (#35)
* Added baclog, you-are, who-am-i, create-object, delete-object, write-group,
  bramfs, bsramfs, and color-rgb modules to cmake. (#35)
* Added zephyr settings_handler to restore data using settings_load()
  after initialization. Changed shell for bacnet settings and storage
  get and set values to use BACnet Stack parse and snprintf.
  Added BACnet settings subsys to zephyr sample profiles
  B-LD B-LS B-SA and B-SS. (#33)
* Added BACnet Settings subys into the profile samples (#30)
* Added espressif and rpi_pico HAL to west for more sample testing.
* Added Load Control object to zephyr basic device
* Added BACnet Storage configuration NVS for storing BACnet settings.
  Added overlay for nucleo_f429zi board to place storage map at the
  correct place in memory. (#22)
* Added BACDL_CUSTOM and BACDL_MULTIPLE to Kconfig for datalink options.
* Added BACnet Lighting Device B-LD profile sample
* Added BACnet Lighting Supervisor B-LS profile sample. (#21)

## [1.4.0] - 2024-11-11
* Initial release of BACnet Stack v1.4 on Zephyr v3.7.0
