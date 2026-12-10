/* Assembly-safe build selection. Never enable investigation features by default. */
#ifndef CUBE_DIAGNOSTICS_CONFIG_H
#define CUBE_DIAGNOSTICS_CONFIG_H

#define CUBE_DIAG_VALID_RAW(x) CUBE_DIAG_VALID_ ## x
#define CUBE_DIAG_VALID(x) CUBE_DIAG_VALID_RAW(x)
#define CUBE_DIAG_VALID_ 1
#define CUBE_DIAG_VALID_0 1
#define CUBE_DIAG_VALID_1 1
#define CUBE_DIAG_VALUE_RAW(x) CUBE_DIAG_VALUE_ ## x
#define CUBE_DIAG_VALUE(x) CUBE_DIAG_VALUE_RAW(x)
#define CUBE_DIAG_VALUE_ 1
#define CUBE_DIAG_VALUE_0 0
#define CUBE_DIAG_VALUE_1 1

#ifdef CUBE_RADIO_DIAGNOSTICS
#if !CUBE_DIAG_VALID(CUBE_RADIO_DIAGNOSTICS)
#error CUBE_RADIO_DIAGNOSTICS must be empty,0 or1
#endif
#if CUBE_DIAG_VALUE(CUBE_RADIO_DIAGNOSTICS)
#define CUBE_DIAG_LEGACY_STATE 1
#else
#define CUBE_DIAG_LEGACY_STATE 0
#endif
#endif
#ifndef CUBE_DIAGNOSTICS
#ifdef CUBE_RADIO_DIAGNOSTICS
#define CUBE_DIAGNOSTICS CUBE_DIAG_LEGACY_STATE
#else
#define CUBE_DIAGNOSTICS 0
#endif
#endif
#if !CUBE_DIAG_VALID(CUBE_DIAGNOSTICS)
#error CUBE_DIAGNOSTICS must be empty,0 or1
#endif
#if CUBE_DIAG_VALUE(CUBE_DIAGNOSTICS)
#undef CUBE_DIAGNOSTICS
#define CUBE_DIAGNOSTICS 1
#else
#undef CUBE_DIAGNOSTICS
#define CUBE_DIAGNOSTICS 0
#endif
#if defined(CUBE_RADIO_DIAGNOSTICS) && CUBE_DIAGNOSTICS != CUBE_DIAG_LEGACY_STATE
#error Conflicting diagnostic build options
#endif
#if defined(CUBE_INCIDENT_JOURNAL) && !CUBE_DIAGNOSTICS
#error Incident journal requires CUBE_DIAGNOSTICS=1
#endif
#if CUBE_DIAGNOSTICS && !defined(CUBE_RECOVERY)
#undef CUBE_RADIO_DIAGNOSTICS
#define CUBE_RADIO_DIAGNOSTICS 1
#else
/* Existing presence-tested hooks remain truly absent for explicit legacy0. */
#undef CUBE_RADIO_DIAGNOSTICS
#endif
#undef CUBE_DIAG_VALID_RAW
#undef CUBE_DIAG_VALID
#undef CUBE_DIAG_VALID_
#undef CUBE_DIAG_VALID_0
#undef CUBE_DIAG_VALID_1
#undef CUBE_DIAG_VALUE_RAW
#undef CUBE_DIAG_VALUE
#undef CUBE_DIAG_VALUE_
#undef CUBE_DIAG_VALUE_0
#undef CUBE_DIAG_VALUE_1
#undef CUBE_DIAG_LEGACY_STATE
#endif
