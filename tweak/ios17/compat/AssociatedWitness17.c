// shims/mobile/AssociatedWitness.c, and one more answer that iOS 17 needs.
//
// iOS 17 has the protocol CameraCaptureIntent, and iOS 18 gave it the associated type AppContext. The descriptor of that requirement is
// NULL here, so whoever asks for the type (our CameraCaptureIntent.appContext does, and Halide calls it as it opens) would make the runtime
// index the witness table with (0 - requirement base). The app's conformance names the type all the same: in its list of witnesses for
// requirements, where the runtime skips those it does not know.
//
// SL (iOS 26 app on iOS 17.0) reaches the same path through newer SwiftUI
// protocols whose conformances may name several requirements this iOS does
// not know. With a NULL descriptor there is no way to tell which one was
// asked for, so all unknown candidates are logged persistently (see
// encoreWitnessLog) and the first is used for now; the log then shows which
// candidate should be chosen in the next iteration.
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

static const void *typeInConformance(void *table, const void *type);
#define ENCORE_TYPE_IN_CONFORMANCE typeInConformance
#include "../../../shims/mobile/AssociatedWitness.c"

static const void *unsigned_(const void *pointer) { return (const void *)((uintptr_t)pointer & 0x7fffffffff); }    // of the system's types: signed

static const void *relative(const int32_t *field) {    // may go through a pointer (low bit); the next bit is for the caller
    if (!*field) return NULL;
    const uintptr_t to = (uintptr_t)field + (intptr_t)(*field & ~3);
    return *field & 1 ? *(const void *const *)to : (const void *)to;
}

static size_t mangledLength(const char *name) {
    size_t length = 0;
    while (name[length]) {
        const unsigned char c = (unsigned char)name[length];
        length += c >= 0x18 && c < 0x20 ? 9 : c < 0x18 ? 5 : 1;    // substitutions, as the demangler reads them
    }
    return length;
}

// swift/ABI/Metadata.h, TargetProtocolConformanceDescriptor
static const void *typeInConformance(void *table, const void *type) {
    const int32_t *conformance = table ? unsigned_(*(const void **)table) : NULL;
    if (!conformance || !type) {
        encoreWitnessLog("[EncoreLite] swift_getAssociatedTypeWitness typeInConformance: no conformance/type table %p type %p", table, type);
        return NULL;
    }
    const uint32_t flags = (uint32_t)conformance[3];
    if (!(flags & 1u << 16) || flags >> 24) {
        encoreWitnessLog("[EncoreLite] swift_getAssociatedTypeWitness typeInConformance: no witness list conformance %p protocol %s flags %x",
                         (const void *)conformance, encoreProtocolName(conformance), flags);
        return NULL;    // no such list; packs, which come before it
    }
    const int32_t *at = conformance + 4;
    if (flags & 1u << 6) at++;                                             // the module of a retroactive conformance
    at += 3 * (flags >> 8 & 0xff);                                         // the requirements of a conditional one
    const char *name = NULL; const char *unknown[16]; uint32_t unknowns = 0;
    for (uint32_t i = 0, count = (uint32_t)*at++; i < count; i++, at += 2) {
        const char *found = (const char *)(at + 1) + (at[1] & ~1);
        if (!(at[1] & 1) || relative(at) || *found == '\xff') continue;    // a function; a requirement that this iOS has; a conformance
        if (unknowns < 16) unknown[unknowns] = found;
        unknowns++;
        if (!name) name = found;                                           // several unknown: first for now, all logged below
    }
    if (!name) {
        encoreWitnessLog("[EncoreLite] swift_getAssociatedTypeWitness: no unknown requirement, conformance %p protocol %s",
                         (const void *)conformance, encoreProtocolName(conformance));
        return NULL;
    }
    encoreWitnessLog("[EncoreLite] swift_getAssociatedTypeWitness: %u unknown requirement(s), conformance %p protocol %s, using first",
                     unknowns, (const void *)conformance, encoreProtocolName(conformance));
    for (uint32_t i = 0; i < unknowns && i < 16; i++)
        encoreWitnessLog("[EncoreLite]   unknown[%u] %.*s%s", i, (int)mangledLength(unknown[i]), unknown[i],
                         unknown[i] == name ? " (chosen)" : "");
    MangledNameFn demangle = (MangledNameFn)dlsym(swiftCore(), "swift_getTypeByMangledNameInContext");
    const void *result = demangle ? demangle(name, mangledLength(name), NULL, NULL) : NULL;
    encoreWitnessLog("[EncoreLite] swift_getAssociatedTypeWitness: demangle %.*s -> %p",
                     (int)mangledLength(name), name, result);
    return result;
}
