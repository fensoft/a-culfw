# micro-ecc

Vendored from [kmackay/micro-ecc](https://github.com/kmackay/micro-ecc),
tag v2.0, commit `08896c7872c861617a1800de314efe29b7a6961b`.
See [LICENSE.txt](LICENSE.txt) for the BSD 2-clause license.

Only files required by the configured portable P-256 verifier are included;
assembly backends and unused Curve25519/Ed25519 implementations are omitted.

The Cube wrapper selects portable C, 32-bit words, optimization level 1 and
P-256 only. Firmware links only public-key validation and signature verification;
unused key agreement and signing functions are removed by section GC. The only
vendor change adds a CUBE_ECC_VERIFY_ONLY branch in platform-specific.inc to omit
the unnecessary default OS RNG and its platform dependencies.
