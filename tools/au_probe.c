#include <AudioToolbox/AudioToolbox.h>
#include <CoreFoundation/CoreFoundation.h>
#include <stdio.h>

static void print_fourcc(OSType value, char out[5]) {
    out[0] = (char)((value >> 24) & 0xFF);
    out[1] = (char)((value >> 16) & 0xFF);
    out[2] = (char)((value >> 8) & 0xFF);
    out[3] = (char)(value & 0xFF);
    out[4] = '\0';
}

int main(void) {
    AudioComponentDescription desc = {0};
    desc.componentType = 'aufx';
    desc.componentSubType = 'Gss1';
    desc.componentManufacturer = 'Open';
    desc.componentFlags = 0;
    desc.componentFlagsMask = 0;

    AudioComponent comp = AudioComponentFindNext(NULL, &desc);
    if (comp == NULL) {
        fprintf(stderr, "AudioComponentFindNext returned NULL\n");
        return 2;
    }

    AudioComponentDescription found = {0};
    OSStatus status = AudioComponentGetDescription(comp, &found);
    if (status != noErr) {
        fprintf(stderr, "AudioComponentGetDescription failed: %d\n", (int)status);
        return 3;
    }

    char type[5], subType[5], manufacturer[5];
    print_fourcc(found.componentType, type);
    print_fourcc(found.componentSubType, subType);
    print_fourcc(found.componentManufacturer, manufacturer);
    printf("Found component: %s / %s / %s\n", type, subType, manufacturer);

    CFStringRef name = NULL;
    status = AudioComponentCopyName(comp, &name);
    if (status != noErr) {
        fprintf(stderr, "AudioComponentCopyName failed: %d\n", (int)status);
    } else if (name != NULL) {
        char buffer[512];
        if (CFStringGetCString(name, buffer, sizeof(buffer), kCFStringEncodingUTF8))
            printf("Name: %s\n", buffer);
        CFRelease(name);
    }

    UInt32 version = 0;
    status = AudioComponentGetVersion(comp, &version);
    if (status != noErr) {
        fprintf(stderr, "AudioComponentGetVersion failed: %d\n", (int)status);
    } else {
        printf("Version: %u (0x%08x)\n", (unsigned)version, (unsigned)version);
    }

    return 0;
}
