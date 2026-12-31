// Swift 6 added the `Failure` associated type (and `Failure: Error`) to
// AsyncSequence and AsyncIteratorProtocol. iOS 16's libswift_Concurrency
// predates both requirements, so a rewritten client weak-links their
// requirement descriptors to NULL. The runtime already skips NULL
// descriptors when it instantiates resilient witness tables, but a client
// that asks for `Iterator.Failure` passes the NULL descriptor straight to
// swift_getAssociatedTypeWitness, which indexes the witness table with
// (0 - requirement base) and faults.
//
// The rewriter routes clients' runtime imports through these wrappers
// (shims/mobile/forced.txt). Every call passes through unchanged except a
// NULL associated-type/conformance requirement on those two protocols,
// which resolves to `any Error` and its self-conformance. That is the
// widest correct answer: iOS 16 iterators throw untyped `any Error`.
//
// SL (iOS 26 app on iOS 17.0) also reaches swift_getAssociatedTypeWitness
// with a NULL requirement descriptor (or a NULL witness-table entry) for
// newer SwiftUI protocols. Those are resolved from the conformance itself
// by ENCORE_TYPE_IN_CONFORMANCE (tweak/ios17/compat/AssociatedWitness17.c)
// and logged persistently to /private/var/tmp/encore-witness.log so the
// candidates can be inspected after a crash (stderr alone is lost).
#include <dlfcn.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <unistd.h>

#define ENCORE_WITNESS_LOG_PATH "/private/var/tmp/encore-witness.log"

__attribute__((visibility("hidden")))
void encoreWitnessLog(const char *format, ...) {
    va_list args;
    va_start(args, format);
    vfprintf(stderr, format, args);
    va_end(args);
    fputc(10, stderr);
    FILE *log = fopen(ENCORE_WITNESS_LOG_PATH, "a");
    if (log) {
        va_start(args, format);
        vfprintf(log, format, args);
        va_end(args);
        fputc(10, log);
        fflush(log);
        fsync(fileno(log));
        fclose(log);
    }
}

// Guarded relative-pointer read: conformance descriptor -> protocol
// descriptor -> protocol name. Returns "(unreadable)" on any doubt.
static const char *encoreProtocolName(const void *conformance) {
    if (!conformance || ((uintptr_t)conformance & 3))
        return "(unreadable)";
    const int32_t *descriptor = (const int32_t *)conformance;
    if (!descriptor[0])
        return "(unreadable)";
    const char *protocol = (const char *)descriptor + descriptor[0];
    if (((uintptr_t)protocol & 3))
        return "(unreadable)";
    const int32_t *fields = (const int32_t *)protocol;
    if (!fields[2])
        return "(unreadable)";
    const char *name = (const char *)&fields[2] + fields[2];
    for (size_t i = 0; i < 128; i++) {
        unsigned char c = (unsigned char)name[i];
        if (!c)
            return i ? name : "(unreadable)";
        if (c < 0x20 || c > 0x7e)
            return "(unreadable)";
    }
    return "(unreadable)";
}

typedef struct {
    const void *value;
    size_t state;
} MetadataResponse;

typedef MetadataResponse (*TypeWitnessFn)(size_t, void *, const void *,
                                          const void *, const void *);
typedef const void *(*ConformanceWitnessFn)(void *, const void *, const void *,
                                            const void *, const void *);
typedef const void *(*MangledNameFn)(const char *, size_t, const void *,
                                     const void *const *);

extern const char sequenceBase __asm__("_$sSciTL");
extern const char iteratorBase __asm__("_$sScITL");
extern const char errorSelfConformance __asm__("_$ss5ErrorWS");

static void *swiftCore(void) {
    static void *handle;
    if (!handle)
        handle = dlopen("/usr/lib/swift/libswiftCore.dylib", RTLD_LAZY | RTLD_NOLOAD);
    return handle;
}

static int failureRequirement(const void *base) {
    return base == &sequenceBase || base == &iteratorBase;
}

static const void *anyError(void) {
    static const void *metadata;
    if (!metadata) {
        MangledNameFn demangle = (MangledNameFn)dlsym(swiftCore(), "swift_getTypeByMangledNameInContext");
        if (demangle)
            metadata = demangle("s5Error_p", 9, NULL, NULL);
    }
    return metadata;
}

__attribute__((visibility("default")))
MetadataResponse swift_getAssociatedTypeWitness(size_t request, void *table,
                                                const void *type, const void *base,
                                                const void *requirement) {
    if (!requirement && failureRequirement(base)) {
        const void *error = anyError();
        if (error)
            return (MetadataResponse){error, 0};
    }
#ifdef ENCORE_TYPE_IN_CONFORMANCE        // tweak/ios17/compat/AssociatedWitness17.c
    else if (!requirement) {
        encoreWitnessLog("[EncoreLite] swift_getAssociatedTypeWitness NULL requirement request %zu table %p type %p base %p protocol %s",
                         request, table, type, base,
                         encoreProtocolName(table ? *(void *const *)table : NULL));
        const void *found = ENCORE_TYPE_IN_CONFORMANCE(table, type);
        encoreWitnessLog("[EncoreLite] swift_getAssociatedTypeWitness NULL requirement resolved %p", found);
        if (found)
            return (MetadataResponse){found, 0};
    } else if (table && base && requirement > base) {
        // Requirement descriptor present, but its witness-table entry is
        // NULL (weak-linked descriptor the runtime skipped). table[0] is
        // the conformance descriptor; entries follow it.
        ptrdiff_t index = ((const char *)requirement - (const char *)base) / 8;
        if (index >= 0 && index <= 256 && !((void *const *)table)[index + 1]) {
            encoreWitnessLog("[EncoreLite] swift_getAssociatedTypeWitness NULL witness entry request %zu index %td table %p type %p base %p requirement %p protocol %s",
                             request, index, table, type, base, requirement,
                             encoreProtocolName(*(void *const *)table));
            const void *found = ENCORE_TYPE_IN_CONFORMANCE(table, type);
            encoreWitnessLog("[EncoreLite] swift_getAssociatedTypeWitness NULL witness entry resolved %p", found);
            if (found)
                return (MetadataResponse){found, 0};
        }
    }
#endif
    static TypeWitnessFn original;
    if (!original)
        original = (TypeWitnessFn)dlsym(swiftCore(), "swift_getAssociatedTypeWitness");
    if (!requirement)
        encoreWitnessLog("[EncoreLite] swift_getAssociatedTypeWitness unresolved NULL requirement request %zu, calling original", request);
    return original(request, table, type, base, requirement);
}

__attribute__((visibility("default")))
const void *swift_getAssociatedConformanceWitness(void *table, const void *type,
                                                  const void *associated, const void *base,
                                                  const void *requirement) {
    if (!requirement && failureRequirement(base))
        return &errorSelfConformance;
    static ConformanceWitnessFn original;
    if (!original)
        original = (ConformanceWitnessFn)dlsym(swiftCore(), "swift_getAssociatedConformanceWitness");
    return original(table, type, associated, base, requirement);
}
