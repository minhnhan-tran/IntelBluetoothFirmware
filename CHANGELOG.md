# Changelog

All notable changes to the IntelBT kexts (IntelBTPatcher, IntelBluetoothFirmware,
IntelBluetoothInjector). They share one version (`MODULE_VERSION`). Format follows
Keep a Changelog.

## [2.6.4] — 2026-12-09

### Fixed

- IntelBTPatcher: clear `BinaryModPatchFlags::LocalOnly` (`flags = 0`, `SectionDisabled`) on
  the `bluetoothd`/`nearbyd` `UserPatcher` patches so Lilu's `cs_validate_range` page hook
  applies them to standalone binaries instead of skipping them.

## [2.6.3] — 2026-12-09

### Fixed

- IntelBTPatcher: remap unknown LE advertising channel 40 (0x28) to channel 37 (0x25) in
  `/usr/sbin/bluetoothd` and accept channel 40 alongside `{37, 38, 39}` in
  `/usr/libexec/nearbyd` (`MAX_OF_MEAN_CHAN_FILTER::filter`) via Lilu `UserPatcher` (opt-out
  with `-ibtnochanfix`). USB Intel BT controllers lack Broadcom's vendor channel field and tag
  all advertisements as Ch 40, which previously kept `nearbyd`'s `#threshold-detector` at
  `-200 dBm` and blocked Continuity Camera `Near` detection.

## [2.6.2] — 2026-12-03

### Changed

- IntelBTPatcher: bumped `maxKernel` from `KernelVersion::Tahoe` (Darwin 25) to Darwin 27 (macOS 27).

## [2.6.1] — 2026-11-16

### Fixed

- IntelBTPatcher: keep the host's own LE random address. On Tahoe, bluetoothd sets its resolvable
  private address (LE Set Random Address 0x2005) before the scan parameters, but the patcher still
  replaced it with its fixed fallback address. The iPhone then couldn't resolve the Mac when the
  Mac initiated, so with 2.6.0's resolving list the connection came up but encryption failed with
  PIN or Key Missing (0x06). The fallback is now sent only if the host hasn't set a random address
  since the last HCI reset.

### Added

- `scripts/ibt-irk.sh oc|oc-remove <config.plist>`: persist the current `ibt-irk` value through
  OpenCore `NVRAM > Add` (with a `Delete` entry, and a backup of the config) for machines where
  NVRAM written from macOS doesn't survive a reboot.

## [2.6.0] — 2026-11-16

### Added

- IntelBTPatcher: optional LE resolving-list programming for Instant Hotspot. bluetoothd never fills
  the controller resolving list on third-party controllers. It resolves the iPhone's rotating address
  (RPA) in software and puts only the identity address in the accept list, so Mac-initiated LE
  connections to the iPhone time out (status 702). With a peer IRK supplied via boot-arg
  `ibtirk=` or NVRAM `ibt-irk` (format `[P|R]AABBCCDDEEFF:<32 hex IRK>[,...]`, up to 4 peers),
  the patcher injects LE Add Device To Resolving List (0x2027) and LE Set Address Resolution Enable
  (0x202D) once after each HCI reset, before the first LE Set Event Mask, while scanning and
  advertising are still off. The key is never logged. No key means no change.
- `scripts/ibt-irk.sh`: list/set/clear the NVRAM key from the System keychain `BluetoothLE`
  items (`Remote IRK`) without printing key values.

## [2.5.3] — 2026-11-16

### Added

- IntelBTPatcher: HCI event parser (inactive, see Fixed). Would parse LE advertising reports (legacy and extended) and LE
  connection-complete events, and flags adverts matching the host's accept list.
- IntelBTPatcher: counters/logging of privacy commands (resolving list, address
  resolution) and a `RandomState` summary line at each LE scan/connect command.

### Fixed

- IntelBTPatcher: the USB interrupt-pipe hook is no longer routed. With the symbol resolving it
  panicked macOS 26 at boot (`IOGMD: not wired for the IODMACommand`, IOUSBHostFamily). The event
  parser stays compiled in but inactive.

### Changed

- IntelBTPatcher: the random-address injection also triggers on LE Set Extended
  Scan Parameters (0x2041), not only the legacy LE Set Scan Parameters (0x200B).

## [2.5.0]

- Upstream baseline.
