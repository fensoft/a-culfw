# MAX Cube Ethernet + USB recovery v4

Recovery v4 authenticates updates with **ECDSA P-256/SHA-256**. The Cube contains
only a public verification key. The private key signs releases on the host or in
GitHub Actions and is never compiled into firmware. USB mass storage and Ethernet
HTTP recovery remain available together; only one transfer owns staging at once.

## Migration and hardware status

The Cube at 10.68.69.121 now runs **v11-dev-4 / recovery v4**, installed through
B02/ROM on 2026-12-01 with a fresh private backup and matching complete 256 KiB
flash readback. The physical Cube rejected a corrupted ECDSA signature with
HTTP 422, accepted the valid Ethernet update and restarted, then accepted the
same signed UF2 through its verified ATMEL USB disk and restarted again. Both
TCP2323 and USB COM4 reported v11-dev-4 / recovery v4 afterward. Ethernet needed
more than the initial 14-second check window after the USB update, then returned
without intervention. After the user's power-cycle and normal-startup retry
without holding the button, both Ethernet and USB returned v11-dev-4 / recovery
v4. An initial set of probes timed out; the subsequent checks passed without a
firmware change. The reason for that initial unreachability is not established.
Earlier v3 builds passed cold-start and USB mass-storage updates.

A v3 HMAC key cannot be converted to an asymmetric verification key. The v4
manifest and signature format are deliberately incompatible: do not send a v4
UF2 to a v3 loader, or install a v4 application by itself on v3. Migration requires
one complete **B02/ROM SAM-BA** installation containing the v4 bootloader,
application and signed manifest. Application addresses and staging geometry stay
the same. No device flash or GitHub secret upload is performed by key generation.

1. Retain the original internal/external flash backups and old provisioning key.
2. Build and sign a full v4 image using the new keypair, as shown below.
3. Send `B02` through the installed application's TCP2323 or USB command port.
4. Program `CUBE_RECOVERY_FULL.bin` using ROM SAM-BA at flash offset 0
   (CPU address 0x00100000), and verify the complete 256 KiB readback.
5. Set Boot from Flash (GPNVM2), restart, and check `V` reports `(Recovery: 4)`.
6. Test `B01`, signed Ethernet and USB updates before relying on remote recovery.

J1 remains the physical fallback if B02 cannot run. Keep the Cube accessible
during migration. Actual interrupted-power hardware testing remains outstanding.

## Signing key and public verification files

Install the host dependency from the Cube directory:

```sh
python -m pip install -r bootloader/tools/requirements.txt
```

Generate the private key **outside the repository and cloud-synced folders**,
and export only the public files into the bootloader directory:

```sh
python bootloader/tools/recovery_tool.py keygen \
  --directory /private/maxcube-signing --public-directory bootloader
```

The private output is `recovery-signing-key.pem` (PKCS8 PEM, P-256). Public outputs
are `bootloader/recovery-public-key.pem` and `bootloader/recovery_public_key.h`.
Both public files can be committed and distributed. Key generation is idempotent
and refuses to overwrite different existing files. Always give a separate public
output directory for production; the default single-directory output is useful
for disposable test fixtures only.

For this Windows installation the private key is in
`%LOCALAPPDATA%/maxcube2ha/signing/recovery-signing-key.pem`, outside Dropbox.
Its folder ACL is restricted to the owning Windows account and SYSTEM. Keep an
encrypted offline backup; the PEM itself is not password-encrypted because the
release job must use it unattended. Protect the host/storage accordingly. The
private key is not recoverable from the public key or from v4 firmware. Losing
it requires provisioning a new trusted public key through ROM. Key rotation and
version-based anti-rollback are not implemented.

Old v3 bootloaders, full images and internal-flash backups **still contain the
old HMAC secret**. Preserve them privately even after migration. New v4 loader
and full-image bytes contain only the public verification key, but personalized
full images are still excluded from public release artifacts.

## Store the private key in GitHub without making it public

Configured for `fensoft/a-culfw` on 2026-12-01: environment `firmware-release`
contains `CUBE_SIGNING_KEY_PEM`, permits only `v*` tags, requires approval from
`fensoft`, and disables administrator bypass. Self-review remains allowed so the
owner can approve their own releases. The key was validated against the tracked
public key and encrypted locally with GitHub's environment public key before
upload; the accepted update and persisted settings were verified. Release tags must include the matching workflow and public-key source files.

In the GitHub repository, open **Settings → Environments**, create
**firmware-release**, then:

1. Restrict its deployment branches/tags to your release tags (for example `v*`)
   and protect creation/modification of those tags with a repository ruleset.
2. Add a required reviewer before the signing job can access environment secrets.
   If another trusted reviewer is available, also prevent self-review.
3. Under **Environment secrets**, add **CUBE_SIGNING_KEY_PEM**. Its value must be
   the complete contents of the new `recovery-signing-key.pem`, including the
   BEGIN/END lines. This is the new asymmetric PEM, not the old HMAC binary.
4. Commit/push the public key, verifier, tooling and workflow changes, then create
   a release tag. Approve only a signing job whose tagged source you trust.

To upload the file without displaying its contents, GitHub CLI can read it on
standard input. From PowerShell with `gh` already authenticated:

```powershell
Get-Content -Raw "$env:LOCALAPPDATA/maxcube2ha/signing/recovery-signing-key.pem" |
  gh secret set CUBE_SIGNING_KEY_PEM --env firmware-release --repo fensoft/a-culfw
```

GitHub encrypts secrets before storage. Public repository readers cannot view
their values, and the web/API do not provide a plaintext readback after saving.
However, a workflow authorized to use a secret can access it during its step.
Someone who can change and run that workflow could exfiltrate it: protected
tags, environment approvals and review of workflow changes are essential. Log
masking is protection against accidental disclosure, not a security boundary.
Never print the key, put it in a repository variable, pass it as a command-line
value, cache it, or include it in an artifact. Do not paste it into chat.

The workflow exposes this secret only to the tag release's signing step. Build,
compile-check and pull-request jobs use only public files. The helper loads the
private PEM in memory, checks its public half matches the tracked PEM/header,
signs both supported Cube variants, and verifies the resulting UF2 files before
packaging. Missing/mismatched signing material stops the release. The ZIP
contains signatures and the public PEM, never a private key or full image.

See GitHub's [environment setup documentation](https://docs.github.com/en/actions/how-tos/deploy/configure-and-manage-deployments/manage-environments),
[secret documentation](https://docs.github.com/en/actions/concepts/security/secrets)
and [compromised runner guidance](https://docs.github.com/en/actions/concepts/security/compromised-runners).

## Normal remote and USB updates after migration

Public releases include `CUBE_RECOVERY.uf2` (normal credit limits) and
`cube_nocredit.uf2` (credit limits disabled), both for validated SAM7X256 Cube.
CUBEx4/SAM7X512 recovery is not validated and is not signed by this pipeline.
Raw application binaries are included for tooling, but the recovery endpoint
accepts signed UF2 only. The standalone release tool is beside this document;
install its adjacent `requirements.txt` before using it.

From the source Cube directory:

```sh
python bootloader/tools/recovery_tool.py verify \
  --public-key bootloader/recovery-public-key.pem recovery-output/CUBE_RECOVERY.uf2
python bootloader/tools/recovery_tool.py upload --host 10.68.69.121 \
  --public-key bootloader/recovery-public-key.pem --enter-recovery \
  recovery-output/CUBE_RECOVERY.uf2
```

`--enter-recovery` sends B01 to TCP2323. Omit it if already in recovery; use
`--port` for a different application command port. The tool authenticates the
package locally and checks the v4 HTTP endpoint before sending it. The Cube
installs and restarts automatically after accepting the complete package. Wait
and query `V` to verify return to the application; a timeout alone does not prove
rejection. Uploading/verifying an existing release never needs the private key.

The endpoint also accepts a fixed-length HTTP PUT to `/firmware`. Over USB,
copy the signed UF2 to the recovery drive. Its FAT volume is a virtual transport,
not persistent storage. Out-of-order/repeated sectors are supported; USB retries
of a complete transfer repeat authentication and pending-record commit after a
transient write/readback failure. Incomplete transfers release ownership after
a timeout. Both interfaces remain available until installation starts.

Recovery uses saved Ethernet settings. DHCP fallback after 30 seconds is
192.168.0.244/24, gateway 192.168.0.1; a later DHCP reply may replace it. Renewal
is not implemented during recovery. Use static settings for remote deployments
where appropriate. HTTP has no TLS; expose it only through a trusted LAN/VPN.

## Local build and signing

Use an ARM7-capable arm-none-eabi GCC toolchain with newlib/libnosys and GNU make.
`ARMBASE` contains arm-none-eabi/include and arm-none-eabi/lib; put bin on PATH.
Preserve the existing per-installation `bootloader/recovery_local.mk`. For a new
Cube, select an erased staging region from a read-only external flash backup:

```sh
python bootloader/tools/recovery_tool.py plan-staging \
  --backup recovery-output/CUBE_DATAFLASH_BACKUP.bin --page-size 264 \
  --pages 2048 --config bootloader/recovery_local.mk
make -C bootloader all ARMBASE=/path/to/toolchain
make OUTPUT=CUBE_BL LINK=CUBE_BL target ARMBASE=/path/to/toolchain \
  'LIBS=-Wl,--start-group -lc -lm -lgcc -lnosys -Wl,--end-group'
python bootloader/tools/recovery_tool.py package \
  --key /private/maxcube-signing/recovery-signing-key.pem --app CUBE_BL.bin \
  --bootloader bootloader/bootloader_CUBE.bin --output recovery-output
```

For an application-only UF2, omit `--bootloader`. Providing it additionally
creates the full ROM installation image and checks the loader contains the
matching public-key record. Shell continuations above use POSIX syntax; use one
line in PowerShell. Make tracks compiler flags, configuration and linker inputs.
Programming targets select the exact STAGE_PAGE/TRIAL image; clean/clean2/clean3
remove only that configuration's build directory, preserving legacy copied
binaries and parent application outputs.

## Layout, staging and interruption recovery

| CPU address | Purpose |
| --- | --- |
| 0x00100000..0x0010ffff | 64 KiB bootloader, locked against application updates |
| 0x00110000..0x0013feff | Up to 196352 application bytes |
| 0x0013ff00..0x0013ffff | Signed application manifest |

UF2 retains family 0x43554245 and 256-byte data blocks. Its **96-byte** manifest
at sector offset 288 contains 32 bytes of fields (CUBENET4, version 4, target,
length, CRC32 and reserved fields) plus a 64-byte big-endian r||s P-256 signature.
The signature covers SHA256(fields || complete unpadded application). CRC32 is
only an integrity check; ECDSA authorizes the firmware. Every block repeats the
manifest; target, bounds, ARM startup and duplicate contents are checked.

Staging requires 769 physical AT45 pages, using 256 bytes per page. This Cube has
2048 physical pages of 264 bytes and retains its selected pages **477..1245**.
Original settings/identity pages and AT45 spare bytes are preserved. The staging
ownership marker remains CUBESTG3 for compatible region ownership across the
migration; update manifests require CUBENET4. Unknown occupied staging data is
rejected rather than erased. Keep the read-only backup and local staging config.

The full staged image is authenticated before committing pending metadata and
again before installation. Installation invalidates the application manifest,
copies/verifies every internal page, authenticates the installed image and only
then writes its valid manifest and clears pending. Pending survives a reset for
retry; corrupt pending images are discarded so a fresh upload can proceed.

If a torn first reservation prevents claiming an otherwise erased region, an
explicit signed USB-only repair package is available:

```sh
python bootloader/tools/recovery_tool.py repair-staging \
  --key /private/maxcube-signing/recovery-signing-key.pem \
  --confirm-owner-reset --output repair.uf2
```

This never permits network repair and refuses to reset ownership if the image
region is not erased. It authenticates its maintenance fields with the same
public key and cannot be installed as an application.

The volatile remap probe, NRST low-then-high wait, disabled user-reset detection
and handoff without a standalone peripheral reset remain required startup
protections. Do not remove them during future bootloader changes.

## Validation

The portable recovery runner covers SHA256 vectors, P-256 signatures (including
Q=G and Q=-G), invalid public points/scalars, Python-to-C package interoperability,
layout/bounds, duplicate retries, interruption/corruption, USB, HTTP, DHCP and
Ethernet frame parsing. Fixtures are disposable: tests never discover/read an
installed signing key or private flash backup. Release tests cover key binding,
secret exclusion and public package verification. CI runs these before release.

```sh
python bootloader/tests/run.py cc
python bootloader/tests/test_makefile.py
python -m unittest discover -s ../../scripts -p 'test_*.py'
```
